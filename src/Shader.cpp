// Shader.cpp
#include "Shader.h"
#include <fstream>
#include <iostream>
#include <sstream>

Shader::Shader() : m_program(0) {}

Shader::~Shader() {
  if (m_program != 0u) {
    glDeleteProgram(m_program);
  }
}

Shader::Shader(Shader &&other) noexcept
    : m_program(other.m_program),
      m_uniformCache(std::move(other.m_uniformCache)) {
  other.m_program = 0;
}

Shader &Shader::operator=(Shader &&other) noexcept {
  if (this != &other) {
    if (m_program != 0u) {
      glDeleteProgram(m_program);
    }
    m_program = other.m_program;
    m_uniformCache = std::move(other.m_uniformCache);
    other.m_program = 0;
  }
  return *this;
}

bool Shader::LoadFromFiles(const std::string &vertexPath,
                           const std::string &fragmentPath) {
  std::string vertexSource = ReadFile(vertexPath);
  std::string fragmentSource = ReadFile(fragmentPath);

  if (vertexSource.empty() || fragmentSource.empty()) {
    std::cerr << "Failed to read shader files" << std::endl;
    return false;
  }

  return LoadFromSource(vertexSource, fragmentSource);
}

bool Shader::LoadFromSource(const std::string &vertexSource,
                            const std::string &fragmentSource) {
  GLuint vertexShader = glCreateShader(GL_VERTEX_SHADER);
  GLuint fragmentShader = glCreateShader(GL_FRAGMENT_SHADER);

  if (!CompileShader(vertexShader, vertexSource, "VERTEX")) {
    glDeleteShader(vertexShader);
    glDeleteShader(fragmentShader);
    return false;
  }

  if (!CompileShader(fragmentShader, fragmentSource, "FRAGMENT")) {
    glDeleteShader(vertexShader);
    glDeleteShader(fragmentShader);
    return false;
  }

  if (!LinkProgram(vertexShader, fragmentShader)) {
    glDeleteShader(vertexShader);
    glDeleteShader(fragmentShader);
    return false;
  }

  glDeleteShader(vertexShader);
  glDeleteShader(fragmentShader);

  return true;
}

void Shader::Use() const {
  if (m_program != 0u) {
    glUseProgram(m_program);
  }
}

void Shader::Unuse() { glUseProgram(0); }

bool Shader::CompileShader(GLuint shader, const std::string &source,
                           const std::string &type) {
  const char *sourceCStr = source.c_str();
  glShaderSource(shader, 1, &sourceCStr, nullptr);
  glCompileShader(shader);

  GLint success;
  glGetShaderiv(shader, GL_COMPILE_STATUS, &success);

  if (success == 0) {
    GLchar infoLog[1024];
    glGetShaderInfoLog(shader, 1024, nullptr, infoLog);
    std::cerr << "Shader compilation error (" << type << "): " << infoLog
              << std::endl;
    return false;
  }

  return true;
}

bool Shader::LinkProgram(GLuint vertexShader, GLuint fragmentShader) {
  m_program = glCreateProgram();
  glAttachShader(m_program, vertexShader);
  glAttachShader(m_program, fragmentShader);
  glLinkProgram(m_program);

  GLint success;
  glGetProgramiv(m_program, GL_LINK_STATUS, &success);

  if (success == 0) {
    GLchar infoLog[1024];
    glGetProgramInfoLog(m_program, 1024, nullptr, infoLog);
    std::cerr << "Shader linking error: " << infoLog << std::endl;
    glDeleteProgram(m_program);
    m_program = 0;
    return false;
  }

  return true;
}

std::string Shader::ReadFile(const std::string &filepath) {
  std::ifstream file(filepath);
  if (!file.is_open()) {
    std::cerr << "Failed to open file: " << filepath << std::endl;
    return "";
  }

  std::stringstream buffer;
  buffer << file.rdbuf();
  return buffer.str();
}

GLint Shader::GetUniformLocation(const std::string &name) const {
  auto it = m_uniformCache.find(name);
  if (it != m_uniformCache.end()) {
    return it->second;
  }

  GLint location = glGetUniformLocation(m_program, name.c_str());
  m_uniformCache[name] = location;

  if (location == -1) {
    std::cerr << "Warning: Uniform '" << name << "' not found in shader"
              << std::endl;
  }

  return location;
}

void Shader::SetBool(const std::string &name, bool value) {
  glUniform1i(GetUniformLocation(name), static_cast<int>(value));
}

void Shader::SetInt(const std::string &name, int value) {
  glUniform1i(GetUniformLocation(name), value);
}

void Shader::SetFloat(const std::string &name, float value) {
  glUniform1f(GetUniformLocation(name), value);
}

void Shader::SetVec2(const std::string &name, const glm::vec2 &value) {
  glUniform2fv(GetUniformLocation(name), 1, glm::value_ptr(value));
}

void Shader::SetVec3(const std::string &name, const glm::vec3 &value) {
  glUniform3fv(GetUniformLocation(name), 1, glm::value_ptr(value));
}

void Shader::SetVec4(const std::string &name, const glm::vec4 &value) {
  glUniform4fv(GetUniformLocation(name), 1, glm::value_ptr(value));
}

void Shader::SetMat4(const std::string &name, const glm::mat4 &value) {
  glUniformMatrix4fv(GetUniformLocation(name), 1, GL_FALSE,
                     glm::value_ptr(value));
}