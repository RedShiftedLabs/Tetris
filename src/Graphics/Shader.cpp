// Shader.cpp
#include "Shader.h"
#include "Paths.h"
#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_log.h>
#include <filesystem>
#include <string>

Shader::~Shader() { Release(); }

Shader::Shader(Shader &&other) noexcept
    : m_device(other.m_device), m_shader(other.m_shader) {
  other.m_device = nullptr;
  other.m_shader = nullptr;
}

Shader &Shader::operator=(Shader &&other) noexcept {
  if (this != &other) {
    Release();
    m_device = other.m_device;
    m_shader = other.m_shader;
    other.m_device = nullptr;
    other.m_shader = nullptr;
  }
  return *this;
}

void Shader::Release() {
  if (m_device != nullptr && m_shader != nullptr) {
    SDL_ReleaseGPUShader(m_device, m_shader);
  }
  m_shader = nullptr;
  m_device = nullptr;
}

bool Shader::Load(SDL_GPUDevice *device, const char *name,
                  SDL_GPUShaderStage stage, Uint32 numSamplers,
                  Uint32 numUniformBuffers, Uint32 numStorageTextures,
                  Uint32 numStorageBuffers) {
  Release();
  if (device == nullptr || name == nullptr) {
    return false;
  }

  const SDL_GPUShaderFormat supported = SDL_GetGPUShaderFormats(device);
  struct Candidate {
    SDL_GPUShaderFormat format;
    const char *dir;
    const char *ext;
    const char *entry;
  };
  static constexpr Candidate candidates[] = {
      {SDL_GPU_SHADERFORMAT_MSL, "shaders/msl", ".msl", "main0"},
      {SDL_GPU_SHADERFORMAT_DXIL, "shaders/dxil", ".dxil", "main"},
      {SDL_GPU_SHADERFORMAT_DXBC, "shaders/dxbc", ".dxbc", "main"},
      {SDL_GPU_SHADERFORMAT_SPIRV, "shaders/spirv", ".spv", "main"},
  };

  for (const auto &cand : candidates) {
    if ((supported & cand.format) == 0) {
      continue;
    }
    const std::filesystem::path assetPath =
        Paths::Asset((std::string(cand.dir) + "/" + name + cand.ext).c_str());
    const auto utf8Path = assetPath.u8string();
    std::error_code ec;
    if (!std::filesystem::exists(assetPath, ec)) {
      continue;
    }
    size_t codeSize = 0;
    void *code =
        SDL_LoadFile(reinterpret_cast<const char *>(utf8Path.c_str()), &codeSize);
    if (code == nullptr || codeSize == 0) {
      SDL_Log("Failed to read shader file %s: %s",
              reinterpret_cast<const char *>(utf8Path.c_str()), SDL_GetError());
      if (code != nullptr) {
        SDL_free(code);
      }
      return false;
    }

    SDL_GPUShaderCreateInfo info{};
    info.code_size = codeSize;
    info.code = static_cast<const Uint8 *>(code);
    info.entrypoint = cand.entry;
    info.format = cand.format;
    info.stage = stage;
    info.num_samplers = numSamplers;
    info.num_storage_textures = numStorageTextures;
    info.num_storage_buffers = numStorageBuffers;
    info.num_uniform_buffers = numUniformBuffers;

    m_shader = SDL_CreateGPUShader(device, &info);
    SDL_free(code);

    if (m_shader == nullptr) {
      SDL_Log("SDL_CreateGPUShader failed for %s: %s", name, SDL_GetError());
      return false;
    }
    m_device = device;
    return true;
  }

  SDL_Log("No compatible compiled shader found for %s (supported formats=0x%x)",
          name, static_cast<unsigned>(supported));
  return false;
}
