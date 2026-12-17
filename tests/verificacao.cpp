// Verificações de correção para os contêineres e para a carga de movimento.
// Não usa asserts (que somem com NDEBUG): cada falha é registrada e reportada.

#include <atomic>
#include <cmath>
#include <new>
#include <cstdio>
#include <random>
#include <set>
#include <thread>
#include <vector>

#include "Cenas/GeradorCena.hpp"
#include "Components/MovimentoComponents.hpp"
#include "Containers/ArenaAllocator.hpp"
#include "Containers/Octree.hpp"

static int falhas = 0;

#define CHECK(cond)                                                             \
    do                                                                          \
    {                                                                           \
        if (!(cond))                                                            \
        {                                                                       \
            std::fprintf(stderr, "FALHA %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++falhas;                                                           \
        }                                                                       \
    } while (0)

static Particle MakeParticle(size_t entity, glm::vec3 position, float radius)
{
    Particle p {};
    p.entity                  = entity;
    p.transform.position      = position;
    p.sphereCollider.radius   = radius;
    return p;
}

// Caso mínimo da auditoria: esfera que atravessa a divisão da raiz.
static void TesteContraexemploAuditoria()
{
    ArenaAllocator arena;
    Octree         tree(glm::vec3(0), 100, &arena);

    for (int i = 0; i < 6; ++i)
    {
        Particle p = MakeParticle(i, {-80.f + i, -80, -80}, 5);
        CHECK(tree.Insert(p) != nullptr);
    }

    Particle p = MakeParticle(6, {1, 20, 20}, 5);
    CHECK(tree.Insert(p) != nullptr);

    Particle q = MakeParticle(7, {-8, 20, 20}, 5);
    CHECK(tree.Insert(q) != nullptr);

    CHECK(q.Intersect(p));

    std::vector<Particle> found;
    tree.Query(q, found);
    CHECK(found.size() == 1);
    CHECK(!found.empty() && found.front().entity == p.entity);
}

// Compara a busca da octree com a busca exaustiva em cenas aleatórias de vários raios.
static void TesteComparacaoExaustiva(unsigned seed, int quantidade, float raioMaximo)
{
    std::mt19937                          gen(seed);
    std::uniform_real_distribution<float> posicao(-1000.0f, 1000.0f);
    std::uniform_real_distribution<float> raio(0.5f, raioMaximo);

    std::vector<Particle> cena;
    cena.reserve(quantidade);
    for (int i = 0; i < quantidade; ++i)
    {
        cena.push_back(MakeParticle(i, {posicao(gen), posicao(gen), posicao(gen)}, raio(gen)));
    }

    ArenaAllocator arena;
    Octree         tree(glm::vec3(0), 1024, &arena);

    for (const auto& p : cena)
    {
        CHECK(tree.Insert(p) != nullptr);
    }

    for (const auto& consulta : cena)
    {
        std::set<size_t> esperado;
        for (const auto& outro : cena)
        {
            if (outro.entity != consulta.entity && consulta.Intersect(outro))
            {
                esperado.insert(outro.entity);
            }
        }

        Particle                   q = consulta;
        std::vector<Particle>      encontrados;
        tree.Query(q, encontrados);

        std::set<size_t> obtido;
        for (const auto& e : encontrados)
        {
            obtido.insert(e.entity);
        }

        CHECK(obtido.size() == encontrados.size()); // sem duplicatas
        if (obtido != esperado)
        {
            std::fprintf(stderr, "  divergência na entidade %zu: esperado %zu vizinhos, obtido %zu\n",
                         consulta.entity, esperado.size(), obtido.size());
            ++falhas;
        }
    }
}

// Tangência exata: distância igual à soma dos raios deve ser reportada como colisão.
static void TesteTangencia()
{
    ArenaAllocator arena;
    Octree         tree(glm::vec3(0), 100, &arena);

    Particle a = MakeParticle(1, {0, 0, 0}, 5);
    Particle b = MakeParticle(2, {10, 0, 0}, 5);
    CHECK(tree.Insert(a) != nullptr);
    CHECK(tree.Insert(b) != nullptr);

    std::vector<Particle> found;
    Particle              q = a;
    tree.Query(q, found);
    CHECK(found.size() == 1 && found.front().entity == 2);
}

// Várias threads alocam concorrentemente, com blocos pequenos para forçar muitas expansões.
static void TesteArenaConcorrente()
{
    constexpr int THREADS    = 8;
    constexpr int ALOCACOES  = 20000;
    constexpr int TAMANHO    = 48;

    ArenaAllocator arena(256);
    std::vector<std::vector<uint8_t*>> ponteiros(THREADS);
    std::vector<std::thread>           workers;

    for (int t = 0; t < THREADS; ++t)
    {
        workers.emplace_back([&, t] {
            ponteiros[t].reserve(ALOCACOES);
            for (int i = 0; i < ALOCACOES; ++i)
            {
                auto* ptr = static_cast<uint8_t*>(arena.allocate(TAMANHO, 8));
                for (int b = 0; b < TAMANHO; ++b)
                {
                    ptr[b] = static_cast<uint8_t>(t);
                }
                ponteiros[t].push_back(ptr);
            }
        });
    }

    for (auto& w : workers)
    {
        w.join();
    }

    // Cada região deve manter o padrão escrito por sua thread e não se sobrepor a outra.
    std::set<uintptr_t> inicios;
    bool                integra = true;
    for (int t = 0; t < THREADS; ++t)
    {
        for (auto* ptr : ponteiros[t])
        {
            inicios.insert(reinterpret_cast<uintptr_t>(ptr));
            for (int b = 0; b < TAMANHO; ++b)
            {
                if (ptr[b] != static_cast<uint8_t>(t))
                {
                    integra = false;
                }
            }
        }
    }

    CHECK(integra);
    CHECK(inicios.size() == static_cast<size_t>(THREADS) * ALOCACOES);
}

// Integração semi-implícita com aceleração (1,2,3), v0 = p0 = 0.
// Após n passos: v_n = n·a·dt e p_n = a·dt²·n(n+1)/2.
static void TesteMovimento()
{
    const float ax = 1.0f, ay = 2.0f, az = 3.0f;
    const float dt = DELTA_TIME;

    Position     pos {};
    Velocity     vel {};
    Acceleration acc { .x = ax, .y = ay, .z = az };

    MovementSystem(pos, vel, acc);
    auto cerca = [](float obtido, float esperado) {
        return std::fabs(obtido - esperado) <= 1e-5f * (1.0f + std::fabs(esperado));
    };
    CHECK(cerca(vel.x, ax * dt));
    CHECK(cerca(vel.y, ay * dt));
    CHECK(cerca(vel.z, az * dt));
    CHECK(cerca(pos.x, ax * dt * dt));
    CHECK(cerca(pos.y, ay * dt * dt));
    CHECK(cerca(pos.z, az * dt * dt));

    const int n = 100;
    for (int i = 1; i < n; ++i)
    {
        MovementSystem(pos, vel, acc);
    }

    const float fator = dt * dt * n * (n + 1) / 2.0f;
    CHECK(cerca(vel.x, ax * dt * n));
    CHECK(cerca(vel.y, ay * dt * n));
    CHECK(cerca(vel.z, az * dt * n));
    CHECK(cerca(pos.x, ax * fator));
    CHECK(cerca(pos.y, ay * fator));
    CHECK(cerca(pos.z, az * fator));
}


// Remove entidades (inclusive as que estão em filhos) e compara as consultas com a busca exaustiva.
static void TesteRemocao()
{
    std::mt19937                          gen(7);
    std::uniform_real_distribution<float> posicao(-900.0f, 900.0f);
    std::uniform_real_distribution<float> raio(0.5f, 40.0f);

    std::vector<Particle> cena;
    for (int i = 0; i < 800; ++i)
    {
        cena.push_back(MakeParticle(i, {posicao(gen), posicao(gen), posicao(gen)}, raio(gen)));
    }

    ArenaAllocator arena;
    Octree         tree(glm::vec3(0), 1024, &arena);
    for (const auto& p : cena)
    {
        CHECK(tree.Insert(p) != nullptr);
    }

    // Remove uma em cada três; as remanescentes formam a referência.
    std::vector<Particle> restante;
    for (const auto& p : cena)
    {
        if (p.entity % 3 == 0)
        {
            tree.Remove(p.entity);
        }
        else
        {
            restante.push_back(p);
        }
    }

    for (const auto& consulta : restante)
    {
        std::set<size_t> esperado;
        for (const auto& outro : restante)
        {
            if (outro.entity != consulta.entity && consulta.Intersect(outro))
            {
                esperado.insert(outro.entity);
            }
        }

        Particle              q = consulta;
        std::vector<Particle> encontrados;
        tree.Query(q, encontrados);

        std::set<size_t> obtido;
        for (const auto& e : encontrados)
        {
            obtido.insert(e.entity);
        }

        if (obtido != esperado)
        {
            std::fprintf(stderr, "  remoção: divergência na entidade %zu\n", consulta.entity);
            ++falhas;
            break;
        }
    }
}

// Pedido maior que um bloco deve falhar de forma explícita, e não travar.
static void TesteAlocacaoGrande()
{
    ArenaAllocator arena(256);

    bool lancou = false;
    try
    {
        arena.allocate(300, 8);
    }
    catch (const std::bad_alloc&)
    {
        lancou = true;
    }
    CHECK(lancou);

    // Pedido que cabe em um bloco continua funcionando depois da falha.
    CHECK(arena.allocate(200, 8) != nullptr);
}


// Cenas reprodutíveis: mesma semente gera o mesmo hash; sementes diferentes geram cenas diferentes;
// a contagem de pares por força bruta coincide com a obtida por pares explícitos.
static void TesteGeradorCena()
{
    auto a = cena::Gerar(500, 42, cena::Modo::Uniforme, 200000.0f);
    auto b = cena::Gerar(500, 42, cena::Modo::Uniforme, 200000.0f);
    auto c = cena::Gerar(500, 43, cena::Modo::Uniforme, 200000.0f);
    CHECK(a.hash == b.hash);
    CHECK(a.hash != c.hash);
    CHECK(a.registros.size() == 500);

    bool raiosValidos = true;
    for (const auto& r : a.registros)
    {
        raiosValidos = raiosValidos && r.raio >= 5.0f && r.raio <= 15.0f;
    }
    CHECK(raiosValidos);

    auto agrupada = cena::Gerar(800, 7, cena::Modo::Agrupado, 200000.0f, 8, 5.0f, 15.0f, 50.0f);
    auto pares    = cena::ContarPares(agrupada.registros);
    CHECK(pares.has_value());

    size_t explicito = 0;
    for (size_t i = 0; i < agrupada.registros.size(); ++i)
    {
        for (size_t j = i + 1; j < agrupada.registros.size(); ++j)
        {
            if (glm::distance(agrupada.registros[i].posicao, agrupada.registros[j].posicao) <=
                agrupada.registros[i].raio + agrupada.registros[j].raio)
            {
                ++explicito;
            }
        }
    }
    CHECK(pares.has_value() && *pares == explicito);
    CHECK(explicito > 0); // cena agrupada deve conter colisões de fato

    CHECK(!cena::ContarPares(std::vector<cena::Registro>(20001)).has_value());
}

int main()
{
    TesteContraexemploAuditoria();
    TesteTangencia();
    TesteComparacaoExaustiva(1, 300, 50.0f);
    TesteComparacaoExaustiva(2, 1500, 150.0f);
    TesteComparacaoExaustiva(3, 1500, 5.0f);
    TesteArenaConcorrente();
    TesteMovimento();
    TesteRemocao();
    TesteAlocacaoGrande();
    TesteGeradorCena();

    if (falhas == 0)
    {
        std::puts("Todas as verificações passaram.");
        return 0;
    }

    std::fprintf(stderr, "%d falha(s).\n", falhas);
    return 1;
}
