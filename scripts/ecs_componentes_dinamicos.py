import plotly.express as px
from benchmark import Benchmark, carregar_resultados
from pathlib import Path

benchmark = Benchmark("ecs_componentes_dinamicos")
benchmark.execute()
dados = carregar_resultados(benchmark.output)

dados["Operação"] = dados["base"].str.split("_").str[0]
dados["Biblioteca"] = dados["base"].str.split("_").str[1]
dados["Entidades"] = dados["args"].map(lambda a: a[0])
dados["Fração (%)"] = dados["args"].map(lambda a: a[1])
dados["Alteradas"] = dados["Entidades"] * dados["Fração (%)"] // 100
dados["ns/entidade alterada"] = dados["tempo_ns"] / dados["Alteradas"]
dados["Rótulo"] = dados["ns/entidade alterada"].map(lambda ns: f"{ns:.0f} ns")
dados["Total de entidades"] = dados["Entidades"].map(lambda n: f"{n:,} entidades")
dados = dados.sort_values(by=["Operação", "Biblioteca", "Entidades", "Fração (%)"])

for operacao, arquivo, verbo in (
    ("Adicionar", "adicionar", "adicionar"),
    ("Remover", "remover", "remover"),
):
    parte = dados[dados["Operação"] == operacao]
    fig = px.line(
        parte,
        x="Fração (%)",
        y="ns/entidade alterada",
        color="Biblioteca",
        facet_col="Total de entidades",
        title=f"Custo por entidade ao {verbo} um componente (16 bytes) em tempo de execução",
        text="Rótulo",
        markers=True,
        log_x=True,
        log_y=True,
    )
    fig.update_traces(textposition="top center")
    fig.write_html(Path(f"../resources/ecs_componentes_dinamicos_{arquivo}.html"))
