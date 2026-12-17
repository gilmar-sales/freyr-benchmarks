import plotly.express as px
import pandas as pd
from pathlib import Path

from benchmark import Benchmark

benchmark = Benchmark("layout_memoria")

benchmark.execute()
bench_data = pd.read_csv(benchmark.output)


def getFrameTime(nanoseconds):
    return 1000 / (nanoseconds / 1000000)


data = pd.DataFrame(
    {
        "Cenário": bench_data["name"].map(lambda name: name.split("/")[0]),
        "Entidades": bench_data["name"].map(lambda name: int(name.split("/")[1])),
        "iterations": bench_data["iterations"],
        "Tempo(ms)": bench_data["real_time"].map(lambda time: time / 1000000),
        "Quadros/s": bench_data["real_time"].map(getFrameTime),
    }
).sort_values(by=["Cenário", "Entidades"])

fig = px.line(
    data,
    x="Entidades",
    y="Tempo(ms)",
    color="Cenário",
    title="Tempo de execução — layout de memória",
    log_x=True,
    log_y=True,
    markers=True,
)
fig.update_layout(hovermode="x unified")
fig.write_html(Path("../resources/layout_memoria_tempo_execucao.html"))

fig = px.line(
    data,
    x="Entidades",
    y="Quadros/s",
    color="Cenário",
    title="Taxa de atualização — layout de memória",
    log_x=True,
    log_y=True,
    markers=True,
)
fig.update_layout(hovermode="x unified")
fig.write_html(Path("../resources/layout_memoria_fps.html"))
