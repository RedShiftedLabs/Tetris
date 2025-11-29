// ParticleSystem.cpp

#include "ParticleSystem.h"
#include "Random.h"

ParticleSystem::ParticleSystem(unsigned int maxParticles) {
  m_particlePool.resize(maxParticles);
}

void ParticleSystem::Update(float deltaTime) {
  for (size_t i = 0; i < m_activeParticleCount; ++i) {
    Particle &particle = m_particlePool[i];

    particle.life -= deltaTime;
    if (particle.life <= 0.0f) {
      m_particlePool[i] = m_particlePool[m_activeParticleCount - 1];
      m_activeParticleCount--;
      i--;
      continue;
    }

    particle.position += particle.velocity * deltaTime;
    particle.rotation += particle.angularVelocity * deltaTime;

    float lifeRatio = particle.life / particle.lifeTime;
    particle.color.a = lifeRatio;
  }
}

void ParticleSystem::Render(Renderer *renderer) {
  renderer->BeginBatchQuads();

  for (size_t i = 0; i < m_activeParticleCount; ++i) {
    const auto &particle = m_particlePool[i];

    glm::mat4 model = glm::mat4(1.0f);
    model = glm::translate(model, glm::vec3(particle.position, 0.0f));
    model = glm::rotate(model, glm::radians(particle.rotation),
                        glm::vec3(0.0f, 0.0f, 1.0f));
    model = glm::scale(model, glm::vec3(particle.size, particle.size, 1.0f));

    renderer->AddQuadToBatch(model, particle.color);
  }

  renderer->EndBatchQuads();
}

void ParticleSystem::Emit(const Particle &particleProperties) {
  if (m_activeParticleCount >= m_particlePool.size()) {
    return;
  }

  Particle &particle = m_particlePool[m_activeParticleCount];

  particle.position = particleProperties.position;
  particle.velocity = particleProperties.velocity;
  particle.color = particleProperties.color;
  particle.rotation = Random::Float() * 360.0f;
  particle.angularVelocity = particleProperties.angularVelocity;
  particle.size = particleProperties.size;
  particle.life = particleProperties.life;
  particle.lifeTime = particleProperties.life;

  m_activeParticleCount++;
}