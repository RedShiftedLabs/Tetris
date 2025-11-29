#include "TextRenderer.h"
#include "Shader.h"
#include <ft2build.h>
#include FT_FREETYPE_H
#include <algorithm>
#include <filesystem>
#include <iostream>
#include <vector>

static const char *textVertexShaderSrc = R"(
#version 330 core
layout (location = 0) in vec4 vertex;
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

TextRenderer::TextRenderer() {}

TextRenderer::~TextRenderer() { Shutdown(); }

void TextRenderer::Initialize() {
  if (m_isInitialized) {
    return;
  }

  m_shader = std::make_unique<Shader>();
  if (!m_shader->LoadFromSource(textVertexShaderSrc, textFragmentShaderSrc)) {
    std::cerr << "ERROR::TEXTRENDERER: Failed to load text shader" << std::endl;
    return;
  }

  glGenVertexArrays(1, &m_VAO);
  glGenBuffers(1, &m_VBO);
  glBindVertexArray(m_VAO);
  glBindBuffer(GL_ARRAY_BUFFER, m_VBO);
  glBufferData(GL_ARRAY_BUFFER, sizeof(GLfloat) * 6 * 4 * 1024, nullptr,
               GL_DYNAMIC_DRAW);
  glEnableVertexAttribArray(0);
  glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 4 * sizeof(GLfloat), nullptr);
  glBindBuffer(GL_ARRAY_BUFFER, 0);
  glBindVertexArray(0);
  m_isInitialized = true;
}

bool TextRenderer::LoadFont(const std::string &fontFamilyName,
                            FontWeight weight, const std::string &fontPath,
                            FontType type, GLuint fontSize) {
  if (!m_isInitialized) {
    Initialize();
  }
  if (!std::filesystem::exists(fontPath)) {
    std::cerr << "Font file not found: " << fontPath << std::endl;
    return false;
  }

  auto &family = m_fontFamilies[fontFamilyName];
  if (family.styles.contains(weight)) {
    return true; // Already loaded
  }

  family.name = fontFamilyName;
  family.type = type;

  FontStyleData styleData;
  styleData.path = fontPath;
  styleData.defaultSize = fontSize;
  family.styles[weight] = std::move(styleData);

  m_atlasNeedsRebuild = true;
  return true;
}

std::pair<uint32_t, uint32_t> TextRenderer::GetCharacterRange(FontType type) {
  return (type == FontType::ICON) ? std::make_pair(0xf000u, 0xf8ffu)
                                  : std::make_pair(32u, 126u);
}

void TextRenderer::UpdateAtlasLayout(int glyphWidth, int glyphHeight,
                                     int atlasWidth, int &currentX,
                                     int &currentY, int &maxRowHeight) {
  if (currentX + glyphWidth + 1 > atlasWidth) {
    currentX = 0;
    currentY += maxRowHeight + 1;
    maxRowHeight = 0;
  }
  currentX += glyphWidth + 1;
  maxRowHeight = std::max(maxRowHeight, glyphHeight);
}

int TextRenderer::CalculateAtlasHeight(FT_Library ft, int atlasWidth) {
  int currentX = 0;
  int currentY = 0;
  int maxRowHeight = 0;

  for (auto &[familyName, familyInfo] : m_fontFamilies) {
    for (auto &[weight, styleInfo] : familyInfo.styles) {
      FT_Face face;
      if (FT_New_Face(ft, styleInfo.path.c_str(), 0, &face) != 0) {
        continue;
      }
      FT_Set_Pixel_Sizes(face, 0, styleInfo.defaultSize);

      const auto [startChar, endChar] = GetCharacterRange(familyInfo.type);
      for (uint32_t c = startChar; c <= endChar; ++c) {
        if (FT_Load_Char(face, c, FT_LOAD_RENDER) != 0) {
          continue;
        }
        const int glyphWidth = static_cast<int>(face->glyph->bitmap.width);
        const int glyphHeight = static_cast<int>(face->glyph->bitmap.rows);
        UpdateAtlasLayout(glyphWidth, glyphHeight, atlasWidth, currentX,
                          currentY, maxRowHeight);
      }
      FT_Done_Face(face);
    }
  }
  return currentY + maxRowHeight;
}

void TextRenderer::CreateAtlasTexture(int atlasWidth, int atlasHeight) {
  if (m_atlasTextureID != 0) {
    glDeleteTextures(1, &m_atlasTextureID);
  }

  glGenTextures(1, &m_atlasTextureID);
  glBindTexture(GL_TEXTURE_2D, m_atlasTextureID);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, atlasWidth, atlasHeight, 0, GL_RED,
               GL_UNSIGNED_BYTE, nullptr);

  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
}

