from pathlib import Path

import plotly.express as px
from benchmark import Benchmark, carregar_resultados

benchmark = Benchmark("ecs_consumo_memoria")
benchmark.execute()
dados = carregar_resultados(benchmark.output)

dados[["Cenário", "ECS"]] = dados["base"].str.split("_", expand=True)
dados["Entidades"] = dados["args"].map(lambda a: a[0])


def salvar(tabela, x, y, titulo, arquivo, **extra):
    fig = px.line(
        tabela.sort_values(by=["ECS", x]),
        x=x,
        y=y,
        color="ECS",
        title=titulo,
        labels={y: "bytes/entidade"},
        markers=True,
        **extra,
    )
    fig.write_html(Path(f"../resources/ecs_consumo_memoria_{arquivo}.html"))


criar = dados[dados["Cenário"] == "Criar"]
for coluna, arquivo, titulo in [
    ("inicial_bytes/ent", "criacao", "Memória por entidade após a criação"),
    ("pico_bytes/ent", "pico", "Pico de memória por entidade"),
    ("final_bytes/ent", "retida", "Memória retida por entidade destruída"),
    ("ocioso_bytes/ent", "retida_ociosa", "Memória retida por entidade destruída, após 16 quadros ociosos"),
]:
    salvar(criar, "Entidades", coluna, titulo, arquivo, log_x=True)

fragmentacao = dados[dados["Cenário"] == "Fragmentacao"].copy()
fragmentacao["Archetypes"] = fragmentacao["args"].map(lambda a: a[1])
fragmentacao["sobrecarga"] = fragmentacao["inicial_bytes/ent"] - fragmentacao["brutos/ent"]
salvar(
    fragmentacao,
    "Archetypes",
    "sobrecarga",
    "Sobrecarga por entidade conforme o número de archetypes",
    "fragmentacao",
    facet_col="Entidades",
    log_x=True,
)

migracao = dados[dados["Cenário"] == "Migracao"]
salvar(
    migracao,
    "Entidades",
    "final_bytes/ent",
    "Memória por entidade após adicionar e remover um componente",
    "migracao",
    log_x=True,
)
salvar(
    migracao,
    "Entidades",
    "ocioso_bytes/ent",
    "Memória por entidade após adicionar e remover um componente e 16 quadros ociosos",
    "migracao_ociosa",
    log_x=True,
)
