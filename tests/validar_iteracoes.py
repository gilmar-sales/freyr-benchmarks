#!/usr/bin/env python3
# Valida ITERACOES=curto contra a referência (padrão 1000), conforme PLANO_REDUCAO_COLETA.md, §4.
#
# Cada rodada executa cada (caso, protocolo) em um processo separado, com a ordem dos protocolos
# sorteada por rodada. Razão por rodada = tempo por atualização (curto) / tempo (referência).
# Intervalo de confiança de 95% por bootstrap sobre as rodadas. Critério: IC inteiro dentro de
# [1 - margem, 1 + margem] para cada caso, e para a razão de ganhos relativos entre concorrentes.
#
# Uso:
#   python3 tests/validar_iteracoes.py --exe build/ecs_iteracao_sequencial --curto 30 \
#       --referencia 1000 --rodadas 10 --saida /tmp/validar_iteracoes.json
import argparse
import json
import os
import random
import re
import statistics
import subprocess
import sys

CASOS = [
    "ECS_Iteracao_Freyr/4000000/4096",
    "ECS_Iteracao_Entt/4000000",
    "ECS_Iteracao_Flecs/4000000",
]
CONCORRENTE_BASE = "ECS_Iteracao_Entt/4000000"
CONCORRENTE_ALVO = "ECS_Iteracao_Freyr/4000000/4096"


def executar_caso(exe, caso, iteracoes):
    env = dict(os.environ, ITERACOES=str(iteracoes))
    filtro = "^" + re.escape(caso) + "/iterations:" + str(iteracoes) + "$"
    saida = subprocess.run(
        [exe, f"--benchmark_filter={filtro}", "--benchmark_repetitions=1",
         "--benchmark_format=json"],
        capture_output=True, text=True, env=env,
    )
    if saida.returncode != 0:
        sys.exit(f"falhou: {caso} ITERACOES={iteracoes}\n{saida.stderr[-1000:]}")
    dados = json.loads(saida.stdout)
    for b in dados["benchmarks"]:
        if b.get("run_type") == "iteration":
            divisor = {"ns": 1e6, "us": 1e3, "ms": 1.0, "s": 1e-3}[b.get("time_unit", "ns")]
            return b["real_time"] / divisor
    sys.exit(f"nenhuma iteração encontrada para {caso}")


