import plotly.express as px
from benchmark import Benchmark, carregar_resultados
from pathlib import Path

benchmark = Benchmark("ecs_fragmentacao_archetypes")
benchmark.execute()
dados = carregar_resultados(benchmark.output)


def cenario(linha):
    nome = linha["base"].split("_", 1)[1].replace("_", " ")
    if linha["base"] == "Fragmentacao_Freyr":
        return f"{nome} (bloco {linha['args'][2]})"
    return nome


dados["Cenário"] = dados.apply(cenario, axis=1)
dados["Entidades"] = dados["args"].map(lambda a: a[0])
dados["Archetypes"] = dados["args"].map(lambda a: a[1])
# O benchmark cria (N / A) * A entidades.
dados["Criadas"] = (dados["Entidades"] // dados["Archetypes"]) * dados["Archetypes"]
dados["ns/entidade"] = dados["tempo_ns"] / dados["Criadas"]
dados["Rótulo"] = dados["ns/entidade"].map(lambda ns: f"{ns:.1f} ns")
dados["Total de entidades"] = dados["Entidades"].map(lambda n: f"{n:,} entidades")
dados["Entidades por archetype"] = dados["Criadas"] // dados["Archetypes"]
dados = dados.sort_values(by=["Cenário", "Entidades", "Archetypes"])

fig = px.line(
    dados,
    x="Archetypes",
    y="ns/entidade",
    color="Cenário",
    facet_col="Total de entidades",
    title="Custo por entidade conforme a fragmentação em archetypes (query Position + Velocity)",
    text="Rótulo",
    markers=True,
    hover_data=["Entidades por archetype"],
    log_x=True,
)
fig.update_xaxes(tickvals=[1, 4, 16, 64, 256])
fig.update_traces(textposition="top center")
fig.write_html(Path("../resources/ecs_fragmentacao_archetypes.html"))
