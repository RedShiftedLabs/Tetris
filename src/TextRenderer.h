// TextRenderer.h
#pragma once

#include "Shader.h"
#include <glad/glad.h>
#include <glm/glm.hpp>
#include <map>
#include <string>

// Holds all state information relevant to a character as loaded from FreeType
struct Character {
  GLuint TextureID;   // ID handle of the glyph texture
  glm::ivec2 Size;    // Size of glyph
  glm::ivec2 Bearing; // Offset from baseline to left/top of glyph
  GLuint Advance;     // Horizontal offset to advance to next glyph
};

class TextRenderer {
public:
  TextRenderer();
  ~TextRenderer();

  // Loads a font from file and generates character glyphs.
  // Call this once in Application::Initialize.
  bool LoadFont(const std::string &fontPath, GLuint fontSize);

  // Renders a string of text using the loaded font.
  void RenderText(const glm::mat4 &projection, const std::string &text,
                  GLfloat x, GLfloat y, GLfloat scale, const glm::vec4 &color);

  // Shader used for text rendering
  Shader TextShader;

private:
  std::map<GLchar, Character> m_characters;
  GLuint m_VAO, m_VBO;

  void Shutdown();
};