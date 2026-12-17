#include <atomic>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <utility>

#include <benchmark/benchmark.h>

#include <Freyr/Freyr.hpp>

#include <entt/entt.hpp>
#include <tbb/blocked_range.h>
#include <tbb/parallel_for.h>
#include <tbb/tbb.h>

#include <flecs.h>

#include "Cenas/GeradorCena.hpp"
#include "Components/SphereColliderComponent.hpp"
#include "Components/TransformComponent.hpp"
#include "Containers/Octree.hpp"
#include "Orcamento/OrcamentoThreads.hpp"

// ---------------------------------------------------------------------------------------------
// Cena
// ---------------------------------------------------------------------------------------------
//
// Variáveis de ambiente (todas opcionais):
//   CENA_MODO        uniforme (padrão) | densidade | agrupado | vizinhos
//   CENA_SIGMA       desvio dos aglomerados no modo agrupado (padrão 1000)
//   CENA_SEMENTE     semente (padrão 42)
//   CENA_ARQUETIPOS  1 (padrão) ou 2: com 2, metade das entidades recebe o componente Marcador,
//                    criando dois arquétipos no Freyr e duas tabelas no Flecs e no EnTT
//   ECS_THREADS      orçamento de threads de trabalho (ver Orcamento/OrcamentoThreads.hpp)
//   CONTAR_THREADS   1 para registrar as threads que executam callbacks (custa um mutex por chamada)

struct CenaPreparada
{
    cena::Cena            cena;
    std::optional<size_t> paresReferencia; // força bruta; ausente para N grande
    size_t                paresConhecidos = 0; // só no modo vizinhos
};

static std::string Variavel(const char* nome, const char* padrao)
{
    const char* valor = std::getenv(nome);
    return valor ? valor : padrao;
}

static std::string NomeModoCena()
{
    return Variavel("CENA_MODO", "uniforme");
}

static int Arquetipos()
{
    return std::atoi(Variavel("CENA_ARQUETIPOS", "1").c_str()) >= 2 ? 2 : 1;
}

static const CenaPreparada& CenaPara(size_t n)
{
    static std::map<std::pair<std::string, size_t>, CenaPreparada> cache;

    const auto modo  = NomeModoCena();
    const auto chave = std::make_pair(modo, n);

    auto it = cache.find(chave);
    if (it == cache.end())
    {
        const auto seed = std::strtoull(Variavel("CENA_SEMENTE", "42").c_str(), nullptr, 10);

        CenaPreparada preparada;
        if (modo == "agrupado")
        {
            const auto sigma  = std::strtof(Variavel("CENA_SIGMA", "1000").c_str(), nullptr);
            preparada.cena    = cena::Gerar(n, seed, cena::Modo::Agrupado, 200000.0f, 64, 5.0f, 15.0f, sigma);
        }
        else if (modo == "densidade")
        {
            const float lado = cena::LadoDensidadeConstante(n, 100000, 200000.0f);
            preparada.cena   = cena::Gerar(n, seed, cena::Modo::Uniforme, lado);
        }
        else if (modo == "vizinhos")
        {
            preparada.cena           = cena::Gerar(n, seed, cena::Modo::Vizinhos, 200000.0f);
            preparada.paresConhecidos = n / 2;
        }
        else
        {
            preparada.cena = cena::Gerar(n, seed, cena::Modo::Uniforme, 200000.0f);
        }

        preparada.paresReferencia = cena::ContarPares(preparada.cena.registros);
        it = cache.emplace(chave, std::move(preparada)).first;
    }
    return it->second;
}

// Componente que cria o segundo arquétipo (CENA_ARQUETIPOS=2).
struct Marcador
{
};

// ---------------------------------------------------------------------------------------------
// Octree e contadores de verificação
// ---------------------------------------------------------------------------------------------

auto    arena = ArenaAllocator();
Octree* octree;

