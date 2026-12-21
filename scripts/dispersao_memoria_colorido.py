import pandas as pd
import plotly.graph_objects as go
from benchmark import PerfBenchmark
from pathlib import Path

# Coleta real: de onde cada load retirado foi atendido (contadores
# mem_load_uops_retired.*, Intel Haswell-EP / Xeon E5-2697 v3).
# São 4 eventos para caber nos contadores programáveis sem multiplexação;
# l3_miss (DRAM) é desprezível neste conjunto de trabalho (~20 mil de ~1 bilhão).
EVENTOS = {
    "mem_load_uops_retired.l1_hit": ("L1", "#27ae60"),
    "mem_load_uops_retired.hit_lfb": ("Buffer de preenchimento (já em voo)", "#2980b9"),
    "mem_load_uops_retired.l2_hit": ("L2", "#f1c40f"),
    "mem_load_uops_retired.l3_hit": ("L3", "#e74c3c"),
}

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
        "dispersao_memoria_execucao", filtro, events=list(EVENTOS), tag="origem_loads"
    )
    b.execute()
    contagens.append(b.parse_perf_results())

dados = pd.DataFrame(contagens, index=[c[0] for c in cenarios])[list(EVENTOS)]
percentual = dados.div(dados.sum(axis=1), axis=0) * 100

fig = go.Figure()
for evento, (rotulo, cor) in EVENTOS.items():
    fig.add_trace(
        go.Bar(
            name=rotulo,
            x=percentual.index,
            y=percentual[evento],
            text=[f"{v:.1f}%" for v in percentual[evento]],
            textposition="inside",
            marker_color=cor,
        )
    )

fig.update_layout(
    barmode="stack",
    title="Origem dos loads por cenário (contadores reais do perf)",
    yaxis=dict(title="% dos loads", ticksuffix="%", range=[0, 100]),
    legend_title="Atendido por",
    font=dict(family="Arial", size=12),
)

fig.write_html(Path("../resources/dispersao_memoria_colorido.html"))
