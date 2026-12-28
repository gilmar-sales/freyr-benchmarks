#include <Freyr/Freyr.hpp>
#include "Coleta/ContadoresHw.hpp"
#include "Coleta/Iteracoes.hpp"
#include "Coleta/TemposQuadro.hpp"
#include <benchmark/benchmark.h>
#include <entt/entt.hpp>
#include <flecs.h>

#include "Components/MovimentoComponents.hpp"

class MyApp final : public skr::IApplication
{
  public:
    explicit MyApp(const skr::Arc<skr::ServiceProvider>& rootServiceProvider) :
        IApplication(rootServiceProvider) {}

    void Run() override
    {
    }
};

skr::Arc<MyApp> app;
void       ECS_Iteracao_Freyr_Iniciar(const benchmark::State& state)
{
    app = skr::ApplicationBuilder()
              .WithExtension<fr::FreyrExtension>([&](fr::FreyrExtension& freyr) {
                  freyr.WithOptions([&](fr::FreyrOptionsBuilder& freyrOptions) {
                           freyrOptions.WithArchetypeChunkCapacity(state.range(1));
                       })
                      .WithComponent<Position>()
                      .WithComponent<Velocity>()
                      .WithComponent<Acceleration>();
              })
              .Build<MyApp>();

    auto freyrRegistry = app->GetRootServiceProvider()->GetService<fr::Registry>();

    freyrRegistry->CreateArchetypeBuilder()
        .WithComponent(Position {})
        .WithComponent(Velocity {})
        .WithComponent(Acceleration { .x = 1.0f, .y = 1.0f, .z = 0.0f })
        .WithEntities(state.range())
        .Build();
}

static void ECS_Iteracao_Freyr(benchmark::State& state)
{
    auto freyrRegistry = app->GetRootServiceProvider()->GetService<fr::Registry>();

    TemposQuadro quadros(state.max_iterations);
    ContadoresHw hw;
    hw.Iniciar();
    for (auto _ : state)
    {
        quadros.Medir([&] {
            freyrRegistry->CreateMutation()->Each([](Position& position, Velocity& velocity, Acceleration& acceleration) { MovementSystem(position, velocity, acceleration); });
        });
    }
    hw.Parar();
    hw.Reportar(state, static_cast<double>(state.range(0)));
    quadros.Reportar(state);
}

entt::basic_registry<size_t>* registry;

static void ECS_Iteracao_Entt_Iniciar(const benchmark::State& state)
{
    if (registry != nullptr)
        delete registry;

    registry = new entt::basic_registry<size_t>;

    for (auto i = 0u; i < state.range(); ++i)
    {
        const auto entity = registry->create();
        registry->emplace<Position>(entity, Position {});
        registry->emplace<Velocity>(entity, Velocity {});
        registry->emplace<Acceleration>(entity, Acceleration { .x = 1.0f, .y = 1.0f, .z = 0.0f });
    }
}

static void ECS_Iteracao_Entt(benchmark::State& state)
{
    const auto group = registry->group<Position, Velocity, Acceleration>();

    TemposQuadro quadros(state.max_iterations);
    ContadoresHw hw;
    hw.Iniciar();
    for (auto _ : state)
    {
        quadros.Medir([&] {
            group.each(MovementSystem);
        });
    }
    hw.Parar();
    hw.Reportar(state, static_cast<double>(state.range(0)));
    quadros.Reportar(state);
}

flecs::world* flecsWorld = nullptr;

static void ECS_Iteracao_Flecs_Iniciar(const benchmark::State& state)
{
    delete flecsWorld; // libera o mundo do Setup anterior
    flecsWorld = new flecs::world;
    flecsWorld->set_threads(1);
    flecsWorld->set_task_threads(1);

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

static void ECS_Iteracao_Flecs(benchmark::State& state)
{
    TemposQuadro quadros(state.max_iterations);
    ContadoresHw hw;
    hw.Iniciar();
    for (auto _ : state)
    {
        quadros.Medir([&] {
            flecsWorld->each(MovementSystem);
        });
    }
    hw.Parar();
    hw.Reportar(state, static_cast<double>(state.range(0)));
    quadros.Reportar(state);
}

BENCHMARK(ECS_Iteracao_Freyr)
    ->Setup(ECS_Iteracao_Freyr_Iniciar)
    ->Iterations(Iteracoes(1000))
    ->ArgsProduct({
        benchmark::CreateDenseRange(4'000'000, 10'000'000, 1'000'000),
        benchmark::CreateDenseRange(512, 4096, 3584),
    })
    ->ReportAggregatesOnly(true);

BENCHMARK(ECS_Iteracao_Entt)
    ->Setup(ECS_Iteracao_Entt_Iniciar)
    ->Iterations(Iteracoes(1000))
    ->DenseRange(4'000'000, 10'000'000, 1'000'000)
    ->ReportAggregatesOnly(true);

BENCHMARK(ECS_Iteracao_Flecs)
    ->Setup(ECS_Iteracao_Flecs_Iniciar)
    ->Iterations(Iteracoes(1000))
    ->DenseRange(4'000'000, 10'000'000, 1'000'000)
    ->ReportAggregatesOnly(true);

BENCHMARK_MAIN();
