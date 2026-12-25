// ParticleSystem.cpp

#include "ParticleSystem.h"
#include "Grid.h"
#include "Random.h"
#include "TetrisCell.h"
#include "Tetromino.h"
#include "Theme.h"
#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

namespace {
constexpr float kTwoPi = 6.2831853f;
constexpr float kRadToDeg = 57.2957795f;
} // namespace

ParticleSystem::ParticleSystem(unsigned int maxParticles) {
  m_particlePool.resize(maxParticles);
}

void ParticleSystem::Update(float deltaTime) {
  if (deltaTime <= 0.0f) {
    return;
  }
  for (size_t i = 0; i < m_activeParticleCount; ++i) {
    Particle &particle = m_particlePool[i];

    particle.life -= deltaTime;
    if (particle.life <= 0.0f) {
      m_particlePool[i] = m_particlePool[m_activeParticleCount - 1];
      m_activeParticleCount--;
      i--;
      continue;
    }

    if (particle.drag > 0.0f) {
      particle.velocity *= std::exp(-particle.drag * deltaTime);
    }
    particle.velocity.y += particle.gravity * deltaTime;
    particle.position += particle.velocity * deltaTime;
    particle.rotation += particle.angularVelocity * deltaTime;

    const float lifeRatio =
        std::clamp(particle.life / particle.lifeTime, 0.0f, 1.0f);
    particle.color.a =
        particle.initialAlpha * lifeRatio * (0.35f + 0.65f * lifeRatio);
  }
}

void ParticleSystem::Render(Renderer *renderer) {
  if (renderer == nullptr || m_activeParticleCount == 0) {
    return;
  }
  renderer->BeginBatchQuads();

  for (size_t i = 0; i < m_activeParticleCount; ++i) {
    const auto &particle = m_particlePool[i];
    const float lifeRatio =
        std::clamp(particle.life / particle.lifeTime, 0.0f, 1.0f);
    const float taper = 0.35f + 0.65f * lifeRatio;

    glm::mat4 model = glm::mat4(1.0f);
    model = glm::translate(model, glm::vec3(particle.position, 0.0f));
    model = glm::rotate(model, glm::radians(particle.rotation),
                        glm::vec3(0.0f, 0.0f, 1.0f));
    model = glm::scale(model,
                       glm::vec3(particle.size * particle.aspect * taper,
                                 particle.size * taper, 1.0f));

    renderer->AddQuadToBatch(model, particle.color);
  }

  renderer->EndBatchQuads();
}

void ParticleSystem::Emit(const Particle &particleProperties) {
  if (particleProperties.life <= 0.0f ||
      m_activeParticleCount >= m_particlePool.size()) {
    return;
  }

  Particle &particle = m_particlePool[m_activeParticleCount];
  particle = particleProperties;
  particle.lifeTime = particleProperties.life;
  particle.initialAlpha = particleProperties.color.a;
  if (!particleProperties.preserveRotation) {
    particle.rotation = Random::Float() * 360.0f;
  }

  m_activeParticleCount++;
}

