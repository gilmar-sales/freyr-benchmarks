#pragma once

// Distribuição do tempo de quadro (uma iteração do laço = um quadro).
//
// A média do google benchmark esconde picos (realocação, migração, escalonamento de threads);
// aqui cada quadro é cronometrado e publicado como p50_ms, p99_ms e max_ms.
//
// Uso:
//     TemposQuadro quadros(state.max_iterations);
//     for (auto _ : state) { quadros.Medir([&] { ... }); }
//     quadros.Reportar(state);
//
// Percentil pelo método do posto mais próximo. Com menos de 100 quadros o p99 coincide com o máximo.

#include <benchmark/benchmark.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <vector>

class TemposQuadro
{
  public:
    explicit TemposQuadro(const benchmark::IterationCount quadros)
    {
        // Reservado antes do laço para que a coleta não aloque durante a medição.
        mTempos.reserve(static_cast<std::size_t>(quadros));
    }

    template <typename Quadro>
    void Medir(Quadro&& quadro)
    {
        const auto inicio = std::chrono::steady_clock::now();
        quadro();
        const auto fim = std::chrono::steady_clock::now();
        mTempos.push_back(std::chrono::duration<double, std::milli>(fim - inicio).count());
    }

    void Reportar(benchmark::State& state)
    {
        if (mTempos.empty())
            return;

        std::sort(mTempos.begin(), mTempos.end());
        state.counters["p50_ms"] = Percentil(50);
        state.counters["p99_ms"] = Percentil(99);
        state.counters["max_ms"] = mTempos.back();
    }

  private:
    // Requer mTempos ordenado. Posto = teto(p% de n), em aritmética inteira.
    [[nodiscard]] double Percentil(const std::size_t p) const
    {
        const std::size_t posto = (p * mTempos.size() + 99) / 100;
        return mTempos[posto - 1];
    }

    std::vector<double> mTempos;
};
