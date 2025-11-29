#include "GameStateManager.h"
#include "Application.h"

GameStateManager::GameStateManager(Application *app) : m_app(app) {}

GameStateManager::~GameStateManager() {
  while (!m_states.empty()) {
    m_states.top()->OnExit();
    m_states.pop();
  }
}

void GameStateManager::PushState(std::unique_ptr<GameState> state) {
  state->OnEnter(m_app);
  m_states.push(std::move(state));
}

void GameStateManager::PopState() {
  if (!m_states.empty()) {
    m_states.top()->OnExit();
    m_states.pop();
  }
}

void GameStateManager::ChangeState(std::unique_ptr<GameState> state) {
  PopState();
  PushState(std::move(state));
}

void GameStateManager::HandleInput() {
  if (!m_states.empty()) {
    m_states.top()->HandleInput(m_app);
  }
}

void GameStateManager::Update(float deltaTime) {
  if (!m_states.empty()) {
    m_states.top()->Update(m_app, deltaTime);
  }
}

void GameStateManager::Render(Renderer *renderer) {
  if (!m_states.empty()) {
    m_states.top()->Render(m_app, renderer);
  }
}