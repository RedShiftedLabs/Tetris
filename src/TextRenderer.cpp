#include "TextRenderer.h"
#include "Shader.h"
#include <ft2build.h>
#include FT_FREETYPE_H
#include <algorithm>
#include <filesystem>
#include <iostream>

// Shader sources
static const char *textVertexShaderSrc = R"(
#version 330 core
layout (location = 0) in vec4 vertex; // <vec2 pos, vec2 tex>
out vec2 TexCoords;
uniform mat4 projection;
void main() {
    gl_Position = projection * vec4(vertex.xy, 0.0, 1.0);
    TexCoords = vertex.zw;
}
)";

static const char *textFragmentShaderSrc = R"(
#version 330 core
in vec2 TexCoords;
out vec4 color;
uniform sampler2D text;
uniform vec4 textColor;
void main() {
    vec4 sampled = vec4(1.0, 1.0, 1.0, texture(text, TexCoords).r);
    color = textColor * sampled;
}
)";

TextRenderer::TextRenderer() {
  // Constructor
}

TextRenderer::~TextRenderer() { Shutdown(); }

bool TextRenderer::Initialize() {
  if (m_isInitialized) {
    return true;
  }

  m_shader = std::make_unique<Shader>();
  if (!m_shader->LoadFromSource(textVertexShaderSrc, textFragmentShaderSrc)) {
    std::cerr << "ERROR::TEXTRENDERER: Failed to load text shader" << std::endl;
    return false;
  }

  glGenVertexArrays(1, &m_VAO);
  glGenBuffers(1, &m_VBO);
  glBindVertexArray(m_VAO);
  glBindBuffer(GL_ARRAY_BUFFER, m_VBO);
  glBufferData(GL_ARRAY_BUFFER, sizeof(float) * 6 * 4, NULL, GL_DYNAMIC_DRAW);
  glEnableVertexAttribArray(0);
  glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void *)0);
  glBindBuffer(GL_ARRAY_BUFFER, 0);
  glBindVertexArray(0);

  CheckGLError("TextRenderer initialization");

  m_isInitialized = true;
  return true;
}

bool TextRenderer::LoadFont(const std::string &fontName,
                            const std::string &fontPath, FontType type,
                            GLuint fontSize) {
  if (!Initialize()) {
    return false;
  }

  if (!std::filesystem::exists(fontPath)) {
    std::cerr << "Font file not found: " << fontPath << std::endl;
    return false;
  }

  FontInfo fontInfo;
  fontInfo.name = fontName;
  fontInfo.path = fontPath;
  fontInfo.type = type;
  fontInfo.defaultSize = fontSize;

  if (LoadFontInternal(fontInfo, fontSize)) {
    m_fonts[fontName] = std::move(fontInfo);
    return true;
  }

  return false;
}

