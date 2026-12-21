#include <algorithm>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

#include "churn_heap.hpp"

class GameObject
{
  public:
    GameObject() = default;

    virtual ~GameObject() = default;

    virtual void Start() {
    };

    virtual void Update() {
    };

    virtual void AfterUpdate() {
    };
};

class DynamicObject final : public GameObject
{
  public:
    DynamicObject() :
        x(0),
        y(0),
        z(0)
    {
    }

    void Update() override
    {
        x += 1.0f;
        y += 1.0f;
        z += 1.0f;
    }

  private:
    float x, y, z;
};

constexpr auto GameObjectCount = 10'000;
constexpr auto CacheLineSize   = 64;

// Imprime o deslocamento em bytes em relacao ao menor endereco do cenario.
// delta e a distancia em bytes para o objeto anterior (ordem de criacao).
template <typename T>
static void Report(const char* scenario, const std::vector<T*>& objects)
{
    std::vector<std::uintptr_t> addresses;
    addresses.reserve(objects.size());
    for (auto object : objects)
        addresses.push_back(reinterpret_cast<std::uintptr_t>(object));

    const auto minAddress = *std::min_element(addresses.begin(), addresses.end());

    for (std::size_t i = 0; i < addresses.size(); i++)
    {
        const auto offset = addresses[i] - minAddress;
        const auto delta  = i == 0 ? 0 : static_cast<std::int64_t>(addresses[i]) - static_cast<std::int64_t>(addresses[i - 1]);

        std::cout << scenario << "," << i << "," << offset << "," << offset / CacheLineSize << "," << delta << "\n";
    }
}

int main()
{
    std::cout << "cenario,n,deslocamento,linha_cache,delta\n";

    // Alocacao inicial da aplicacao: N alocacoes consecutivas em heap limpo
    ChurnHeap<DynamicObject> heap(GameObjectCount);
    Report("inicial", heap.Objects());

    // Os mesmos objetos depois de muitas alocacoes e liberacoes ao longo do tempo
    auto done = 0;
    for (const auto rounds : {10, 100, 1000})
    {
        heap.Run(rounds - done);
        done = rounds;
        Report(("apos_" + std::to_string(rounds) + "_rodadas").c_str(), heap.Objects());
    }

    return 0;
}
