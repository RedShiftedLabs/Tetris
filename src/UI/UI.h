#pragma once

#include "Profile.h"
#include "TetrisGame.h"
#include "Theme.h"

class InputManager;

class UI {
public:
  void OnResize(glm::vec2 screen, TetrisGame &game, Renderer *renderer);
  void Update(float dt, const TetrisGame &game);
  void Reset();
  void RenderBoard(const Theme::Canvas &canvas, float danger = 0.f) const;
  void Render(const Theme::Canvas &canvas, const TetrisGame &game, int best,
              const Bindings &bindings, const InputManager *input = nullptr,
              bool isReplay = false, int replaySpeed = 1,
              const TetrisGame *pbGhost = nullptr, int pbTimeMs = 0) const;

  float Scale() const { return m_scale; }
  glm::vec2 BoardCenter() const { return m_boardCenter; }
  glm::vec2 ActionCenter() const;

private:
  glm::vec2 m_screen{};
  glm::vec2 m_boardCenter{};
  float m_scale = 1;
  bool m_portrait = false;
  int m_score = 0;
  float m_displayScore = 0;
  int m_level = 1;
  int m_quads = 0;
  int m_spins = 0;
  bool m_b2b = false;
  float m_scorePulse = 0;
  float m_levelPulse = 0;
  float m_rimPulse = 0;
  glm::vec4 m_rimColor = Theme::Lime;

  glm::vec2 At(float x, float y) const;
  void Stats(const Theme::Canvas &ui, const TetrisGame &game, int best,
             const TetrisGame *pbGhost, int pbTimeMs) const;
  void GhostBoard(const Theme::Canvas &ui, const TetrisGame &ghost,
                  int pbTimeMs) const;
  void Preview(const Theme::Canvas &ui, glm::vec2 center,
               const TetrisGame &game, bool hold, const Bindings &bindings,
               const InputManager *input) const;
  void Controls(const Theme::Canvas &ui, const Bindings &bindings,
                const InputManager *input) const;
};
