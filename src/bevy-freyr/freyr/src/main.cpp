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

class ApplyGravitySystem : public fr::System
{

  public:
    explicit ApplyGravitySystem(const skr::Arc<fr::Registry>& freyrRegistry) : System(freyrRegistry) {}

    void Update(float deltaTime) override
    {
        mRegistry->CreateMutation()->EachAsync([deltaTime](Acceleration& acceleration) {
            acceleration.y -= 9.84f * deltaTime;
        });
    }
};

class ApplyAccelerationSystem : public fr::System
{

  public:
    explicit ApplyAccelerationSystem(const skr::Arc<fr::Registry>& freyrRegistry) : System(freyrRegistry) {}

    void Update(float deltaTime) override
    {
        mRegistry->CreateMutation()->EachAsync([deltaTime](Velocity& velocity, const Acceleration& acceleration) {
            velocity.x += acceleration.x * deltaTime;
            velocity.y += acceleration.y * deltaTime;
            velocity.z += acceleration.z * deltaTime;
        });
    }
};

class ApplyVelocitySystem : public fr::System
{

  public:
    explicit ApplyVelocitySystem(const skr::Arc<fr::Registry>& freyrRegistry) : System(freyrRegistry) {}

    void Update(float deltaTime) override
    {
        mRegistry->CreateMutation()->EachAsync([deltaTime](Position& position, const Velocity& velocity) {
            position.x += velocity.x * deltaTime;
            position.y += velocity.y * deltaTime;
            position.z += velocity.z * deltaTime;
        });
    }
};

class MyApp final : public skr::IApplication
{
  public:
    explicit MyApp(const skr::Arc<skr::ServiceProvider>& rootServiceProvider) :
        IApplication(rootServiceProvider), mRegistry(rootServiceProvider->GetService<fr::Registry>()) {}

    void Run() override
    {
        mRegistry->BeginProfiling();

        mRegistry->CreateArchetypeBuilder()
            .WithComponent(Position {})
            .WithComponent(Acceleration { .x = 1.0f, .y = 1.0f, .z = 1.0f })
            .WithComponent(Velocity {})
            .WithEntities(10'000'000)
            .Build();

        for (auto i = 0; i < 1000; i++)
        {
            mRegistry->Update(0.016f);
        }

        mRegistry->EndProfiling();
    }

  private:
    skr::Arc<fr::Registry> mRegistry;
};

int main()
{
    auto app = skr::ApplicationBuilder()
                   .WithExtension<fr::FreyrExtension>([&](fr::FreyrExtension& freyr) {
                       freyr.WithOptions([&](fr::FreyrOptionsBuilder& freyrOptions) {
                                freyrOptions
                                    .WithThreadCount(std::thread::hardware_concurrency() - 1)
                                    .WithArchetypeChunkCapacity(8192);
                            })
                           .WithComponent<Position>()
                           .WithComponent<Velocity>()
                           .WithComponent<Acceleration>()
                           .WithPipeline([](fr::PipelineBuilder& pipeline) {
                               pipeline
                                   .WithSystem<ApplyGravitySystem>()
                                   .WithSystem<ApplyAccelerationSystem>()
                                   .WithSystem<ApplyVelocitySystem>();
                           });
                   })
                   .Build<MyApp>();

    app->Run();

    return 0;
}
