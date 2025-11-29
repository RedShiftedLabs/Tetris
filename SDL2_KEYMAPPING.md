# SDL2 Migration - Key Mapping Reference

## GLFW to SDL2 Key Mappings

Common keys used in the game:
- `GLFW_KEY_ESCAPE` → `SDL_SCANCODE_ESCAPE`
- `GLFW_KEY_ENTER` → `SDL_SCANCODE_RETURN`
- `GLFW_KEY_SPACE` → `SDL_SCANCODE_SPACE`
- `GLFW_KEY_LEFT` → `SDL_SCANCODE_LEFT`
- `GLFW_KEY_RIGHT` → `SDL_SCANCODE_RIGHT`
- `GLFW_KEY_UP` → `SDL_SCANCODE_UP`
- `GLFW_KEY_DOWN` → `SDL_SCANCODE_DOWN`
- `GLFW_KEY_A` → `SDL_SCANCODE_A`
- `GLFW_KEY_D` → `SDL_SCANCODE_D`
- `GLFW_KEY_W` → `SDL_SCANCODE_W`
- `GLFW_KEY_S` → `SDL_SCANCODE_S`

##Mouse Buttons:
- `GLFW_MOUSE_BUTTON_LEFT` → `SDL_BUTTON_LEFT` (value: 1)
- `GLFW_MOUSE_BUTTON_RIGHT` → `SDL_BUTTON_RIGHT` (value: 3)
- `GLFW_MOUSE_BUTTON_MIDDLE` → `SDL_BUTTON_MIDDLE` (value: 2)

## Event Handling
SDL2 uses event polling instead of callbacks:
- `glfwPollEvents()` → `SDL_PollEvent(&event)` in loop
- Process events in `HandleSDLEvent(const SDL_Event&)`
