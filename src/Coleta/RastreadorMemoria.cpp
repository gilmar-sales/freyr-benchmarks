#include "RastreadorMemoria.hpp"

#include <atomic>
#include <cerrno>
#include <cstdlib>
#include <malloc.h>

extern "C"
{
    void* __libc_malloc(std::size_t);
    void* __libc_calloc(std::size_t, std::size_t);
    void* __libc_realloc(void*, std::size_t);
    void* __libc_memalign(std::size_t, std::size_t);
    void  __libc_free(void*);
}

namespace
{
    std::atomic<std::size_t> vivos { 0 };
    std::atomic<std::size_t> pico { 0 };

    std::size_t Tamanho(void* p)
    {
        return malloc_usable_size(p) + sizeof(std::size_t);
    }

    void* Somar(void* p)
    {
        if (p == nullptr)
            return p;

        const auto n     = Tamanho(p);
        const auto atual = vivos.fetch_add(n, std::memory_order_relaxed) + n;
        auto       maior = pico.load(std::memory_order_relaxed);
        while (atual > maior && !pico.compare_exchange_weak(maior, atual, std::memory_order_relaxed))
        {
        }
        return p;
    }

    void Subtrair(const std::size_t n)
    {
        vivos.fetch_sub(n, std::memory_order_relaxed);
    }
} // namespace

namespace memoria
{
    std::size_t Vivos() { return vivos.load(); }
    std::size_t Pico() { return pico.load(); }
    void        ReiniciarPico() { pico.store(vivos.load()); }
} // namespace memoria

#define SUBSTITUI extern "C" __attribute__((used, externally_visible, visibility("default")))

SUBSTITUI void* malloc(std::size_t n) noexcept { return Somar(__libc_malloc(n)); }

SUBSTITUI void* calloc(std::size_t q, std::size_t n) noexcept { return Somar(__libc_calloc(q, n)); }

SUBSTITUI void free(void* p) noexcept
{
    if (p == nullptr)
        return;
    Subtrair(Tamanho(p));
    __libc_free(p);
}

SUBSTITUI void* realloc(void* p, std::size_t n) noexcept
{
    const auto antigo = p != nullptr ? Tamanho(p) : 0;
    void*      novo   = __libc_realloc(p, n);
    // Em falha o bloco antigo continua válido; com n == 0 ele foi liberado.
    if (novo != nullptr || n == 0)
        Subtrair(antigo);
    return Somar(novo);
}

SUBSTITUI void* reallocarray(void* p, std::size_t q, std::size_t n) noexcept
{
    std::size_t total = 0;
    if (__builtin_mul_overflow(q, n, &total))
    {
        errno = ENOMEM;
        return nullptr;
    }
    return realloc(p, total);
}

SUBSTITUI void* memalign(std::size_t a, std::size_t n) noexcept { return Somar(__libc_memalign(a, n)); }

SUBSTITUI void* aligned_alloc(std::size_t a, std::size_t n) noexcept { return Somar(__libc_memalign(a, n)); }

SUBSTITUI int posix_memalign(void** saida, std::size_t a, std::size_t n) noexcept
{
    if (a % sizeof(void*) != 0 || (a & (a - 1)) != 0 || a == 0)
        return EINVAL;
    void* p = Somar(__libc_memalign(a, n));
    if (p == nullptr)
        return ENOMEM;
    *saida = p;
    return 0;
}
