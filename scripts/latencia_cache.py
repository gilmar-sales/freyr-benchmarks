import os
import subprocess
import pandas as pd
import plotly.graph_objects as go
from benchmark import Benchmark, PerfBenchmark
from plotly.subplots import make_subplots
from pathlib import Path

# --- Coleta 1: latência por nível (pointer chasing, src/latencia_cache.cpp) ---
benchmark = Benchmark("latencia_cache")
benchmark.execute()
lat = pd.read_csv(benchmark.output)
lat["kib"] = lat["tamanho_bytes"] / 1024


def patamar(paginas, kib_min, kib_max):
    faixa = lat[
        (lat["paginas"] == paginas) & (lat["kib"] >= kib_min) & (lat["kib"] <= kib_max)
    ]
    return faixa["ns_por_acesso"].median()


def joelho_mib(paginas, l3, dram):
    """Maior conjunto (MiB) ainda abaixo do ponto médio entre L3 e DRAM."""
    serie = lat[(lat["paginas"] == paginas) & (lat["kib"] > 1024)]
    rapido = serie[serie["ns_por_acesso"] < (l3 + dram) / 2]
    return rapido["kib"].max() / 1024


# Faixas bem dentro de cada nível (L1 32 KiB, L2 256 KiB, L3 35 MiB nominais).
# Páginas de 2 MiB dão a latência mais próxima da do cache em si; as de 4 KiB
# incluem o custo de TLB.
P = "2MiB"
L1 = patamar(P, 4, 32)
L2 = patamar(P, 48, 128)
L3 = patamar(P, 512, 8 * 1024)
DRAM = patamar(P, 64 * 1024, 256 * 1024)
L3_4K = patamar("4KiB", 512, 8 * 1024)
DRAM_4K = patamar("4KiB", 64 * 1024, 256 * 1024)
JOELHO = joelho_mib(P, L3, DRAM)
JOELHO_4K = joelho_mib("4KiB", L3_4K, DRAM_4K)


# --- Frequência real do núcleo, para converter ns em ciclos ---
# Mede cycles:u / task-clock rodando o próprio binário em um conjunto que cabe no L1.
def frequencia_ghz():
    saida = subprocess.run(
        ["perf", "stat", "-x,", "-e", "cycles:u,task-clock", benchmark.executable, "32768"],
        capture_output=True,
        text=True,
        env={**os.environ, "LC_ALL": "C"},
    ).stderr
    valores = {}
    for linha in saida.splitlines():
        campos = linha.split(",")
        if len(campos) > 2 and campos[0].replace(".", "", 1).isdigit():
            valores[campos[2].split(":")[0]] = float(campos[0])
    return valores["cycles"] / (valores["task-clock"] * 1e6)  # task-clock em ms


GHZ = frequencia_ghz()

# --- Coleta 2: origem dos loads (mesmos dados do dispersao_memoria_colorido) ---
EVENTOS = [
    "mem_load_uops_retired.l1_hit",
    "mem_load_uops_retired.hit_lfb",
    "mem_load_uops_retired.l2_hit",
    "mem_load_uops_retired.l3_hit",
]
churn = "Alocacao_Churn_Execucao/10000/{}$"
cenarios = [
    ("Contígua (referência)", "Alocacao_Contigua_Execucao"),
    ("Antes (alocação inicial)", "Alocacao_Dinamica_Execucao"),
    ("Depois de 10 rodadas", churn.format(10)),
    ("Depois de 100 rodadas", churn.format(100)),
    ("Depois de 1000 rodadas", churn.format(1000)),
]

contagens = []
for _, filtro in cenarios:
    b = PerfBenchmark(
        "dispersao_memoria_execucao", filtro, events=EVENTOS, tag="origem_loads"
    )
    b.execute()
    contagens.append(b.parse_perf_results())

dados = pd.DataFrame(contagens, index=[c[0] for c in cenarios])[EVENTOS]
fracao = dados.div(dados.sum(axis=1), axis=0)

# Latência média ponderada por load: cada fatia de origem vezes a latência do nível
# (medida acima). NÃO é uma previsão de tempo: o loop real sobrepõe loads (paralelismo
# de memória) e o tempo medido por objeto fica 4x a 9x abaixo desta soma serial.
# O fill buffer (LFB) entra com a latência de L1, ou seja, subestima seu custo.
custos = {
    "L1": (EVENTOS[0], L1, "#27ae60"),
    "Buffer de preenchimento (piso = L1)": (EVENTOS[1], L1, "#2980b9"),
    "L2": (EVENTOS[2], L2, "#f1c40f"),
    "L3": (EVENTOS[3], L3, "#e74c3c"),
}

