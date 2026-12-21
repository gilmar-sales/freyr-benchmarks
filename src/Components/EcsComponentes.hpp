#pragma once

#include "MovimentoComponents.hpp"

// Componentes de 16 bytes com nomes distintos (o Freyr identifica componentes pelo nome do tipo).
// Usados pelos benchmarks de composição de queries, fragmentação de archetypes e
// adição/remoção dinâmica de componentes.
#define FREYR_BENCH_DEFINIR_COMP(N) \
    struct Comp##N                  \
    {                               \
        float x;                    \
        float y;                    \
        float z;                    \
        float w;                    \
    }

FREYR_BENCH_DEFINIR_COMP(0);
FREYR_BENCH_DEFINIR_COMP(1);
FREYR_BENCH_DEFINIR_COMP(2);
FREYR_BENCH_DEFINIR_COMP(3);
FREYR_BENCH_DEFINIR_COMP(4);
FREYR_BENCH_DEFINIR_COMP(5);
FREYR_BENCH_DEFINIR_COMP(6);
FREYR_BENCH_DEFINIR_COMP(7);

#undef FREYR_BENCH_DEFINIR_COMP

// Aplica `f.template operator()<Ci>()` para cada componente CompN, N < K.
// Permite escolher em tempo de execução quais componentes uma entidade recebe
// (máscara de bits), mantendo os tipos em tempo de compilação.
template <typename F, std::size_t... Is>
inline void ParaCadaCompImpl(F&& f, std::index_sequence<Is...>)
{
    (f(std::integral_constant<std::size_t, Is> {}), ...);
}

template <std::size_t K, typename F>
inline void ParaCadaComp(F&& f)
{
    ParaCadaCompImpl(std::forward<F>(f), std::make_index_sequence<K> {});
}

template <std::size_t I>
struct CompDe;

#define FREYR_BENCH_MAPEAR_COMP(N) \
    template <>                    \
    struct CompDe<N>               \
    {                              \
        using Tipo = Comp##N;      \
    }

FREYR_BENCH_MAPEAR_COMP(0);
FREYR_BENCH_MAPEAR_COMP(1);
FREYR_BENCH_MAPEAR_COMP(2);
FREYR_BENCH_MAPEAR_COMP(3);
FREYR_BENCH_MAPEAR_COMP(4);
FREYR_BENCH_MAPEAR_COMP(5);
FREYR_BENCH_MAPEAR_COMP(6);
FREYR_BENCH_MAPEAR_COMP(7);

#undef FREYR_BENCH_MAPEAR_COMP

template <std::size_t I>
using CompT = typename CompDe<I>::Tipo;