// Cada par é encontrado duas vezes (A consulta B e B consulta A); os contadores reportam pares.
static std::atomic<size_t> paresEncontrados {0};
static std::atomic<size_t> insercoes {0};
static std::atomic<size_t> consultas {0};

static const bool contarThreads = Variavel("CONTAR_THREADS", "0") == "1";
static std::mutex                threadsMutex;
static std::set<std::thread::id> threadsComTrabalho;

static void RegistrarThread()
{
    if (!contarThreads)
    {
        return;
    }
    std::lock_guard lock(threadsMutex);
    threadsComTrabalho.insert(std::this_thread::get_id());
}

static void BuildOctree(size_t entity, const TransformComponent& transform, const SphereColliderComponent& sphereCollider)
{
    const auto particle = Particle {
        .entity         = entity,
        .transform      = transform,
        .sphereCollider = sphereCollider
    };
    octree->Insert(particle);
    insercoes.fetch_add(1, std::memory_order_relaxed);
    RegistrarThread();
}

// Leitura por chunk (Query::ForEachChunk). Não marca mudanças de componente, como o Each do v0.26.
static void BuildOctreeChunk(fr::ChunkView chunk)
{
    const auto entities   = chunk.Entities();
    const auto transforms = chunk.Column<TransformComponent>();
    const auto colliders  = chunk.Column<SphereColliderComponent>();
    for (size_t i = 0; i < chunk.size(); ++i)
    {
        BuildOctree(entities[i], transforms[i], colliders[i]);
    }
}

static void QueryOctree(std::vector<Particle>& found, size_t entity, const TransformComponent& transform, const SphereColliderComponent& sphereCollider)
{
    auto particle = Particle {
        .entity         = entity,
        .transform      = transform,
        .sphereCollider = sphereCollider
    };
    octree->Query(particle, found);

    consultas.fetch_add(1, std::memory_order_relaxed);
    if (!found.empty())
    {
        paresEncontrados.fetch_add(found.size(), std::memory_order_relaxed);
    }
    RegistrarThread();
}

static void QueryOctreeChunk(fr::ChunkView chunk)
{
    const auto entities   = chunk.Entities();
    const auto transforms = chunk.Column<TransformComponent>();
    const auto colliders  = chunk.Column<SphereColliderComponent>();
    for (size_t i = 0; i < chunk.size(); ++i)
    {
        auto collisions = std::vector<Particle>();
        QueryOctree(collisions, entities[i], transforms[i], colliders[i]);
        benchmark::DoNotOptimize(collisions);
    }
}

// Threads do processo no momento da medição (inclui as ociosas do pool).
static size_t ThreadsExistentes()
{
    std::ifstream status("/proc/self/status");
    std::string   linha;
    while (std::getline(status, linha))
    {
        if (linha.rfind("Threads:", 0) == 0)
        {
            return std::strtoul(linha.c_str() + 8, nullptr, 10);
        }
    }
    return 0;
}

// Reinicia contadores ao entrar e publica tudo ao sair.
//
// Tempos de construção e de consulta são acumulados por fase, dentro do laço; o tempo total do
// benchmark (atualização completa) continua sendo o tempo de parede do registro.
class Medicao
{
  public:
    explicit Medicao(benchmark::State& state) : mState(state)
    {
        paresEncontrados = 0;
        insercoes        = 0;
        consultas        = 0;
        {
            std::lock_guard lock(threadsMutex);
            threadsComTrabalho.clear();
        }

        const auto& preparada = CenaPara(static_cast<size_t>(state.range(0)));
        mState.SetLabel(NomeModoCena() + " arq=" + std::to_string(Arquetipos()) +
                        " hash=" + std::to_string(preparada.cena.hash));
    }

