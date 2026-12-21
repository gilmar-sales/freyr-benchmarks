#include <benchmark/benchmark.h>
#include <vector>

#include "churn_heap.hpp"

class GameObject
{
  public:
    GameObject()          = default;
    virtual ~GameObject() = default;

    virtual void Start() {};
    virtual void BeforeUpdate() {};
    virtual void Update() {};
    virtual void AfterUpdate() {};
};

class DynamicObject final : public GameObject
{
  public:
    void Update() override
    {
        x += 1.0f;
        y += 1.0f;
        z += 1.0f;
    }

  private:
    float x {}, y {}, z {};
};

struct Position
{
    float x;
    float y;
    float z;
};

static void Alocacao_Dinamica_Execucao(benchmark::State& state)
{
    auto gameObjects = std::vector<DynamicObject*>();

    for (auto i = 0; i < state.range(); i++)
    {
        gameObjects.push_back(new DynamicObject());
    }

    for (auto _ : state)
    {
        for (const auto gameObject : gameObjects)
        {
            gameObject->Update();
        }
    }

    for (const auto gameObject : gameObjects)
    {
        delete gameObject;
    }
}

static void Alocacao_Contigua_Execucao(benchmark::State& state)
{
    auto gameObjects = std::vector<DynamicObject*>();
    gameObjects.reserve(state.range());

    auto allocs = new DynamicObject[state.range()];
    for (auto i = 0; i < state.range(); i++)
    {
        gameObjects.push_back(&allocs[i]);
    }

    for (auto _ : state)
    {
        for (const auto gameObject : gameObjects)
        {
            gameObject->Update();
        }
    }

    delete[] allocs;
}

// Mesmo trabalho de Alocacao_Dinamica_Execucao, mas depois de a aplicacao ter
// rodado `state.range(1)` rodadas de criacao/destruicao de objetos (ver ChurnHeap).
static void Alocacao_Churn_Execucao(benchmark::State& state)
{
    ChurnHeap<DynamicObject> heap(state.range(0));
    heap.Run(static_cast<int>(state.range(1)));

    for (auto _ : state)
    {
        for (const auto gameObject : heap.Objects())
        {
            gameObject->Update();
        }
    }
}

BENCHMARK(Alocacao_Dinamica_Execucao)->Arg(10'000);
BENCHMARK(Alocacao_Churn_Execucao)->Args({10'000, 10})->Args({10'000, 100})->Args({10'000, 1000});
BENCHMARK(Alocacao_Contigua_Execucao)->Arg(10'000);

BENCHMARK_MAIN();