bool TextRenderer::LoadFontInternal(FontInfo &fontInfo, GLuint fontSize) {
  FT_Library ft;
  if (FT_Init_FreeType(&ft) != 0) {
    std::cerr << "ERROR::FREETYPE: Could not init FreeType Library"
              << std::endl;
    return false;
  }

  FT_Face face;
  if (FT_New_Face(ft, fontInfo.path.c_str(), 0, &face) != 0) {
    std::cerr << "ERROR::FREETYPE: Failed to load font: " << fontInfo.path
              << std::endl;
    FT_Done_FreeType(ft);
    return false;
  }

  FT_Set_Pixel_Sizes(face, 0, fontSize);

  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

  std::vector<uint32_t> charsToLoad;

  if (fontInfo.type == FontType::ICON) {
    for (uint32_t i = 0xf000; i <= 0xf8ff; ++i) {
      charsToLoad.push_back(i);
    }
    charsToLoad.insert(charsToLoad.end(), {0x2022, 0x25B6, 0x25BC, 0x2610,
                                           0x2611, 0x25CB, 0x25CF});
  } else {
    for (uint32_t i = 32; i < 127; ++i) {
      charsToLoad.push_back(i);
    }
    for (uint32_t i = 0xA0; i <= 0xFF; ++i) {
      charsToLoad.push_back(i);
    }
    charsToLoad.insert(charsToLoad.end(), {0x2013, 0x2014, 0x2018, 0x2019,
                                           0x201C, 0x201D, 0x2026});
  }

  for (uint32_t c : charsToLoad) {
    if (FT_Load_Char(face, c, FT_LOAD_RENDER) != 0) {
      continue;
    }

    if (face->glyph->bitmap.width == 0 || face->glyph->bitmap.rows == 0) {
      Character character = {
          0, glm::ivec2(0, 0),
          glm::ivec2(face->glyph->bitmap_left, face->glyph->bitmap_top),
          static_cast<GLuint>(face->glyph->advance.x)};
      fontInfo.characters.insert({c, character});
      continue;
    }

    GLuint texture;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);

    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, face->glyph->bitmap.width,
                 face->glyph->bitmap.rows, 0, GL_RED, GL_UNSIGNED_BYTE,
                 face->glyph->bitmap.buffer);

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

    Character character = {
        texture,
        glm::ivec2(face->glyph->bitmap.width, face->glyph->bitmap.rows),
        glm::ivec2(face->glyph->bitmap_left, face->glyph->bitmap_top),
        static_cast<GLuint>(face->glyph->advance.x)};

    fontInfo.characters.insert({c, character});
    CheckGLError("Loading character " + std::to_string(c));
  }

  glBindTexture(GL_TEXTURE_2D, 0);
  FT_Done_Face(face);
  FT_Done_FreeType(ft);

  fontInfo.isLoaded = true;
  return true;
}

void TextRenderer::RenderText(const std::string &fontName,
                              const glm::mat4 &projection,
                              const std::string &text, GLfloat x, GLfloat y,
                              GLfloat scale, const glm::vec4 &color) {
  auto it = m_fonts.find(fontName);
  if (it == m_fonts.end() || !it->second.isLoaded) {
    it = m_fonts.find("DefaultMono");
    if (it == m_fonts.end() || !it->second.isLoaded) {
      return;
    }
  }

  RenderTextInternal(it->second, projection, text, x, y, scale, color);
}

void TextRenderer::RenderIcon(const glm::mat4 &projection,
                              const std::string &iconCode, GLfloat x, GLfloat y,
                              GLfloat scale, const glm::vec4 &color) {
  auto it = m_fonts.find("FontAwesome");
  if (it == m_fonts.end() || !it->second.isLoaded) {
    return;
  }

  RenderTextInternal(it->second, projection, iconCode, x, y, scale, color);
}

void TextRenderer::RenderTextInternal(const FontInfo &font,
                                      const glm::mat4 &projection,
                                      const std::string &text, GLfloat x,
                                      GLfloat y, GLfloat scale,
                                      const glm::vec4 &color) {
  if (!m_isInitialized) {
    return;
  }

  m_shader->Use();
  m_shader->SetVec4("textColor", color);
  m_shader->SetMat4("projection", projection);
  m_shader->SetInt("text", 0);

  glActiveTexture(GL_TEXTURE0);
  glBindVertexArray(m_VAO);

  std::string::const_iterator it = text.begin();
  while (it != text.end()) {
    uint32_t charCode = DecodeUTF8(it, text.end());

    auto char_it = font.characters.find(charCode);
    if (char_it == font.characters.end()) {
      char_it = font.characters.find('?');
      if (char_it == font.characters.end()) {
        continue;
      }
    }

    const Character &ch = char_it->second;

    if (ch.TextureID != 0) {
      GLfloat xpos = x + (ch.Bearing.x * scale);
      GLfloat ypos = y - ((ch.Size.y - ch.Bearing.y) * scale);
      GLfloat w = ch.Size.x * scale;
      GLfloat h = ch.Size.y * scale;

      float vertices[6][4] = {
          {xpos, ypos + h, 0.0f, 0.0f}, {xpos, ypos, 0.0f, 1.0f},
          {xpos + w, ypos, 1.0f, 1.0f}, {xpos, ypos + h, 0.0f, 0.0f},
          {xpos + w, ypos, 1.0f, 1.0f}, {xpos + w, ypos + h, 1.0f, 0.0f}};

      glBindTexture(GL_TEXTURE_2D, ch.TextureID);
      glBindBuffer(GL_ARRAY_BUFFER, m_VBO);
      glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(vertices), vertices);
      glDrawArrays(GL_TRIANGLES, 0, 6);
    }

    x += (ch.Advance >> 6) * scale;
  }

  glBindVertexArray(0);
  glBindTexture(GL_TEXTURE_2D, 0);
}

