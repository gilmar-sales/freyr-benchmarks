// Acesso por entidade (get<T>(entity)) contra iteração por query.
//
// Os benchmarks de iteração percorrem os dados linearmente, que é o melhor caso do DOD. Aqui
// mede-se o oposto: buscar os componentes de uma entidade a partir do seu identificador, o que
// exige uma indireção (id → archetype/chunk/linha no Freyr e no Flecs; id → sparse set no EnTT).
//
// Ordem (segundo argumento):
//   0 = ids em ordem de criação (acesso por id, mas com localidade);
//   1 = ids embaralhados (semente fixa): cada acesso cai em outra linha de cache;
//   2 = query/each (referência linear, sem busca por id).
//
// Cada iteração visita as N entidades (Position + Velocity) e faz o mesmo trabalho. Contadores
// de hardware restritos ao laço, por entidade visitada. Conjuntos de 10 mil a 4 milhões de
// entidades cruzam L2, L3 e DRAM.

#include "Coleta/TiposEntt.hpp"
#include <Freyr/Freyr.hpp>
#include <benchmark/benchmark.h>
#include <flecs.h>

#include <algorithm>
#include <random>
#include <vector>

#include "Coleta/AppFreyr.hpp"
#include "Coleta/ContadoresHw.hpp"
#include "Coleta/Iteracoes.hpp"
#include "Components/EcsComponentes.hpp"

namespace
{
    constexpr std::size_t kCapacidadeChunk = 4096;
    constexpr Velocity    kVelocidade { 1.0f, 1.0f, 1.0f };
    constexpr int64_t     kOrdemSequencial = 0;
    constexpr int64_t     kOrdemAleatoria  = 1;
    constexpr int64_t     kOrdemQuery      = 2;

    inline void Trabalho(Position& posicao, Velocity& velocidade)
    {
        posicao.x += velocidade.x * DELTA_TIME;
        posicao.y += velocidade.y * DELTA_TIME;
        posicao.z += velocidade.z * DELTA_TIME;
    }

    // Ordem de visita conforme o argumento `ordem`.
    template <typename Id>
    std::vector<Id> Ordenar(std::vector<Id> ids, const int64_t ordem)
    {
        if (ordem == kOrdemAleatoria)
        {
            std::mt19937 gerador(12345);
            std::shuffle(ids.begin(), ids.end(), gerador);
        }
        return ids;
    }

    void Concluir(benchmark::State& state, ContadoresHw& hw)
    {
        hw.Parar();
        hw.Reportar(state, static_cast<double>(state.range(0)));
        state.SetItemsProcessed(state.iterations() * state.range(0));
    }

    // ---------------------------------------------------------------- Freyr
    skr::Arc<fr::Registry>  freyr;
    std::vector<fr::Entity> visitaFreyr;

    void Freyr_Iniciar(const benchmark::State& state)
    {
        freyr = IniciarFreyr<Position, Velocity>(kCapacidadeChunk);

        freyr->CreateArchetypeBuilder()
            .WithComponent(Position {})
            .WithComponent(kVelocidade)
            .WithEntities(static_cast<fr::Entity>(state.range(0)))
            .Build();

        std::vector<fr::Entity> ids;
        ids.reserve(static_cast<std::size_t>(state.range(0)));
        freyr->CreateMutation()->Each([&](fr::Entity entidade, Position&) { ids.push_back(entidade); });
        visitaFreyr = Ordenar(std::move(ids), state.range(1));
    }

    void Acesso_Freyr(benchmark::State& state)
    {
        ContadoresHw hw;
        hw.Iniciar();
        if (state.range(1) == kOrdemQuery)
        {
            for (auto _ : state)
            {
                freyr->CreateMutation()->Each([](Position& p, Velocity& v) { Trabalho(p, v); });
            }
        }
        else
        {
            for (auto _ : state)
            {
                for (const auto entidade : visitaFreyr)
                {
                    freyr->TryGetComponents<Position, Velocity>(
                        entidade, [](Position& p, Velocity& v) { Trabalho(p, v); });
                }
            }
        }
        Concluir(state, hw);
    }

