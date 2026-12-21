import plotly.express as px
from benchmark import Benchmark, carregar_resultados
from pathlib import Path

benchmark = Benchmark("ecs_acesso_aleatorio")
benchmark.execute()
dados = carregar_resultados(benchmark.output)

ORDENS = {0: "Por id, em ordem", 1: "Por id, embaralhado", 2: "Query (each)"}

dados["Biblioteca"] = dados["base"].str.split("_").str[1]
dados["Entidades"] = dados["args"].map(lambda a: a[0])
dados["Acesso"] = dados["args"].map(lambda a: ORDENS[a[1]])
dados["ns/entidade"] = dados["tempo_ns"] / dados["Entidades"]
dados["Rótulo"] = dados["ns/entidade"].map(lambda ns: f"{ns:.1f} ns")
dados = dados.sort_values(by=["Biblioteca", "Acesso", "Entidades"])

fig = px.line(
    dados,
    x="Entidades",
    y="ns/entidade",
    color="Biblioteca",
    line_dash="Acesso",
    title="Custo por entidade: busca por id contra iteração por query",
    markers=True,
    log_x=True,
    log_y=True,
    hover_data=["Rótulo"],
)
fig.write_html(Path("../resources/ecs_acesso_aleatorio.html"))