fig = make_subplots(
    rows=2,
    cols=2,
    row_heights=[0.28, 0.72],
    specs=[[{"type": "table", "colspan": 2}, None], [{"type": "xy"}, {"type": "xy"}]],
    subplot_titles=(
        "",
        "",
        "Latência por tamanho do conjunto de trabalho",
        "Latência média ponderada por load (ns, loads em série)",
    ),
    vertical_spacing=0.12,
    horizontal_spacing=0.1,
)

niveis = [
    ("L1", "32 KiB", L1, L1),
    ("L2", "256 KiB", L2, patamar("4KiB", 48, 128)),
    ("L3", f"35 MiB nominal; ~{JOELHO:.0f} MiB efetivo medido", L3, L3_4K),
    ("DRAM", "> L3", DRAM, DRAM_4K),
]
fig.add_trace(
    go.Table(
        header=dict(
            values=[
                "Nível",
                "Capacidade",
                "Latência (ns)",
                "Latência (ciclos)",
                "× L1",
                "Com páginas de 4 KiB (ns)",
            ],
            fill_color="#34495e",
            font=dict(color="white"),
            align="left",
        ),
        cells=dict(
            values=[
                [n[0] for n in niveis],
                [n[1] for n in niveis],
                [f"{n[2]:.2f}" for n in niveis],
                [f"{n[2] * GHZ:.0f}" for n in niveis],
                [f"{n[2] / L1:.1f}×" for n in niveis],
                [f"{n[3]:.2f}" for n in niveis],
            ],
            align="left",
            height=26,
        ),
    ),
    row=1,
    col=1,
)

for paginas, cor in [("4KiB", "#7f8c8d"), ("2MiB", "#34495e")]:
    serie = lat[lat["paginas"] == paginas]
    fig.add_trace(
        go.Scatter(
            name=f"Páginas de {paginas.replace('KiB', ' KiB').replace('MiB', ' MiB')}",
            x=serie["kib"],
            y=serie["ns_por_acesso"],
            mode="lines+markers",
            marker_color=cor,
            hovertemplate="%{x:,.0f} KiB<br>%{y:.2f} ns<extra></extra>",
        ),
        row=2,
        col=1,
    )

for nome, kib, ns in [
    ("L1 32 KiB", 32, L1),
    ("L2 256 KiB", 256, L2),
    ("L3 35 MiB", 35 * 1024, L3),
]:
    fig.add_vline(
        x=kib, line_dash="dot", line_color="gray", row=2, col=1,
        annotation_text=f"{nome}<br>≈ {ns:.1f} ns", annotation_position="top left",
    )

for rotulo, (evento, ns, cor) in custos.items():
    contribuicao = fracao[evento] * ns
    fig.add_trace(
        go.Bar(
            name=rotulo,
            x=fracao.index,
            y=contribuicao,
            marker_color=cor,
            hovertemplate="%{y:.2f} ns<extra>" + rotulo + "</extra>",
        ),
        row=2,
        col=2,
    )

totais = sum(fracao[ev] * ns for ev, ns, _ in custos.values())
fig.add_trace(
    go.Scatter(
        x=fracao.index,
        y=totais,
        mode="text",
        text=[f"{v:.2f} ns" for v in totais],
        textposition="top center",
        showlegend=False,
    ),
    row=2,
    col=2,
)

fig.update_xaxes(type="log", title_text="Conjunto de trabalho (KiB)", row=2, col=1)
fig.update_yaxes(type="log", title_text="ns por acesso", row=2, col=1)
fig.update_yaxes(title_text="ns por load", row=2, col=2)
fig.update_xaxes(tickangle=-30, row=2, col=2)
fig.update_layout(
    barmode="stack",
    title=dict(text="Latência da hierarquia de cache e latência média por load", x=0.5),
    legend=dict(orientation="h", y=-0.2),
    font=dict(family="Arial", size=12),
    height=800,
)

fig.write_html(Path("../resources/latencia_cache.html"))
print(f"joelho 2MiB={JOELHO:.0f} MiB  4KiB={JOELHO_4K:.0f} MiB")
print(f"freq={GHZ:.2f} GHz  L1={L1:.2f} ns  L2={L2:.2f} ns  L3={L3:.2f} ns  DRAM={DRAM:.2f} ns")
print((totais).round(2).to_string())