glm::vec2 TextRenderer::MeasureText(const std::string &fontName,
                                    const std::string &text,
                                    float scale) const {
  auto it = m_fonts.find(fontName);
  if (it == m_fonts.end() || !it->second.isLoaded) {
    return {0, 0};
  }

  float totalWidth = 0;
  float maxHeight = 0;

  std::string::const_iterator str_it = text.begin();
  while (str_it != text.end()) {
    uint32_t charCode = DecodeUTF8(str_it, text.end());
    auto char_it = it->second.characters.find(charCode);
    if (char_it != it->second.characters.end()) {
      const Character &ch = char_it->second;
      totalWidth += (ch.Advance >> 6) * scale;
      maxHeight = std::max(ch.Size.y * scale, maxHeight);
    }
  }

  return {totalWidth, maxHeight};
}

glm::vec2 TextRenderer::MeasureIcon(const std::string &iconCode,
                                    float scale) const {
  return MeasureText("FontAwesome", iconCode, scale);
}

uint32_t TextRenderer::DecodeUTF8(std::string::const_iterator &it,
                                  const std::string::const_iterator &end) {
  if (it == end) {
    return '?';
  }

  unsigned char c1 = *it++;

  if (c1 < 0x80) {
    return c1;
  }
  if (c1 < 0xE0) {
    if (it == end) {
      return '?';
    }
    unsigned char c2 = *it++;
    return ((c1 & 0x1F) << 6) | (c2 & 0x3F);
  }
  if (c1 < 0xF0) {
    if (it == end) {
      return '?';
    }
    unsigned char c2 = *it++;
    if (it == end) {
      return '?';
    }
    unsigned char c3 = *it++;
    return ((c1 & 0x0F) << 12) | ((c2 & 0x3F) << 6) | (c3 & 0x3F);
  }
  if (it == end) {
    return '?';
  }
  unsigned char c2 = *it++;
  if (it == end) {
    return '?';
  }
  unsigned char c3 = *it++;
  if (it == end) {
    return '?';
  }
  unsigned char c4 = *it++;
  return ((c1 & 0x07) << 18) | ((c2 & 0x3F) << 12) | ((c3 & 0x3F) << 6) |
         (c4 & 0x3F);
}

void TextRenderer::CheckGLError(const std::string &operation) {
  GLenum error = glGetError();
  if (error != GL_NO_ERROR) {
    std::cerr << "OpenGL Error after " << operation << ": 0x" << std::hex
              << error << std::dec << std::endl;
  }
}

bool TextRenderer::HasFont(const std::string &fontName) const {
  auto it = m_fonts.find(fontName);
  return it != m_fonts.end() && it->second.isLoaded;
}

std::vector<std::string> TextRenderer::GetAvailableFonts() const {
  std::vector<std::string> fontNames;
  for (const auto &[name, font] : m_fonts) {
    if (font.isLoaded) {
      fontNames.push_back(name);
    }
  }
  return fontNames;
}

void TextRenderer::Shutdown() {
  for (auto &[fontName, font] : m_fonts) {
    for (auto &[charCode, character] : font.characters) {
      if (character.TextureID != 0) {
        glDeleteTextures(1, &character.TextureID);
      }
    }
  }
  m_fonts.clear();

  if (m_VAO != 0) {
    glDeleteVertexArrays(1, &m_VAO);
    m_VAO = 0;
  }
  if (m_VBO != 0) {
    glDeleteBuffers(1, &m_VBO);
    m_VBO = 0;
  }

  m_shader.reset();
  m_isInitialized = false;
}