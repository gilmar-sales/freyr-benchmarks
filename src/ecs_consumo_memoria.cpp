// Consumo de memória por entidade (bytes de heap alocados / entidade).
//
// A linha de base é tomada antes de criar o mundo, então inicial_bytes/ent inclui o custo fixo
// (mundo_vazio_bytes), que só pesa com poucas entidades. Os vetores de ids do próprio benchmark
// são reservados antes da linha de base e não contam.
//
// Contadores (todos os casos publicam o mesmo conjunto):
//   inicial_bytes/ent  vivos após povoar o mundo
//   pico_bytes/ent     maior total vivo durante todo o caso
//   final_bytes/ent    vivos após a segunda fase:
//                      Criar e Fragmentacao destroem todas as entidades (memória retida,
//                      descontado o mundo vazio); Migracao adiciona e remove Comp0 em todas
//                      (mesma linha de base de inicial_bytes/ent, para comparar os dois).
//   ocioso_bytes/ent   como final_bytes/ent, mas após kQuadrosOciosos quadros sem mudanças: o Freyr
//                      só devolve memória depois de alguns flushes ociosos
//   brutos/ent         soma de sizeof dos componentes, a referência sem sobrecarga

#include "Coleta/TiposEntt.hpp"
#include <Freyr/Freyr.hpp>
#include <benchmark/benchmark.h>
#include <flecs.h>

#include <bit>
#include <optional>
#include <vector>

#include <sys/wait.h>
#include <unistd.h>

#include "Coleta/AppFreyr.hpp"
#include "Coleta/RastreadorMemoria.hpp"
#include "Components/EcsComponentes.hpp"

namespace
{
    constexpr std::size_t kCapacidadeChunk = 4096;
    constexpr int         kQuadrosOciosos  = 16;

    // Os três adaptadores expõem a mesma interface. `mascara` escolhe quais de Comp0..Comp7
    // as n entidades recebem além de Position + Velocity (+ Acceleration se `aceleracao`).
    struct Freyr
    {
        skr::Arc<fr::Registry>  registro;
        std::vector<fr::Entity> ids;

        void Reservar(const std::size_t n) { ids.reserve(n); }

        void CriarMundo()
        {
            registro = IniciarFreyr<Position, Velocity, Acceleration, Comp0, Comp1, Comp2, Comp3, Comp4, Comp5, Comp6, Comp7>(kCapacidadeChunk);
        }

        void Povoar(const std::size_t n, const std::size_t mascara, const bool aceleracao)
        {
            auto construtor = registro->CreateArchetypeBuilder();
            construtor.WithComponent(Position {}).WithComponent(Velocity {});
            if (aceleracao)
                construtor.WithComponent(Acceleration {});
            ParaCadaComp<8>([&](auto indice) {
                constexpr std::size_t I = decltype(indice)::value;
                if ((mascara >> I) & 1u)
                    construtor.WithComponent(CompT<I> {});
            });
            construtor.WithEntities(static_cast<fr::Entity>(n)).Build();
        }

        void ColetarIds()
        {
            ids.clear();
            registro->CreateMutation()->Each([this](fr::Entity entidade, Position&) { ids.push_back(entidade); });
        }

        std::size_t Contar()
        {
            ColetarIds();
            return ids.size();
        }

        void Migrar()
        {
            ColetarIds();
            for (const auto entidade : ids)
                registro->AddComponent(entidade, Comp0 {});
            registro->ExecuteTasks();
            for (const auto entidade : ids)
                registro->RemoveComponent<Comp0>(entidade);
            registro->ExecuteTasks();
        }

        void DestruirTodos()
        {
            ColetarIds();
            for (const auto entidade : ids)
                registro->DestroyEntity(entidade);
            registro->ExecuteTasks();
        }

        void QuadroOcioso() { registro->ExecuteTasks(); }

        void Liberar()
        {
            registro = {};
            AppFreyr().reset();
            ids = {};
        }
    };

    struct Entt
    {
        std::optional<RegistroEntt> registro;
        std::vector<EntidadeEntt>   ids;

        void Reservar(const std::size_t n) { ids.reserve(n); }

        void CriarMundo() { registro.emplace(); }

