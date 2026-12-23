#!/usr/bin/env python3
"""Bench da Jabu: roda os mesmos programas em Jabu, C, Go, Node, Bun (normal e compilado) e Python.

    python3 bench/rodar.py            # roda tudo
    python3 bench/rodar.py fib mapa   # só alguns testes

Antes de medir, confere se todas as linguagens imprimiram a mesma resposta.
Se alguma der diferente, o teste para, porque aí não estão fazendo o mesmo trabalho.

Cada programa roda 1 vez pra aquecer e depois VOLTAS vezes. O tempo é a mediana,
e a memória é o pico (RSS máximo), medido pelo bench/medidor.c. Linguagens que não estiverem
instaladas são puladas. O resultado vai pra bench/resultado.json e bench/resultado.md.
"""
import json
import os
import platform
import shutil
import statistics
import subprocess
import sys

AQUI = os.path.dirname(os.path.abspath(__file__))
OBRA = os.path.join(AQUI, "build")
VOLTAS = int(os.environ.get("VOLTAS", "5"))
TESTES = ["fib", "primos", "mapa", "ola"]
MEDIDOR = None

NOMES = {
    "fib": "fib(35): chamadas de função",
    "primos": "primos até 10 milhões: laços e lista",
    "mapa": "1 milhão de textos num mapa",
    "ola": "só ligar e imprimir",
}


def versao(comando):
    try:
        saida = subprocess.run(comando, capture_output=True, text=True).stdout.strip()
        return saida.splitlines()[0] if saida else "?"
    except OSError:
        return None


def jabu_cmd():
    local = os.path.join(AQUI, "..", "build", "jabu")
    return os.path.abspath(local) if os.path.exists(local) else shutil.which("jabu")


def linguagens():
    """Cada linguagem: como preparar o teste e como rodar."""
    jabu = jabu_cmd()
    lista = []
    if jabu:
        lista.append(("Jabu", versao([jabu, "version"]), "jabu", "build"))
    if shutil.which("gcc"):
        lista.append(("C (gcc -O2)", versao(["gcc", "--version"]), "c", "build"))
    if shutil.which("go"):
        lista.append(("Go", versao(["go", "version"]), "go", "build"))
    if shutil.which("node"):
        lista.append(("Node", versao(["node", "--version"]), "js", "node"))
    if shutil.which("bun"):
        lista.append(("Bun", versao(["bun", "--version"]), "js", "bun"))
        # o mesmo JavaScript num executável só, com bun build --compile
        lista.append(("Bun compilado", versao(["bun", "--version"]), "js", "build"))
    if shutil.which("python3"):
        lista.append(("Python", versao(["python3", "--version"]), "py", "python3"))
    return jabu, lista


def preparar(jabu, teste, ext):
    """Compila quando precisa e devolve o comando pra rodar."""
    fonte = os.path.join(AQUI, teste, f"{teste}.{ext}")
    os.makedirs(OBRA, exist_ok=True)
    saida = os.path.join(OBRA, f"{teste}-{ext}")
    if ext == "jabu":
        pasta = os.path.join(OBRA, f"jabu-{teste}")
        os.makedirs(pasta, exist_ok=True)
        shutil.copy(fonte, pasta)
        subprocess.run([jabu, "build", f"{teste}.jabu"], cwd=pasta, check=True, capture_output=True)
        shutil.copy(os.path.join(pasta, "build", teste), saida)
    elif ext == "c":
        subprocess.run(["gcc", "-O2", "-o", saida, fonte], check=True)
    elif ext == "js":
        subprocess.run(["bun", "build", "--compile", fonte, "--outfile", saida], check=True, capture_output=True)
    elif ext == "go":
        subprocess.run(["go", "build", "-o", saida, fonte], check=True,
                       env={**os.environ, "GO111MODULE": "off"})
    return saida


def medidor():
    """Compila o bench/medidor.c, que mede tempo e memória de verdade."""
    exe = os.path.join(OBRA, "medidor")
    os.makedirs(OBRA, exist_ok=True)
    subprocess.run(["gcc", "-O2", "-o", exe, os.path.join(AQUI, "medidor.c")], check=True)
    return exe


def medir(comando):
    """Roda uma vez e devolve (segundos, pico de memória em KB, saída)."""
    proc = subprocess.run([MEDIDOR] + comando, capture_output=True, text=True)
    if proc.returncode != 0:
        raise RuntimeError(f"{' '.join(comando)} saiu com erro")
    segundos, kb = proc.stderr.strip().splitlines()[-1].split()
    return float(segundos), int(kb), proc.stdout.strip()


def main():
    global MEDIDOR
    MEDIDOR = medidor()
    escolhidos = sys.argv[1:] or TESTES
    jabu, langs = linguagens()
    resultado = {
        "maquina": {
            "sistema": f"{platform.system()} {platform.machine()}",
            "processador": processador(),
            "nucleos": os.cpu_count(),
        },
        "versoes": {nome: v for nome, v, _, _ in langs},
        "voltas": VOLTAS,
        "testes": {},
    }
    for teste in escolhidos:
        print(f"\n== {NOMES[teste]}")
        linhas = []
        resposta = None
        for nome, _, ext, modo in langs:
            if modo == "build":
                comando = [preparar(jabu, teste, ext)]
            else:
                comando = [modo, os.path.join(AQUI, teste, f"{teste}.{ext}")]
            _, _, saida = medir(comando)  # aquece
            if resposta is None:
                resposta = saida
            elif saida != resposta:
                sys.exit(f"{nome} respondeu '{saida}', mas era '{resposta}'. Os programas não batem.")
            tempos, memorias = [], []
            for _ in range(VOLTAS):
                s, kb, _ = medir(comando)
                tempos.append(s)
                memorias.append(kb)
            linha = {
                "linguagem": nome,
                "ms": round(statistics.median(tempos) * 1000, 1),
                "mb": round(max(memorias) / 1024, 1),
            }
            if modo == "build":
                linha["executavel_kb"] = round(os.path.getsize(comando[0]) / 1024)
            linhas.append(linha)
            print(f"  {nome:12} {linha['ms']:>9.1f} ms {linha['mb']:>7.1f} MB")
        resultado["testes"][teste] = {"nome": NOMES[teste], "resposta": resposta, "linhas": linhas}

    with open(os.path.join(AQUI, "resultado.json"), "w") as f:
        json.dump(resultado, f, ensure_ascii=False, indent=2)
    with open(os.path.join(AQUI, "resultado.md"), "w") as f:
        f.write(markdown(resultado))
    print("\nresultado em bench/resultado.json e bench/resultado.md")


def processador():
    try:
        with open("/proc/cpuinfo") as f:
            for linha in f:
                if linha.startswith("model name"):
                    return linha.split(":", 1)[1].strip()
    except OSError:
        pass
    return platform.processor() or "?"


def markdown(r):
    m = r["maquina"]
    out = [f"Máquina: {m['processador']}, {m['nucleos']} núcleos, {m['sistema']}. "
           f"Mediana de {r['voltas']} voltas.\n"]
    for teste in r["testes"].values():
        out.append(f"\n### {teste['nome']}\n\n| Linguagem | Tempo | Memória |\n|---|---:|---:|")
        for l in teste["linhas"]:
            out.append(f"| {l['linguagem']} | {l['ms']} ms | {l['mb']} MB |")
        out.append("")
    out.append("\nVersões: " + ", ".join(f"{k} {v}" for k, v in r["versoes"].items()) + "\n")
    return "\n".join(out)


if __name__ == "__main__":
    main()
