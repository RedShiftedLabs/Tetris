#include "Application.h"
#include "Renderer.h"
#include <SDL3/SDL_main.h>
#include <exception>
#include <string_view>

int main(int argc, char **argv) {
  try {
    const Uint64 t0 = SDL_GetPerformanceCounter();
    Application app;
    if (!app.Initialize()) {
      return 1;
    }

    if (argc == 2 && std::string_view(argv[1]) == "--smoke-test") {
      app.RunFrame();
      return (app.GetRenderer() && !app.GetRenderer()->HasError()) ? 0 : 1;
    }
    if (argc == 2 && std::string_view(argv[1]) == "--benchmark") {
      const double initMs =
          1000.0 * static_cast<double>(SDL_GetPerformanceCounter() - t0) /
          static_cast<double>(SDL_GetPerformanceFrequency());
      app.RunBenchmark(initMs);
      return (app.GetRenderer() && !app.GetRenderer()->HasError()) ? 0 : 1;
    }
    for (int i = 1; i < argc; ++i) {
      const std::string_view arg(argv[i]);
      if (!arg.empty() && arg.front() != '-') {
        (void)app.OpenSaveFileFromUtf8(argv[i]);
        break;
      }
    }
    app.Run();
    return 0;
  } catch (const std::exception &e) {
    SDL_Log("Application error: %s", e.what());
    return 1;
  }
}
