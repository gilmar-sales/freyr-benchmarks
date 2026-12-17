#pragma once

#include <Freyr/Freyr.hpp>

struct Position
{
    float x;
    float y;
    float z;
};

struct Velocity
{
    float x;
    float y;
    float z;
};

struct Acceleration
{
    float x;
    float y;
    float z;
};

constexpr float DELTA_TIME = 1.0f / 60.0f;

// Integração semi-implícita: v += a·dt; p += v·dt.
// Compartilhada pelos benchmarks sequencial e assíncrono para que a carga seja idêntica.
inline void MovementSystem(Position& position, Velocity& velocity, Acceleration& acceleration)
{
    velocity.x += acceleration.x * DELTA_TIME;
    velocity.y += acceleration.y * DELTA_TIME;
    velocity.z += acceleration.z * DELTA_TIME;

    position.x += velocity.x * DELTA_TIME;
    position.y += velocity.y * DELTA_TIME;
    position.z += velocity.z * DELTA_TIME;
}
