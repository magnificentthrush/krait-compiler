"""Run three-address code, as printed by krait --tac or --tac-opt.

    python tests/tac_interpreter.py program.tac             run it
    python tests/tac_interpreter.py --globals program.tac   run it, then a line "=====" and the globals
    krait --tac program.py | python tests/tac_interpreter.py -

The tests use it to check that the code does what Python does, before there is
an x86 back end, and that the optimizer does not change what a program does.
It follows the meaning of each instruction given in src/backend/tac.h.
"""
import ast
import re
import sys

TOKEN = re.compile(r'"(?:[^"\\]|\\.)*"|\S+')
BINARY = {"+", "-", "*", "/", "//", "%", "**", "==", "!=", "<", "<=", ">", ">="}


class KraitError(Exception):
    """A runtime error of the compiled program."""


class KList:
    def __init__(self, elem_size, items=None):
        self.elem_size = elem_size
        self.items = items if items is not None else []


class KObject:
    def __init__(self, size):
        self.size = size
        self.fields = {}


class Address:
    """Where a list element is: krait_list_at, krait_list_push, krait_list_pop."""

    def __init__(self, items, index):
        self.items = items
        self.index = index


def wrap(value):
    """int is 32 bits."""
    if isinstance(value, int):
        value &= 0xFFFFFFFF
        return value - (1 << 32) if value >= 1 << 31 else value
    return value


def is_ref(value):
    return value is None or isinstance(value, (str, KList, KObject, Address))


def strip_comment(line):
    in_string = escaped = False
    for i, c in enumerate(line):
        if in_string:
            if escaped:
                escaped = False
            elif c == "\\":
                escaped = True
            elif c == '"':
                in_string = False
        elif c == '"':
            in_string = True
        elif c == "#":
            return line[:i].rstrip()
    return line.rstrip()


def default(type_text):
    if type_text in ("int", "bool"):
        return 0
    if type_text == "float":
        return 0.0
    return None


class Function:
    def __init__(self, name, params):
        self.name = name
        self.params = params            # names
        self.locals = {}                # name -> starting value
        self.code = []                  # (kind, fields)
        self.labels = {}                # label -> index in code


class Program:
    def __init__(self, text):
        self.globals = {}
        self.global_types = {}
        self.funcs = {}
        func = None
        for raw in text.splitlines():
            line = strip_comment(raw)
            if not line.strip():
                continue
            m = re.match(r"(global|\s+local) (\S+): (\S+)", line)
            if m:
                if m.group(1) == "global":
                    self.globals[m.group(2)] = default(m.group(3))
                    self.global_types[m.group(2)] = m.group(3)
                else:
                    func.locals[m.group(2)] = default(m.group(3))
                continue
            m = re.match(r"function (\S+)\((.*?)\)", line)
            if m:
                params = [p.split(":")[0].strip() for p in m.group(2).split(",") if p.strip()]
                func = self.funcs[m.group(1)] = Function(m.group(1), params)
                continue
            m = re.match(r"L(\d+):$", line)
            if m:
                func.labels[int(m.group(1))] = len(func.code)
                continue
            func.code.append(parse_instr(line.strip()))


def parse_operand(text):
    if text.startswith('"'):
        return ("const", ast.literal_eval(text))
    if text == "None":
        return ("const", None)
    if re.fullmatch(r"t\d+", text):
        return ("temp", text)
    if re.fullmatch(r"-?\d+", text):
        return ("const", int(text))
    if re.fullmatch(r"-?(\d+\.\d*|\d+(\.\d*)?e[-+]?\d+|inf|nan)", text):
        return ("const", float(text))
    return ("var", text)


