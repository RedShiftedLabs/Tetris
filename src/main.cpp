#include "Application.h"
#include <iostream>

int main() {
  try {
    Application app;

    if (!app.Initialize()) {
      std::cerr << "Failed to initialize application" << std::endl;
      return -1;
    }

    app.Run();
    return 0;
  } catch (const std::exception &e) {
    std::cerr << "Application error: " << e.what() << std::endl;
    return -1;
  }
}