#include <thread>
#include "Coleta/Iteracoes.hpp"
#include "Coleta/TemposQuadro.hpp"

#include <benchmark/benchmark.h>

#include <Freyr/Freyr.hpp>

#include <entt/entt.hpp>
#include <tbb/blocked_range.h>
#include <tbb/parallel_for.h>
#include <tbb/tbb.h>

#include <flecs.h>

#include "Components/MovimentoComponents.hpp"
#include "Orcamento/OrcamentoThreads.hpp"

class MyApp final : public skr::IApplication
{
  public:
    explicit MyApp(const skr::Arc<skr::ServiceProvider>& rootServiceProvider) :
        IApplication(rootServiceProvider) {}

    void Run() override
    {
    }
};

constexpr auto BLOCK_SIZE = 4096;

skr::Arc<MyApp>  app;
static void Freyr_Iniciar(const benchmark::State& state)
{
    app = skr::ApplicationBuilder()
              .WithExtension<fr::FreyrExtension>([&](fr::FreyrExtension& freyr) {
                  freyr.WithOptions([&](fr::FreyrOptionsBuilder& freyrOptions) {
                           freyrOptions
                               .WithThreadCount(orcamento::Threads())
                               .WithArchetypeChunkCapacity(BLOCK_SIZE);
                       })
                      .WithComponent<Position>()
                      .WithComponent<Velocity>()
                      .WithComponent<Acceleration>();
              })
              .Build<MyApp>();

    auto freyrRegistry = app->GetRootServiceProvider()->GetService<fr::Registry>();

    freyrRegistry->CreateArchetypeBuilder().WithComponent(Position {}).WithComponent(Velocity {}).WithComponent(Acceleration { .x = 1.0f, .y = 1.0f, .z = 0.0f }).WithEntities(state.range(0)).Build();
}

static void ECS_Iteracao_Freyr_RouboTrabalho(benchmark::State& state)
{
    auto freyrRegistry = app->GetRootServiceProvider()->GetService<fr::Registry>();

    TemposQuadro quadros(state.max_iterations);
    for (auto _ : state)
    {
        quadros.Medir([&] {
            freyrRegistry->CreateMutation()->EachAsync([](Position& position, Velocity& velocity, Acceleration& acceleration) { MovementSystem(position, velocity, acceleration); });
            freyrRegistry->ExecuteTasks();
        });
    }
    quadros.Reportar(state);
}

entt::basic_registry<size_t>* registry;

void EnTT_Iniciar(const benchmark::State& state)
{
    if (registry != nullptr)
        delete registry;

    registry          = new entt::basic_registry<size_t>;
    auto entity_count = state.range(0);

    for (auto i = 0u; i < entity_count; ++i)
    {
        const auto entity = registry->create();
        registry->emplace<Position>(entity, Position {});
        registry->emplace<Velocity>(entity, Velocity {});
        registry->emplace<Acceleration>(entity, Acceleration { .x = 1.0f, .y = 1.0f, .z = 0.0f });
    }
}

void ECS_Iteracao_EnTT_TBB(benchmark::State& state)
{
    const orcamento::LimiteTBB limite;

    auto group = registry->group<Position, Velocity, Acceleration>();
    auto count = state.range(0);

    TemposQuadro quadros(state.max_iterations);
    for (auto _ : state)
    {
        quadros.Medir([&] {
            tbb::parallel_for(tbb::blocked_range<size_t>(0, count, BLOCK_SIZE), [&group](const tbb::blocked_range<size_t>& range) {
                for (auto i = range.begin(); i != range.end(); ++i)
                {
                    auto entity                             = group[i];
                    auto [position, velocity, acceleration] = group.get(entity);
                    MovementSystem(position, velocity, acceleration);
                }
            });
        });
    }
    quadros.Reportar(state);
}

flecs::world* flecsWorld = nullptr;
flecs::system flecsSystem;

static void ECS_Iteracao_Flecs_Iniciar(const benchmark::State& state)
{
    delete flecsWorld; // libera o mundo do Setup anterior
    flecsWorld = new flecs::world;
    flecsWorld->set_threads(orcamento::Threads());

    flecsSystem = flecsWorld->system<Position, Velocity, Acceleration>()
                      .multi_threaded()
                      .each(MovementSystem);

    flecsWorld->component<Position>();
    flecsWorld->component<Velocity>();
    flecsWorld->component<Acceleration>();

    for (auto i = 0u; i < state.range(); ++i)
    {
        flecsWorld->entity()
            .add<Position>()
            .add<Velocity>()
            .set<Acceleration>({ .x = 1.0f, .y = 1.0f, .z = 0.0f });
    }
}

static void ECS_Iteracao_Flecs_Multi(benchmark::State& state)
{
    TemposQuadro quadros(state.max_iterations);
    for (auto _ : state)
    {
        quadros.Medir([&] {
            flecsWorld->progress();
        });
    }
    quadros.Reportar(state);
}

BENCHMARK(ECS_Iteracao_EnTT_TBB)
    ->Setup(EnTT_Iniciar)
    ->Iterations(Iteracoes(1000))
    ->DenseRange(4'000'000, 10'000'000, 1'000'000);

BENCHMARK(ECS_Iteracao_Freyr_RouboTrabalho)
    ->Setup(Freyr_Iniciar)
    ->Iterations(Iteracoes(1000))
    ->DenseRange(4'000'000, 10'000'000, 1'000'000);

BENCHMARK(ECS_Iteracao_Flecs_Multi)
    ->Setup(ECS_Iteracao_Flecs_Iniciar)
    ->Iterations(Iteracoes(1000))
    ->DenseRange(4'000'000, 10'000'000, 1'000'000);

BENCHMARK_MAIN();
