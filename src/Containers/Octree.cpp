#include "Octree.hpp"

#include <glm/ext/matrix_transform.hpp>

void Octree::Remove(fr::Entity entity)
{
    // Percorre todos os slots: remove() não desloca elementos, então o índice não pode depender de size().
    for (size_t i = 0; i < decltype(mElements)::capacity(); ++i)
    {
        if (auto element = mElements.get(i); element.has_value() && element->entity == entity)
            mElements.remove(i);
    }

    // Query consulta os filhos, então a remoção também precisa descer até eles.
    if (mNearTopLeft)
    {
        mNearTopLeft->Remove(entity);
        mNearTopRight->Remove(entity);
        mNearBotLeft->Remove(entity);
        mNearBotRight->Remove(entity);
        mFarTopLeft->Remove(entity);
        mFarTopRight->Remove(entity);
        mFarBotLeft->Remove(entity);
        mFarBotRight->Remove(entity);
    }
}

Octree::Octree(const glm::vec3 position, const float halfRange, ArenaAllocator* allocator, Octree* root) :
    mRoot(root), mAllocator(allocator), mPosition(position), mCapacity(0), mHalfRange(halfRange), mMaxRadius(0.0f)
{
    if (mRoot == nullptr)
        mRoot = this;

    mNearTopLeft = nullptr;
}

void Octree::RaiseMaxRadius(const float radius)
{
    float current = mMaxRadius.load(std::memory_order_relaxed);

    while (radius > current &&
           !mMaxRadius.compare_exchange_weak(current, radius, std::memory_order_release, std::memory_order_relaxed))
    {
    }
}

float Octree::MaxRadius() const
{
    return mMaxRadius.load(std::memory_order_acquire);
}

bool Octree::Contains(const Particle& particle) const
{
    return (particle.transform.position.x >= mPosition.x - mHalfRange &&
            particle.transform.position.x <= mPosition.x + mHalfRange &&
            particle.transform.position.y >= mPosition.y - mHalfRange &&
            particle.transform.position.y <= mPosition.y + mHalfRange &&
            particle.transform.position.z >= mPosition.z - mHalfRange &&
            particle.transform.position.z <= mPosition.z + mHalfRange);
}

Octree* Octree::Insert(const Particle& particle)
{
    if (!Contains(particle))
    {
        return nullptr;
    }

    // Registrado antes da inserção: é uma cota superior, então nunca subestima o alcance.
    mRoot->RaiseMaxRadius(particle.sphereCollider.radius);

    return InsertNode(particle);
}

Octree* Octree::InsertNode(const Particle& particle)
{
    if (!Contains(particle))
    {
        return nullptr;
    }

    while (true)
    {

        if (State current_state = mState.load(std::memory_order_acquire); current_state == State::Leaf)
        {
            if (mElements.push(particle))
            {
                return this;
            }

            TrySubdivide();
        }
        else if (current_state == State::Branch)
        {
            auto ptr = mNearTopLeft->InsertNode(particle);

            if (ptr)
                return ptr;

            ptr = mNearTopRight->InsertNode(particle);

            if (ptr)
                return ptr;

            ptr = mNearBotLeft->InsertNode(particle);

            if (ptr)
                return ptr;

            ptr = mNearBotRight->InsertNode(particle);

            if (ptr)
                return ptr;

            ptr = mFarTopLeft->InsertNode(particle);

            if (ptr)
                return ptr;

            ptr = mFarTopRight->InsertNode(particle);

            if (ptr)
                return ptr;

            ptr = mFarBotLeft->InsertNode(particle);

            if (ptr)
                return ptr;

            ptr = mFarBotRight->InsertNode(particle);

            if (ptr)
                return ptr;

            return nullptr;
        }
    }
}

