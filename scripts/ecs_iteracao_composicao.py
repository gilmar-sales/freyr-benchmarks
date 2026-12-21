import plotly.express as px
from benchmark import Benchmark, carregar_resultados
from pathlib import Path

benchmark = Benchmark("ecs_iteracao_composicao")
benchmark.execute()
dados = carregar_resultados(benchmark.output)

dados["Cenário"] = dados["base"].str.split("_", n=1).str[1].str.replace("_", " ")
dados["Tipo"] = dados["base"].str.split("_").str[0]
dados["Entidades"] = dados["args"].map(lambda a: a[0])
dados["Total de entidades"] = dados["Entidades"].map(lambda n: f"{n:,} entidades")

# --- Composição: custo por entidade conforme o número de componentes da query ---
comp = dados[dados["Tipo"] == "Composicao"].copy()
comp["Componentes na query"] = comp["args"].map(lambda a: a[1])
comp["ns/entidade"] = comp["tempo_ns"] / comp["Entidades"]
comp["Rótulo"] = comp["ns/entidade"].map(lambda ns: f"{ns:.1f} ns")
comp = comp.sort_values(by=["Cenário", "Entidades", "Componentes na query"])

fig = px.line(
    comp,
    x="Componentes na query",
    y="ns/entidade",
    color="Cenário",
    facet_col="Total de entidades",
    title="Custo por entidade conforme o número de componentes da query (16 bytes cada)",
    text="Rótulo",
    markers=True,
)
fig.update_xaxes(type="category")
fig.update_traces(textposition="top center")
fig.write_html(Path("../resources/ecs_iteracao_composicao_componentes.html"))

# --- Filtro: query (Comp0, Comp1) excluindo Comp7, presente em metade das entidades ---
filtro = dados[dados["Tipo"] == "Filtro"].copy()
filtro["Visitadas"] = filtro["Entidades"] // 2
filtro["ns/entidade visitada"] = filtro["tempo_ns"] / filtro["Visitadas"]
filtro["Rótulo"] = filtro["ns/entidade visitada"].map(lambda ns: f"{ns:.1f} ns")
filtro = filtro.sort_values(by=["Entidades", "Cenário"])

fig = px.bar(
    filtro,
    x="Cenário",
    y="ns/entidade visitada",
    color="Cenário",
    facet_col="Total de entidades",
    title="Custo por entidade visitada em query com filtro negativo (sem Comp7 em 50% das entidades)",
    text="Rótulo",
)
fig.update_xaxes(matches=None)
fig.write_html(Path("../resources/ecs_iteracao_composicao_filtro.html"))
