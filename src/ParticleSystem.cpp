// src/ParticleSystem.cpp

#include "ParticleSystem.h"
#include "Random.h" // We will create this simple Random helper next!

ParticleSystem::ParticleSystem(unsigned int maxParticles) {
  m_particlePool.resize(maxParticles);
}

void ParticleSystem::Update(float deltaTime) {
  for (auto &particle : m_particlePool) {
    if (!particle.IsActive()) {
      continue;
    }

    // Check if particle life has ended
    if (particle.life <= 0.0f) {
      particle.life = -1.0f; // Mark as inactive
      continue;
    }

    // Update particle state
    particle.life -= deltaTime;
    particle.position += particle.velocity * deltaTime;
    particle.rotation += particle.angularVelocity * deltaTime;

    // Optional: fade out
    float lifeRatio = particle.life / particle.lifeTime;
    particle.color.a = lifeRatio;
  }
}

void ParticleSystem::Render(Renderer *renderer) {
  for (const auto &particle : m_particlePool) {
    if (!particle.IsActive()) {
      continue;
    }

    // --- THE FIX ---
    // This now correctly uses the renderer's ACTIVE shader and projection
    // matrix, which was set by BeginFrame(). We only provide the per-particle
    // details. Your old renderer->DrawQuad that takes a transform and color is
    // perfect here.
    glm::mat4 model = glm::mat4(1.0f);
    model = glm::translate(model, glm::vec3(particle.position, 0.0f));
    model = glm::rotate(model, glm::radians(particle.rotation),
                        glm::vec3(0.0f, 0.0f, 1.0f));
    model = glm::scale(model, glm::vec3(particle.size, particle.size, 1.0f));

    renderer->DrawQuad(model, particle.color);
  }
}

void ParticleSystem::Emit(const Particle &particleProperties) {
  Particle &particle = m_particlePool[m_poolIndex];

  particle.position = particleProperties.position;
  particle.velocity = particleProperties.velocity;
  particle.color = particleProperties.color;
  particle.rotation =
      Random::Float() * 360.0f; // Give it a random start rotation
  particle.angularVelocity = particleProperties.angularVelocity;
  particle.size = particleProperties.size;
  particle.life = particleProperties.life;
  particle.lifeTime = particleProperties.life;

  // Move to the next particle in the pool, wrapping around if necessary
  m_poolIndex = (m_poolIndex + 1) % m_particlePool.size();
}