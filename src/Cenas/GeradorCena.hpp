#pragma once

// Geração reprodutível de cenas para os benchmarks espaciais.
//
// Uma cena é uma sequência de registros (posição, raio) produzida por um único gerador
// pseudoaleatório com semente explícita. Todos os concorrentes de uma mesma condição usam os
// mesmos registros, na mesma ordem, e o hash da cena identifica o conteúdo exato.

#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>
#include <random>
#include <vector>

#include <glm/glm.hpp>

namespace cena
{

struct Registro
{
    glm::vec3 posicao;
    float     raio;
};

enum class Modo
{
    Uniforme,
    Agrupado,
    Vizinhos // pares de esferas que se tocam de propósito: 2k entidades formam k pares conhecidos
};

struct Cena
{
    uint64_t              semente = 0;
    Modo                  modo    = Modo::Uniforme;
    float                 lado    = 0.0f; // aresta do cubo onde os centros são sorteados
    std::vector<Registro> registros;
    uint64_t              hash = 0;
};

// Aresta do cubo que mantém a densidade constante: volume proporcional a n.
inline float LadoDensidadeConstante(size_t n, size_t nReferencia, float ladoReferencia)
{
    return ladoReferencia * std::cbrt(static_cast<float>(n) / static_cast<float>(nReferencia));
}

// Hash FNV-1a de 64 bits sobre os bytes dos registros (posições e raios, em ordem).
inline uint64_t Hash(const std::vector<Registro>& registros)
{
    uint64_t h = 0xcbf29ce484222325ull;
    for (const auto& r : registros)
    {
        const float valores[4] = { r.posicao.x, r.posicao.y, r.posicao.z, r.raio };
        unsigned char bytes[sizeof(valores)];
        std::memcpy(bytes, valores, sizeof(valores));
        for (unsigned char b : bytes)
        {
            h ^= b;
            h *= 0x100000001b3ull;
        }
    }
    return h;
}

// Gera n registros. Raios são uniformes em [raioMin, raioMax], como nos benchmarks originais.
//  - Uniforme: centros uniformes no cubo de aresta `lado`.
//  - Agrupado: centros em `grupos` aglomerados gaussianos de desvio `sigma` (padrão lado/200).
//  - Vizinhos: cada par tem centros a 0,8·(r1+r2) um do outro, logo se intersectam. Com n par,
//    há exatamente n/2 pares intencionais (pares adicionais por acaso são contados à parte).
inline Cena Gerar(size_t n, uint64_t semente, Modo modo, float lado = 200000.0f, size_t grupos = 64,
                  float raioMin = 5.0f, float raioMax = 15.0f, float sigma = -1.0f)
{
    std::mt19937_64                       gen(semente);
    std::uniform_real_distribution<float> uniforme(-lado / 2.0f, lado / 2.0f);
    std::uniform_real_distribution<float> raio(raioMin, raioMax);

    Cena c;
    c.semente = semente;
    c.modo    = modo;
    c.lado    = lado;
    c.registros.reserve(n);

    if (modo == Modo::Vizinhos)
    {
        // Margem mantém os pares dentro do cubo (raio máximo do par é 30).
        const float                           margem = 50.0f;
        std::uniform_real_distribution<float> centro(-lado / 2.0f + margem, lado / 2.0f - margem);
        std::uniform_real_distribution<float> unitario(-1.0f, 1.0f);

        while (c.registros.size() < n)
        {
            const glm::vec3 a  = { centro(gen), centro(gen), centro(gen) };
            const float     ra = raio(gen);
            const float     rb = raio(gen);

            glm::vec3 direcao;
            do
            {
                direcao = { unitario(gen), unitario(gen), unitario(gen) };
            } while (glm::length(direcao) < 1e-3f);
            direcao = glm::normalize(direcao);

            c.registros.push_back({ a, ra });
            if (c.registros.size() < n)
            {
                c.registros.push_back({ a + direcao * (0.8f * (ra + rb)), rb });
            }
        }

        c.hash = Hash(c.registros);
        return c;
    }

    std::vector<glm::vec3> centros;
    if (modo == Modo::Agrupado)
    {
        for (size_t g = 0; g < grupos; ++g)
        {
            centros.push_back({ uniforme(gen), uniforme(gen), uniforme(gen) });
        }
    }

    // Desvio padrão dos aglomerados; por padrão, lado/200.
    std::normal_distribution<float> normal(0.0f, sigma > 0.0f ? sigma : lado / 200.0f);
    auto                            limitar = [lado](float v) { return std::fmax(-lado / 2.0f, std::fmin(lado / 2.0f, v)); };

    for (size_t i = 0; i < n; ++i)
    {
        glm::vec3 p;
        if (modo == Modo::Agrupado)
        {
            const glm::vec3& centro = centros[i % grupos];
            p = { limitar(centro.x + normal(gen)), limitar(centro.y + normal(gen)), limitar(centro.z + normal(gen)) };
        }
        else
        {
            p = { uniforme(gen), uniforme(gen), uniforme(gen) };
        }

        c.registros.push_back({ p, raio(gen) });
    }

    c.hash = Hash(c.registros);
    return c;
}

// Número de pares que se intersectam (distância <= soma dos raios), por força bruta.
// Retorna nulo quando n excede o limite, para não dominar a preparação do benchmark.
inline std::optional<size_t> ContarPares(const std::vector<Registro>& registros, size_t limite = 20000)
{
    if (registros.size() > limite)
    {
        return std::nullopt;
    }

    size_t pares = 0;
    for (size_t i = 0; i < registros.size(); ++i)
    {
        for (size_t j = i + 1; j < registros.size(); ++j)
        {
            const float alcance = registros[i].raio + registros[j].raio;
            if (glm::distance(registros[i].posicao, registros[j].posicao) <= alcance)
            {
                ++pares;
            }
        }
    }
    return pares;
}

}  // namespace cena
