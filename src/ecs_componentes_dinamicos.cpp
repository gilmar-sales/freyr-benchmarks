// Adição e remoção de componentes em tempo de execução.
//
// É o custo clássico do modelo de archetypes: adicionar/remover um componente move a entidade
// para outro archetype (cópia dos demais componentes), enquanto em um sparse set (EnTT) basta
// anexar/retirar um elemento do pool do componente.
//
// Cenário: N entidades com Position + Velocity. Em cada iteração, uma fração (1%, 10% ou 100%,
// espaçadas uniformemente) recebe Comp0 (16 bytes); em "Remover" a fração já o possui e o perde.
// A operação inversa, que devolve o mundo ao estado inicial, roda com o tempo pausado.
//
// O Freyr adia AddComponent/RemoveComponent até ExecuteTasks(); o tempo medido inclui o flush.

#include "Coleta/TiposEntt.hpp"
#include <Freyr/Freyr.hpp>
#include <benchmark/benchmark.h>
#include <flecs.h>

#include <vector>

#include "Coleta/AppFreyr.hpp"
#include "Coleta/Iteracoes.hpp"
#include "Components/EcsComponentes.hpp"

namespace
{
    constexpr std::size_t kCapacidadeChunk = 4096;

    // Entidades de uma fração: uma a cada `passo`, de modo que a seleção seja espalhada.
    template <typename Id>
    std::vector<Id> Selecionar(const std::vector<Id>& todas, const std::size_t porcentagem)
    {
        const std::size_t passo = 100 / porcentagem;
        std::vector<Id>   selecao;
        selecao.reserve(todas.size() / passo + 1);
        for (std::size_t i = 0; i < todas.size(); i += passo)
        {
            selecao.push_back(todas[i]);
        }
        return selecao;
    }

    // ---------------------------------------------------------------- Freyr
    skr::Arc<fr::Registry>  freyr;
    std::vector<fr::Entity> selecaoFreyr;

    void Freyr_Iniciar(const benchmark::State& state)
    {
        freyr = IniciarFreyr<Position, Velocity, Comp0>(kCapacidadeChunk);

        freyr->CreateArchetypeBuilder()
            .WithComponent(Position {})
            .WithComponent(Velocity {})
            .WithEntities(static_cast<fr::Entity>(state.range(0)))
            .Build();

        std::vector<fr::Entity> todas;
        freyr->CreateMutation()->Each([&](fr::Entity entidade, Position&) { todas.push_back(entidade); });
        selecaoFreyr = Selecionar(todas, static_cast<std::size_t>(state.range(1)));
    }

    void Freyr_Adicionar()
    {
        for (const auto entidade : selecaoFreyr)
            freyr->AddComponent(entidade, Comp0 {});
        freyr->ExecuteTasks();
    }

    void Freyr_Remover()
    {
        for (const auto entidade : selecaoFreyr)
            freyr->RemoveComponent<Comp0>(entidade);
        freyr->ExecuteTasks();
    }

    // ----------------------------------------------------------------- EnTT
    RegistroEntt              registroEntt;
    std::vector<EntidadeEntt> selecaoEntt;

    void Entt_Iniciar(const benchmark::State& state)
    {
        registroEntt = RegistroEntt {};

        std::vector<EntidadeEntt> todas(static_cast<std::size_t>(state.range(0)));
        registroEntt.create(todas.begin(), todas.end());
        registroEntt.insert<Position>(todas.begin(), todas.end(), Position {});
        registroEntt.insert<Velocity>(todas.begin(), todas.end(), Velocity {});
        selecaoEntt = Selecionar(todas, static_cast<std::size_t>(state.range(1)));
    }

    void Entt_Adicionar()
    {
        for (const auto entidade : selecaoEntt)
            registroEntt.emplace<Comp0>(entidade, Comp0 {});
    }

    void Entt_Remover()
    {
        for (const auto entidade : selecaoEntt)
            registroEntt.remove<Comp0>(entidade);
    }

    // ---------------------------------------------------------------- Flecs
    flecs::world*             mundo = nullptr;
    std::vector<ecs_entity_t> selecaoFlecs;

