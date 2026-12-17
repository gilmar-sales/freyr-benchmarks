#pragma once

#include <cstdint>
#include <cstdlib>

// Iterações internas por rodada dos benchmarks de iteração.
// Padrão 100, aplicado antes de validação completa: na validação pareada de 10 rodadas, o Freyr
// ficou dentro de ±2%, e EnTT e Flecs saíram da margem por pouco (docs/fase2-medicao.md, §0).
// Para reverter ao valor validado anterior, definir ITERACOES=1000. ITERACOES=30 foi descartado.
inline std::uint64_t Iteracoes(std::uint64_t padrao = 100)
{
    const char* valor = std::getenv("ITERACOES");
    if (valor == nullptr || *valor == '\0')
    {
        return padrao;
    }

    const auto n = std::strtoull(valor, nullptr, 10);
    return n > 0 ? n : padrao;
}
