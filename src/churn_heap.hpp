#pragma once

#include <cstddef>
#include <cstdint>
#include <random>
#include <vector>

// Simula a vida de uma aplicacao ao longo do tempo sobre o heap.
//
// `objects` e o conjunto medido: ele nasce com N alocacoes consecutivas e a ordem
// logica (indice no vetor) nunca muda. A cada rodada, uma fracao aleatoria dos
// objetos e destruida e substituida por um novo no mesmo indice, enquanto
// alocacoes de outros tamanhos (`fillers`) sao criadas e recicladas ao redor,
// como acontece com o resto dos sistemas de um jogo.
template <typename Object>
class ChurnHeap
{
  public:
    explicit ChurnHeap(std::size_t count, std::uint32_t seed = 42) :
        mRng(seed)
    {
        mObjects.reserve(count);
        for (std::size_t i = 0; i < count; i++)
            mObjects.push_back(new Object());
    }

    ChurnHeap(const ChurnHeap&)            = delete;
    ChurnHeap& operator=(const ChurnHeap&) = delete;

    ~ChurnHeap()
    {
        for (auto object : mObjects)
            delete object;
        for (auto filler : mFillers)
            ::operator delete(filler);
    }

    // Cada rodada substitui 10% dos objetos
    void Run(int rounds)
    {
        constexpr std::size_t FillerSizes[] = {16, 48, 96, 200};

        const auto replacements = mObjects.size() / 10;
        const auto maxFillers   = mObjects.size() / 2;

        for (int round = 0; round < rounds; round++)
        {
            for (std::size_t i = 0; i < replacements; i++)
            {
                const auto slot = mRng() % mObjects.size();
                delete mObjects[slot];

                if (mFillers.size() >= maxFillers)
                {
                    const auto victim = mRng() % mFillers.size();
                    ::operator delete(mFillers[victim]);
                    mFillers[victim] = mFillers.back();
                    mFillers.pop_back();
                }

                mFillers.push_back(::operator new(FillerSizes[mRng() % 4]));
                mObjects[slot] = new Object();
            }
        }
    }

    const std::vector<Object*>& Objects() const
    {
        return mObjects;
    }

  private:
    std::mt19937         mRng;
    std::vector<Object*> mObjects;
    std::vector<void*>   mFillers;
};
