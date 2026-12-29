#pragma once

// Bytes de heap vivos e pico do processo (somente glibc).
//
// RastreadorMemoria.cpp substitui a família malloc; como operator new, a libstdc++ e as
// bibliotecas em C passam por ela, a contagem cobre Freyr, EnTT e Flecs sem instrumentá-las.
// Cada bloco conta malloc_usable_size + cabeçalho do chunk. São bytes ALOCADOS, não residentes:
// memória reservada e nunca tocada também conta. mmap direto e pilhas de threads ficam de fora.

#include <cstddef>

namespace memoria
{
    std::size_t Vivos();
    std::size_t Pico();
    // Passa o pico a valer o total vivo atual.
    void ReiniciarPico();
} // namespace memoria
