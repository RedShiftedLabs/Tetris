#include "Application.h"
#include <print>

int main() {
  try {
    Application app;

    if (!app.Initialize()) {
      std::println("Failed to initialize application");
      return -1;
    }

    app.Run();
    return 0;
  } catch (const std::exception &e) {
    std::println("Application error: {}", e.what());
    return -1;
  }
}