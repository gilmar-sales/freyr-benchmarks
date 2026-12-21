#pragma once

#include <entt/entt.hpp>

#include <cstddef>

// EnTT com identificador de 64 bits (32 de índice). O entt::registry padrão usa 32 bits no total,
// dos quais apenas 20 para o índice: comporta no máximo ~1 milhão de entidades e corrompe a
// memória acima disso. Mesma escolha dos benchmarks de iteração (basic_registry<size_t>).
using RegistroEntt = entt::basic_registry<std::size_t>;
using EntidadeEntt = RegistroEntt::entity_type;
