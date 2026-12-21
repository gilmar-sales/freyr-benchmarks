// Fragmentação de archetypes.
//
// O número total de entidades é (aproximadamente) constante, mas elas são distribuídas em A
// archetypes distintos, A ∈ {1, 4, 16, 64, 256}. Todas possuem Position + Velocity; a máscara
// de bits da entidade decide quais dos primeiros log2(A) componentes opcionais (Comp0..Comp7)
// ela recebe. A query (Position, Velocity) visita todas, então a diferença entre A=1 e A=256 é
// o custo de percorrer muitos blocos pequenos (Freyr: chunks sub-ocupados; Flecs: tabelas) em
// vez de um bloco grande. No EnTT as entidades continuam em um único pool por componente, de
// modo que se espera um custo praticamente independente de A.
//
// Com N=100k e A=256 há ~390 entidades por archetype, menos que um chunk de 512 do Freyr; por
// isso o Freyr é medido com capacidade de chunk 512 e 4096.
//
// Como N não é múltiplo de A, usa-se N' = (N / A) · A entidades, igual para todas as bibliotecas.
// Contadores de hardware restritos ao laço, normalizados por entidade visitada.

#include "Coleta/TiposEntt.hpp"
#include <Freyr/Freyr.hpp>
#include <benchmark/benchmark.h>
#include <flecs.h>

#include <vector>

#include "Coleta/AppFreyr.hpp"
#include "Coleta/ContadoresHw.hpp"
#include "Coleta/Iteracoes.hpp"
#include "Components/EcsComponentes.hpp"

namespace
{
    inline void Trabalho(Position& posicao, Velocity& velocidade)
    {
        posicao.x += velocidade.x * DELTA_TIME;
        posicao.y += velocidade.y * DELTA_TIME;
        posicao.z += velocidade.z * DELTA_TIME;
    }

    constexpr Velocity kVelocidade { 1.0f, 1.0f, 1.0f };

    std::size_t Archetypes(const benchmark::State& state)
    {
        return static_cast<std::size_t>(state.range(1));
    }

    std::size_t PorArchetype(const benchmark::State& state)
    {
        return static_cast<std::size_t>(state.range(0)) / Archetypes(state);
    }

    // Entidades efetivamente criadas.
    std::size_t Total(const benchmark::State& state)
    {
        return PorArchetype(state) * Archetypes(state);
    }

    // A máscara `m` (0 ≤ m < A) liga o componente I quando o bit I de m está ligado.
    constexpr bool TemBit(const std::size_t mascara, const std::size_t i)
    {
        return (mascara >> i) & 1u;
    }

    // ---------------------------------------------------------------- Freyr
    skr::Arc<fr::Registry> freyr;

    void Freyr_Iniciar(const benchmark::State& state)
    {
        freyr = IniciarFreyr<Position, Velocity, Comp0, Comp1, Comp2, Comp3, Comp4, Comp5, Comp6, Comp7>(
            static_cast<std::size_t>(state.range(2)));

        for (std::size_t mascara = 0; mascara < Archetypes(state); ++mascara)
        {
            auto construtor = freyr->CreateArchetypeBuilder();
            construtor.WithComponent(Position {}).WithComponent(kVelocidade);
            ParaCadaComp<8>([&](auto indice) {
                constexpr std::size_t I = decltype(indice)::value;
                if (TemBit(mascara, I))
                    construtor.WithComponent(CompT<I> {});
            });
            construtor.WithEntities(static_cast<fr::Entity>(PorArchetype(state))).Build();
        }
    }

    void Fragmentacao_Freyr(benchmark::State& state)
    {
        ContadoresHw hw;
        hw.Iniciar();
        for (auto _ : state)
        {
            freyr->CreateMutation()->Each([](Position& p, Velocity& v) { Trabalho(p, v); });
        }
        hw.Parar();
        hw.Reportar(state, static_cast<double>(Total(state)));
        state.SetItemsProcessed(state.iterations() * static_cast<int64_t>(Total(state)));
    }

    // ----------------------------------------------------------------- EnTT
    RegistroEntt registroEntt;

