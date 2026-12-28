import pandas as pd
import plotly.express as px
from benchmark import Benchmark
from pathlib import Path

benchmark = Benchmark("ecs_iteracao_sequencial")

benchmark.execute()
bench_data = pd.read_csv(benchmark.output)


def getFrameTime(nanoseconds):
    return 1000 / (nanoseconds / 1000000)


def getName(name):
    split = name.split("/")

    if "Freyr" not in name:
        return split[0]

    return f"{split[0]}_Bloco{split[2]}"


data = pd.DataFrame(
    {
        "Cenário": bench_data["name"].map(getName),
        "Entidades": bench_data["name"].map(lambda name: int(name.split("/")[1])),
        "iterations": bench_data["iterations"],
        "Tempo(ms)": bench_data["real_time"].map(lambda time: time / 1000000),
        "Tempo": bench_data["real_time"].map(lambda time: f"{int(time / 1000000)}ms"),
        "Quadros/s": bench_data["real_time"].map(getFrameTime),
        "Quadros": bench_data["real_time"]
        .map(getFrameTime)
        .map(lambda quadros: f"{int(quadros)}fps"),
    }
).sort_values(by=["Cenário", "Entidades"])

fig = px.line(
    data,
    x="Entidades",
    y="Tempo(ms)",
    color="Cenário",
    title="Tempo de execução de iterações sincronas",
    text="Tempo",
    markers=True,
)
fig.update_traces(textposition="bottom right")
fig.write_html(Path("../resources/ecs_iteracao_sequencial_tempo_execucao.html"))

fig = px.line(
    data,
    x="Entidades",
    y="Quadros/s",
    color="Cenário",
    title="Taxa de atualização de iterações sincronas",
    text="Quadros",
    markers=True,
)
fig.update_traces(textposition="bottom right")
fig.write_html(Path("../resources/ecs_iteracao_sequencial_fps.html"))

# Pior caso: p99 e máximo do tempo de quadro. CSVs antigos não têm essas colunas.
if "p99_ms" in bench_data.columns:
    for coluna, sufixo, titulo in [("p99_ms", "p99", "p99"), ("max_ms", "max", "máximo")]:
        cauda = data.assign(**{"Tempo(ms)": bench_data[coluna]})
        fig = px.line(
            cauda,
            x="Entidades",
            y="Tempo(ms)",
            color="Cenário",
            title=f"Tempo de quadro ({titulo}) de iterações sincronas",
            markers=True,
        )
        fig.write_html(Path(f"../resources/ecs_iteracao_sequencial_quadro_{sufixo}.html"))
else:
    print(f"Sem p99/máximo: apague {benchmark.output} para medir de novo.")
