// Shader.h
#pragma once

#include <SDL3/SDL_gpu.h>
#include <cstdint>

class Shader {
public:
  Shader() = default;
  ~Shader();

  Shader(const Shader &) = delete;
  Shader &operator=(const Shader &) = delete;

  Shader(Shader &&other) noexcept;
  Shader &operator=(Shader &&other) noexcept;

  bool Load(SDL_GPUDevice *device, const char *name, SDL_GPUShaderStage stage,
            Uint32 numSamplers = 0, Uint32 numUniformBuffers = 0,
            Uint32 numStorageTextures = 0, Uint32 numStorageBuffers = 0);

  void Release();

  [[nodiscard]] SDL_GPUShader *Handle() const { return m_shader; }
  [[nodiscard]] bool IsValid() const { return m_shader != nullptr; }

private:
  SDL_GPUDevice *m_device = nullptr;
  SDL_GPUShader *m_shader = nullptr;
};
