#pragma once

#include "GameState.h"
#include <memory>
#include <stack>

class Application;
class Renderer;

class GameStateManager {
public:
  explicit GameStateManager(Application *app);
  ~GameStateManager();

  void PushState(std::unique_ptr<GameState> state);
  void PopState();
  void ChangeState(std::unique_ptr<GameState> state);

  void HandleInput();
  void Update(float deltaTime);
  void Render(Renderer *renderer);

  [[nodiscard]] bool HasPreviousState() const { return m_states.size() > 1; }
  [[nodiscard]] bool IsEmpty() const { return m_states.empty(); }

  GameState *GetCurrentState() {
    if (m_states.empty()) {
      return nullptr;
    }
    return m_states.top().get();
  }

private:
  Application *m_app;
  std::stack<std::unique_ptr<GameState>> m_states;

  // Transition state management
  float m_transitionAlpha = 0.0f; // 0.0 = fully visible, 1.0 = fully black
  bool m_isTransitioning = false;
  bool m_isFadingOut =
      true; // true = fading to black, false = fading from black
  float m_transitionSpeed = 3.0f; // Speed of transition (higher = faster)
  std::unique_ptr<GameState> m_pendingState = nullptr;
};