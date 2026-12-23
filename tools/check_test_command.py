"""Checks the `jabu test` command in temporary projects.

    python3 tools/check_test_command.py [path/to/jabu]
"""
import os
import subprocess
import sys
import tempfile

root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
jabu = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else os.path.join(root, "build", "jabu")
failed = 0


def program(*cases, top="", end=""):
    items = "".join(f'tests.Test {{ description: "{name}", handler: fn(): bool {{ {body} }} }},\n' for name, body in cases)
    return f"import jabu/tests\n{top}\nfn main() {{\n    tests.test([\n{items}])\n{end}\n}}\n"


def check(name, files, args, status, has=(), lacks=(), cwd=".", link=None):
    global failed
    with tempfile.TemporaryDirectory() as work:
        for path, text in files.items():
            full = os.path.join(work, path)
            os.makedirs(os.path.dirname(full), exist_ok=True)
            with open(full, "w", encoding="utf-8") as file:
                file.write(text)
        if link:
            os.symlink(work, os.path.join(work, link))
        env = {k: v for k, v in os.environ.items() if not k.startswith("JABU_")}
        result = subprocess.run([jabu, "test", *args], cwd=os.path.join(work, cwd), env=env,
                                capture_output=True, encoding="utf-8", timeout=60)
    out = result.stdout + result.stderr
    problems = [f"no {text!r}" for text in has if text not in out] + [f"has {text!r}" for text in lacks if text in out]
    if result.returncode != status:
        problems.append(f"exit code {result.returncode}, not {status}")
    print(f"  {'FAIL' if problems else 'ok  '}  {name}")
    if problems:
        failed += 1
        print("\n".join(problems) + "\n" + out)


good = program(("bom", "return true"))
bad = program(("bom", "return true"), ("ruim", "return false"))
crash = program(("bom", "return true"), ("quebra", "let l = [1]\nlet i = 5\nreturn l[i] == 1"), ("depois", "return true"))

check("all pass", {"a.test.jabu": good, "sub/a.test.jabu": good}, [], 0, ["Files  2 passed\n", "Tests  2 passed\n"], ["Failed"])
check("a failure", {"a.test.jabu": good, "b.test.jabu": bad}, [], 1,
      ["b.test.jabu: ruim", "Files  1 passed, 1 failed", "Tests  2 passed, 1 failed"])
check("a crash", {"a.test.jabu": crash, "b.test.jabu": good}, [], 1,
      ["quebra (the program stopped here", "Tests  2 passed, 1 failed, 1 not run", "Files  1 passed, 1 failed"])
check("does not compile", {"a.test.jabu": good.replace("return true", "return 1"), "b.test.jabu": good}, [], 1,
      ["a.test.jabu: did not compile", "Files  1 passed, 1 failed"])
check("folder given", {"t/a.test.jabu": good, "b.test.jabu": bad}, ["t"], 0, ["Files  1 passed\n"])
check("folder with a slash", {"t/a.test.jabu": good}, ["t/"], 0, ["t/a.test.jabu\n"], ["t//a.test.jabu"])
check("file given", {"t/a.test.jabu": good, "t/b.test.jabu": bad}, ["t/a.test.jabu"], 0, ["Files  1 passed\n"])
check("spaces in the names", {"com espaço/meu teste.test.jabu": good}, [], 0, ["Files  1 passed\n"])
check("no tests", {"a.jabu": good, "test.jabu": good}, [], 1, ["no tests in this folder"])
check("folder missing", {"a.test.jabu": good}, ["nada"], 1, ["nada was not found"])
check("skipped folders", {"a.test.jabu": good, "jabu_modules/x/b.test.jabu": bad, "build/b.test.jabu": bad, ".x/b.test.jabu": bad}, [], 0,
      ["Files  1 passed\n"])
check("imported helper", {"a.test.jabu": good, "casos.jabu": "import jabu/tests\npub fn um(): bool {\n    return true\n}\n"}, [], 0,
      ["Files  1 passed\n"])
check("file given with another name", {"a.jabu": good}, ["a.jabu"], 0, ["Files  1 passed\n"])
check("imports the code it tests", {"soma.jabu": "pub fn soma(a: int, b: int): int {\n    return a + b\n}\n", "soma.test.jabu": program(("soma", "return soma.soma(1, 2) == 3"), top="import soma")}, [], 0,
      ["Files  1 passed\n"])
check("link in circles", {"a.test.jabu": good}, [], 0, ["Files  1 passed\n"], link="volta")
check("tests in two lists", {"a.test.jabu": program(("um", "return true"), end='tests.test([tests.Test { description: "dois", handler: fn(): bool { return true } }])')},
      [], 0, ["Tests  2 passed\n"])
check("the project's script wins", {"jabu.json": '{"scripts": {"test": "jabu run a.test.jabu"}}', "a.test.jabu": bad}, [], 0,
      ["> test: jabu run a.test.jabu", "1 passed, 1 failed"], ["Files"])
check("script that calls jabu test", {"jabu.json": '{"scripts": {"test": "jabu test t"}}', "t/a.test.jabu": good, "b.test.jabu": bad}, [], 0,
      ["Files  1 passed\n"])

sys.exit(1 if failed else 0)
