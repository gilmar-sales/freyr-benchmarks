#!/bin/bash
set -e

cd "$(dirname "$0")"

for script in *.py; do
    [[ $script == benchmark.py ]] && continue
    if [[ $script == memory_bench.py && ! -f ../data/memory_bench.csv ]]; then
        echo "Ignorando memory_bench.py (sem data/memory_bench.csv)"
        continue
    fi
    echo "Gerando gráficos com $script"
    python3 "$script"
done

xdg-open ../resources/index.html
