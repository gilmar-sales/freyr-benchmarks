#pragma once

// Contadores de hardware medidos DENTRO do benchmark (perf_event_open), restritos ao laço
// cronometrado. Diferente de `perf stat` sobre o processo inteiro, não incluem a montagem do
// cenário (Setup), que para 10 milhões de entidades domina qualquer contagem.
//
// Uso:
//     ContadoresHw hw;
//     hw.Iniciar();
//     for (auto _ : state) { ... }
//     hw.Parar();
//     hw.Reportar(state, entidades_por_iteracao);
//
// Só conta espaço de usuário (exclude_kernel), portanto funciona com perf_event_paranoid <= 2.
// Se o sistema negar o acesso, os contadores simplesmente não são reportados.

#include <benchmark/benchmark.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#if defined(__linux__)
    #include <linux/perf_event.h>
    #include <sys/ioctl.h>
    #include <sys/syscall.h>
    #include <unistd.h>
#endif

class ContadoresHw
{
  public:
    ContadoresHw()
    {
#if defined(__linux__)
        // O primeiro evento aberto é o líder do grupo; todos são lidos de forma atômica.
        Abrir("ciclos", PERF_TYPE_HARDWARE, PERF_COUNT_HW_CPU_CYCLES);
        Abrir("instrucoes", PERF_TYPE_HARDWARE, PERF_COUNT_HW_INSTRUCTIONS);
        Abrir("falhas_ramo", PERF_TYPE_HARDWARE, PERF_COUNT_HW_BRANCH_MISSES);
        Abrir("falhas_l1d", PERF_TYPE_HW_CACHE, CacheConfig(PERF_COUNT_HW_CACHE_L1D));
        Abrir("falhas_llc", PERF_TYPE_HW_CACHE, CacheConfig(PERF_COUNT_HW_CACHE_LL));
#endif
    }

    ~ContadoresHw()
    {
#if defined(__linux__)
        for (const int fd : mFds)
            close(fd);
#endif
    }

    ContadoresHw(const ContadoresHw&)            = delete;
    ContadoresHw& operator=(const ContadoresHw&) = delete;

    [[nodiscard]] bool Disponivel() const { return !mFds.empty(); }

    void Iniciar()
    {
#if defined(__linux__)
        if (mFds.empty())
            return;
        ioctl(mFds[0], PERF_EVENT_IOC_RESET, PERF_IOC_FLAG_GROUP);
        ioctl(mFds[0], PERF_EVENT_IOC_ENABLE, PERF_IOC_FLAG_GROUP);
#endif
    }

    void Parar()
    {
#if defined(__linux__)
        if (mFds.empty())
            return;
        ioctl(mFds[0], PERF_EVENT_IOC_DISABLE, PERF_IOC_FLAG_GROUP);

        // Formato do grupo: { nr, valores[nr] } na ordem de abertura.
        std::vector<std::uint64_t> buffer(1 + mFds.size());
        if (read(mFds[0], buffer.data(), buffer.size() * sizeof(std::uint64_t)) > 0)
        {
            mValores.assign(buffer.begin() + 1, buffer.begin() + 1 + mFds.size());
        }
#endif
    }

    // Publica contadores normalizados por entidade processada (iterações × entidades).
    void Reportar(benchmark::State& state, const double entidadesPorIteracao)
    {
        if (mValores.empty())
            return;

        const double unidades = static_cast<double>(state.iterations()) * entidadesPorIteracao;
        if (unidades <= 0)
            return;

        for (std::size_t i = 0; i < mValores.size(); ++i)
        {
            state.counters[mNomes[i] + "/ent"] = static_cast<double>(mValores[i]) / unidades;
        }

        const auto ciclos     = Valor("ciclos");
        const auto instrucoes = Valor("instrucoes");
        if (ciclos > 0)
        {
            state.counters["IPC"] = instrucoes / ciclos;
        }
    }

  private:
    [[nodiscard]] double Valor(const std::string& nome) const
    {
        for (std::size_t i = 0; i < mNomes.size() && i < mValores.size(); ++i)
        {
            if (mNomes[i] == nome)
                return static_cast<double>(mValores[i]);
        }
        return 0.0;
    }

#if defined(__linux__)
    static constexpr std::uint64_t CacheConfig(const std::uint64_t cache)
    {
        return cache | (PERF_COUNT_HW_CACHE_OP_READ << 8) | (PERF_COUNT_HW_CACHE_RESULT_MISS << 16);
    }

    void Abrir(const char* nome, const std::uint32_t tipo, const std::uint64_t config)
    {
        perf_event_attr atributos {};
        atributos.type           = tipo;
        atributos.size           = sizeof(atributos);
        atributos.config         = config;
        atributos.disabled       = mFds.empty() ? 1 : 0; // só o líder precisa nascer desligado
        atributos.exclude_kernel = 1;
        atributos.exclude_hv     = 1;
        atributos.read_format    = PERF_FORMAT_GROUP;

        const int lider = mFds.empty() ? -1 : mFds[0];
        const int fd    = static_cast<int>(syscall(SYS_perf_event_open, &atributos, 0, -1, lider, 0));
        if (fd < 0)
        {
            // Sem o líder não há grupo; evento isolado indisponível apenas é ignorado.
            return;
        }

        mFds.push_back(fd);
        mNomes.emplace_back(nome);
    }
#endif

    std::vector<int>           mFds;
    std::vector<std::string>   mNomes;
    std::vector<std::uint64_t> mValores;
};
