// Mede a latencia de um load dependente (pointer chasing) em funcao do tamanho
// do conjunto de trabalho. Cada elemento ocupa uma linha de cache e aponta para
// o proximo numa ordem aleatoria (ciclo unico), o que derrota o prefetcher e
// serializa os loads. Os patamares da curva sao as latencias de L1, L2, L3 e DRAM.
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <numeric>
#include <random>
#include <string>

#include <sys/mman.h>
#include <vector>

constexpr std::size_t CacheLine  = 64;
constexpr int         Repetitions = 5;

struct alignas(CacheLine) Node
{
    Node* next;
};

// Alocado alinhado a 2 MiB. huge=true pede paginas de 2 MiB (MADV_HUGEPAGE);
// huge=false forca paginas de 4 KiB (MADV_NOHUGEPAGE), para separar o efeito do
// TLB / mapeamento de paginas.
static double MeasureNs(std::size_t bytes, bool huge = false)
{
    const auto count = bytes / CacheLine;

    // Ciclo aleatorio unico (algoritmo de Sattolo)
    std::vector<std::size_t> order(count);
    std::iota(order.begin(), order.end(), 0);
    std::mt19937_64 rng(42);
    for (std::size_t i = count - 1; i > 0; i--)
    {
        std::uniform_int_distribution<std::size_t> dist(0, i - 1);
        std::swap(order[i], order[dist(rng)]);
    }

    constexpr std::size_t HugePage = 2 * 1024 * 1024;
    const auto            alloc    = (bytes + HugePage - 1) / HugePage * HugePage;
    auto*                 raw      = static_cast<Node*>(std::aligned_alloc(HugePage, alloc));
    // THP pode estar em "always": fixa explicitamente o tamanho de pagina em cada modo
    madvise(raw, alloc, huge ? MADV_HUGEPAGE : MADV_NOHUGEPAGE);
    // toca todas as paginas antes de medir
    std::fill(reinterpret_cast<char*>(raw), reinterpret_cast<char*>(raw) + alloc, 0);
    Node* nodes = raw;
    for (std::size_t i = 0; i < count; i++)
        nodes[order[i]].next = &nodes[order[(i + 1) % count]];

    // Acessos suficientes para amortizar o relogio, com no minimo 2 voltas
    const std::size_t steps = std::max<std::size_t>(20'000'000, count * 2);

    auto best = 1e30;
    for (int rep = 0; rep < Repetitions; rep++)
    {
        auto* node = &nodes[order[0]];

        // aquecimento: uma volta completa
        for (std::size_t i = 0; i < count; i++)
            node = node->next;

        const auto start = std::chrono::steady_clock::now();
        for (std::size_t i = 0; i < steps; i++)
            node = node->next;
        const auto end = std::chrono::steady_clock::now();

        // impede a otimizacao do laco
        asm volatile("" : : "r"(node) : "memory");

        const auto ns = std::chrono::duration<double, std::nano>(end - start).count() / steps;
        best          = std::min(best, ns);
    }
    std::free(raw);
    return best;
}

int main(int argc, char** argv)
{
    std::cout << "tamanho_bytes,ns_por_acesso,paginas\n";

    // Com um argumento, mede so esse tamanho (usado para calibrar a frequencia com o perf).
    // Um segundo argumento "huge" pede paginas de 2 MiB; sem ele, 4 KiB.
    // (argumentos que nao sao numeros, como --benchmark_format, sao ignorados)
    if (argc > 1 && std::isdigit(static_cast<unsigned char>(argv[1][0])))
    {
        const auto size = static_cast<std::size_t>(std::stoull(argv[1]));
        const auto huge = argc > 2 && std::string(argv[2]) == "huge";
        std::cout << size << "," << MeasureNs(size, huge) << "," << (huge ? "2MiB" : "4KiB") << std::endl;
        return 0;
    }

    // 4 KiB ate 256 MiB: potencias de 2, pontos x1,5 e passos de 1 MiB perto do
    // tamanho do L3 efetivo (9 a 15 MiB) para localizar o joelho da curva.
    constexpr std::size_t MiB = 1024 * 1024;
    std::vector<std::size_t> sizes;
    for (std::size_t base = 4 * 1024; base <= 256 * MiB; base *= 2)
    {
        sizes.push_back(base);
        if (base + base / 2 <= 256 * MiB)
            sizes.push_back(base + base / 2);
    }
    for (std::size_t m = 9; m <= 15; m++)
        sizes.push_back(m * MiB);
    std::sort(sizes.begin(), sizes.end());
    sizes.erase(std::unique(sizes.begin(), sizes.end()), sizes.end());

    for (const auto huge : {false, true})
    {
        for (const auto size : sizes)
        {
            std::cout << size << "," << MeasureNs(size, huge) << "," << (huge ? "2MiB" : "4KiB") << std::endl;
        }
    }
    return 0;
}