def bootstrap_ic(valores, amostras=10000, semente=12345):
    rng = random.Random(semente)
    n = len(valores)
    medias = []
    for _ in range(amostras):
        reamostra = [valores[rng.randrange(n)] for _ in range(n)]
        medias.append(statistics.fmean(reamostra))
    medias.sort()
    return medias[int(0.025 * amostras)], medias[int(0.975 * amostras)]


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--exe", required=True)
    p.add_argument("--curto", type=int, default=30)
    p.add_argument("--referencia", type=int, default=1000)
    p.add_argument("--rodadas", type=int, default=10)
    p.add_argument("--margem", type=float, default=0.02)
    p.add_argument("--semente", type=int, default=2024)
    p.add_argument("--saida", required=True)
    p.add_argument("--reusar-referencia", metavar="JSON",
                   help="usa as medidas de referência de uma execução anterior (sem pareamento: triagem)")
    args = p.parse_args()

    rng = random.Random(args.semente)
    protocolos = [args.curto, args.referencia]
    medidas = {caso: {args.curto: [], args.referencia: []} for caso in CASOS}
    ordens = []
    pareado = args.reusar_referencia is None

    if not pareado:
        with open(args.reusar_referencia, encoding="utf-8") as f:
            anterior = json.load(f)["medidas_ms"]
        for caso in CASOS:
            medidas[caso][args.referencia] = anterior[caso][str(args.referencia)]
        protocolos = [args.curto]
        print(f"referência reaproveitada de {args.reusar_referencia} (não pareada)", flush=True)

    for r in range(args.rodadas):
        ordem = protocolos[:]
        if pareado:
            rng.shuffle(ordem)
        ordens.append(ordem)
        for it in ordem:
            for caso in CASOS:
                medidas[caso][it].append(executar_caso(args.exe, caso, it))
        print(f"rodada {r + 1}/{args.rodadas} (ordem {ordem}) concluída", flush=True)

    resultados = {"curto": args.curto, "referencia": args.referencia, "margem": args.margem,
                  "rodadas": args.rodadas, "ordens": ordens, "medidas_ms": medidas, "casos": {}}
    if not pareado:
        # Sem pareamento: reamostra cada grupo independentemente e compara as médias.
        def ic_nao_pareado(a, b, amostras=10000, semente=12345):
            rng2 = random.Random(semente)
            razoes = []
            for _ in range(amostras):
                ma = statistics.fmean(a[rng2.randrange(len(a))] for _ in a)
                mb = statistics.fmean(b[rng2.randrange(len(b))] for _ in b)
                razoes.append(ma / mb)
            razoes.sort()
            return razoes[int(0.025 * amostras)], razoes[int(0.975 * amostras)]
    else:
        ic_nao_pareado = None

    print(f"\n{'caso':<36}{'razão mediana':>15}{'IC 95%':>22}{'dentro ±' + str(int(args.margem * 100)) + '%':>16}")
    tudo_ok = True
    for caso in CASOS:
        if pareado:
            razoes = [c / r for c, r in zip(medidas[caso][args.curto], medidas[caso][args.referencia])]
            lo, hi = bootstrap_ic(razoes)
            central = statistics.median(razoes)
        else:
            a, b = medidas[caso][args.curto], medidas[caso][args.referencia]
            lo, hi = ic_nao_pareado(a, b)
            central = statistics.fmean(a) / statistics.fmean(b)
        dentro = (1 - args.margem) <= lo and hi <= (1 + args.margem)
        tudo_ok &= dentro
        resultados["casos"][caso] = {"razao_central": central, "ic95": [lo, hi], "dentro": dentro}
        print(f"{caso:<36}{central:>15.4f}{f'[{lo:.4f}, {hi:.4f}]':>22}{'sim' if dentro else 'não':>16}")

    # Razão de ganhos relativos entre concorrentes: (alvo/base) sob o protocolo curto dividido
    # pelo mesmo sob a referência, pareado por rodada.
    def relativo(protocolo, i):
        return medidas[CONCORRENTE_ALVO][protocolo][i] / medidas[CONCORRENTE_BASE][protocolo][i]

    if pareado:
        rel = [relativo(args.curto, i) / relativo(args.referencia, i) for i in range(args.rodadas)]
        lo, hi = bootstrap_ic(rel)
        central = statistics.median(rel)
    else:
        rel_curto = [relativo(args.curto, i) for i in range(args.rodadas)]
        rel_ref = [relativo(args.referencia, i) for i in range(len(medidas[CONCORRENTE_BASE][args.referencia]))]
        lo, hi = ic_nao_pareado(rel_curto, rel_ref)
        central = statistics.fmean(rel_curto) / statistics.fmean(rel_ref)
    dentro = (1 - args.margem) <= lo and hi <= (1 + args.margem)
    tudo_ok &= dentro
    resultados["ganho_relativo"] = {"razao_central": central, "ic95": [lo, hi], "dentro": dentro, "pareado": pareado}
    print(f"\nganho relativo Freyr/EnTT (curto ÷ referência): {central:.4f}, "
          f"IC 95% [{lo:.4f}, {hi:.4f}], dentro ±{int(args.margem * 100)}%: {'sim' if dentro else 'não'}"
          f"{'' if pareado else ' (não pareado)'}")
    print("\nCONCLUSÃO:", "equivalente dentro da margem" if tudo_ok else
          "NÃO equivalente dentro da margem (ou inconclusivo: ver IC)")

    with open(args.saida, "w", encoding="utf-8") as f:
        json.dump(resultados, f, indent=2)


if __name__ == "__main__":
    main()
