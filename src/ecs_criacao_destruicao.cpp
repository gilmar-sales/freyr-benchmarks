// Criação e destruição de entidades em massa (spawn/despawn).
//
// Mede o custo de popular e esvaziar o mundo, que os benchmarks de iteração não cobrem.
// Cada entidade recebe Position + Velocity + Acceleration (mesma composição do benchmark de
// iteração). Variantes:
//   - Individual: uma chamada de API por entidade (o caminho comum em jogos);
//   - Lote:       API em lote da biblioteca. No Freyr é o ArchetypeBuilder (mesmos componentes,
//                 N entidades, um único archetype); no EnTT, create/insert por intervalo; no
//                 Flecs, ecs_bulk_init / ecs_delete_with.
//
// Observações de método:
//   - As operações do Freyr (CreateEntity/DestroyEntity) são adiadas até ExecuteTasks(); o
//     tempo medido inclui esse flush, pois só depois dele as entidades existem de fato.
//     ArchetypeBuilder::Build() é imediato.
//   - Entre iterações o mundo é esvaziado com o tempo pausado, mantendo as bibliotecas em
//     regime permanente (capacidade já alocada). A primeira iteração paga a alocação inicial.
//   - EnTT usa basic_registry<size_t> (ids de 64 bits); o registry padrão só comporta ~1M entidades.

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
    constexpr Acceleration kAceleracao { .x = 1.0f, .y = 1.0f, .z = 0.0f };
    constexpr std::size_t  kCapacidadeChunk = 4096;

    // ---------------------------------------------------------------- Freyr
    skr::Arc<fr::Registry>  freyr;
    std::vector<fr::Entity> idsFreyr;

    void Freyr_Iniciar(const benchmark::State&)
    {
        freyr = IniciarFreyr<Position, Velocity, Acceleration>(kCapacidadeChunk);
        idsFreyr.clear();
    }

    void Freyr_CriarLote(const std::size_t n)
    {
        freyr->CreateArchetypeBuilder()
            .WithComponent(Position {})
            .WithComponent(Velocity {})
            .WithComponent(kAceleracao)
            .WithEntities(static_cast<fr::Entity>(n))
            .Build();
    }

    void Freyr_CriarIndividual(const std::size_t n)
    {
        for (std::size_t i = 0; i < n; ++i)
        {
            freyr->CreateEntity(Position {}, Velocity {}, kAceleracao);
        }
        freyr->ExecuteTasks();
    }

    void Freyr_ColetarIds()
    {
        idsFreyr.clear();
        freyr->CreateMutation()->Each([](fr::Entity entidade, Position&) { idsFreyr.push_back(entidade); });
    }

    // Devolve quantas entidades existiam antes de destruí-las (usado para validar a criação).
    std::size_t Freyr_DestruirTodos()
    {
        Freyr_ColetarIds();
        const auto existentes = idsFreyr.size();
        for (const auto entidade : idsFreyr)
        {
            freyr->DestroyEntity(entidade);
        }
        freyr->ExecuteTasks();
        return existentes;
    }

    // Falha o benchmark se a contagem divergir: sem isso, um flush esquecido produziria tempos
    // "rápidos" falsos.
    bool ContagemInvalida(benchmark::State& state, const std::size_t obtido, const std::size_t esperado)
    {
        if (obtido == esperado)
            return false;
        state.SkipWithError("contagem de entidades divergente do esperado");
        return true;
    }

    // ----------------------------------------------------------------- EnTT
    RegistroEntt              registroEntt;
    std::vector<EntidadeEntt> idsEntt;

    void Entt_Iniciar(const benchmark::State& state)
    {
        registroEntt = RegistroEntt {};
        idsEntt.assign(static_cast<std::size_t>(state.range(0)), entt::null);
    }

    void Entt_CriarLote()
    {
        registroEntt.create(idsEntt.begin(), idsEntt.end());
        registroEntt.insert<Position>(idsEntt.begin(), idsEntt.end(), Position {});
        registroEntt.insert<Velocity>(idsEntt.begin(), idsEntt.end(), Velocity {});
        registroEntt.insert<Acceleration>(idsEntt.begin(), idsEntt.end(), kAceleracao);
    }

    // ---------------------------------------------------------------- Flecs
    flecs::world*             mundo = nullptr;
    std::vector<ecs_entity_t> idsFlecs;

    void Flecs_Iniciar(const benchmark::State&)
    {
        delete mundo;
        mundo = new flecs::world;
        mundo->set_threads(1);
        mundo->set_task_threads(1);

        mundo->component<Position>();
        mundo->component<Velocity>();
        mundo->component<Acceleration>();
        idsFlecs.clear();
    }

    // Cria n entidades de uma vez; devolve os ids copiados para idsFlecs quando `guardar`.
    void Flecs_CriarLote(const std::size_t n, const bool guardar = false)
    {
        ecs_bulk_desc_t desc {};
        desc.count  = static_cast<int32_t>(n);
        desc.ids[0] = mundo->id<Position>();
        desc.ids[1] = mundo->id<Velocity>();
        desc.ids[2] = mundo->id<Acceleration>();

        const ecs_entity_t* criadas = ecs_bulk_init(mundo->c_ptr(), &desc);
        if (guardar)
        {
            idsFlecs.assign(criadas, criadas + n);
        }
    }

    void Flecs_CriarIndividual(const std::size_t n)
    {
        for (std::size_t i = 0; i < n; ++i)
        {
            mundo->entity()
                .set<Position>(Position {})
                .set<Velocity>(Velocity {})
                .set<Acceleration>(kAceleracao);
        }
    }

    void Flecs_DestruirTodos()
    {
        ecs_delete_with(mundo->c_ptr(), mundo->id<Position>());
    }

    // ============================================================== CRIAR
    void Criar_Freyr_Individual(benchmark::State& state)
    {
        const auto n = static_cast<std::size_t>(state.range(0));
        for (auto _ : state)
        {
            Freyr_CriarIndividual(n);

            state.PauseTiming();
            const auto existentes = Freyr_DestruirTodos();
            state.ResumeTiming();

            if (ContagemInvalida(state, existentes, n))
                return;
        }
        state.SetItemsProcessed(state.iterations() * static_cast<int64_t>(n));
    }

    void Criar_Freyr_ArchetypeBuilder(benchmark::State& state)
    {
        const auto n = static_cast<std::size_t>(state.range(0));
        for (auto _ : state)
        {
            Freyr_CriarLote(n);

            state.PauseTiming();
            const auto existentes = Freyr_DestruirTodos();
            state.ResumeTiming();

            if (ContagemInvalida(state, existentes, n))
                return;
        }
        state.SetItemsProcessed(state.iterations() * static_cast<int64_t>(n));
    }

    void Criar_Entt_Individual(benchmark::State& state)
    {
        const auto n = static_cast<std::size_t>(state.range(0));
        for (auto _ : state)
        {
            for (std::size_t i = 0; i < n; ++i)
            {
                const auto entidade = registroEntt.create();
                registroEntt.emplace<Position>(entidade, Position {});
                registroEntt.emplace<Velocity>(entidade, Velocity {});
                registroEntt.emplace<Acceleration>(entidade, kAceleracao);
            }

            state.PauseTiming();
            registroEntt.clear();
            state.ResumeTiming();
        }
        state.SetItemsProcessed(state.iterations() * static_cast<int64_t>(n));
    }

    void Criar_Entt_Lote(benchmark::State& state)
    {
        const auto n = static_cast<std::size_t>(state.range(0));
        for (auto _ : state)
        {
            Entt_CriarLote();

            state.PauseTiming();
            registroEntt.clear();
            state.ResumeTiming();
        }
        state.SetItemsProcessed(state.iterations() * static_cast<int64_t>(n));
    }

    void Criar_Flecs_Individual(benchmark::State& state)
    {
        const auto n = static_cast<std::size_t>(state.range(0));
        for (auto _ : state)
        {
            Flecs_CriarIndividual(n);

            state.PauseTiming();
            Flecs_DestruirTodos();
            state.ResumeTiming();
        }
        state.SetItemsProcessed(state.iterations() * static_cast<int64_t>(n));
    }

    void Criar_Flecs_Lote(benchmark::State& state)
    {
        const auto n = static_cast<std::size_t>(state.range(0));
        for (auto _ : state)
        {
            Flecs_CriarLote(n);

            state.PauseTiming();
            Flecs_DestruirTodos();
            state.ResumeTiming();
        }
        state.SetItemsProcessed(state.iterations() * static_cast<int64_t>(n));
    }

    // ============================================================ DESTRUIR
    void Destruir_Freyr(benchmark::State& state)
    {
        const auto n = static_cast<std::size_t>(state.range(0));
        for (auto _ : state)
        {
            state.PauseTiming();
            Freyr_CriarLote(n);
            Freyr_ColetarIds();
            state.ResumeTiming();

            if (ContagemInvalida(state, idsFreyr.size(), n))
                return;

            for (const auto entidade : idsFreyr)
            {
                freyr->DestroyEntity(entidade);
            }
            freyr->ExecuteTasks();
        }
        state.SetItemsProcessed(state.iterations() * static_cast<int64_t>(n));
    }

    void Destruir_Entt_Individual(benchmark::State& state)
    {
        const auto n = static_cast<std::size_t>(state.range(0));
        for (auto _ : state)
        {
            state.PauseTiming();
            Entt_CriarLote();
            state.ResumeTiming();

            if (ContagemInvalida(state, registroEntt.storage<Position>().size(), n))
                return;

            for (const auto entidade : idsEntt)
            {
                registroEntt.destroy(entidade);
            }
        }
        state.SetItemsProcessed(state.iterations() * static_cast<int64_t>(n));
    }

    void Destruir_Entt_Lote(benchmark::State& state)
    {
        const auto n = static_cast<std::size_t>(state.range(0));
        for (auto _ : state)
        {
            state.PauseTiming();
            Entt_CriarLote();
            state.ResumeTiming();

            registroEntt.destroy(idsEntt.begin(), idsEntt.end());
        }
        state.SetItemsProcessed(state.iterations() * static_cast<int64_t>(n));
    }

    void Destruir_Flecs_Individual(benchmark::State& state)
    {
        const auto n = static_cast<std::size_t>(state.range(0));
        for (auto _ : state)
        {
            state.PauseTiming();
            Flecs_CriarLote(n, true);
            state.ResumeTiming();

            if (ContagemInvalida(state, idsFlecs.size(), n))
                return;

            for (const auto id : idsFlecs)
            {
                ecs_delete(mundo->c_ptr(), id);
            }
        }
        state.SetItemsProcessed(state.iterations() * static_cast<int64_t>(n));
    }

    void Destruir_Flecs_Lote(benchmark::State& state)
    {
        const auto n = static_cast<std::size_t>(state.range(0));
        for (auto _ : state)
        {
            state.PauseTiming();
            Flecs_CriarLote(n);
            state.ResumeTiming();

            Flecs_DestruirTodos();
        }
        state.SetItemsProcessed(state.iterations() * static_cast<int64_t>(n));
    }
} // namespace

#define REGISTRAR(nome, setup)      \
    BENCHMARK(nome)                 \
        ->Setup(setup)              \
        ->Iterations(Iteracoes(10)) \
        ->Arg(10'000)               \
        ->Arg(100'000)              \
        ->Arg(1'000'000)            \
        ->Unit(benchmark::kMillisecond)

REGISTRAR(Criar_Freyr_Individual, Freyr_Iniciar);
REGISTRAR(Criar_Freyr_ArchetypeBuilder, Freyr_Iniciar);
REGISTRAR(Criar_Entt_Individual, Entt_Iniciar);
REGISTRAR(Criar_Entt_Lote, Entt_Iniciar);
REGISTRAR(Criar_Flecs_Individual, Flecs_Iniciar);
REGISTRAR(Criar_Flecs_Lote, Flecs_Iniciar);

REGISTRAR(Destruir_Freyr, Freyr_Iniciar);
REGISTRAR(Destruir_Entt_Individual, Entt_Iniciar);
REGISTRAR(Destruir_Entt_Lote, Entt_Iniciar);
REGISTRAR(Destruir_Flecs_Individual, Flecs_Iniciar);
REGISTRAR(Destruir_Flecs_Lote, Flecs_Iniciar);

BENCHMARK_MAIN();
