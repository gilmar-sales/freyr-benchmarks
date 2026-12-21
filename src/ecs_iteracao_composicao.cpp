// Iteração com composição variada de queries.
//
// 1) Composicao_*: todas as N entidades possuem os 8 componentes (Comp0..Comp7, 16 bytes cada) e
//    a query lê/escreve os K primeiros, K ∈ {1, 2, 4, 8}. Mostra como o custo por entidade
//    escala com o número de arrays de componentes percorridos (e a banda de memória associada).
// 2) Filtro_*: metade das entidades possui Comp7; a query (Comp0, Comp1) EXCLUI Comp7. Mede o
//    custo do filtro negativo: archetypes/tabelas separados (Freyr, Flecs) contra teste de
//    pertinência no pool (EnTT).
//
// A mesma função de trabalho é usada por todas as bibliotecas. No EnTT são medidos view (query
// genérica) e group (propriedade dos pools, o caminho mais rápido). Cada benchmark roda com
// contadores de hardware restritos ao laço (ver Coleta/ContadoresHw.hpp), normalizados por
// entidade visitada.

#include "Coleta/TiposEntt.hpp"
#include <Freyr/Freyr.hpp>
#include <benchmark/benchmark.h>
#include <flecs.h>

#include <tuple>
#include <vector>

#include "Coleta/AppFreyr.hpp"
#include "Coleta/ContadoresHw.hpp"
#include "Coleta/Iteracoes.hpp"
#include "Components/EcsComponentes.hpp"

namespace
{
    constexpr std::size_t kCapacidadeChunk = 4096;

    template <std::size_t I>
    constexpr CompT<I> ValorInicial()
    {
        return CompT<I> { 1.0f, 1.0f, 1.0f, 1.0f };
    }

    // x_i += y_{i+1} * dt (circular): toca todos os componentes recebidos, lendo e escrevendo.
    template <typename... Cs>
    inline void Trabalho(Cs&... cs)
    {
        auto componentes = std::tie(cs...);
        [&]<std::size_t... Is>(std::index_sequence<Is...>) {
            ((std::get<Is>(componentes).x += std::get<(Is + 1) % sizeof...(Cs)>(componentes).y * DELTA_TIME), ...);
        }(std::index_sequence_for<Cs...> {});
    }

    // ---------------------------------------------------------------- Freyr
    skr::Arc<fr::Registry> freyr;

    void Freyr_IniciarComposicao(const benchmark::State& state)
    {
        freyr = IniciarFreyr<Comp0, Comp1, Comp2, Comp3, Comp4, Comp5, Comp6, Comp7>(kCapacidadeChunk);

        auto construtor = freyr->CreateArchetypeBuilder();
        ParaCadaComp<8>([&](auto indice) {
            constexpr std::size_t I = decltype(indice)::value;
            construtor.WithComponent(ValorInicial<I>());
        });
        construtor.WithEntities(static_cast<fr::Entity>(state.range(0))).Build();
    }

    void Freyr_IniciarFiltro(const benchmark::State& state)
    {
        freyr = IniciarFreyr<Comp0, Comp1, Comp7>(kCapacidadeChunk);

        const auto metade = static_cast<fr::Entity>(state.range(0) / 2);
        freyr->CreateArchetypeBuilder()
            .WithComponent(ValorInicial<0>())
            .WithComponent(ValorInicial<1>())
            .WithEntities(metade)
            .Build();
        freyr->CreateArchetypeBuilder()
            .WithComponent(ValorInicial<0>())
            .WithComponent(ValorInicial<1>())
            .WithComponent(ValorInicial<7>())
            .WithEntities(metade)
            .Build();
    }

    template <std::size_t... Is>
    void Freyr_Executar(benchmark::State& state, std::index_sequence<Is...>)
    {
        ContadoresHw hw;
        hw.Iniciar();
        for (auto _ : state)
        {
            freyr->CreateMutation()->Each([](CompT<Is>&... c) { Trabalho(c...); });
        }
        hw.Parar();
        hw.Reportar(state, static_cast<double>(state.range(0)));
    }

    // ----------------------------------------------------------------- EnTT
    RegistroEntt registroEntt;

    void Entt_IniciarComposicao(const benchmark::State& state)
    {
        registroEntt = RegistroEntt {};

        std::vector<EntidadeEntt> entidades(static_cast<std::size_t>(state.range(0)));
        registroEntt.create(entidades.begin(), entidades.end());
        ParaCadaComp<8>([&](auto indice) {
            constexpr std::size_t I = decltype(indice)::value;
            registroEntt.insert<CompT<I>>(entidades.begin(), entidades.end(), ValorInicial<I>());
        });
    }

