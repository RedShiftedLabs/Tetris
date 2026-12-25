#include "GameStateManager.h"
#include "Application.h"
#include "Renderer.h"
#include "Theme.h"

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
    if (!m_states.empty()) {
      const auto size = m_app->GetFramebufferDimensions();
      m_states.top()->OnResize(static_cast<int>(size.x),
                               static_cast<int>(size.y));
    }
  }
}

void GameStateManager::ChangeState(std::unique_ptr<GameState> state) {
  // Store the new state and initiate fade-out transition
  m_pendingState = std::move(state);
  m_isTransitioning = true;
  m_isFadingOut = true;
  m_transitionAlpha = 0.0f;
}

void GameStateManager::HandleInput() {
  if (!m_states.empty() && !m_isTransitioning) {
    m_states.top()->HandleInput(m_app);
  }
}

void GameStateManager::Update(float deltaTime) {
  if (m_isTransitioning && Theme::ReducedMotion) {
    if (m_isFadingOut) {
      PopState();
      PushState(std::move(m_pendingState));
    }
    m_isTransitioning = false;
  }
  // Handle transition animation
  if (m_isTransitioning) {
    if (m_isFadingOut) {
      // Fade out: increase alpha from 0 to 1
      m_transitionAlpha += m_transitionSpeed * deltaTime;
      if (m_transitionAlpha >= 1.0f) {
        m_transitionAlpha = 1.0f;
        // At full black, swap the state
        PopState();
        PushState(std::move(m_pendingState));
        // Now start fading in
        m_isFadingOut = false;
      }
    } else {
      // Fade in: decrease alpha from 1 to 0
      m_transitionAlpha -= m_transitionSpeed * deltaTime;
      if (m_transitionAlpha <= 0.0f) {
        m_transitionAlpha = 0.0f;
        m_isTransitioning = false;
      }
    }
  }

  // Update current state (only if not swapping)
  if (!m_states.empty() &&
      (!m_isTransitioning || !m_isFadingOut || m_transitionAlpha < 1.0f)) {
    m_states.top()->Update(m_app, deltaTime);
  }
}

void GameStateManager::Render(Renderer *renderer) {
  if (!m_states.empty()) {
    m_states.top()->Render(m_app, renderer);

    // Draw fade overlay if transitioning
    if (m_isTransitioning && m_transitionAlpha > 0.0f) {
      // Get framebuffer dimensions from the application
      auto fbSize = m_app->GetFramebufferDimensions();
      glm::mat4 overlayProjection =
          glm::ortho(0.0f, fbSize.x, 0.0f, fbSize.y, -1.0f, 1.0f);

      renderer->BeginFrame(overlayProjection);
      renderer->DrawQuad({0, 0, 0}, fbSize,
                         {0.0f, 0.0f, 0.0f, m_transitionAlpha});
      renderer->EndFrame();
    }
  }
}
