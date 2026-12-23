#!/usr/bin/env python3
"""Puts QuickJS inside the compiler, as C strings in src/quickjs_embedded.h. Only needed to change its version:

    python3 tools/embed_quickjs.py quickjs-amalgam.zip

The zip comes from https://github.com/quickjs-ng/quickjs/releases. Update VERSION and SHA256 with it."""
import hashlib
import os
import sys
import zipfile

VERSION = "0.18.0"
SHA256 = "6c05066a6b62b483e2ba0f83d7a16688c6958182b214bfd693529434cef84a9e"

root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
with open(sys.argv[1], "rb") as file:
    if hashlib.sha256(file.read()).hexdigest() != SHA256:
        sys.exit("error: this is not the quickjs-amalgam.zip of version " + VERSION)
with zipfile.ZipFile(sys.argv[1]) as zip_file:
    name = next(n for n in zip_file.namelist() if n.endswith("quickjs-amalgam.c"))
    source = zip_file.read(name).decode("utf-8")

lines = [f"/* QuickJS-ng {VERSION} (MIT, licenses/QUICKJS.txt), written by tools/embed_quickjs.py. Do not edit. */", "",
         "static const char *quickjs_source[] = {"]
for line in source.splitlines():
    escaped = line.replace("\\", "\\\\").replace('"', '\\"').replace("??", "?\\?")
    lines.append(f'"{escaped}\\n",')
lines += ["NULL", "};", ""]
with open(os.path.join(root, "src", "quickjs_embedded.h"), "w", encoding="utf-8", newline="\n") as file:
    file.write("\n".join(lines))
print("wrote src/quickjs_embedded.h with QuickJS-ng " + VERSION)
