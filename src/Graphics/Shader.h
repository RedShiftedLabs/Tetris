// Shader.h
#pragma once

#include <glad/glad.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <string>
#include <unordered_map>

class Shader {
public:
  Shader();
  ~Shader();

  // Prevent copying
  Shader(const Shader &) = delete;
  Shader &operator=(const Shader &) = delete;

  // Allow moving
  Shader(Shader &&other) noexcept;
  Shader &operator=(Shader &&other) noexcept;

  bool LoadFromFiles(const std::string &vertexPath,
                     const std::string &fragmentPath);
  bool LoadFromSource(const std::string &vertexSource,
                      const std::string &fragmentSource);

  void Use() const;
  static void Unuse();

  GLuint GetProgram() const { return m_program; }
  bool IsValid() const { return m_program != 0; }

  // Uniform setters
  void SetBool(const std::string &name, bool value);
  void SetInt(const std::string &name, int value);
  void SetFloat(const std::string &name, float value);
  void SetVec2(const std::string &name, const glm::vec2 &value);
  void SetVec3(const std::string &name, const glm::vec3 &value);
  void SetVec4(const std::string &name, const glm::vec4 &value);
  void SetMat4(const std::string &name, const glm::mat4 &value);

private:
  GLuint m_program;
  mutable std::unordered_map<std::string, GLint> m_uniformCache;

  GLint GetUniformLocation(const std::string &name) const;
  static bool CompileShader(GLuint shader, const std::string &source,
                            const std::string &type);
  bool LinkProgram(GLuint vertexShader, GLuint fragmentShader);
  static std::string ReadFile(const std::string &filepath);
};