"""Krait test runner.

    python tests/run_tests.py            run everything
    python tests/run_tests.py --update   save the current output as expected

Each folder below holds small programs. The compiler's output for NAME.py must
match NAME.expected. Programs named bad_*.py must be rejected with exit code 1,
and all others must be accepted with exit code 0.

Every program Krait accepts must also be a valid Python program, so accepted
programs are run with Python too.

The back end is checked by running programs: their three-address code in
tests/tac_interpreter.py, and the .exe that krait builds. Both must print what
Python prints. A program NAME.py reads its input from NAME.txt, if there is one.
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
    "opt": ["--tac", "--tac-opt"],          # each optimization, before and after
}
INTERPRETER = os.path.join(ROOT, "tests", "tac_interpreter.py")
EXE_FOLDER = os.path.join(ROOT, "build", "test-exe")

# Runs a Python program, then prints its globals the way tac_interpreter.py --globals does.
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
    result = subprocess.run([KRAIT, *flags, path], cwd=ROOT, capture_output=True, text=True,
                            stdin=subprocess.DEVNULL)
    tac = result.stdout             # warnings go to stderr
    if result.returncode:
        return f"krait {' '.join(flags)} failed with exit code {result.returncode}\n{tac}{result.stderr}", None
    result = subprocess.run([sys.executable, INTERPRETER, *interpreter_flags, "-"], cwd=ROOT,
                            input=tac, capture_output=True, text=True)
    if result.returncode:
        return f"the three-address code failed\n{result.stdout}{result.stderr}", None
    return None, result.stdout


def check_tac_runs(path, flags):
    """Running the three-address code prints what Python prints, and leaves the
    global variables with the same values."""
    problem, output = run_tac(path, flags, "--globals")
    if problem:
        return problem
    printed, _, shown = output.rpartition("\n=====\n") if "\n=====\n" in output else ("", "", output)
    names = [line.split(" = ")[0] for line in shown.splitlines()]
    result = subprocess.run([sys.executable, "-c", PYTHON_GLOBALS, path, *names], cwd=ROOT,
                            capture_output=True, text=True, stdin=subprocess.DEVNULL)
    python = result.stdout
    python_names = {line.split(" = ")[0] for line in python.splitlines()}
    kept = "".join(line + "\n" for line in shown.splitlines()
                   if line.split(" = ")[0] in python_names)
    got = printed + kept
    if got != python:
        return f"{' '.join(flags)} differs from Python\n--- Python\n{python}\n--- three-address code\n{got}"
    return None


def stdin_for(path):
    """NAME.txt is the input of NAME.py."""
    text = os.path.join(ROOT, path[:-3] + ".txt")
    return open(text, "rb").read() if os.path.exists(text) else b""


def check_exe_runs(path, flags):
    """The .exe prints what Python prints and stops with the same exit code.
    For a runtime error both exit with 1; only the printed output is compared,
    because Python's traceback is longer than Krait's one-line message."""
    os.makedirs(EXE_FOLDER, exist_ok=True)
    exe = os.path.join(EXE_FOLDER, path[:-3].replace("/", "_") + ("_noopt" if flags else "") + ".exe")
    code, output = run([KRAIT, *flags, "-o", exe, path])
    if code:
        return f"krait {' '.join(flags)} -o failed with exit code {code}\n{output}"
    given = stdin_for(path)
    got = subprocess.run([exe], cwd=ROOT, input=given, capture_output=True, timeout=60)
    want = subprocess.run([sys.executable, path], cwd=ROOT, input=given, capture_output=True,
                          timeout=60)
    got_text = got.stdout.decode("utf-8", "replace").replace("\r\n", "\n")
    want_text = want.stdout.decode("utf-8", "replace").replace("\r\n", "\n")
    if got_text != want_text or got.returncode != want.returncode:
        return (f".exe {' '.join(flags)} differs from Python\n--- Python (exit {want.returncode})\n"
                f"{want_text}--- .exe (exit {got.returncode})\n{got_text}"
                f"{got.stderr.decode('utf-8', 'replace')}")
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
    back_end = programs("examples") + programs("tests", "tac") + programs("tests", "opt")
    for path in back_end:
        checks.append((path + " (--tac)", check_tac_runs(path, ["--tac"])))
        checks.append((path + " (--tac-opt)", check_tac_runs(path, ["--tac-opt"])))
    compiled = back_end + programs("tests", "x86")
    for path in compiled:
        checks.append((path + " (.exe)", check_exe_runs(path, [])))
        checks.append((path + " (.exe --no-opt)", check_exe_runs(path, ["--no-opt"])))
    for path in programs("examples") + programs("tests", "semantic") + programs("tests", "tac") + \
            programs("tests", "opt"):
        if not os.path.basename(path).startswith("bad_"):
            checks.append((path + " (Python)", check_is_python(path)))

    failures = [(path, problem) for path, problem in checks if problem]

    for path, problem in failures:
        print(f"FAIL {path}: {problem}")
    print(f"{len(checks) - len(failures)} passed, {len(failures)} failed")
    sys.exit(1 if failures else 0)


if __name__ == "__main__":
    main()