    template <typename F>
    void Construir(F&& fase)
    {
        const auto inicio = std::chrono::steady_clock::now();
        fase();
        mConstrucaoNs += std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - inicio).count();
    }

    template <typename F>
    void Consultar(F&& fase)
    {
        const auto inicio = std::chrono::steady_clock::now();
        fase();
        mConsultaNs += std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - inicio).count();
    }

    ~Medicao()
    {
        const auto& preparada = CenaPara(static_cast<size_t>(mState.range(0)));

        mState.counters["pares"]         = benchmark::Counter(static_cast<double>(paresEncontrados.load()) / 2.0,
                                                      benchmark::Counter::kAvgIterations);
        mState.counters["insercoes"]     = benchmark::Counter(static_cast<double>(insercoes.load()), benchmark::Counter::kAvgIterations);
        mState.counters["consultas"]     = benchmark::Counter(static_cast<double>(consultas.load()), benchmark::Counter::kAvgIterations);
        mState.counters["construcao_ms"] = benchmark::Counter(mConstrucaoNs / 1e6, benchmark::Counter::kAvgIterations);
        mState.counters["consulta_ms"]   = benchmark::Counter(mConsultaNs / 1e6, benchmark::Counter::kAvgIterations);
        mState.counters["orcamento"]     = static_cast<double>(orcamento::Threads());
        mState.counters["threads_existentes"] = static_cast<double>(ThreadsExistentes());

        if (preparada.paresReferencia)
        {
            mState.counters["pares_referencia"] = static_cast<double>(*preparada.paresReferencia);
        }
        if (NomeModoCena() == "vizinhos")
        {
            mState.counters["pares_conhecidos"] = static_cast<double>(preparada.paresConhecidos);
        }
        if (contarThreads)
        {
            std::lock_guard lock(threadsMutex);
            mState.counters["threads_com_trabalho"] = static_cast<double>(threadsComTrabalho.size());
        }
    }

  private:
    benchmark::State& mState;
    double            mConstrucaoNs = 0.0;
    double            mConsultaNs   = 0.0;
};

// ---------------------------------------------------------------------------------------------
// Preparação das entidades (uma por concorrente, mesma cena)
// ---------------------------------------------------------------------------------------------

class MyApp final : public skr::IApplication
{
  public:
    explicit MyApp(const skr::Arc<skr::ServiceProvider>& rootServiceProvider) :
        IApplication(rootServiceProvider) {}

    void Run() override
    {
    }
};

static void SetarEntidade(TransformComponent& transform, SphereColliderComponent& sphereCollider, const cena::Registro& r)
{
    transform.position = r.posicao;
    transform.rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    transform.scale    = glm::vec3(1.0f);

    sphereCollider.radius = r.raio;
    sphereCollider.offset = glm::vec3(0.0f);
}

skr::Arc<MyApp> app;

static void ECS_Particionamento_Freyr_Iniciar(const benchmark::State& state)
{
    const auto n = static_cast<size_t>(state.range(0));

    app = skr::ApplicationBuilder()
              .WithExtension<fr::FreyrExtension>([&](fr::FreyrExtension& freyr) {
                  freyr.WithOptions([&](fr::FreyrOptionsBuilder& freyrOptions) {
                           freyrOptions.WithThreadCount(orcamento::Threads());
                       })
                      .WithComponent<TransformComponent>()
                      .WithComponent<SphereColliderComponent>()
                      .WithComponent<Marcador>();
              })
              .Build<MyApp>();

    auto freyrRegistry = app->GetRootServiceProvider()->GetService<fr::Registry>();

    // Os registros são consumidos na ordem de visita do ForEach: primeiro o arquétipo sem
    // Marcador, depois o arquétipo com Marcador. A igualdade de pares entre os concorrentes
    // valida essa correspondência.
    const auto& registros = CenaPara(n).cena.registros;
    static size_t indice;
    indice = 0;

    const auto comMarcador = Arquetipos() >= 2 ? n / 2 : 0;
    const auto semMarcador = n - comMarcador;

    freyrRegistry->CreateArchetypeBuilder()
        .WithComponent(TransformComponent {})
        .WithComponent(SphereColliderComponent {})
        .ForEach<TransformComponent, SphereColliderComponent>([&registros](auto entity, TransformComponent& transform, SphereColliderComponent& sphereCollider) {
            SetarEntidade(transform, sphereCollider, registros[indice++]);
        })
        .WithEntities(semMarcador)
        .Build();

    if (comMarcador > 0)
    {
        freyrRegistry->CreateArchetypeBuilder()
            .WithComponent(TransformComponent {})
            .WithComponent(SphereColliderComponent {})
            .WithComponent(Marcador {})
            .ForEach<TransformComponent, SphereColliderComponent>([&registros](auto entity, TransformComponent& transform, SphereColliderComponent& sphereCollider) {
                SetarEntidade(transform, sphereCollider, registros[indice++]);
            })
            .WithEntities(comMarcador)
            .Build();
    }

    freyrRegistry->ExecuteTasks();
}

