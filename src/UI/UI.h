#pragma once

#include "Profile.h"
#include "TetrisGame.h"
#include "Theme.h"
#include <string_view>

class InputManager;
namespace Seasonal {
class WinterWorld;
}

class UI {
public:
  void OnResize(glm::vec2 screen, TetrisGame &game, Renderer *renderer);
  void Update(float dt, const TetrisGame &game);
  void Reset();
  void RenderBoard(const Theme::Canvas &ui, float danger = 0.f) const;
  void Render(const Theme::Canvas &ui, const TetrisGame &game, int best,
              const Bindings &bindings, const InputManager *input = nullptr,
              bool isReplay = false, int replaySpeed = 1,
              const TetrisGame *pbGhost = nullptr, int pbTimeMs = 0,
              std::string_view ghostLabel = "PB GHOST",
              int ghostTargetScore = 0) const;

  [[nodiscard]] float Scale() const { return m_scale; }
  [[nodiscard]] glm::vec2 BoardCenter() const { return m_boardCenter; }
  [[nodiscard]] glm::vec2 ActionCenter() const;
  void GatherWinterObstacles(Seasonal::WinterWorld &world,
                             bool hasPbGhost = false) const;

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
  int m_pieces = 0;
  int m_holdType = -1;
  int m_nextType = -1;
  bool m_canHold = true;
  bool m_b2b = false;
  float m_scorePulse = 0;
  float m_levelPulse = 0;
  float m_rimPulse = 0;
  float m_holdPulse = 0;
  float m_nextPulse = 0;
  glm::vec4 m_rimColor = Theme::Lime;

  [[nodiscard]] glm::vec2 At(float x, float y) const;
  void Stats(const Theme::Canvas &ui, const TetrisGame &game, int best,
             const TetrisGame *pbGhost, int pbTimeMs,
             std::string_view ghostLabel, int ghostTargetScore) const;
  void GhostBoard(const Theme::Canvas &ui, const TetrisGame &ghost,
                  int pbTimeMs, std::string_view ghostLabel,
                  int ghostTargetScore) const;
  void Preview(const Theme::Canvas &ui, glm::vec2 center,
               const TetrisGame &game, bool hold, const Bindings &bindings,
               const InputManager *input) const;
  void Controls(const Theme::Canvas &ui, const Bindings &bindings,
                const InputManager *input) const;
};
