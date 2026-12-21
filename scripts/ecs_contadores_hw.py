import pandas as pd
import plotly.graph_objects as go
from benchmark import Benchmark, carregar_resultados
from plotly.subplots import make_subplots
from pathlib import Path

# Contadores de hardware medidos dentro do laço cronometrado (src/Coleta/ContadoresHw.hpp),
# já normalizados por entidade visitada. Cada cenário usa o maior conjunto relevante para
# expor o comportamento de memória.

METRICAS = [
    ("ciclos/ent", "Ciclos por entidade"),
    ("instrucoes/ent", "Instruções por entidade"),
    ("IPC", "Instruções por ciclo (IPC)"),
    ("falhas_l1d/ent", "Falhas de L1d por entidade"),
    ("falhas_llc/ent", "Falhas de LLC por entidade"),
    ("falhas_ramo/ent", "Falhas de ramo por entidade"),
]


def carregar(nome):
    benchmark = Benchmark(nome)
    benchmark.execute()
    dados = carregar_resultados(benchmark.output)
    if "IPC" not in dados.columns:
        raise SystemExit(
            f"{benchmark.output} não tem contadores de hardware (gerado antes da instrumentação "
            "ou sem acesso ao perf). Apague o arquivo e rode novamente."
        )
    return dados


def escolher(dados, base, filtros):
    """Linha de `base` cujos args batem com filtros {posição: valor}; None se não existir."""
    for _, linha in dados[dados["base"] == base].iterrows():
        if all(len(linha["args"]) > i and linha["args"][i] == v for i, v in filtros.items()):
            return linha
    return None


sequencial = carregar("ecs_iteracao_sequencial")
composicao = carregar("ecs_iteracao_composicao")
fragmentacao = carregar("ecs_fragmentacao_archetypes")
acesso = carregar("ecs_acesso_aleatorio")

n_seq = sequencial["args"].map(lambda a: a[0]).max()

# (cenário, biblioteca, linha)
linhas = []


def adicionar(cenario, biblioteca, linha):
    if linha is not None:
        linhas.append((cenario, biblioteca, linha))


c = f"Iteração sequencial ({n_seq // 1_000_000}M)"
adicionar(c, "Freyr", escolher(sequencial, "ECS_Iteracao_Freyr", {0: n_seq, 1: 4096}))
adicionar(c, "EnTT (group)", escolher(sequencial, "ECS_Iteracao_Entt", {0: n_seq}))
adicionar(c, "Flecs", escolher(sequencial, "ECS_Iteracao_Flecs", {0: n_seq}))

c = "Query com 8 componentes (1M)"
adicionar(c, "Freyr", escolher(composicao, "Composicao_Freyr", {0: 1_000_000, 1: 8}))
adicionar(c, "EnTT (group)", escolher(composicao, "Composicao_Entt_Group", {0: 1_000_000, 1: 8}))
adicionar(c, "EnTT (view)", escolher(composicao, "Composicao_Entt_View", {0: 1_000_000, 1: 8}))
adicionar(c, "Flecs", escolher(composicao, "Composicao_Flecs", {0: 1_000_000, 1: 8}))

c = "256 archetypes (1M)"
adicionar(c, "Freyr", escolher(fragmentacao, "Fragmentacao_Freyr", {0: 1_000_000, 1: 256, 2: 4096}))
adicionar(c, "EnTT (group)", escolher(fragmentacao, "Fragmentacao_Entt_Group", {0: 1_000_000, 1: 256}))
adicionar(c, "EnTT (view)", escolher(fragmentacao, "Fragmentacao_Entt_View", {0: 1_000_000, 1: 256}))
adicionar(c, "Flecs", escolher(fragmentacao, "Fragmentacao_Flecs", {0: 1_000_000, 1: 256}))

for ordem, rotulo in ((0, "Acesso por id, em ordem (1M)"), (1, "Acesso por id, embaralhado (1M)")):
    adicionar(rotulo, "Freyr", escolher(acesso, "Acesso_Freyr", {0: 1_000_000, 1: ordem}))
    adicionar(rotulo, "EnTT", escolher(acesso, "Acesso_Entt", {0: 1_000_000, 1: ordem}))
    adicionar(rotulo, "Flecs", escolher(acesso, "Acesso_Flecs", {0: 1_000_000, 1: ordem}))

tabela = pd.DataFrame(
    [
        {"Cenário": cenario, "Biblioteca": biblioteca, **{m: linha[m] for m, _ in METRICAS}}
        for cenario, biblioteca, linha in linhas
    ]
)

CORES = {
    "Freyr": "#2e86de",
    "EnTT": "#27ae60",
    "EnTT (group)": "#27ae60",
    "EnTT (view)": "#82e0aa",
    "Flecs": "#e67e22",
}

fig = make_subplots(
    rows=2,
    cols=3,
    subplot_titles=[titulo for _, titulo in METRICAS],
    vertical_spacing=0.28,
    horizontal_spacing=0.08,
)

for indice, (coluna, _) in enumerate(METRICAS):
    linha, col = divmod(indice, 3)
    for biblioteca in tabela["Biblioteca"].unique():
        parte = tabela[tabela["Biblioteca"] == biblioteca]
        fig.add_trace(
            go.Bar(
                x=parte["Cenário"],
                y=parte[coluna],
                name=biblioteca,
                legendgroup=biblioteca,
                showlegend=indice == 0,
                marker_color=CORES.get(biblioteca),
            ),
            row=linha + 1,
            col=col + 1,
        )

fig.update_layout(
    title="Contadores de hardware por entidade (apenas o laço cronometrado, espaço de usuário)",
    barmode="group",
)
fig.update_xaxes(tickangle=30)
fig.write_html(Path("../resources/ecs_contadores_hw.html"))
