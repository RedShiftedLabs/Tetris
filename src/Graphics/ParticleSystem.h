// ParticleSystem.h

#pragma once

#include "Renderer.h"
#include <glm/glm.hpp>
#include <vector>

class TetrisCell;
class Tetromino;
struct PlaceResult;

struct Particle {
  glm::vec2 position{0.0f, 0.0f};
  glm::vec2 velocity{0.0f, 0.0f};
  glm::vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
  float rotation = 0.0f;
  float angularVelocity = 0.0f;
  float size = 10.0f;
  float aspect = 1.0f;
  float gravity = 0.0f;
  float drag = 0.0f;
  float life = 0.0f;
  float lifeTime = 1.0f;
  float initialAlpha = 1.0f;
  bool preserveRotation = false;

  [[nodiscard]] bool IsActive() const { return life > 0.0f; }
};

class ParticleSystem {
public:
  ParticleSystem(unsigned int maxParticles = 1200);

  void Update(float deltaTime);
  void Render(Renderer *renderer);

  void Emit(const Particle &particleProperties);
  void EmitHardDropBurst(const TetrisCell &cell, const Tetromino &landingPiece,
                         int dropDistance);
  void EmitLineClearBurst(const TetrisCell &cell, const PlaceResult &result,
                          int comboCount);
  void EmitTSpinBurst(const TetrisCell &cell, const Tetromino &piece, bool mini,
                      int linesCleared);
  void EmitGarbageSlamBurst(const TetrisCell &cell, int lines);
  void EmitWinterLockBurst(const TetrisCell &cell,
                           const Tetromino &landingPiece);
  void EmitIceLineShatter(const TetrisCell &cell, const PlaceResult &result,
                          int comboCount);
  void EmitWinterFirework(glm::vec2 center, float scale);
  [[nodiscard]] size_t ActiveCount() const { return m_activeParticleCount; }

private:
  std::vector<Particle> m_particlePool;
  size_t m_activeParticleCount = 0;
};