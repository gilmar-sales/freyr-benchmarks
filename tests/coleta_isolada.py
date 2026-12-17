#!/usr/bin/env python3
# Coleta com um processo por (caso, rodada), para que um caso não herde threads, memória
# ou mundos dos casos anteriores (docs/fase2-medicao.md, §2.3). Cada processo executa um único
# caso com --benchmark_repetitions internas. Saída: JSON por processo e resumo por caso.
#
# Uso:
#   python3 tests/coleta_isolada.py --exe build/ecs_particionamento_espacial --n 10900 \
#       --rodadas 5 --repeticoes 3 --saida /tmp/isolada --env CENA_MODO=vizinhos
#
# Com --modo-compartilhado, executa uma vez por rodada com todos os casos de --n no mesmo
# processo (o modo atual), para comparar dispersão entre os dois protocolos.
import argparse
import json
import os
import re
import statistics
import subprocess
import sys


def listar_casos(exe, n, env):
    saida = subprocess.run([exe, "--benchmark_list_tests=true"], capture_output=True, text=True, env=env, check=True)
    casos = []
    for linha in saida.stdout.splitlines():
        nome = linha.strip()
        if re.fullmatch(rf".*/{n}(/real_time)?", nome):
            base = nome.replace("/real_time", "")
            if base not in casos:
                casos.append(base)
    return casos


def executar(exe, filtro, saida_json, repeticoes, env):
    comando = [
        exe,
        f"--benchmark_filter={filtro}",
        f"--benchmark_repetitions={repeticoes}",
        "--benchmark_out=" + saida_json,
        "--benchmark_out_format=json",
    ]
    resultado = subprocess.run(comando, capture_output=True, text=True, env=env)
    if resultado.returncode != 0:
        sys.exit(f"falhou ({resultado.returncode}): {' '.join(comando)}\n{resultado.stderr[-2000:]}")
    with open(saida_json, encoding="utf-8") as f:
        return json.load(f)["benchmarks"]


def tempo_ms(b):
    divisor = {"ns": 1e6, "us": 1e3, "ms": 1.0, "s": 1e-3}[b.get("time_unit", "ns")]
    return b["real_time"] / divisor


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--exe", required=True)
    p.add_argument("--n", type=int, required=True, help="tamanho N do caso (sufixo do nome)")
    p.add_argument("--rodadas", type=int, default=5)
    p.add_argument("--repeticoes", type=int, default=3, help="repetições internas por processo")
    p.add_argument("--saida", required=True)
    p.add_argument("--env", action="append", default=[], help="CHAVE=VALOR (repetível)")
    p.add_argument("--modo-compartilhado", action="store_true")
    args = p.parse_args()

    env = dict(os.environ)
    for par in args.env:
        chave, valor = par.split("=", 1)
        env[chave] = valor
    os.makedirs(args.saida, exist_ok=True)

    casos = listar_casos(args.exe, args.n, env)
    if not casos:
        sys.exit(f"nenhum caso com N={args.n} em {args.exe}")
    print(f"{len(casos)} casos, N={args.n}, {args.rodadas} rodadas, modo "
          f"{'compartilhado' if args.modo_compartilhado else 'isolado'}")

    medidas = {c: [] for c in casos}
    for rodada in range(args.rodadas):
        if args.modo_compartilhado:
            filtro = f"/{args.n}(/real_time)?$"
            arquivo = os.path.join(args.saida, f"compartilhado_r{rodada}.json")
            linhas = executar(args.exe, filtro, arquivo, args.repeticoes, env)
            for b in linhas:
                if b.get("run_type") != "iteration":
                    continue
                base = b["name"].replace("/real_time", "")
                if base in medidas:
                    medidas[base].append(tempo_ms(b))
        else:
            for caso in casos:
                filtro = "^" + re.escape(caso) + "(/real_time)?$"
                arquivo = os.path.join(args.saida, f"{caso.replace('/', '_')}_r{rodada}.json")
                linhas = executar(args.exe, filtro, arquivo, args.repeticoes, env)
                for b in linhas:
                    if b.get("run_type") == "iteration":
                        medidas[caso].append(tempo_ms(b))
        print(f"rodada {rodada + 1}/{args.rodadas} concluída", flush=True)

    print(f"\n{'caso':<48}{'mediana ms':>12}{'mín':>10}{'máx':>10}{'CV %':>8}")
    for caso in casos:
        v = medidas[caso]
        if not v:
            continue
        mediana = statistics.median(v)
        cv = 100 * statistics.pstdev(v) / statistics.mean(v) if len(v) > 1 else 0.0
        print(f"{caso:<48}{mediana:>12.3f}{min(v):>10.3f}{max(v):>10.3f}{cv:>8.1f}")

    with open(os.path.join(args.saida, "resumo.json"), "w", encoding="utf-8") as f:
        json.dump({"n": args.n, "modo_compartilhado": args.modo_compartilhado, "medidas_ms": medidas}, f, indent=2)


if __name__ == "__main__":
    main()
