from pathlib import Path

import pandas as pd
import plotly.express as px
from benchmark import Benchmark

benchmark = Benchmark("ecs_particionamento_espacial")
benchmark.execute()
data = pd.read_csv(benchmark.output)


def classify(name):
    base = name.split("/", 1)[0]
    _, phase, engine = base.split("_", 2)
    if phase == "Iteracao":
        phase = "Particionamento"
    mode = "Assíncrono" if engine.endswith(("_Assinc", "_TBB", "_Multi")) else "Síncrono"
    engine = engine.replace("Entt", "EnTT").replace("_Assinc", " assíncrono")
    return phase, mode, f"{phase} · {engine.replace('_', ' ')}"


def filter_menu(key, labels, offset):
    return dict(
        type="buttons",
        direction="right",
        buttons=[dict(label=label, name=key, method="skip") for label in labels],
        x=0,
        xanchor="left",
        y=1,
        pad=dict(b=offset),
        yanchor="bottom",
    )


# Os dois menus compartilham a seleção para que um filtro preserve o outro.
FILTER_SCRIPT = """
const chart = document.getElementById('{plot_id}');
const filters = {phase: "Todos", mode: "Todos"};
chart.on("plotly_buttonclicked", ({button}) => {
    filters[button.name] = button.label;
    const visible = chart.data.map(trace =>
        Object.entries(filters).every(([key, value]) =>
            value === "Todos" || trace.meta[key] === value
        )
    );
    Plotly.update(chart, {visible}, {"xaxis.autorange": true, "yaxis.autorange": true});
});

// Reposiciona os rótulos após filtros, zoom e redimensionamento.
function placeLabels() {
    const bounds = chart.querySelector(".nsewdrag").getBoundingClientRect();
    const labels = [...chart.querySelectorAll(".scatterlayer .textpoint")];
    for (const label of labels) {
        label.style.translate = "";
        label.style.visibility = "";
    }
    const boxes = labels.map(label => label.getBoundingClientRect());
    const used = boxes.map(box => {
        const x = box.left + box.width / 2, y = box.top + box.height / 2;
        return {left: x - 3, right: x + 3, top: y - 3, bottom: y + 3};
    });
    labels.forEach((label, i) => {
        const box = boxes[i];
        const x = box.left + box.width / 2, y = box.top + box.height / 2;
        if (x < bounds.left || x > bounds.right || y < bounds.top || y > bounds.bottom) {
            label.style.visibility = "hidden";
            return;
        }
        const side = box.width / 2 + 6;
        const offsets = [[0,-12], [0,12], [side,0], [-side,0]];
        for (const dy of [-16,16,-23,23,-30,30,-37,37]) {
            offsets.push([0,dy], [side,dy], [-side,dy]);
        }
        for (const [dx, dy] of offsets) {
            const left = box.left + dx, right = box.right + dx;
            const top = box.top + dy, bottom = box.bottom + dy;
            if (left < bounds.left || right > bounds.right ||
                top < bounds.top || bottom > bounds.bottom) continue;
            if (used.some(r => left < r.right + 2 && right > r.left - 2 &&
                               top < r.bottom && bottom > r.top)) continue;
            label.style.translate = dx + "px " + dy + "px";
            used.push({left, right, top, bottom});
            return;
        }
        label.style.visibility = "hidden";
    });
}
chart.on("plotly_afterplot", placeLabels);
placeLabels();
"""

labels = {}
scenarios = {}
for name in data["name"].unique():
    phase, mode, label = classify(name)
    labels[name] = label
    scenarios[label] = {"phase": phase, "mode": mode}
data["Cenário"] = data["name"].map(labels)
data["Entidades"] = data["name"].str.split("/").str[1].astype(int)
data["Tempo (ms)"] = data["real_time"] / 1_000_000
data["Quadros/s"] = 1000 / data["Tempo (ms)"]
data = data.sort_values(["Cenário", "Entidades"])

for metric, suffix in [("Tempo (ms)", "tempo_execucao"), ("Quadros/s", "fps")]:
    fig = px.line(
        data,
        x="Entidades",
        y=metric,
        color="Cenário",
        color_discrete_sequence=px.colors.qualitative.Dark24,
        title=f"Particionamento espacial e travessia · {metric}",
        log_x=True,
        log_y=True,
        markers=True,
    )
    unit = "ms" if suffix == "tempo_execucao" else "FPS"
    for trace in fig.data:
        if unit == "ms":
            values = [f"{v:.3g}" if v < 1 else f"{v:.2f}" for v in trace.y]
        else:
            values = [f"{v:,.0f}".replace(",", " ") for v in trace.y]
        trace.update(
            mode="lines+markers+text",
            text=[value.replace(".", ",") + " " + unit for value in values],
            textposition="middle center",
            textfont=dict(size=11, color="#203047", shadow="0 0 3px white"),
            hovertemplate="%{text}<extra>%{fullData.name}</extra>",
        )
        trace.meta = scenarios[trace.name]

    fig.update_layout(
        hovermode="x unified",
        margin=dict(t=170),
        title_y=0.98,
        updatemenus=[
            filter_menu("phase", ["Todos", "Particionamento", "Travessia"], 50),
            filter_menu("mode", ["Todos", "Síncrono", "Assíncrono"], 6),
        ],
    )
    fig.write_html(
        Path(f"../resources/ecs_particionamento_espacial_{suffix}.html"),
        post_script=FILTER_SCRIPT,
    )
