#pragma once

// Orçamento de threads de trabalho, igual para todos os concorrentes de uma execução.
//
// Definição: ECS_THREADS é o número de threads de trabalho permitido a cada concorrente
// paralelo. Padrão: hardware_concurrency - 1, o que preserva a configuração anterior do Freyr
// e do Flecs. Aplicação:
//   - Freyr:  WithThreadCount(orcamento)
//   - Flecs:  set_threads(orcamento)
//   - TBB:    tbb::global_control(max_allowed_parallelism, orcamento) durante a medição

#include <algorithm>
#include <cstdlib>
#include <thread>

#include <oneapi/tbb/global_control.h>

namespace orcamento
{

inline unsigned Threads()
{
    if (const char* valor = std::getenv("ECS_THREADS"); valor != nullptr)
    {
        const auto n = std::strtoul(valor, nullptr, 10);
        if (n > 0)
        {
            return static_cast<unsigned>(n);
        }
    }

    return std::max(1u, std::thread::hardware_concurrency() - 1);
}

// Limita o TBB enquanto o objeto estiver vivo. Criar no início da função medida.
class LimiteTBB
{
  public:
    LimiteTBB() : mControle(tbb::global_control::max_allowed_parallelism, Threads()) {}

  private:
    tbb::global_control mControle;
};

}  // namespace orcamento