    // ----------------------------------------------------------------- EnTT
    RegistroEntt              registroEntt;
    std::vector<EntidadeEntt> visitaEntt;

    void Entt_Iniciar(const benchmark::State& state)
    {
        registroEntt = RegistroEntt {};

        std::vector<EntidadeEntt> ids(static_cast<std::size_t>(state.range(0)));
        registroEntt.create(ids.begin(), ids.end());
        registroEntt.insert<Position>(ids.begin(), ids.end(), Position {});
        registroEntt.insert<Velocity>(ids.begin(), ids.end(), kVelocidade);
        visitaEntt = Ordenar(std::move(ids), state.range(1));
    }

    void Acesso_Entt(benchmark::State& state)
    {
        ContadoresHw hw;
        hw.Iniciar();
        if (state.range(1) == kOrdemQuery)
        {
            auto grupo = registroEntt.group<Position, Velocity>();
            for (auto _ : state)
            {
                grupo.each([](Position& p, Velocity& v) { Trabalho(p, v); });
            }
        }
        else
        {
            for (auto _ : state)
            {
                for (const auto entidade : visitaEntt)
                {
                    auto [posicao, velocidade] = registroEntt.get<Position, Velocity>(entidade);
                    Trabalho(posicao, velocidade);
                }
            }
        }
        Concluir(state, hw);
    }

    // ---------------------------------------------------------------- Flecs
    flecs::world*             mundo = nullptr;
    std::vector<ecs_entity_t> visitaFlecs;

    void Flecs_Iniciar(const benchmark::State& state)
    {
        delete mundo;
        mundo = new flecs::world;
        mundo->set_threads(1);
        mundo->set_task_threads(1);

        mundo->component<Position>();
        mundo->component<Velocity>();

        const auto      n = static_cast<std::size_t>(state.range(0));
        ecs_bulk_desc_t desc {};
        desc.count  = static_cast<int32_t>(n);
        desc.ids[0] = mundo->id<Position>();
        desc.ids[1] = mundo->id<Velocity>();

        const ecs_entity_t*       criadas = ecs_bulk_init(mundo->c_ptr(), &desc);
        std::vector<ecs_entity_t> ids(criadas, criadas + n);

        // ecs_bulk_init não inicializa os valores; uniformiza com as outras bibliotecas.
        mundo->query<Position, Velocity>().each([](Position& p, Velocity& v) {
            p = Position {};
            v = kVelocidade;
        });
        visitaFlecs = Ordenar(std::move(ids), state.range(1));
    }

    void Acesso_Flecs(benchmark::State& state)
    {
        ContadoresHw hw;
        hw.Iniciar();
        if (state.range(1) == kOrdemQuery)
        {
            auto consulta = mundo->query<Position, Velocity>();
            for (auto _ : state)
            {
                consulta.each([](Position& p, Velocity& v) { Trabalho(p, v); });
            }
        }
        else
        {
            for (auto _ : state)
            {
                for (const auto id : visitaFlecs)
                {
                    const flecs::entity entidade(*mundo, id);
                    Trabalho(entidade.get_mut<Position>(), entidade.get_mut<Velocity>());
                }
            }
        }
        Concluir(state, hw);
    }
} // namespace

#define REGISTRAR(nome, setup)                                                                                           \
    BENCHMARK(nome)                                                                                                      \
        ->Setup(setup)                                                                                                   \
        ->Iterations(Iteracoes(10))                                                                                      \
        ->ArgsProduct({ { 10'000, 100'000, 1'000'000, 4'000'000 }, { kOrdemSequencial, kOrdemAleatoria, kOrdemQuery } }) \
        ->Unit(benchmark::kMicrosecond)

REGISTRAR(Acesso_Freyr, Freyr_Iniciar);
REGISTRAR(Acesso_Entt, Entt_Iniciar);
REGISTRAR(Acesso_Flecs, Flecs_Iniciar);

BENCHMARK_MAIN();