def parse_instr(line):
    m = re.fullmatch(r"goto L(\d+)", line)
    if m:
        return ("goto", int(m.group(1)))
    m = re.fullmatch(r"(if|ifFalse) (\S+) goto L(\d+)", line)
    if m:
        return (m.group(1), parse_operand(m.group(2)), int(m.group(3)))
    m = re.fullmatch(r"(check|param) (.+)", line)
    if m:
        return (m.group(1), parse_operand(m.group(2)))
    m = re.fullmatch(r"return(?: (.+))?", line)
    if m:
        return ("return", parse_operand(m.group(1)) if m.group(1) else None)
    m = re.fullmatch(r"(?:(\S+) = )?call (\S+), (\d+)", line)
    if m:
        return ("call", parse_operand(m.group(1)) if m.group(1) else None, m.group(2),
                int(m.group(3)))
    m = re.fullmatch(r"\*\((\S+) \+ (\d+)\) = (.+)", line)
    if m:
        return ("store", parse_operand(m.group(1)), int(m.group(2)), parse_operand(m.group(3)))
    m = re.fullmatch(r"(\S+) = \*\((\S+) \+ (\d+)\)", line)
    if m:
        return ("load", parse_operand(m.group(1)), parse_operand(m.group(2)), int(m.group(3)))

    target, rhs = line.split(" = ", 1)
    target = parse_operand(target)
    words = TOKEN.findall(rhs)
    if len(words) == 3 and words[1] in BINARY:
        return ("binary", target, words[1], parse_operand(words[0]), parse_operand(words[2]))
    if len(words) == 2 and words[0] in ("not", "(float)", "(int)"):
        return ("unary", target, words[0], parse_operand(words[1]))
    if len(words) == 1 and words[0].startswith("-") and not re.match(r"-[\d.]", words[0]):
        return ("unary", target, "-", parse_operand(words[0][1:]))
    if len(words) == 1:
        return ("copy", target, parse_operand(words[0]))
    raise SyntaxError(f"cannot read: {line}")


def text_of(value, kind):
    if kind == "bool":
        return "True" if value else "False"
    if kind == "float":
        return repr(float(value))
    return str(value)


def divide(op, a, b):
    if b == 0:
        raise KraitError("division by zero")
    if op == "/":
        return a / b
    return a // b if op == "//" else a % b