    void Flecs_Iniciar(const benchmark::State& state)
    {
        delete mundo;
        mundo = new flecs::world;
        mundo->set_threads(1);
        mundo->set_task_threads(1);

        mundo->component<Position>();
        mundo->component<Velocity>();
        mundo->component<Comp0>();

        const auto      n = static_cast<std::size_t>(state.range(0));
        ecs_bulk_desc_t desc {};
        desc.count  = static_cast<int32_t>(n);
        desc.ids[0] = mundo->id<Position>();
        desc.ids[1] = mundo->id<Velocity>();

        const ecs_entity_t*             criadas = ecs_bulk_init(mundo->c_ptr(), &desc);
        const std::vector<ecs_entity_t> todas(criadas, criadas + n);
        selecaoFlecs = Selecionar(todas, static_cast<std::size_t>(state.range(1)));
    }

    void Flecs_Adicionar()
    {
        for (const auto id : selecaoFlecs)
            flecs::entity(*mundo, id).set<Comp0>(Comp0 {});
    }

    void Flecs_Remover()
    {
        for (const auto id : selecaoFlecs)
            flecs::entity(*mundo, id).remove<Comp0>();
    }

    int64_t Alteradas(const benchmark::State& state)
    {
        const auto n = static_cast<int64_t>(state.range(0));
        return n * state.range(1) / 100;
    }

    // ============================================================ BENCHMARKS
    void Adicionar_Freyr(benchmark::State& state)
    {
        for (auto _ : state)
        {
            Freyr_Adicionar();

            state.PauseTiming();
            if (!freyr->HasComponent<Comp0>(selecaoFreyr.front()))
            {
                state.SkipWithError("AddComponent não surtiu efeito após ExecuteTasks");
                return;
            }
            Freyr_Remover();
            state.ResumeTiming();
        }
        state.SetItemsProcessed(state.iterations() * Alteradas(state));
    }

    void Remover_Freyr(benchmark::State& state)
    {
        for (auto _ : state)
        {
            state.PauseTiming();
            Freyr_Adicionar();
            state.ResumeTiming();

            Freyr_Remover();
        }
        if (freyr->HasComponent<Comp0>(selecaoFreyr.front()))
            state.SkipWithError("RemoveComponent não surtiu efeito após ExecuteTasks");
        state.SetItemsProcessed(state.iterations() * Alteradas(state));
    }

    void Adicionar_Entt(benchmark::State& state)
    {
        for (auto _ : state)
        {
            Entt_Adicionar();

            state.PauseTiming();
            Entt_Remover();
            state.ResumeTiming();
        }
        state.SetItemsProcessed(state.iterations() * Alteradas(state));
    }

    void Remover_Entt(benchmark::State& state)
    {
        for (auto _ : state)
        {
            state.PauseTiming();
            Entt_Adicionar();
            state.ResumeTiming();

            Entt_Remover();
        }
        state.SetItemsProcessed(state.iterations() * Alteradas(state));
    }

    void Adicionar_Flecs(benchmark::State& state)
    {
        for (auto _ : state)
        {
            Flecs_Adicionar();

            state.PauseTiming();
            Flecs_Remover();
            state.ResumeTiming();
        }
        state.SetItemsProcessed(state.iterations() * Alteradas(state));
    }

    void Remover_Flecs(benchmark::State& state)
    {
        for (auto _ : state)
        {
            state.PauseTiming();
            Flecs_Adicionar();
            state.ResumeTiming();

            Flecs_Remover();
        }
        state.SetItemsProcessed(state.iterations() * Alteradas(state));
    }
} // namespace

#define REGISTRAR(nome, setup)                                    \
    BENCHMARK(nome)                                               \
        ->Setup(setup)                                            \
        ->Iterations(Iteracoes(10))                               \
        ->ArgsProduct({ { 100'000, 1'000'000 }, { 1, 10, 100 } }) \
        ->Unit(benchmark::kMillisecond)

REGISTRAR(Adicionar_Freyr, Freyr_Iniciar);
REGISTRAR(Adicionar_Entt, Entt_Iniciar);
REGISTRAR(Adicionar_Flecs, Flecs_Iniciar);

REGISTRAR(Remover_Freyr, Freyr_Iniciar);
REGISTRAR(Remover_Entt, Entt_Iniciar);
REGISTRAR(Remover_Flecs, Flecs_Iniciar);

BENCHMARK_MAIN();