void TextRenderer::PopulateAtlasData(FT_Library ft, int atlasWidth,
                                     float invAtlasWidth,
                                     float invAtlasHeight) {
  int currentX = 0;
  int currentY = 0;
  int maxRowHeight = 0;

  for (auto &[familyName, familyInfo] : m_fontFamilies) {
    for (auto &[weight, styleInfo] : familyInfo.styles) {
      FT_Face face;
      if (FT_New_Face(ft, styleInfo.path.c_str(), 0, &face) != 0) {
        continue;
      }
      FT_Set_Pixel_Sizes(face, 0, styleInfo.defaultSize);
      styleInfo.characters.clear();

      const auto [startChar, endChar] = GetCharacterRange(familyInfo.type);
      for (uint32_t c = startChar; c <= endChar; ++c) {
        if (FT_Load_Char(face, c, FT_LOAD_RENDER) != 0) {
          continue;
        }

        const int glyphWidth = static_cast<int>(face->glyph->bitmap.width);
        const int glyphHeight = static_cast<int>(face->glyph->bitmap.rows);

        if (currentX + glyphWidth + 1 > atlasWidth) {
          currentX = 0;
          currentY += maxRowHeight + 1;
          maxRowHeight = 0;
        }

        if (glyphWidth > 0 && glyphHeight > 0) {
          glTexSubImage2D(GL_TEXTURE_2D, 0, currentX, currentY, glyphWidth,
                          glyphHeight, GL_RED, GL_UNSIGNED_BYTE,
                          face->glyph->bitmap.buffer);
        }

        Character character;
        character.Size = {glyphWidth, glyphHeight};
        character.Bearing = {face->glyph->bitmap_left, face->glyph->bitmap_top};
        character.Advance = static_cast<GLuint>(face->glyph->advance.x);
        character.AtlasCoords = {
            currentX * invAtlasWidth, currentY * invAtlasHeight,
            glyphWidth * invAtlasWidth, glyphHeight * invAtlasHeight};
        styleInfo.characters[c] = character;

        currentX += glyphWidth + 1;
        maxRowHeight = std::max(maxRowHeight, glyphHeight);
      }
      FT_Done_Face(face);
    }
  }
}

void TextRenderer::BuildAtlas() {
  if (!m_atlasNeedsRebuild) {
    return;
  }

  FT_Library ft;
  if (FT_Init_FreeType(&ft) != 0) {
    std::cerr << "ERROR::FREETYPE: Could not init FreeType Library" << std::endl;
    return;
  }

  constexpr int atlasWidth = 1024;
  const int atlasHeight = CalculateAtlasHeight(ft, atlasWidth);

  CreateAtlasTexture(atlasWidth, atlasHeight);

  const float invAtlasWidth = 1.0f / atlasWidth;
  const float invAtlasHeight = 1.0f / atlasHeight;

  PopulateAtlasData(ft, atlasWidth, invAtlasWidth, invAtlasHeight);

  FT_Done_FreeType(ft);
  m_atlasNeedsRebuild = false;
  std::cout << "Font atlas rebuilt successfully." << std::endl;
}

void TextRenderer::RenderText(const std::string &fontFamilyName,
                              const glm::mat4 &projection,
                              const std::string &text, GLfloat x, GLfloat y,
                              GLfloat scale, const glm::vec4 &color,
                              FontWeight weight) {
  if (m_atlasNeedsRebuild) {
    BuildAtlas();
  }
  if (m_atlasTextureID == 0 || text.empty()) {
    return;
  }

  auto familyIt = m_fontFamilies.find(fontFamilyName);
  if (familyIt == m_fontFamilies.end()) {
    familyIt = m_fontFamilies.find("Default");
    if (familyIt == m_fontFamilies.end()) {
      return;
    }
  }

  auto &family = familyIt->second;
  auto styleIt = family.styles.find(weight);
  // Fallback to regular weight if requested weight is not found
  if (styleIt == family.styles.end()) {
    styleIt = family.styles.find(FontWeight::REGULAR);
    if (styleIt == family.styles.end()) {
      return;
    }
  }

  const auto &characters = styleIt->second.characters;
  if (characters.empty()) {
    return;
  }

  m_shader->Use();
  m_shader->SetVec4("textColor", color);
  m_shader->SetMat4("projection", projection);
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, m_atlasTextureID);
  glBindVertexArray(m_VAO);

  std::vector<GLfloat> vertices;
  vertices.reserve(text.length() * 24);
  GLfloat currentX = x;

  std::string::const_iterator text_it = text.begin();
  while (text_it != text.end()) {
    const uint32_t charCode = DecodeUTF8(text_it, text.end());
    const auto char_it = characters.find(charCode);
    if (char_it == characters.end()) {
      continue;
    }

    const Character &ch = char_it->second;
    const GLfloat xpos = currentX + (ch.Bearing.x * scale);
    const GLfloat ypos = y - ((ch.Size.y - ch.Bearing.y) * scale);
    const GLfloat w = ch.Size.x * scale;
    const GLfloat h = ch.Size.y * scale;

    const GLfloat u0 = ch.AtlasCoords.x;
    const GLfloat v0 = ch.AtlasCoords.y;
    const GLfloat u1 = ch.AtlasCoords.x + ch.AtlasCoords.z;
    const GLfloat v1 = ch.AtlasCoords.y + ch.AtlasCoords.w;

    const GLfloat quad[] = {xpos, ypos + h, u0,       v0,       xpos,     ypos,
                            u0,   v1,       xpos + w, ypos,     u1,       v1,
                            xpos, ypos + h, u0,       v0,       xpos + w, ypos,
                            u1,   v1,       xpos + w, ypos + h, u1,       v0};

    vertices.insert(vertices.end(), std::begin(quad), std::end(quad));
    currentX += (ch.Advance >> 6) * scale;
  }

  if (!vertices.empty()) {
    const GLsizeiptr bufferSize = sizeof(GLfloat) * vertices.size();
    glBindBuffer(GL_ARRAY_BUFFER, m_VBO);
    if (bufferSize > static_cast<GLsizeiptr>(sizeof(GLfloat) * 6 * 4 * 1024)) {
      glBufferData(GL_ARRAY_BUFFER, bufferSize, vertices.data(),
                   GL_DYNAMIC_DRAW);
    } else {
      glBufferSubData(GL_ARRAY_BUFFER, 0, bufferSize, vertices.data());
    }
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(vertices.size() / 4));
  }

  glBindVertexArray(0);
  glBindTexture(GL_TEXTURE_2D, 0);
}

