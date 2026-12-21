#pragma once

#include <Freyr/Freyr.hpp>

#include <cstddef>

// Aplicação mínima do Skirnir usada pelos benchmarks para obter um fr::Registry.
class AppBench final : public skr::IApplication
{
  public:
    explicit AppBench(const skr::Arc<skr::ServiceProvider>& rootServiceProvider) :
        IApplication(rootServiceProvider) {}

    void Run() override {}
};

inline skr::Arc<AppBench>& AppFreyr()
{
    static skr::Arc<AppBench> app;
    return app;
}

// Recria a aplicação do zero (registry vazio) registrando os componentes Ts.
// `capacidadeChunk` = entidades por chunk de archetype (FreyrOptions::ArchetypeChunkCapacity).
template <typename... Ts>
inline skr::Arc<fr::Registry> IniciarFreyr(const std::size_t capacidadeChunk)
{
    auto& app = AppFreyr();
    app.reset();

    app = skr::ApplicationBuilder()
              .WithExtension<fr::FreyrExtension>([&](fr::FreyrExtension& freyr) {
                  freyr.WithOptions([&](fr::FreyrOptionsBuilder& opcoes) {
                      opcoes.WithArchetypeChunkCapacity(capacidadeChunk);
                  });
                  (freyr.WithComponent<Ts>(), ...);
              })
              .template Build<AppBench>();

    return app->GetRootServiceProvider()->GetService<fr::Registry>();
}