class Machine:
    def __init__(self, program, out):
        self.program = program
        self.out = out
        self.steps = 0

    def run(self):
        self.call(self.program.funcs["<main>"], [])

    # ---- runtime library ---------------------------------------------------

    def runtime(self, name, args):
        out = self.out
        if name == "krait_print_int":
            out.write(text_of(args[0], "int"))
        elif name == "krait_print_bool":
            out.write(text_of(args[0], "bool"))
        elif name == "krait_print_float":
            out.write(text_of(args[0], "float"))
        elif name == "krait_print_str":
            out.write(args[0])
        elif name == "krait_input":
            line = sys.stdin.readline()
            return line[:-1] if line.endswith("\n") else line
        elif name == "krait_str_concat":
            return args[0] + args[1]
        elif name == "krait_str_compare":
            return (args[0] > args[1]) - (args[0] < args[1])
        elif name == "krait_str_len":
            return len(args[0].encode("utf-8"))
        elif name == "krait_str_index":
            s, i = args
            if not -len(s) <= i < len(s):
                raise KraitError("string index out of range")
            return s[i]
        elif name == "krait_str_from_int":
            return text_of(args[0], "int")
        elif name == "krait_str_from_bool":
            return text_of(args[0], "bool")
        elif name == "krait_str_from_float":
            return text_of(args[0], "float")
        elif name == "krait_int_from_str":
            try:
                return wrap(int(args[0]))
            except ValueError:
                raise KraitError(f"invalid literal for int(): {args[0]!r}")
        elif name == "krait_float_from_str":
            try:
                return float(args[0])
            except ValueError:
                raise KraitError(f"could not convert string to float: {args[0]!r}")
        elif name == "krait_list_new":
            return KList(args[0])
        elif name == "krait_list_len":
            return len(args[0].items)
        elif name == "krait_list_at":
            items, i = args[0].items, args[1]
            if not -len(items) <= i < len(items):
                raise KraitError("list index out of range")
            return Address(items, i % len(items))
        elif name == "krait_list_push":
            lst = args[0]
            lst.items.append(0.0 if lst.elem_size == 8 else 0)
            return Address(lst.items, len(lst.items) - 1)
        elif name == "krait_list_pop":
            if not args[0].items:
                raise KraitError("pop from empty list")
            return Address([args[0].items.pop()], 0)
        elif name == "krait_list_repeat":
            return KList(args[0].elem_size, args[0].items * max(args[1], 0))
        elif name == "krait_new":
            return KObject(args[0])
        else:
            raise SyntaxError(f"unknown runtime function {name}")
        return None

    # ---- functions ---------------------------------------------------------

    def call(self, func, args):
        frame = dict(func.locals)
        frame.update(zip(func.params, args))
        temps = {}
        params = []
        is_main = func.name == "<main>"
        globals_ = self.program.globals

        def read(o):
            kind, value = o
            if kind == "const":
                return value
            if kind == "temp":
                return temps[value]
            if not is_main and value in frame:
                return frame[value]
            return globals_[value]

        def write(o, value):
            kind, name = o
            if kind == "temp":
                temps[name] = value
            elif not is_main and name in frame:
                frame[name] = value
            else:
                globals_[name] = value

        pc = 0
        code = func.code
        while pc < len(code):
            self.steps += 1
            if self.steps > 50_000_000:
                raise KraitError("the program runs too long")
            ins = code[pc]
            pc += 1
            kind = ins[0]
            if kind == "copy":
                write(ins[1], read(ins[2]))
            elif kind == "binary":
                _, r, op, a, b = ins
                x, y = read(a), read(b)
                if op in ("==", "!="):
                    same = x is y if is_ref(x) or is_ref(y) else x == y
                    value = int(same if op == "==" else not same)
                elif op == "<":
                    value = int(x < y)
                elif op == "<=":
                    value = int(x <= y)
                elif op == ">":
                    value = int(x > y)
                elif op == ">=":
                    value = int(x >= y)
                elif op in ("/", "//", "%"):
                    value = divide(op, x, y)
                elif op == "+":
                    value = x + y
                elif op == "-":
                    value = x - y
                elif op == "*":
                    value = x * y
                else:
                    value = x ** y
                write(r, wrap(value))
            elif kind == "unary":
                _, r, op, a = ins
                x = read(a)
                if op == "not":
                    value = int(not x)
                elif op == "(float)":
                    value = float(x)
                elif op == "(int)":
                    value = wrap(int(x))
                else:
                    value = wrap(-x)
                write(r, value)
            elif kind == "goto":
                pc = func.labels[ins[1]]
            elif kind == "if":
                if read(ins[1]):
                    pc = func.labels[ins[2]]
            elif kind == "ifFalse":
                if not read(ins[1]):
                    pc = func.labels[ins[2]]
            elif kind == "load":
                _, r, a, offset = ins
                place = read(a)
                if isinstance(place, Address):
                    write(r, place.items[place.index])
                else:
                    write(r, place.fields.get(offset, 0))
            elif kind == "store":
                _, a, offset, b = ins
                place = read(a)
                if isinstance(place, Address):
                    place.items[place.index] = read(b)
                else:
                    place.fields[offset] = read(b)
            elif kind == "check":
                if read(ins[1]) is None:
                    raise KraitError("'NoneType' object has no attribute")
            elif kind == "param":
                params.append(read(ins[1]))
            elif kind == "call":
                _, r, name, nargs = ins
                args = params[len(params) - nargs:]
                del params[len(params) - nargs:]
                if name in self.program.funcs:
                    value = self.call(self.program.funcs[name], args)
                else:
                    value = self.runtime(name, args)
                if r:
                    write(r, value)
            elif kind == "return":
                return read(ins[1]) if ins[1] else None
        return None


def show_globals(program, out):
    for name, kind in program.global_types.items():
        value = program.globals[name]
        if kind in ("int", "bool", "float"):
            out.write(f"{name} = {text_of(value, kind)}\n")
        elif kind == "str":
            out.write(f"{name} = {value!r}\n")


def main():
    args = sys.argv[1:]
    globals_wanted = "--globals" in args
    files = [a for a in args if a != "--globals"]
    if len(files) != 1:
        sys.exit(__doc__)
    text = sys.stdin.read() if files[0] == "-" else open(files[0], encoding="utf-8").read()
    program = Program(text)
    sys.setrecursionlimit(20000)
    try:
        Machine(program, sys.stdout).run()
    except KraitError as error:
        sys.stdout.flush()
        print(f"error: {error}", file=sys.stderr)
        sys.exit(1)
    if globals_wanted:
        sys.stdout.write("\n=====\n")
        show_globals(program, sys.stdout)


if __name__ == "__main__":
    main()
