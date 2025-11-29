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

  bool IsEmpty() const { return m_states.empty(); }

  GameState *GetCurrentState() {
    if (m_states.empty()) {
      return nullptr;
    }
    return m_states.top().get();
  }

private:
  Application *m_app;
  std::stack<std::unique_ptr<GameState>> m_states;
};