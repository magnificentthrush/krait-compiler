"""Krait test runner.

    python tests/run_tests.py            run everything
    python tests/run_tests.py --update   save the current output as expected

Each folder below holds small programs. The compiler's output for NAME.py must
match NAME.expected. Programs named bad_*.py must be rejected with exit code 1,
and all others must be accepted with exit code 0.

Every program Krait accepts must also be a valid Python program, so accepted
programs are run with Python too.
"""
import glob
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
KRAIT = os.path.join(ROOT, "build", "krait.exe" if os.name == "nt" else "krait")

PHASES = {
    "lexer": ["--tokens"],
    "parser": ["--ast"],
    "symbols": ["--symbols"],
    "semantic": ["--typed-ast"],
    "tac": ["--tac"],
}
INTERPRETER = os.path.join(ROOT, "tests", "tac_interpreter.py")

# Prints the globals of a Python program the way tac_interpreter.py --globals does.
PYTHON_GLOBALS = """
import runpy, sys
values = runpy.run_path(sys.argv[1], run_name="__main__")
for name in sys.argv[2:]:
    if name in values:
        v = values[name]
        print(name, "=", repr(v) if isinstance(v, (str, float)) else v)
"""


def run(command):
    result = subprocess.run(command, cwd=ROOT, capture_output=True, stdin=subprocess.DEVNULL)
    output = (result.stdout + result.stderr).decode("utf-8", "replace")
    return result.returncode, output.replace("\r\n", "\n")


def programs(*folder):
    found = glob.glob(os.path.join(ROOT, *folder, "*.py"))
    return [os.path.relpath(p, ROOT).replace(os.sep, "/") for p in sorted(found)]


def check_expected(path, flags, update):
    code, output = run([KRAIT, *flags, path])
    wanted = 1 if os.path.basename(path).startswith("bad_") else 0
    if code != wanted:
        return f"exit code {code}, expected {wanted}\n{output}"

    expected_path = os.path.join(ROOT, path[:-3] + ".expected")
    if update:
        with open(expected_path, "w", encoding="utf-8", newline="\n") as f:
            f.write(output)
        return None
    if not os.path.exists(expected_path):
        return "no .expected file, run with --update"
    with open(expected_path, encoding="utf-8") as f:
        expected = f.read()
    if output != expected:
        return f"output changed\n--- expected\n{expected}\n--- got\n{output}"
    return None


def run_tac(path, flags, *interpreter_flags):
    """Compile to three-address code and run it. Returns (problem, output)."""
    code, tac = run([KRAIT, *flags, path])
    if code:
        return f"krait {' '.join(flags)} failed with exit code {code}\n{tac}", None
    result = subprocess.run([sys.executable, INTERPRETER, *interpreter_flags, "-"], cwd=ROOT,
                            input=tac, capture_output=True, text=True)
    if result.returncode:
        return f"the three-address code failed\n{result.stdout}{result.stderr}", None
    return None, result.stdout


def check_tac_globals(path):
    """The globals after running the three-address code are those Python gets."""
    problem, output = run_tac(path, ["--tac"], "--globals")
    if problem:
        return problem
    lines = output.splitlines()
    names = [line.split(" = ")[0] for line in lines]
    result = subprocess.run([sys.executable, "-c", PYTHON_GLOBALS, path, *names], cwd=ROOT,
                            capture_output=True, text=True, stdin=subprocess.DEVNULL)
    python = result.stdout.splitlines()
    kept = [line for line in lines if line.split(" = ")[0] in {p.split(" = ")[0] for p in python}]
    if kept != python:
        return "globals differ\n--- Python\n" + "\n".join(python) + "\n--- three-address code\n" + "\n".join(kept)
    return None


def check_is_python(path):
    result = subprocess.run([sys.executable, path], cwd=ROOT, capture_output=True, text=True,
                            stdin=subprocess.DEVNULL)
    return f"Python rejects this program\n{result.stderr}" if result.returncode else None


def main():
    update = "--update" in sys.argv[1:]
    if not os.path.exists(KRAIT):
        sys.exit("build the compiler first: mingw32-make")

    checks = []
    for phase, flags in PHASES.items():
        for path in programs("tests", phase):
            checks.append((path, check_expected(path, flags, update)))
    for path in programs("examples"):
        code, output = run([KRAIT, "--typed-ast", path])
        checks.append((path, f"Krait rejects this program\n{output}" if code else None))
    for path in programs("tests", "tac"):
        checks.append((path + " (run)", check_tac_globals(path)))
    for path in programs("examples") + programs("tests", "semantic") + programs("tests", "tac"):
        if not os.path.basename(path).startswith("bad_"):
            checks.append((path + " (Python)", check_is_python(path)))

    failures = [(path, problem) for path, problem in checks if problem]

    for path, problem in failures:
        print(f"FAIL {path}: {problem}")
    print(f"{len(checks) - len(failures)} passed, {len(failures)} failed")
    sys.exit(1 if failures else 0)


if __name__ == "__main__":
    main()
