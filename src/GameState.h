#pragma once

#include "Application.h"

class Application;

class GameState {
public:
  virtual ~GameState() = default;

  virtual void OnEnter(Application *app) = 0;

  virtual void OnExit() = 0;

  virtual void HandleInput(Application *app) = 0;

  virtual void Update(Application *app, float deltaTime) = 0;

  virtual void Render(Application *app, Renderer *renderer) = 0;

protected:
  Application *m_app = nullptr;
};