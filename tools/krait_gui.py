"""Desktop window for the Krait compiler.

    python tools/krait_gui.py [file.py]

The left side is an editor. The right side shows what each phase of the
compiler makes of the program. All the work is done by build/krait.exe, so the
window shows exactly what the command line shows.
"""
import os
import re
import subprocess
import sys
import tempfile
import tkinter as tk
from tkinter import filedialog, ttk

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
KRAIT = os.path.join(ROOT, "build", "krait.exe" if os.name == "nt" else "krait")
EXAMPLES = os.path.join(ROOT, "examples")

PHASES = [
    ("Tokens", "--tokens"),
    ("Syntax tree", "--ast"),
    ("Symbols", "--symbols"),
    ("Checked tree", "--typed-ast"),
    ("Three-address code", "--tac"),
    ("Optimized", "--tac-opt"),
    ("Assembly", "--asm"),
    ("Run", "--run"),
]

FONT = ("Consolas", 11)
MESSAGE = re.compile(r"^program\.py:(\d+):(\d+): (error|warning): ")


class Window:
    def __init__(self, root):
        self.root = root
        self.folder = tempfile.TemporaryDirectory(prefix="krait_")
        root.title("Krait compiler")
        root.geometry("1200x760")

        bar = ttk.Frame(root, padding=6)
        bar.pack(fill="x")
        ttk.Button(bar, text="Open", command=self.ask_open).pack(side="left")
        ttk.Button(bar, text="Save as", command=self.ask_save).pack(side="left", padx=4)
        ttk.Button(bar, text="Compile (F5)", command=self.compile).pack(side="left")
        ttk.Label(bar, text="Example:").pack(side="left", padx=(16, 4))
        self.example = ttk.Combobox(bar, state="readonly", width=16, values=[
            name for name in sorted(os.listdir(EXAMPLES)) if name.endswith(".py")])
        self.example.pack(side="left")
        self.example.bind("<<ComboboxSelected>>", lambda _: self.open(
            os.path.join(EXAMPLES, self.example.get())))
        self.status = ttk.Label(bar)
        self.status.pack(side="right")

        rows = ttk.PanedWindow(root, orient="vertical")
        rows.pack(fill="both", expand=True, padx=6, pady=(0, 6))
        columns = ttk.PanedWindow(rows, orient="horizontal")
        rows.add(columns, weight=4)

        editor = ttk.Frame(columns)
        columns.add(editor, weight=1)
        self.numbers = tk.Text(editor, width=4, font=FONT, state="disabled", relief="flat",
                               background="#f0f0f0", foreground="#707070", takefocus=0)
        self.numbers.pack(side="left", fill="y")
        self.editor = self.text_area(editor, undo=True)
        self.editor.tag_configure("error", background="#ffd6d6")
        self.editor.tag_configure("warning", background="#fff2c2")
        self.editor.bind("<<Modified>>", self.edited)
        self.editor.bind("<Tab>", self.insert_spaces)
        scroll = self.editor.cget("yscrollcommand")
        self.editor.configure(yscrollcommand=lambda *a: (root.tk.call(scroll, *a),
                                                         self.numbers.yview_moveto(a[0])))

        self.tabs = ttk.Notebook(columns)
        columns.add(self.tabs, weight=1)
        self.outputs = {}
        for name, flag in PHASES:
            frame = ttk.Frame(self.tabs)
            self.tabs.add(frame, text=name)
            self.outputs[flag] = self.text_area(frame, state="disabled")

        messages = ttk.Frame(rows)
        rows.add(messages, weight=1)
        self.messages = self.text_area(messages, height=8, state="disabled")
        self.messages.bind("<ButtonRelease-1>", self.go_to_message)
        root.bind("<F5>", lambda _: self.compile())

    def text_area(self, parent, **options):
        text = tk.Text(parent, font=FONT, wrap="none", relief="flat", **options)
        down = ttk.Scrollbar(parent, command=text.yview)
        across = ttk.Scrollbar(parent, orient="horizontal", command=text.xview)
        text.configure(yscrollcommand=down.set, xscrollcommand=across.set)
        across.pack(side="bottom", fill="x")
        down.pack(side="right", fill="y")
        text.pack(side="left", fill="both", expand=True)
        return text

    @staticmethod
    def show(text, content):
        text.configure(state="normal")
        text.delete("1.0", "end")
        text.insert("1.0", content)
        text.configure(state="disabled")

    # ---- editor ----

    def edited(self, _event):
        count = int(self.editor.index("end-1c").split(".")[0])
        self.show(self.numbers, "\n".join(f"{n:>3}" for n in range(1, count + 1)))
        self.numbers.yview_moveto(self.editor.yview()[0])
        self.editor.edit_modified(False)

    def insert_spaces(self, _event):
        self.editor.insert("insert", "    ")
        return "break"

    def ask_open(self):
        path = filedialog.askopenfilename(filetypes=[("Python", "*.py"), ("All files", "*")])
        if path:
            self.open(path)

    def open(self, path):
        with open(path, encoding="utf-8") as f:
            content = f.read()
        self.editor.delete("1.0", "end")
        self.editor.insert("1.0", content)
        name = os.path.basename(path)
        self.root.title(f"Krait compiler - {name}")
        self.example.set(name if name in self.example.cget("values") else "")
        self.compile()

    def ask_save(self):
        path = filedialog.asksaveasfilename(defaultextension=".py")
        if path:
            with open(path, "w", encoding="utf-8", newline="\n") as f:
                f.write(self.editor.get("1.0", "end-1c"))

    # ---- compiling ----

    def krait(self, flag):
        try:
            result = subprocess.run(
                [KRAIT, flag, "program.py"], cwd=self.folder.name, capture_output=True,
                stdin=subprocess.DEVNULL, timeout=10,
                creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        except subprocess.TimeoutExpired:
            return 1, "", "stopped after 10 seconds\n"
        output, errors = (part.decode("utf-8", "replace").replace("\r\n", "\n")
                          for part in (result.stdout, result.stderr))
        return result.returncode, output, errors

    def compile(self):
        if not os.path.exists(KRAIT):
            self.show(self.messages, "build/krait.exe was not found. Run mingw32-make first.")
            return
        with open(os.path.join(self.folder.name, "program.py"), "w", encoding="utf-8",
                  newline="\n") as f:
            f.write(self.editor.get("1.0", "end-1c"))

        code, _, messages = self.krait("--check")
        self.show(self.messages, messages or "No errors.")
        self.status.configure(text="Errors found" if code else "No errors",
                              foreground="#b00020" if code else "#1b7a2f")
        self.mark_lines(messages)
        for _, flag in PHASES:
            result, output, errors = self.krait(flag)
            # Errors are already in the message area.
            self.show(self.outputs[flag], output if not code or output else
                      "Fix the errors first.")
            if not code and result:
                self.show(self.outputs[flag], output + errors)

    def mark_lines(self, messages):
        self.editor.tag_remove("error", "1.0", "end")
        self.editor.tag_remove("warning", "1.0", "end")
        for line in messages.splitlines():
            found = MESSAGE.match(line)
            if found:
                self.editor.tag_add(found[3], f"{found[1]}.0", f"{found[1]}.0 lineend+1c")

    def go_to_message(self, _event):
        line = self.messages.get("insert linestart", "insert lineend")
        found = MESSAGE.match(line)
        if found:
            position = f"{found[1]}.{int(found[2]) - 1}"
            self.editor.mark_set("insert", position)
            self.editor.see(position)
            self.editor.focus_set()


def main():
    root = tk.Tk()
    window = Window(root)
    window.open(sys.argv[1] if len(sys.argv) > 1 else os.path.join(EXAMPLES, "functions.py"))
    root.mainloop()


if __name__ == "__main__":
    main()