        void Povoar(const std::size_t n, const std::size_t mascara, const bool aceleracao)
        {
            const auto antes = ids.size();
            ids.resize(antes + n);
            const auto inicio = ids.begin() + static_cast<std::ptrdiff_t>(antes);
            registro->create(inicio, ids.end());
            registro->insert<Position>(inicio, ids.end(), Position {});
            registro->insert<Velocity>(inicio, ids.end(), Velocity {});
            if (aceleracao)
                registro->insert<Acceleration>(inicio, ids.end(), Acceleration {});
            ParaCadaComp<8>([&](auto indice) {
                constexpr std::size_t I = decltype(indice)::value;
                if ((mascara >> I) & 1u)
                    registro->insert<CompT<I>>(inicio, ids.end(), CompT<I> {});
            });
        }

        std::size_t Contar() { return registro->storage<Position>().size(); }

        void Migrar()
        {
            registro->insert<Comp0>(ids.begin(), ids.end(), Comp0 {});
            registro->remove<Comp0>(ids.begin(), ids.end());
        }

        void DestruirTodos() { registro->destroy(ids.begin(), ids.end()); }

        void QuadroOcioso() {} // o EnTT não tem trabalho por quadro

        void Liberar()
        {
            registro.reset();
            ids = {};
        }
    };

    struct Flecs
    {
        std::optional<flecs::world> mundo;
        std::vector<ecs_entity_t>   ids;

        void Reservar(const std::size_t n) { ids.reserve(n); }

        void CriarMundo()
        {
            mundo.emplace();
            mundo->set_threads(1);
            mundo->set_task_threads(1);
            mundo->component<Position>();
            mundo->component<Velocity>();
            mundo->component<Acceleration>();
            ParaCadaComp<8>([&](auto indice) { mundo->component<CompT<decltype(indice)::value>>(); });
        }

        void Povoar(const std::size_t n, const std::size_t mascara, const bool aceleracao)
        {
            ecs_bulk_desc_t desc {};
            desc.count  = static_cast<int32_t>(n);
            desc.ids[0] = mundo->id<Position>();
            desc.ids[1] = mundo->id<Velocity>();

            std::size_t proximo = 2;
            if (aceleracao)
                desc.ids[proximo++] = mundo->id<Acceleration>();
            ParaCadaComp<8>([&](auto indice) {
                constexpr std::size_t I = decltype(indice)::value;
                if ((mascara >> I) & 1u)
                    desc.ids[proximo++] = mundo->id<CompT<I>>();
            });

            const ecs_entity_t* criadas = ecs_bulk_init(mundo->c_ptr(), &desc);
            ids.insert(ids.end(), criadas, criadas + n);
        }

        std::size_t Contar() { return static_cast<std::size_t>(mundo->count<Position>()); }

        void Migrar()
        {
            for (const auto id : ids)
                flecs::entity(*mundo, id).set<Comp0>(Comp0 {});
            for (const auto id : ids)
                flecs::entity(*mundo, id).remove<Comp0>();
        }

        void DestruirTodos() { ecs_delete_with(mundo->c_ptr(), mundo->id<Position>()); }

        void QuadroOcioso() { mundo->progress(); }

        void Liberar()
        {
            mundo.reset();
            ids = {};
        }
    };

    enum class Cenario
    {
        Criar,
        Fragmentacao,
        Migracao
    };

    struct Amostra
    {
        std::size_t base, vazio, inicial, final_, ocioso, pico;
        bool        valida;
    };

    template <typename Ecs, Cenario cenario>
    Amostra Amostrar(const std::size_t archetypes, const std::size_t porArchetype)
    {
        const auto total = porArchetype * archetypes;

        Ecs ecs;
        ecs.Reservar(total);

        Amostra a {};
        a.base = memoria::Vivos();
        memoria::ReiniciarPico();

        ecs.CriarMundo();
        a.vazio = memoria::Vivos();

        for (std::size_t mascara = 0; mascara < archetypes; ++mascara)
            ecs.Povoar(porArchetype, mascara, cenario != Cenario::Fragmentacao);
        a.inicial = memoria::Vivos();

        const auto criadas = ecs.Contar();

        if constexpr (cenario == Cenario::Migracao)
            ecs.Migrar();
        else
            ecs.DestruirTodos();

        a.final_ = memoria::Vivos();
        a.pico   = memoria::Pico();

        for (int i = 0; i < kQuadrosOciosos; ++i)
            ecs.QuadroOcioso();
        a.ocioso = memoria::Vivos();

        // Sem isso um flush esquecido produziria um consumo "baixo" falso.
        a.valida = criadas == total && ecs.Contar() == (cenario == Cenario::Migracao ? total : 0);
        ecs.Liberar();
        return a;
    }

