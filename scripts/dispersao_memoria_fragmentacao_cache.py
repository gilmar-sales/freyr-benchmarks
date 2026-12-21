import pandas as pd
import plotly.graph_objects as go
from benchmark import PerfBenchmark
from plotly.subplots import make_subplots
from pathlib import Path

# Referência (contígua), antes (alocação inicial da aplicação) e depois
# (mesmos objetos após N rodadas de criação/destruição ao longo do tempo).
churn = "Alocacao_Churn_Execucao/10000/{}$"
cenarios = [
    ("Contígua (referência)", "Alocacao_Contigua_Execucao", "#2980b9"),
    ("Antes (alocação inicial)", "Alocacao_Dinamica_Execucao", "#27ae60"),
    ("Depois de 10 rodadas", churn.format(10), "#f1c40f"),
    ("Depois de 100 rodadas", churn.format(100), "#e67e22"),
    ("Depois de 1000 rodadas", churn.format(1000), "#e74c3c"),
]

# l2_rqsts.* são eventos Intel (testado em Xeon E5-2697 v3, Haswell-EP).
# O conjunto é reduzido para evitar multiplexação excessiva dos contadores.
EVENTOS = [
    "cycles",
    "instructions",
    "L1-dcache-loads",
    "L1-dcache-load-misses",
    "l2_rqsts.all_pf",
    "l2_rqsts.demand_data_rd_miss",
]

benchmarks = []
for _, filtro, _ in cenarios:
    b = PerfBenchmark("dispersao_memoria_execucao", filtro, events=EVENTOS)
    b.execute()
    benchmarks.append(b)

labels = [c[0] for c in cenarios]
colors = [c[2] for c in cenarios]
counters_list = [b.parse_perf_results() for b in benchmarks]


def get(counters, key):
    return counters.get(key, 0) or 0


def ratio(num, den):
    return [get(c, num) / get(c, den) * 100 if get(c, den) > 0 else 0 for c in counters_list]


# O perf mede o processo inteiro e o google-benchmark executa um número
# diferente de iterações por cenário; por isso as contagens absolutas são
# normalizadas por iteração.
dados = [pd.read_csv(b.output).iloc[0] for b in benchmarks]
iteracoes = [int(d["iterations"]) for d in dados]
tempo_us = [d["cpu_time"] / 1000 for d in dados]  # cpu_time em ns

def por_iteracao(evento):
    return [get(c, evento) / n for c, n in zip(counters_list, iteracoes)]


l1_miss_ratio = ratio("L1-dcache-load-misses", "L1-dcache-loads")
l1_miss_iter = por_iteracao("L1-dcache-load-misses")
l2_prefetch_iter = por_iteracao("l2_rqsts.all_pf")
l2_demand_miss_iter = por_iteracao("l2_rqsts.demand_data_rd_miss")
ipc = [
    get(c, "instructions") / get(c, "cycles") if get(c, "cycles") > 0 else 0
    for c in counters_list
]

fig = make_subplots(
    rows=2,
    cols=3,
    subplot_titles=(
        "Tempo por iteração (µs)",
        "Falhas de L1 por iteração",
        "Taxa de Falha L1 (%)",
        "Prefetches de L2 por iteração",
        "Loads que falham no L2 por iteração",
        "Instruções por Ciclo (IPC)",
    ),
    vertical_spacing=0.2,
    horizontal_spacing=0.08,
)

paineis = [
    (tempo_us, lambda v: f"{v:.1f}", 1, 1),
    (l1_miss_iter, lambda v: f"{v:,.0f}", 1, 2),
    (l1_miss_ratio, lambda v: f"{v:.1f}%", 1, 3),
    (l2_prefetch_iter, lambda v: f"{v:,.0f}", 2, 1),
    (l2_demand_miss_iter, lambda v: f"{v:,.0f}", 2, 2),
    (ipc, lambda v: f"{v:.2f}", 2, 3),
]
for valores, fmt, row, col in paineis:
    fig.add_trace(
        go.Bar(
            x=labels,
            y=valores,
            text=[fmt(v) for v in valores],
            textposition="outside",
            marker_color=colors,
            showlegend=False,
        ),
        row=row,
        col=col,
    )

fig.update_layout(
    title=dict(
        text="Efeito da fragmentação do heap ao longo do tempo — Cache, prefetch e IPC",
        font=dict(size=20),
        x=0.5,
    ),
    font=dict(family="Arial", size=12),
    height=720,
    margin=dict(t=80, b=60),
)
fig.update_yaxes(tickformat=",", row=1, col=2)
fig.update_yaxes(ticksuffix="%", row=1, col=3)
fig.update_yaxes(tickformat=",", row=2, col=1)
fig.update_yaxes(tickformat=",", row=2, col=2)
fig.update_xaxes(tickangle=-30)

fig.write_html(Path("../resources/dispersao_memoria_fragmentacao_cache.html"))
