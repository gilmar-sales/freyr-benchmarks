import pandas as pd
import plotly.express as px
from benchmark import Benchmark
from pathlib import Path

benchmark = Benchmark("dispersao_memoria")

benchmark.execute()
bench_data = pd.read_csv(benchmark.output)

fig = px.scatter(
    bench_data,
    x="n",
    y="deslocamento",
    color="cenario",
    category_orders={
        "cenario": ["inicial", "apos_10_rodadas", "apos_100_rodadas", "apos_1000_rodadas"]
    },
    title="Dispersão alocações dinâmicas",
    labels={
        "n": "Ordem de criação",
        "deslocamento": "Deslocamento (bytes)",
        "cenario": "Cenário",
    },
)
fig.write_html(Path("../resources/dispersao_memoria.html"))