void ParticleSystem::EmitHardDropBurst(const TetrisCell &cell,
                                       const Tetromino &landingPiece,
                                       int dropDistance) {
  const float cellSize = cell.GetSize();
  if (cellSize <= 0.0f) {
    return;
  }
  const float s = cellSize / 30.0f;
  const glm::vec2 offset = cell.GetGridOffsets();
  const glm::vec4 baseColor = TetrisCell::PieceColor(landingPiece.GetColor());
  const glm::vec4 coreColor = Theme::Tint(baseColor, 0.55f);

  std::array<Position, Tetromino::BLOCKS_PER_PIECE> positions;
  landingPiece.FillBlockPositions(positions);
  for (size_t idx = 0; idx < positions.size(); ++idx) {
    const auto &pos = positions[idx];
    if (pos.y < Grid::BUFFER_ZONE - 1) {
      continue;
    }
    const float cx = offset.x + (pos.x + 0.5f) * cellSize;
    const float cy =
        offset.y + (pos.y - Grid::BUFFER_ZONE + 0.82f) * cellSize;

    for (int i = 0; i < 4; ++i) {
      Particle p;
      const float side = (i & 1) ? 1.0f : -1.0f;
      p.position = {cx + Random::Float(-0.25f, 0.25f) * cellSize, cy};
      p.velocity = {side * Random::Float(45.f, 155.f) * s,
                    Random::Float(-125.f, -20.f) * s};
      p.gravity = 360.f * s;
      p.drag = 3.2f;
      p.aspect = 2.4f;
      p.preserveRotation = true;
      p.rotation = std::atan2(p.velocity.y, p.velocity.x) * kRadToDeg;
      p.color = (i == 0) ? Theme::Alpha(coreColor, 0.95f) : baseColor;
      p.size = Random::Float(2.4f, 4.3f) * s;
      p.life = Random::Float(0.14f, 0.28f);
      Emit(p);
    }

    if (dropDistance >= 3) {
      Particle wake;
      wake.position = {cx + Random::Float(-0.2f, 0.2f) * cellSize,
                       cy - Random::Float(0.5f, 2.2f) * cellSize};
      wake.velocity = {Random::Float(-12.f, 12.f) * s,
                       Random::Float(-110.f, -45.f) * s};
      wake.gravity = 80.f * s;
      wake.drag = 4.5f;
      wake.aspect = 2.8f;
      wake.preserveRotation = true;
      wake.rotation = 90.0f;
      wake.color = Theme::Alpha(coreColor, 0.72f);
      wake.size = Random::Float(2.2f, 3.6f) * s;
      wake.life = Random::Float(0.12f, 0.22f);
      Emit(wake);
    }
  }
}

void ParticleSystem::EmitLineClearBurst(const TetrisCell &cell,
                                        const PlaceResult &result,
                                        int comboCount) {
  if (result.linesCleared <= 0) {
    return;
  }
  const float cellSize = cell.GetSize();
  if (cellSize <= 0.0f) {
    return;
  }
  const float s = cellSize / 30.0f;
  const glm::vec2 offset = cell.GetGridOffsets();
  const float boardW = Grid::WIDTH * cellSize;
  const float centerX = offset.x + boardW * 0.5f;
  const float comboBoost =
      1.0f + std::min(std::max(0, comboCount - 1), 5) * 0.16f;
  const bool isQuad = (result.linesCleared >= 4);
  const glm::vec4 streakColor =
      isQuad ? Theme::Tint(Theme::Blue, 0.65f) : Theme::Paper;

  for (int row : result.clearedLineIndices) {
    const float rowY =
        offset.y + (row - Grid::BUFFER_ZONE + 0.5f) * cellSize;
    const int streakCount = static_cast<int>((isQuad ? 18 : 10) * comboBoost);
    for (int i = 0; i < streakCount; ++i) {
      Particle p;
      const float x = offset.x + Random::Float(0.0f, boardW);
      const float dir = (x < centerX) ? -1.0f : 1.0f;
      p.position = {x, rowY + Random::Float(-0.25f, 0.25f) * cellSize};
      p.velocity = {dir * Random::Float(130.f, isQuad ? 360.f : 240.f) * s,
                    Random::Float(-50.f, 30.f) * s};
      p.gravity = 150.f * s;
      p.drag = 2.6f;
      p.aspect = 3.2f;
      p.preserveRotation = true;
      p.rotation = std::atan2(p.velocity.y, p.velocity.x) * kRadToDeg;
      p.color = Theme::Alpha(streakColor, 0.92f);
      p.size = Random::Float(2.2f, 3.8f) * s;
      p.life = Random::Float(0.24f, 0.48f);
      Emit(p);
    }

    const int emberCount = static_cast<int>((isQuad ? 28 : 18) * comboBoost);
    for (int i = 0; i < emberCount; ++i) {
      Particle p;
      p.position = {offset.x + Random::Float(0.0f, boardW), rowY};
      p.velocity = {Random::Float(-65.f, 65.f) * s,
                    Random::Float(-145.f, -25.f) * s};
      p.gravity = 260.f * s;
      p.drag = 1.4f;
      p.color = TetrisCell::PieceColor(static_cast<TetrisCell::Color>(
          i % static_cast<int>(TetrisCell::Color::Count)));
      p.size = Random::Float(2.2f, 4.8f) * s;
      p.life = Random::Float(0.45f, 1.05f);
      p.angularVelocity = Random::Float(-300.f, 300.f);
      Emit(p);
    }
  }

  if (result.perfect) {
    const glm::vec2 boardCenter{
        centerX, offset.y + (Grid::VISIBLE_HEIGHT * 0.55f) * cellSize};
    for (int i = 0; i < 44; ++i) {
      Particle p;
      const float theta = (kTwoPi * i) / 44.0f;
      const float speed = Random::Float(150.f, 290.f) * s;
      p.position = boardCenter;
      p.velocity = {std::cos(theta) * speed, std::sin(theta) * speed - 40.f * s};
      p.gravity = 220.f * s;
      p.drag = 1.8f;
      p.aspect = 2.6f;
      p.preserveRotation = true;
      p.rotation = theta * kRadToDeg;
      p.color = (i % 3 == 0) ? Theme::Lime
                             : ((i % 3 == 1) ? Theme::Pink : Theme::Blue);
      p.size = Random::Float(2.8f, 4.6f) * s;
      p.life = Random::Float(0.55f, 0.95f);
      Emit(p);
    }
  }
}