// Freyr síncrono: construção e consulta com ForEachChunk() dentro de cada fase (atualização completa).
static void ECS_Particionamento_Freyr(benchmark::State& state)
{
    auto freyrRegistry = app->GetRootServiceProvider()->GetService<fr::Registry>();

    Medicao medicao(state);
    for (auto _ : state)
    {
        arena.reset();
        octree = arena.construct<Octree>(glm::vec3(0.0f), 100'000.0f, &arena);

        medicao.Construir([&] {
            freyrRegistry->CreateQuery()->ForEachChunk<TransformComponent, SphereColliderComponent>(BuildOctreeChunk);
        });

        medicao.Consultar([&] {
            freyrRegistry->CreateQuery()->ForEachChunk<TransformComponent, SphereColliderComponent>(QueryOctreeChunk);
        });

        benchmark::DoNotOptimize(octree);
    }
}

static void ECS_Particionamento_Freyr_Assinc(benchmark::State& state)
{
    auto freyrRegistry = app->GetRootServiceProvider()->GetService<fr::Registry>();

    Medicao medicao(state);
    for (auto _ : state)
    {
        arena.reset();
        octree = arena.construct<Octree>(glm::vec3(0.0f), 100'000.0f, &arena);

        medicao.Construir([&] {
            freyrRegistry->CreateQuery()->ForEachChunkAsync<TransformComponent, SphereColliderComponent>(BuildOctreeChunk);
            freyrRegistry->ExecuteTasks();
        });

        medicao.Consultar([&] {
            freyrRegistry->CreateQuery()->ForEachChunkAsync<TransformComponent, SphereColliderComponent>(QueryOctreeChunk);
            freyrRegistry->ExecuteTasks();
        });

        benchmark::DoNotOptimize(octree);
    }
}

// Travessia com estrutura preparada: a consulta é reutilizada e a octree já está construída
// antes do laço. Só a fase de consulta é medida.
template <bool Assinc>
static void TravessiaFreyr(benchmark::State& state)
{
    auto freyrRegistry = app->GetRootServiceProvider()->GetService<fr::Registry>();

    arena.reset();
    octree = arena.construct<Octree>(glm::vec3(0.0f), 100'000.0f, &arena);
    freyrRegistry->CreateQuery()->ForEachChunk<TransformComponent, SphereColliderComponent>(BuildOctreeChunk);

    auto consulta = freyrRegistry->CreateQuery();

    Medicao medicao(state);
    for (auto _ : state)
    {
        medicao.Consultar([&] {
            if constexpr (Assinc)
            {
                consulta->ForEachChunkAsync<TransformComponent, SphereColliderComponent>(QueryOctreeChunk);
                freyrRegistry->ExecuteTasks();
            }
            else
            {
                consulta->ForEachChunk<TransformComponent, SphereColliderComponent>(QueryOctreeChunk);
            }
        });
    }
}

static void ECS_Travessia_Freyr(benchmark::State& state)
{
    TravessiaFreyr<false>(state);
}

static void ECS_Travessia_Freyr_Assinc(benchmark::State& state)
{
    TravessiaFreyr<true>(state);
}

entt::basic_registry<size_t>* registry;

static void ECS_Particionamento_Entt_Paralelo_Iniciar(const benchmark::State& state)
{
    if (registry != nullptr)
        delete registry;

    registry = new entt::basic_registry<size_t>;

    const auto  n         = static_cast<size_t>(state.range(0));
    const auto& registros = CenaPara(n).cena.registros;

    for (auto i = 0u; i < n; ++i)
    {
        const auto& r      = registros[i];
        const auto  entity = registry->create();
        registry->emplace<TransformComponent>(entity, TransformComponent {
                                                          .position = r.posicao,
                                                          .rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f),
                                                          .scale    = glm::vec3(1.0f),
                                                      });
        registry->emplace<SphereColliderComponent>(entity, SphereColliderComponent {
                                                               .radius = r.raio,
                                                               .offset = glm::vec3(0.0f),
                                                           });
        if (Arquetipos() >= 2 && i % 2 == 1)
        {
            registry->emplace<Marcador>(entity);
        }
    }
}

static void ECS_Particionamento_Entt(benchmark::State& state)
{
    auto group = registry->group<TransformComponent, SphereColliderComponent>();

    Medicao medicao(state);
    for (auto _ : state)
    {
        arena.reset();
        octree = arena.construct<Octree>(glm::vec3(0.0f), 100'000.0f, &arena);

        medicao.Construir([&] {
            group.each([](const auto entity, TransformComponent& transform, SphereColliderComponent& sphereCollider) {
                BuildOctree(entity, transform, sphereCollider);
            });
        });

        medicao.Consultar([&] {
            group.each([](const auto entity, TransformComponent& transform, SphereColliderComponent& sphereCollider) {
                auto collisions = std::vector<Particle>();
                QueryOctree(collisions, entity, transform, sphereCollider);
                benchmark::DoNotOptimize(collisions);
            });
        });

        benchmark::DoNotOptimize(octree);
    }
}

static void ECS_Travessia_Entt(benchmark::State& state)
{
    auto group = registry->group<TransformComponent, SphereColliderComponent>();

    arena.reset();
    octree = arena.construct<Octree>(glm::vec3(0.0f), 100'000.0f, &arena);
    group.each([](const auto entity, TransformComponent& transform, SphereColliderComponent& sphereCollider) {
        BuildOctree(entity, transform, sphereCollider);
    });

    Medicao medicao(state);
    for (auto _ : state)
    {
        medicao.Consultar([&] {
            group.each([](const auto entity, TransformComponent& transform, SphereColliderComponent& sphereCollider) {
                auto collisions = std::vector<Particle>();
                QueryOctree(collisions, entity, transform, sphereCollider);
                benchmark::DoNotOptimize(collisions);
            });
        });
    }
}

static void ECS_Particionamento_Entt_TBB(benchmark::State& state)
{
    const orcamento::LimiteTBB limite;

    auto group = registry->group<TransformComponent, SphereColliderComponent>();
    auto count = state.range(0);

    Medicao medicao(state);
    for (auto _ : state)
    {
        arena.reset();
        octree = arena.construct<Octree>(glm::vec3(0.0f), 100'000.0f, &arena);

        medicao.Construir([&] {
            tbb::parallel_for(tbb::blocked_range<size_t>(0, count), [&group](const tbb::blocked_range<size_t>& range) {
                for (auto i = range.begin(); i != range.end(); ++i)
                {
                    auto entity                      = group[i];
                    auto [transform, sphereCollider] = group.get(entity);
                    BuildOctree(entity, transform, sphereCollider);
                }
            });
        });

        medicao.Consultar([&] {
            tbb::parallel_for(tbb::blocked_range<size_t>(0, count), [&group](const tbb::blocked_range<size_t>& range) {
                for (auto i = range.begin(); i != range.end(); ++i)
                {
                    auto entity                      = group[i];
                    auto [transform, sphereCollider] = group.get(entity);
                    auto collisions                  = std::vector<Particle>();
                    QueryOctree(collisions, entity, transform, sphereCollider);
                    benchmark::DoNotOptimize(collisions);
                }
            });
        });

        benchmark::DoNotOptimize(octree);
    }
}

static void ECS_Travessia_Entt_TBB(benchmark::State& state)
{
    const orcamento::LimiteTBB limite;

    auto group = registry->group<TransformComponent, SphereColliderComponent>();
    auto count = state.range(0);

    arena.reset();
    octree = arena.construct<Octree>(glm::vec3(0.0f), 100'000.0f, &arena);
    tbb::parallel_for(tbb::blocked_range<size_t>(0, count), [&group](const tbb::blocked_range<size_t>& range) {
        for (auto i = range.begin(); i != range.end(); ++i)
        {
            auto entity                      = group[i];
            auto [transform, sphereCollider] = group.get(entity);
            BuildOctree(entity, transform, sphereCollider);
        }
    });

    Medicao medicao(state);
    for (auto _ : state)
    {
        medicao.Consultar([&] {
            tbb::parallel_for(tbb::blocked_range<size_t>(0, count), [&group](const tbb::blocked_range<size_t>& range) {
                for (auto i = range.begin(); i != range.end(); ++i)
                {
                    auto entity                      = group[i];
                    auto [transform, sphereCollider] = group.get(entity);
                    auto collisions                  = std::vector<Particle>();
                    QueryOctree(collisions, entity, transform, sphereCollider);
                    benchmark::DoNotOptimize(collisions);
                }
            });
        });
    }
}

flecs::world* flecsWorld = nullptr;
flecs::system buildOctreeSystem;
flecs::system queryOctreeSystem;

static void ECS_Iteracao_Flecs_Iniciar(const benchmark::State& state)
{
    delete flecsWorld; // libera o mundo do Setup anterior
    flecsWorld = new flecs::world;
    flecsWorld->set_threads(1);

    buildOctreeSystem =
        flecsWorld->system<TransformComponent, SphereColliderComponent>()
            .each([](size_t entity, TransformComponent& transform, SphereColliderComponent& sphereCollider) {
                BuildOctree(entity, transform, sphereCollider);
            });

    queryOctreeSystem =
        flecsWorld->system<TransformComponent, SphereColliderComponent>()
            .each([](size_t entity, TransformComponent& transform, SphereColliderComponent& sphereCollider) {
                auto collisions = std::vector<Particle>();
                QueryOctree(collisions, entity, transform, sphereCollider);
                benchmark::DoNotOptimize(collisions);
            });

    flecsWorld->component<TransformComponent>();
    flecsWorld->component<SphereColliderComponent>();
    flecsWorld->component<Marcador>();

    const auto n          = static_cast<size_t>(state.range());
    const auto& registros = CenaPara(n).cena.registros;

    for (auto i = 0u; i < n; ++i)
    {
        const auto& r      = registros[i];
        auto        entity = flecsWorld->entity()
                          .set<TransformComponent>({
                              .position = r.posicao,
                              .rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f),
                              .scale    = glm::vec3(1.0f),
                          })
                          .set<SphereColliderComponent>({
                              .radius = r.raio,
                              .offset = glm::vec3(0.0f),
                          });
        if (Arquetipos() >= 2 && i % 2 == 1)
        {
            entity.add<Marcador>();
        }
    }
}

static void ECS_Iteracao_Flecs_Iniciar_multi(const benchmark::State& state)
{
    delete flecsWorld; // libera o mundo do Setup anterior
    flecsWorld = new flecs::world;
    flecsWorld->set_threads(orcamento::Threads());

    buildOctreeSystem =
        flecsWorld->system<TransformComponent, SphereColliderComponent>()
            .multi_threaded()
            .each([](size_t entity, TransformComponent& transform, SphereColliderComponent& sphereCollider) {
                BuildOctree(entity, transform, sphereCollider);
            });

    queryOctreeSystem =
        flecsWorld->system<TransformComponent, SphereColliderComponent>()
            .multi_threaded()
            .each([](size_t entity, TransformComponent& transform, SphereColliderComponent& sphereCollider) {
                auto collisions = std::vector<Particle>();
                QueryOctree(collisions, entity, transform, sphereCollider);
                benchmark::DoNotOptimize(collisions);
            });

    // Só uma fase ativa por progress(): ver ECS_Iteracao_Flecs_Multi.
    queryOctreeSystem.disable();

    flecsWorld->component<TransformComponent>();
    flecsWorld->component<SphereColliderComponent>();
    flecsWorld->component<Marcador>();

    const auto n          = static_cast<size_t>(state.range());
    const auto& registros = CenaPara(n).cena.registros;

    for (auto i = 0u; i < n; ++i)
    {
        const auto& r      = registros[i];
        auto        entity = flecsWorld->entity()
                          .set<TransformComponent>({
                              .position = r.posicao,
                              .rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f),
                              .scale    = glm::vec3(1.0f),
                          })
                          .set<SphereColliderComponent>({
                              .radius = r.raio,
                              .offset = glm::vec3(0.0f),
                          });
        if (Arquetipos() >= 2 && i % 2 == 1)
        {
            entity.add<Marcador>();
        }
    }
}

// Sequencial: systems com run() no próprio thread.
static void ECS_Iteracao_Flecs(benchmark::State& state)
{
    buildOctreeSystem =
        flecsWorld->system<TransformComponent, SphereColliderComponent>()
            .each([](size_t entity, TransformComponent& transform, SphereColliderComponent& sphereCollider) {
                BuildOctree(entity, transform, sphereCollider);
            });

    queryOctreeSystem =
        flecsWorld->system<TransformComponent, SphereColliderComponent>()
            .each([](size_t entity, TransformComponent& transform, SphereColliderComponent& sphereCollider) {
                auto collisions = std::vector<Particle>();
                QueryOctree(collisions, entity, transform, sphereCollider);
                benchmark::DoNotOptimize(collisions);
            });

    Medicao medicao(state);
    for (auto _ : state)
    {
        arena.reset();
        octree = arena.construct<Octree>(glm::vec3(0.0f), 100'000.0f, &arena);

        medicao.Construir([&] { buildOctreeSystem.run(); });
        medicao.Consultar([&] { queryOctreeSystem.run(); });
    }
}

static void ECS_Travessia_Flecs(benchmark::State& state)
{
    buildOctreeSystem =
        flecsWorld->system<TransformComponent, SphereColliderComponent>()
            .each([](size_t entity, TransformComponent& transform, SphereColliderComponent& sphereCollider) {
                BuildOctree(entity, transform, sphereCollider);
            });

    queryOctreeSystem =
        flecsWorld->system<TransformComponent, SphereColliderComponent>()
            .each([](size_t entity, TransformComponent& transform, SphereColliderComponent& sphereCollider) {
                auto collisions = std::vector<Particle>();
                QueryOctree(collisions, entity, transform, sphereCollider);
                benchmark::DoNotOptimize(collisions);
            });

    arena.reset();
    octree = arena.construct<Octree>(glm::vec3(0.0f), 100'000.0f, &arena);
    buildOctreeSystem.run();

    Medicao medicao(state);
    for (auto _ : state)
    {
        medicao.Consultar([&] { queryOctreeSystem.run(); });
    }
}

// Multi-thread: cada fase roda em um progress() próprio. O Flecs não garante barreira entre
// dois sistemas multi-thread do mesmo progress(), e consultas liam uma octree incompleta.
static void ECS_Iteracao_Flecs_Multi(benchmark::State& state)
{
    Medicao medicao(state);
    for (auto _ : state)
    {
        arena.reset();
        octree = arena.construct<Octree>(glm::vec3(0.0f), 100'000.0f, &arena);

        medicao.Construir([&] {
            buildOctreeSystem.enable();
            flecsWorld->progress();
            buildOctreeSystem.disable();
        });

        medicao.Consultar([&] {
            queryOctreeSystem.enable();
            flecsWorld->progress();
            queryOctreeSystem.disable();
        });

        benchmark::DoNotOptimize(octree);
    }
}

// Travessia multi-thread: octree construída antes do laço; só a consulta fica habilitada.
static void ECS_Travessia_Flecs_Multi(benchmark::State& state)
{
    arena.reset();
    octree = arena.construct<Octree>(glm::vec3(0.0f), 100'000.0f, &arena);
    buildOctreeSystem.enable();
    flecsWorld->progress();
    buildOctreeSystem.disable();

    queryOctreeSystem.enable();

    Medicao medicao(state);
    for (auto _ : state)
    {
        medicao.Consultar([&] { flecsWorld->progress(); });
    }

    queryOctreeSystem.disable();
}

// ---------------------------------------------------------------------------------------------
// Registro
// ---------------------------------------------------------------------------------------------
//
// Tamanhos: duas populações pequenas (16 e 128) e a faixa original de 1 mil a 100 mil.
// Todos os casos medem tempo de parede (UseRealTime), para que a calibração acompanhe o relógio.

#define FAIXA_ESPACIAL ->Arg(16)->Arg(128)->DenseRange(1'000, 100'000, 9'900)->UseRealTime()

BENCHMARK(ECS_Particionamento_Entt) FAIXA_ESPACIAL->Setup(ECS_Particionamento_Entt_Paralelo_Iniciar);

BENCHMARK(ECS_Particionamento_Freyr) FAIXA_ESPACIAL->Setup(ECS_Particionamento_Freyr_Iniciar);

BENCHMARK(ECS_Iteracao_Flecs) FAIXA_ESPACIAL->Setup(ECS_Iteracao_Flecs_Iniciar);

BENCHMARK(ECS_Particionamento_Entt_TBB) FAIXA_ESPACIAL->Setup(ECS_Particionamento_Entt_Paralelo_Iniciar);

BENCHMARK(ECS_Particionamento_Freyr_Assinc) FAIXA_ESPACIAL->Setup(ECS_Particionamento_Freyr_Iniciar);

BENCHMARK(ECS_Iteracao_Flecs_Multi) FAIXA_ESPACIAL->Setup(ECS_Iteracao_Flecs_Iniciar_multi);

BENCHMARK(ECS_Travessia_Entt) FAIXA_ESPACIAL->Setup(ECS_Particionamento_Entt_Paralelo_Iniciar);

BENCHMARK(ECS_Travessia_Freyr) FAIXA_ESPACIAL->Setup(ECS_Particionamento_Freyr_Iniciar);

BENCHMARK(ECS_Travessia_Flecs) FAIXA_ESPACIAL->Setup(ECS_Iteracao_Flecs_Iniciar);

BENCHMARK(ECS_Travessia_Entt_TBB) FAIXA_ESPACIAL->Setup(ECS_Particionamento_Entt_Paralelo_Iniciar);

BENCHMARK(ECS_Travessia_Freyr_Assinc) FAIXA_ESPACIAL->Setup(ECS_Particionamento_Freyr_Iniciar);

BENCHMARK(ECS_Travessia_Flecs_Multi) FAIXA_ESPACIAL->Setup(ECS_Iteracao_Flecs_Iniciar_multi);

BENCHMARK_MAIN();