    // Cada caso mede em um processo filho: o estado do alocador herdado de casos
    // anteriores muda o resultado. No Freyr o mesmo caso variava de 82 a 65 bytes/ent: as páginas
    // de EntityLocations, alinhadas a 2 MiB, carregam até ~2 MiB de folga quando a glibc usa mmap,
    // e o limiar de mmap sobe depois que blocos grandes são liberados.
    // O pai nunca cria um mundo, então todo filho parte do mesmo estado.
    template <typename Ecs, Cenario cenario>
    std::optional<Amostra> AmostrarIsolado(const std::size_t archetypes, const std::size_t porArchetype)
    {
        int canal[2];
        if (pipe(canal) != 0)
            return std::nullopt;

        const pid_t filho = fork();
        if (filho == 0)
        {
            close(canal[0]);
            const auto a  = Amostrar<Ecs, cenario>(archetypes, porArchetype);
            const bool ok = write(canal[1], &a, sizeof(a)) == static_cast<ssize_t>(sizeof(a));
            _exit(ok ? 0 : 1); // sem destrutores nem flush dos buffers herdados do pai
        }
        close(canal[1]);

        Amostra    a {};
        const bool lido = filho > 0 && read(canal[0], &a, sizeof(a)) == static_cast<ssize_t>(sizeof(a));
        close(canal[0]);
        if (filho > 0)
            waitpid(filho, nullptr, 0);

        return lido ? std::optional<Amostra>(a) : std::nullopt;
    }

    // Argumentos: N entidades e, na fragmentação, A archetypes (potência de 2).
    template <typename Ecs, Cenario cenario>
    void Medir(benchmark::State& state)
    {
        const auto archetypes   = cenario == Cenario::Fragmentacao ? static_cast<std::size_t>(state.range(1)) : 1;
        const auto porArchetype = static_cast<std::size_t>(state.range(0)) / archetypes;
        const auto total        = porArchetype * archetypes;
        const bool aceleracao   = cenario != Cenario::Fragmentacao;

        for (auto _ : state)
        {
            const auto a = AmostrarIsolado<Ecs, cenario>(archetypes, porArchetype);
            if (!a || !a->valida)
            {
                state.SkipWithError(a ? "contagem de entidades divergente do esperado" : "processo de medição falhou");
                break;
            }

            const auto porEntidade = [total](const std::size_t depois, const std::size_t antes) {
                return (static_cast<double>(depois) - static_cast<double>(antes)) / static_cast<double>(total);
            };

            std::size_t somaComps = 0;
            for (std::size_t mascara = 0; mascara < archetypes; ++mascara)
                somaComps += static_cast<std::size_t>(std::popcount(mascara));

            state.counters["inicial_bytes/ent"] = porEntidade(a->inicial, a->base);
            state.counters["pico_bytes/ent"]    = porEntidade(a->pico, a->base);
            state.counters["final_bytes/ent"]   = porEntidade(a->final_, cenario == Cenario::Migracao ? a->base : a->vazio);
            state.counters["ocioso_bytes/ent"]  = porEntidade(a->ocioso, cenario == Cenario::Migracao ? a->base : a->vazio);
            state.counters["brutos/ent"]        = static_cast<double>(sizeof(Position) + sizeof(Velocity) + (aceleracao ? sizeof(Acceleration) : 0)) +
                                           static_cast<double>(sizeof(Comp0)) * static_cast<double>(somaComps) / static_cast<double>(archetypes);
            state.counters["mundo_vazio_bytes"] = static_cast<double>(a->vazio - a->base);
        }
    }
} // namespace

#define REGISTRAR(cenario, ecs)                                                \
    BENCHMARK(Medir<ecs, Cenario::cenario>)                                    \
        ->Name(#cenario "_" #ecs)                                              \
        ->Iterations(1)                                                        \
        ->Unit(benchmark::kMillisecond)

#define REGISTRAR_TODOS(ecs)                                                                                   \
    REGISTRAR(Criar, ecs)->Arg(10'000)->Arg(100'000)->Arg(1'000'000)->Arg(10'000'000);                         \
    REGISTRAR(Fragmentacao, ecs)->ArgsProduct({ { 100'000, 1'000'000 }, { 1, 4, 16, 64, 256 } });              \
    REGISTRAR(Migracao, ecs)->Arg(100'000)->Arg(1'000'000)

REGISTRAR_TODOS(Freyr);
REGISTRAR_TODOS(Entt);
REGISTRAR_TODOS(Flecs);

BENCHMARK_MAIN();
