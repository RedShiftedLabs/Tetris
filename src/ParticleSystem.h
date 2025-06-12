// ParticleSystem.h

#pragma once

#include "Renderer.h"
#include <glm/glm.hpp>
#include <vector>

struct Particle {
  glm::vec2 position{0.0f, 0.0f};
  glm::vec2 velocity{0.0f, 0.0f};
  glm::vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
  float rotation = 0.0f;
  float angularVelocity = 0.0f;
  float size = 10.0f;
  float life = 0.0f; // Remaining life of the particle. If < 0, it's inactive.
  float lifeTime = 1.0f; // Total life of the particle

  bool IsActive() const { return life > 0.0f; }
};

class ParticleSystem {
public:
  ParticleSystem(unsigned int maxParticles = 500);

  void Update(float deltaTime);
  void Render(Renderer *renderer);

  // Emits a new particle from the pool.
  void Emit(const Particle &particleProperties);

private:
  std::vector<Particle> m_particlePool;
  unsigned int m_poolIndex = 0; // The index of the next particle to use
};