void Octree::TrySubdivide()
{
    State expected = State::Leaf;

    if (!mState.compare_exchange_strong(expected, State::Subdividing, std::memory_order_acquire))
    {
        return;
    }

    float halfRange = mHalfRange / 2;

    glm::vec3 nearTopLeftPos  = { mPosition.x - halfRange, mPosition.y - halfRange, mPosition.z - halfRange };
    glm::vec3 nearTopRightPos = { mPosition.x + halfRange, mPosition.y - halfRange, mPosition.z - halfRange };
    glm::vec3 nearBotLeftPos  = { mPosition.x - halfRange, mPosition.y + halfRange, mPosition.z - halfRange };
    glm::vec3 nearBotRightPos = { mPosition.x + halfRange, mPosition.y + halfRange, mPosition.z - halfRange };

    mNearTopLeft  = mAllocator->construct<Octree>(nearTopLeftPos, halfRange, mAllocator, mRoot);
    mNearTopRight = mAllocator->construct<Octree>(nearTopRightPos, halfRange, mAllocator, mRoot);
    mNearBotLeft  = mAllocator->construct<Octree>(nearBotLeftPos, halfRange, mAllocator, mRoot);
    mNearBotRight = mAllocator->construct<Octree>(nearBotRightPos, halfRange, mAllocator, mRoot);

    glm::vec3 farTopLeftPos  = { mPosition.x - halfRange, mPosition.y - halfRange, mPosition.z + halfRange };
    glm::vec3 farTopRightPos = { mPosition.x + halfRange, mPosition.y - halfRange, mPosition.z + halfRange };
    glm::vec3 farBotLeftPos  = { mPosition.x - halfRange, mPosition.y + halfRange, mPosition.z + halfRange };
    glm::vec3 farBotRightPos = { mPosition.x + halfRange, mPosition.y + halfRange, mPosition.z + halfRange };

    mFarTopLeft  = mAllocator->construct<Octree>(farTopLeftPos, halfRange, mAllocator, mRoot);
    mFarTopRight = mAllocator->construct<Octree>(farTopRightPos, halfRange, mAllocator, mRoot);
    mFarBotLeft  = mAllocator->construct<Octree>(farBotLeftPos, halfRange, mAllocator, mRoot);
    mFarBotRight = mAllocator->construct<Octree>(farBotRightPos, halfRange, mAllocator, mRoot);

    mState.store(State::Branch, std::memory_order_release);
}

void Octree::Query(Particle& particle, std::vector<Particle>& found)
{
    if (!Intersect(particle))
    {
        return;
    }

    // Após remoções os ocupados não são mais 0..size()-1: é preciso varrer todos os slots.
    for (size_t i = 0; i < decltype(mElements)::capacity(); ++i)
    {
        auto other = mElements.get(i);

        if (!other.has_value() || particle.entity == other->entity)
            continue;

        if (particle.Intersect(*other))
        {
            found.push_back(*other);
        }
    }

    if (mNearTopLeft)
    {
        mNearTopLeft->Query(particle, found);
        mNearTopRight->Query(particle, found);
        mNearBotLeft->Query(particle, found);
        mNearBotRight->Query(particle, found);
        mFarTopLeft->Query(particle, found);
        mFarTopRight->Query(particle, found);
        mFarBotLeft->Query(particle, found);
        mFarBotRight->Query(particle, found);
    }
}

bool Octree::Intersect(const Particle& particle) const
{
    // Um objeto armazenado tem centro dentro do nó, mas sua esfera pode ultrapassar a região
    // em até o maior raio armazenado. A poda precisa cobrir esse alcance.
    const float reach = mHalfRange + particle.sphereCollider.radius + mRoot->MaxRadius();

    return (particle.transform.position.x >= mPosition.x - reach &&
            particle.transform.position.x <= mPosition.x + reach &&
            particle.transform.position.y >= mPosition.y - reach &&
            particle.transform.position.y <= mPosition.y + reach &&
            particle.transform.position.z >= mPosition.z - reach &&
            particle.transform.position.z <= mPosition.z + reach);
}
