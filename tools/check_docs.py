"""Checks every ```jabu example in docs/ with `jabu check`.

    python3 tools/check_docs.py [path/to/jabu]

Blocks marked ```jabu must be complete programs. Snippets use a plain ``` block.
"""
import os
import re
import subprocess
import sys
import tempfile

root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
jabu = sys.argv[1] if len(sys.argv) > 1 else os.path.join(root, "build", "jabu")
failed = 0
count = 0

for folder, _, files in os.walk(os.path.join(root, "docs")):
    for name in sorted(files):
        if not name.endswith(".md"):
            continue
        path = os.path.join(folder, name)
        text = open(path, encoding="utf-8").read()
        for number, block in enumerate(re.findall(r"```jabu\n(.*?)```", text, re.S), 1):
            count += 1
            with tempfile.TemporaryDirectory() as work:
                source = os.path.join(work, "example.jabu")
                with open(source, "w", encoding="utf-8") as file:
                    file.write(block)
                result = subprocess.run([jabu, "check", source], capture_output=True, text=True)
            if result.returncode != 0:
                failed += 1
                where = os.path.relpath(path, root)
                print(f"FAIL {where} example {number}")
                print((result.stdout + result.stderr).replace(source, "example.jabu"))

print(f"{count - failed} of {count} examples ok")
sys.exit(1 if failed else 0)