    void Entt_IniciarFiltro(const benchmark::State& state)
    {
        registroEntt = RegistroEntt {};

        const auto                n = static_cast<std::size_t>(state.range(0));
        std::vector<EntidadeEntt> entidades(n);
        registroEntt.create(entidades.begin(), entidades.end());
        registroEntt.insert<Comp0>(entidades.begin(), entidades.end(), ValorInicial<0>());
        registroEntt.insert<Comp1>(entidades.begin(), entidades.end(), ValorInicial<1>());
        // Comp7 em metade das entidades, intercaladas (pares), como em qualquer mundo real.
        for (std::size_t i = 0; i < n; i += 2)
        {
            registroEntt.emplace<Comp7>(entidades[i], ValorInicial<7>());
        }
    }

    template <std::size_t... Is>
    void Entt_ExecutarView(benchmark::State& state, std::index_sequence<Is...>)
    {
        auto visao = registroEntt.view<CompT<Is>...>();

        ContadoresHw hw;
        hw.Iniciar();
        for (auto _ : state)
        {
            visao.each([](CompT<Is>&... c) { Trabalho(c...); });
        }
        hw.Parar();
        hw.Reportar(state, static_cast<double>(state.range(0)));
    }

    template <std::size_t... Is>
    void Entt_ExecutarGroup(benchmark::State& state, std::index_sequence<Is...>)
    {
        auto grupo = registroEntt.group<CompT<Is>...>();

        ContadoresHw hw;
        hw.Iniciar();
        for (auto _ : state)
        {
            grupo.each([](CompT<Is>&... c) { Trabalho(c...); });
        }
        hw.Parar();
        hw.Reportar(state, static_cast<double>(state.range(0)));
    }

    // ---------------------------------------------------------------- Flecs
    flecs::world* mundo = nullptr;

    void Flecs_NovoMundo()
    {
        delete mundo;
        mundo = new flecs::world;
        mundo->set_threads(1);
        mundo->set_task_threads(1);

        ParaCadaComp<8>([&](auto indice) { mundo->component<CompT<decltype(indice)::value>>(); });
    }

    void Flecs_IniciarComposicao(const benchmark::State& state)
    {
        Flecs_NovoMundo();

        ecs_bulk_desc_t desc {};
        desc.count = static_cast<int32_t>(state.range(0));
        ParaCadaComp<8>([&](auto indice) {
            constexpr std::size_t I = decltype(indice)::value;
            desc.ids[I]             = mundo->id<CompT<I>>();
        });
        ecs_bulk_init(mundo->c_ptr(), &desc);

        // ecs_bulk_init não inicializa os valores; uniformiza com as outras bibliotecas.
        mundo->query<Comp0, Comp1, Comp2, Comp3, Comp4, Comp5, Comp6, Comp7>().each(
            [](Comp0& a, Comp1& b, Comp2& c, Comp3& d, Comp4& e, Comp5& f, Comp6& g, Comp7& h) {
                a = ValorInicial<0>();
                b = ValorInicial<1>();
                c = ValorInicial<2>();
                d = ValorInicial<3>();
                e = ValorInicial<4>();
                f = ValorInicial<5>();
                g = ValorInicial<6>();
                h = ValorInicial<7>();
            });
    }

    void Flecs_IniciarFiltro(const benchmark::State& state)
    {
        Flecs_NovoMundo();

        const auto metade = static_cast<int32_t>(state.range(0) / 2);

        ecs_bulk_desc_t sem {};
        sem.count  = metade;
        sem.ids[0] = mundo->id<Comp0>();
        sem.ids[1] = mundo->id<Comp1>();
        ecs_bulk_init(mundo->c_ptr(), &sem);

        ecs_bulk_desc_t com = sem;
        com.ids[2]          = mundo->id<Comp7>();
        ecs_bulk_init(mundo->c_ptr(), &com);

        mundo->query<Comp0, Comp1>().each([](Comp0& a, Comp1& b) {
            a = ValorInicial<0>();
            b = ValorInicial<1>();
        });
    }

    template <std::size_t... Is>
    void Flecs_Executar(benchmark::State& state, std::index_sequence<Is...>)
    {
        auto consulta = mundo->query<CompT<Is>...>();

        ContadoresHw hw;
        hw.Iniciar();
        for (auto _ : state)
        {
            consulta.each([](CompT<Is>&... c) { Trabalho(c...); });
        }
        hw.Parar();
        hw.Reportar(state, static_cast<double>(state.range(0)));
    }

    // -------------------------------------------------- despacho K (runtime → template)
    template <typename Executor>
    void DespacharK(benchmark::State& state, Executor&& executar)
    {
        switch (state.range(1))
        {
            case 1:
                executar(state, std::make_index_sequence<1> {});
                break;
            case 2:
                executar(state, std::make_index_sequence<2> {});
                break;
            case 4:
                executar(state, std::make_index_sequence<4> {});
                break;
            case 8:
                executar(state, std::make_index_sequence<8> {});
                break;
            default:
                state.SkipWithError("K inválido");
                break;
        }
    }