void ParticleSystem::EmitTSpinBurst(const TetrisCell &cell,
                                    const Tetromino &piece, bool mini,
                                    int linesCleared) {
  const float cellSize = cell.GetSize();
  if (cellSize <= 0.0f) {
    return;
  }
  const float s = cellSize / 30.0f;
  const glm::vec2 offset = cell.GetGridOffsets();
  const glm::vec2 center{
      offset.x + (piece.GetX() + 0.5f) * cellSize,
      offset.y + (piece.GetY() - Grid::BUFFER_ZONE + 0.5f) * cellSize};
  const int count = mini ? 16 : (26 + linesCleared * 8);
  const float baseRadius = (mini ? 0.55f : 0.78f) * cellSize;

  for (int i = 0; i < count; ++i) {
    Particle p;
    const float theta = (kTwoPi * i) / static_cast<float>(count) +
                        Random::Float(-0.15f, 0.15f);
    const glm::vec2 radial{std::cos(theta), std::sin(theta)};
    const glm::vec2 tangent{-radial.y, radial.x};
    const float speed = Random::Float(115.f, mini ? 185.f : 250.f) * s;
    p.position = center + radial * baseRadius;
    p.velocity = tangent * speed + radial * (55.f * s);
    p.gravity = 70.f * s;
    p.drag = 3.6f;
    p.aspect = 2.6f;
    p.preserveRotation = true;
    p.rotation = std::atan2(p.velocity.y, p.velocity.x) * kRadToDeg;
    p.color = (i % 4 == 0) ? Theme::Paper
                           : ((i % 2 == 0) ? Theme::Pink : Theme::Violet);
    p.size = Random::Float(2.4f, 4.2f) * s;
    p.life = Random::Float(0.28f, 0.52f);
    Emit(p);
  }
}

void ParticleSystem::EmitGarbageSlamBurst(const TetrisCell &cell, int lines) {
  if (lines <= 0) {
    return;
  }
  const float cellSize = cell.GetSize();
  if (cellSize <= 0.0f) {
    return;
  }
  const float s = cellSize / 30.0f;
  const glm::vec2 offset = cell.GetGridOffsets();
  const float bottomY = offset.y + (Grid::VISIBLE_HEIGHT - 0.35f) * cellSize;
  const int count = std::min(56, 14 + lines * 7);

  for (int i = 0; i < count; ++i) {
    Particle p;
    p.position = {offset.x + Random::Float(0.0f, Grid::WIDTH * cellSize),
                  bottomY};
    p.velocity = {Random::Float(-85.f, 85.f) * s,
                  Random::Float(-240.f, -80.f) * s};
    p.gravity = 420.f * s;
    p.drag = 2.2f;
    p.aspect = 2.5f;
    p.preserveRotation = true;
    p.rotation = std::atan2(p.velocity.y, p.velocity.x) * kRadToDeg;
    p.color = (i % 3 == 0)
                  ? Theme::Tint(Theme::Cherry, 0.45f)
                  : ((i % 3 == 1) ? Theme::Cherry : TetrisCell::GarbageColor());
    p.size = Random::Float(2.6f, 5.0f) * s;
    p.life = Random::Float(0.30f, 0.62f);
    Emit(p);
  }
}