void TextRenderer::RenderIcon(const glm::mat4 &projection,
                              const std::string &iconCode, GLfloat x, GLfloat y,
                              GLfloat scale, const glm::vec4 &color) {
  RenderText("FontAwesome", projection, iconCode, x, y, scale, color);
}

glm::vec2 TextRenderer::MeasureText(const std::string &fontFamilyName,
                                    const std::string &text, float scale,
                                    FontWeight weight) const {
  const auto familyIt = m_fontFamilies.find(fontFamilyName);
  if (familyIt == m_fontFamilies.end() || text.empty()) {
    return {0, 0};
  }

  const auto &family = familyIt->second;
  auto styleIt = family.styles.find(weight);
  if (styleIt == family.styles.end()) {
    styleIt = family.styles.find(FontWeight::REGULAR);
    if (styleIt == family.styles.end()) {
      return {0, 0};
    }
  }

  const auto &characters = styleIt->second.characters;

  float totalWidth = 0;
  float maxHeight = 0;

  std::string::const_iterator str_it = text.begin();
  while (str_it != text.end()) {
    const uint32_t charCode = DecodeUTF8(str_it, text.end());
    const auto char_it = characters.find(charCode);
    if (char_it != characters.end()) {
      const Character &ch = char_it->second;
      totalWidth += (ch.Advance >> 6) * scale;
      maxHeight = std::max(static_cast<float>(ch.Size.y) * scale, maxHeight);
    }
  }

  return {totalWidth, maxHeight};
}

uint32_t TextRenderer::DecodeUTF8(std::string::const_iterator &it,
                                  const std::string::const_iterator &end) {
  if (it == end) {
    return '?';
  }
  const unsigned char c1 = static_cast<unsigned char>(*it++);
  if (c1 < 0x80) {
    return c1;
  }
  if (c1 < 0xE0) {
    if (it == end) {
      return '?';
    }
    const unsigned char c2 = static_cast<unsigned char>(*it++);
    return ((c1 & 0x1F) << 6) | (c2 & 0x3F);
  }
  if (c1 < 0xF0) {
    if (it == end) {
      return '?';
    }
    const unsigned char c2 = static_cast<unsigned char>(*it++);
    if (it == end) {
      return '?';
    }
    const unsigned char c3 = static_cast<unsigned char>(*it++);
    return ((c1 & 0x0F) << 12) | ((c2 & 0x3F) << 6) | (c3 & 0x3F);
  }
  return '?';
}

void TextRenderer::CheckGLError(const std::string &operation) {
  const GLenum error = glGetError();
  if (error != GL_NO_ERROR) {
    std::cerr << "OpenGL Error after " << operation << " : 0x" << std::hex << error << std::dec << " (dec: " << error << ")" << std::endl;
  }
}

bool TextRenderer::HasFont(const std::string &fontFamilyName) const {
  return m_fontFamilies.contains(fontFamilyName);
}

void TextRenderer::Shutdown() {
  m_fontFamilies.clear();

  if (m_atlasTextureID != 0) {
    glDeleteTextures(1, &m_atlasTextureID);
    m_atlasTextureID = 0;
  }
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