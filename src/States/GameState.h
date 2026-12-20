#pragma once

#include "Application.h"

class Application;
class Renderer;

class GameState {
public:
  virtual ~GameState() = default;

  virtual void OnEnter(Application *app) = 0;
  virtual void OnExit() = 0;
  virtual void HandleInput(Application *app) = 0;
  virtual void Update(Application *app, float deltaTime) = 0;
  virtual void Render(Application *app, Renderer *renderer) = 0;
  virtual bool Back() { return false; }
  virtual void TextInput(const char *) {}
  virtual void FocusLost() {}
  virtual void OnResize(int newWidth, int newHeight) {
    (void)newWidth;
    (void)newHeight;
  }

protected:
  Application *m_app = nullptr;
};
