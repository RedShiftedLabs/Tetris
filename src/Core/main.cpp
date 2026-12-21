#include "Application.h"
#include <SDL3/SDL_main.h>
#include <exception>
#include <string_view>

int main(int argc, char **argv) {
  try {
    Application app;
    if (!app.Initialize()) {
      return 1;
    }

    if (argc == 2 && std::string_view(argv[1]) == "--smoke-test") {
      app.RunFrame();
      return glGetError() == GL_NO_ERROR ? 0 : 1;
    }
    app.Run();
    return 0;
  } catch (const std::exception &e) {
    SDL_Log("Application error: %s", e.what());
    return 1;
  }
}
