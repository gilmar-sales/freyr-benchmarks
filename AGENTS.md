# freyr-benchmarks

C++ CMake project benchmarking ECS (Entity Component System) implementations: Freyr, EnTT, Flecs, and Gaia.

## Build

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

Benchmarks are fetched via FetchContent (google-benchmark, glm, freyr, entt, tbb, flecs, gaia). No manual dependency install needed.

- Release builds enable LTO/IPO and `-march=native` / `-O3 -ffast-math -funroll-loops`
- Individual benchmarks: `build/conjunto_trabalho`, `build/ecs_iteracao_assincrona`, etc.

## Run

```bash
./cpu_power.sh  # Requires sudo - sets CPU governor to performance
./build/ecs_iteracao_assincrona --benchmark_format=csv > results.csv
```

Python scripts in `scripts/` run benchmarks and collect results. `scripts/run_all.sh` runs all `*.py` scripts except `benchmark.py`.

## Style

- `.clang-format` with Microsoft style, column limit 0, 4-space indent
- C++17 minimum (some targets require C++20: `conjunto_trabalho`)

## Architecture

- `src/*.cpp` — individual benchmark executables using googlebenchmark
- `src/bevy-freyr/` — Rust/Cargo subprojects (Bevy integration tests)
- `src/Components/`, `src/Containers/` — shared C++ components and data structures
- `src/profiling.hpp` — shared profiling utilities

## Key Targets

| Target | Purpose |
|--------|---------|
| `conjunto_trabalho` | Data-oriented design vs OOP comparison |
| `ecs_iteracao_sequencial` | EnTT vs Freyr sequential iteration |
| `ecs_iteracao_assincrona` | EnTT vs Freyr async iteration with TBB |
| `ecs_particionamento_espacial` | Spatial partitioning with Octree |
| `ecs_criacao_destruicao` | Bulk spawn/despawn (Freyr `ArchetypeBuilder` vs per-entity vs EnTT/Flecs bulk APIs) |
| `ecs_componentes_dinamicos` | Add/remove a component at runtime (archetype migration vs sparse set) |
| `ecs_iteracao_composicao` | Query cost vs number of components (1/2/4/8) and negative filters |
| `ecs_fragmentacao_archetypes` | Same entities spread over 1..256 archetypes |
| `ecs_consumo_memoria` | Heap bytes per entity: creation, peak, retained after destroy (immediately and after 16 idle frames), fragmentation, add/remove (Linux/glibc; `src/Coleta/RastreadorMemoria.cpp` replaces `malloc`) |
| `ecs_acesso_aleatorio` | `get<T>(entity)` sequential/shuffled vs query iteration |

Hardware counters (`src/Coleta/ContadoresHw.hpp`, `perf_event_open`, user space only) are measured inside the timed loop and reported as per-entity benchmark counters (`ciclos/ent`, `IPC`, `falhas_l1d/ent`, ...) by `ecs_iteracao_sequencial`, `ecs_iteracao_composicao`, `ecs_fragmentacao_archetypes` and `ecs_acesso_aleatorio`; `scripts/ecs_contadores_hw.py` consolidates them. Cached CSVs in `data/` generated before this instrumentation lack these columns — delete them to regenerate.

`ecs_iteracao_sequencial` and `ecs_iteracao_assincrona` also time each frame (`src/Coleta/TemposQuadro.hpp`) and report `p50_ms`, `p99_ms` and `max_ms`, with 1000 iterations by default (`ITERACOES` overrides). Cached CSVs without these columns must be deleted to regenerate.

EnTT in these benchmarks uses `entt::basic_registry<size_t>` (`src/Coleta/TiposEntt.hpp`): the default `entt::registry` caps at ~1M entities.

## bevy-freyr Rust Subprojects

Located in `src/bevy-freyr/freyr/` and `src/bevy-freyr/entt_tbb/`. Build with `cargo build --release`. Profiling requires Tracy (`cargo run --release --features bevy/trace_tracy,bevy/debug`).