    void Composicao_Freyr(benchmark::State& state)
    {
        DespacharK(state, [](auto& s, auto seq) { Freyr_Executar(s, seq); });
        state.SetItemsProcessed(state.iterations() * state.range(0));
    }

    void Composicao_Entt_View(benchmark::State& state)
    {
        DespacharK(state, [](auto& s, auto seq) { Entt_ExecutarView(s, seq); });
        state.SetItemsProcessed(state.iterations() * state.range(0));
    }

    void Composicao_Entt_Group(benchmark::State& state)
    {
        DespacharK(state, [](auto& s, auto seq) { Entt_ExecutarGroup(s, seq); });
        state.SetItemsProcessed(state.iterations() * state.range(0));
    }

    void Composicao_Flecs(benchmark::State& state)
    {
        DespacharK(state, [](auto& s, auto seq) { Flecs_Executar(s, seq); });
        state.SetItemsProcessed(state.iterations() * state.range(0));
    }

    // ---------------------------------------------------------------- Filtro
    // Visita N/2 entidades (as sem Comp7); os contadores usam esse denominador.
    void Filtro_Freyr(benchmark::State& state)
    {
        const auto visitadas = static_cast<double>(state.range(0)) / 2.0;

        ContadoresHw hw;
        hw.Iniciar();
        for (auto _ : state)
        {
            freyr->CreateMutation()->Excluding<Comp7>().Each([](Comp0& a, Comp1& b) { Trabalho(a, b); });
        }
        hw.Parar();
        hw.Reportar(state, visitadas);
        state.SetItemsProcessed(state.iterations() * static_cast<int64_t>(visitadas));
    }

    void Filtro_Entt_View(benchmark::State& state)
    {
        const auto visitadas = static_cast<double>(state.range(0)) / 2.0;
        auto       visao     = registroEntt.view<Comp0, Comp1>(entt::exclude<Comp7>);

        ContadoresHw hw;
        hw.Iniciar();
        for (auto _ : state)
        {
            visao.each([](Comp0& a, Comp1& b) { Trabalho(a, b); });
        }
        hw.Parar();
        hw.Reportar(state, visitadas);
        state.SetItemsProcessed(state.iterations() * static_cast<int64_t>(visitadas));
    }

    void Filtro_Entt_Group(benchmark::State& state)
    {
        const auto visitadas = static_cast<double>(state.range(0)) / 2.0;
        auto       grupo     = registroEntt.group<Comp0, Comp1>(entt::get<>, entt::exclude<Comp7>);

        ContadoresHw hw;
        hw.Iniciar();
        for (auto _ : state)
        {
            grupo.each([](Comp0& a, Comp1& b) { Trabalho(a, b); });
        }
        hw.Parar();
        hw.Reportar(state, visitadas);
        state.SetItemsProcessed(state.iterations() * static_cast<int64_t>(visitadas));
    }

    void Filtro_Flecs(benchmark::State& state)
    {
        const auto visitadas = static_cast<double>(state.range(0)) / 2.0;
        auto       consulta  = mundo->query_builder<Comp0, Comp1>().without<Comp7>().build();

        ContadoresHw hw;
        hw.Iniciar();
        for (auto _ : state)
        {
            consulta.each([](Comp0& a, Comp1& b) { Trabalho(a, b); });
        }
        hw.Parar();
        hw.Reportar(state, visitadas);
        state.SetItemsProcessed(state.iterations() * static_cast<int64_t>(visitadas));
    }
} // namespace

#define REGISTRAR_COMPOSICAO(nome, setup)                         \
    BENCHMARK(nome)                                               \
        ->Setup(setup)                                            \
        ->Iterations(Iteracoes())                                 \
        ->ArgsProduct({ { 100'000, 1'000'000 }, { 1, 2, 4, 8 } }) \
        ->Unit(benchmark::kMicrosecond)

#define REGISTRAR_FILTRO(nome, setup) \
    BENCHMARK(nome)                   \
        ->Setup(setup)                \
        ->Iterations(Iteracoes())     \
        ->Arg(100'000)                \
        ->Arg(1'000'000)              \
        ->Unit(benchmark::kMicrosecond)

REGISTRAR_COMPOSICAO(Composicao_Freyr, Freyr_IniciarComposicao);
REGISTRAR_COMPOSICAO(Composicao_Entt_View, Entt_IniciarComposicao);
REGISTRAR_COMPOSICAO(Composicao_Entt_Group, Entt_IniciarComposicao);
REGISTRAR_COMPOSICAO(Composicao_Flecs, Flecs_IniciarComposicao);

REGISTRAR_FILTRO(Filtro_Freyr, Freyr_IniciarFiltro);
REGISTRAR_FILTRO(Filtro_Entt_View, Entt_IniciarFiltro);
REGISTRAR_FILTRO(Filtro_Entt_Group, Entt_IniciarFiltro);
REGISTRAR_FILTRO(Filtro_Flecs, Flecs_IniciarFiltro);

BENCHMARK_MAIN();
