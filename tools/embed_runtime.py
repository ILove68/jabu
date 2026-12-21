#!/usr/bin/env python3
"""Turns src/runtime/gc.c into src/gc_runtime.h, the C strings that codegen.c writes into every program.
Run it (or `make runtime`) after changing src/runtime/gc.c."""
import os

root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
source = os.path.join(root, "src", "runtime", "gc.c")
target = os.path.join(root, "src", "gc_runtime.h")

lines = ["/* Generated from src/runtime/gc.c by tools/embed_runtime.py. Do not edit. */",
         "static const char *gc_runtime[] = {"]
with open(source, encoding="utf-8") as file:
    for line in file:
        line = line.rstrip("\r\n")
        escaped = line.replace("\\", "\\\\").replace('"', '\\"')
        lines.append(f'    "{escaped}\\n",')
lines += ["    NULL", "};", ""]
with open(target, "w", encoding="utf-8", newline="\n") as file:
    file.write("\n".join(lines))
print(f"wrote {os.path.relpath(target, root)}")
