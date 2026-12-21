import plotly.express as px
from benchmark import Benchmark, carregar_resultados
from pathlib import Path

benchmark = Benchmark("ecs_criacao_destruicao")
benchmark.execute()
dados = carregar_resultados(benchmark.output)

# Criar_Freyr_ArchetypeBuilder -> operação "Criar", cenário "Freyr ArchetypeBuilder"
dados["Operação"] = dados["base"].str.split("_").str[0]
dados["Cenário"] = dados["base"].str.split("_", n=1).str[1].str.replace("_", " ")
dados["Entidades"] = dados["args"].map(lambda a: a[0])
dados["ns/entidade"] = dados["tempo_ns"] / dados["Entidades"]
dados["Milhões de entidades/s"] = 1000 / dados["ns/entidade"]
dados["Rótulo"] = dados["ns/entidade"].map(lambda ns: f"{ns:.0f} ns")
dados = dados.sort_values(by=["Operação", "Cenário", "Entidades"])

for operacao, arquivo in (("Criar", "criar"), ("Destruir", "destruir")):
    parte = dados[dados["Operação"] == operacao]
    fig = px.line(
        parte,
        x="Entidades",
        y="ns/entidade",
        color="Cenário",
        title=f"Custo por entidade ao {operacao.lower()} entidades em massa "
        "(Position + Velocity + Acceleration)",
        text="Rótulo",
        markers=True,
        log_x=True,
        log_y=True,
    )
    fig.update_traces(textposition="top center")
    fig.write_html(Path(f"../resources/ecs_criacao_destruicao_{arquivo}.html"))

    fig = px.line(
        parte,
        x="Entidades",
        y="Milhões de entidades/s",
        color="Cenário",
        title=f"Vazão ao {operacao.lower()} entidades em massa",
        markers=True,
        log_x=True,
        log_y=True,
    )
    fig.write_html(Path(f"../resources/ecs_criacao_destruicao_{arquivo}_vazao.html"))