    void Entt_Iniciar(const benchmark::State& state)
    {
        registroEntt = RegistroEntt {};

        const auto                por = PorArchetype(state);
        std::vector<EntidadeEntt> entidades(Total(state));
        registroEntt.create(entidades.begin(), entidades.end());
        registroEntt.insert<Position>(entidades.begin(), entidades.end(), Position {});
        registroEntt.insert<Velocity>(entidades.begin(), entidades.end(), kVelocidade);

        for (std::size_t mascara = 0; mascara < Archetypes(state); ++mascara)
        {
            const auto inicio = entidades.begin() + static_cast<std::ptrdiff_t>(mascara * por);
            const auto fim    = inicio + static_cast<std::ptrdiff_t>(por);
            ParaCadaComp<8>([&](auto indice) {
                constexpr std::size_t I = decltype(indice)::value;
                if (TemBit(mascara, I))
                    registroEntt.insert<CompT<I>>(inicio, fim, CompT<I> {});
            });
        }
    }

    void Fragmentacao_Entt_View(benchmark::State& state)
    {
        auto visao = registroEntt.view<Position, Velocity>();

        ContadoresHw hw;
        hw.Iniciar();
        for (auto _ : state)
        {
            visao.each([](Position& p, Velocity& v) { Trabalho(p, v); });
        }
        hw.Parar();
        hw.Reportar(state, static_cast<double>(Total(state)));
        state.SetItemsProcessed(state.iterations() * static_cast<int64_t>(Total(state)));
    }

    void Fragmentacao_Entt_Group(benchmark::State& state)
    {
        auto grupo = registroEntt.group<Position, Velocity>();

        ContadoresHw hw;
        hw.Iniciar();
        for (auto _ : state)
        {
            grupo.each([](Position& p, Velocity& v) { Trabalho(p, v); });
        }
        hw.Parar();
        hw.Reportar(state, static_cast<double>(Total(state)));
        state.SetItemsProcessed(state.iterations() * static_cast<int64_t>(Total(state)));
    }

    // ---------------------------------------------------------------- Flecs
    flecs::world* mundo = nullptr;

    void Flecs_Iniciar(const benchmark::State& state)
    {
        delete mundo;
        mundo = new flecs::world;
        mundo->set_threads(1);
        mundo->set_task_threads(1);

        mundo->component<Position>();
        mundo->component<Velocity>();
        ParaCadaComp<8>([&](auto indice) { mundo->component<CompT<decltype(indice)::value>>(); });

        for (std::size_t mascara = 0; mascara < Archetypes(state); ++mascara)
        {
            ecs_bulk_desc_t desc {};
            desc.count  = static_cast<int32_t>(PorArchetype(state));
            desc.ids[0] = mundo->id<Position>();
            desc.ids[1] = mundo->id<Velocity>();

            std::size_t proximo = 2;
            ParaCadaComp<8>([&](auto indice) {
                constexpr std::size_t I = decltype(indice)::value;
                if (TemBit(mascara, I))
                    desc.ids[proximo++] = mundo->id<CompT<I>>();
            });
            ecs_bulk_init(mundo->c_ptr(), &desc);
        }

        // ecs_bulk_init não inicializa os valores; uniformiza com as outras bibliotecas.
        mundo->query<Position, Velocity>().each([](Position& p, Velocity& v) {
            p = Position {};
            v = kVelocidade;
        });
    }

    void Fragmentacao_Flecs(benchmark::State& state)
    {
        auto consulta = mundo->query<Position, Velocity>();

        ContadoresHw hw;
        hw.Iniciar();
        for (auto _ : state)
        {
            consulta.each([](Position& p, Velocity& v) { Trabalho(p, v); });
        }
        hw.Parar();
        hw.Reportar(state, static_cast<double>(Total(state)));
        state.SetItemsProcessed(state.iterations() * static_cast<int64_t>(Total(state)));
    }
} // namespace

// Args: { N, A, capacidade de chunk do Freyr }
BENCHMARK(Fragmentacao_Freyr)
    ->Setup(Freyr_Iniciar)
    ->Iterations(Iteracoes())
    ->ArgsProduct({ { 100'000, 1'000'000 }, { 1, 4, 16, 64, 256 }, { 512, 4096 } })
    ->Unit(benchmark::kMicrosecond);

#define REGISTRAR(nome, setup)                                           \
    BENCHMARK(nome)                                                      \
        ->Setup(setup)                                                   \
        ->Iterations(Iteracoes())                                        \
        ->ArgsProduct({ { 100'000, 1'000'000 }, { 1, 4, 16, 64, 256 } }) \
        ->Unit(benchmark::kMicrosecond)

REGISTRAR(Fragmentacao_Entt_View, Entt_Iniciar);
REGISTRAR(Fragmentacao_Entt_Group, Entt_Iniciar);
REGISTRAR(Fragmentacao_Flecs, Flecs_Iniciar);

BENCHMARK_MAIN();
