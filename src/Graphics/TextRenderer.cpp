#include "TextRenderer.h"
#include "Paths.h"
#include "Shader.h"
#include <SDL3/SDL_log.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include <algorithm>
#include <fstream>
#include <stdexcept>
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
    // Average four subpixels. Each tap covers half a pixel at its mip level.
    vec2 dx = dFdx(TexCoords) * 0.25;
    vec2 dy = dFdy(TexCoords) * 0.25;
    float coverage = texture(text, TexCoords - dx - dy, -1.0).r
                   + texture(text, TexCoords + dx - dy, -1.0).r
                   + texture(text, TexCoords - dx + dy, -1.0).r
                   + texture(text, TexCoords + dx + dy, -1.0).r;
    color = vec4(textColor.rgb, textColor.a * coverage * 0.25);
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
    throw std::runtime_error("Failed to load text shader");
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
  auto &family = m_fontFamilies[fontFamilyName];
  if (family.styles.contains(weight)) {
    return true; // Already loaded
  }

  family.name = fontFamilyName;
  family.type = type;

  FontStyleData styleData;
  // FreeType's narrow filename API cannot open every Windows install path.
  // Keep the bytes alive for FreeType when building the atlas.
  std::ifstream file(Paths::Asset(fontPath.c_str()),
                     std::ios::binary | std::ios::ate);
  if (!file || file.tellg() <= 0)
    return false;
  styleData.bytes.resize(static_cast<size_t>(file.tellg()));
  file.seekg(0);
  if (!file.read(reinterpret_cast<char *>(styleData.bytes.data()),
                 static_cast<std::streamsize>(styleData.bytes.size())))
    return false;
  styleData.defaultSize = fontSize;
  family.styles[weight] = std::move(styleData);

  m_atlasNeedsRebuild = true;
  return true;
}

std::pair<uint32_t, uint32_t> TextRenderer::GetCharacterRange(FontType type) {
  return (type == FontType::ICON) ? std::make_pair(0xf000u, 0xf8ffu)
                                  : std::make_pair(32u, 126u);
}

bool TextRenderer::BuildAtlasAtScale(FT_Library ft, int width, int maxHeight,
                                     unsigned scale) {
  // Leave one transparent texel on each side even at the smallest mip level.
  constexpr int maxMip = 3;
  constexpr int padding = 1 << maxMip;
  int x = padding;
  int y = padding;
  int rowHeight = 0;
  std::vector<GLubyte> pixels;

  for (auto &[name, family] : m_fontFamilies) {
    // The icon font contains over a thousand glyphs. Keep its atlas cost
    // bounded.
    const auto factor =
        family.type == FontType::ICON ? std::min(scale, 2u) : scale;
    const auto [first, last] = GetCharacterRange(family.type);
    for (auto &[weight, style] : family.styles) {
      FT_Face rawFace;
      if (FT_New_Memory_Face(ft, style.bytes.data(),
                             static_cast<FT_Long>(style.bytes.size()), 0,
                             &rawFace) != 0)
        throw std::runtime_error("Invalid font data for " + name);
      std::unique_ptr<FT_FaceRec, decltype(&FT_Done_Face)> face(rawFace,
                                                                FT_Done_Face);
      if (FT_Set_Pixel_Sizes(face.get(), 0, style.defaultSize * factor) != 0)
        throw std::runtime_error("Cannot size font " + name);

      style.characters.clear();
      for (uint32_t c = first; c <= last; ++c) {
        const auto index = FT_Get_Char_Index(face.get(), c);
        if (!index || FT_Load_Glyph(face.get(), index,
                                    FT_LOAD_RENDER | FT_LOAD_NO_HINTING))
          continue;

        const auto glyph = face->glyph;
        const auto &bitmap = glyph->bitmap;
        const int w = static_cast<int>(bitmap.width);
        const int h = static_cast<int>(bitmap.rows);
        if (w + 2 * padding > width)
          return false;
        if (x + w + padding > width) {
          x = padding;
          y += rowHeight + 2 * padding;
          rowHeight = 0;
        }
        rowHeight = std::max(rowHeight, h);
        const int bottom = y + rowHeight + padding;
        if (bottom > maxHeight)
          return false;

        // Pack each glyph once. Zero-filled gaps prevent neighboring letters
        // leaking into each other when the GPU filters small labels.
        pixels.resize(static_cast<size_t>(width) * bottom);
        for (int row = 0; row < h; ++row)
          std::copy_n(bitmap.buffer + row * bitmap.pitch, w,
                      pixels.data() + (y + row) * width + x);

        auto &ch = style.characters[c];
        ch.Size = {w, h};
        ch.Bearing = {glyph->bitmap_left, glyph->bitmap_top};
        ch.Advance = glyph->advance.x / 64.f;
        ch.AtlasCoords = glm::vec4(x, y, w, h);
        x += w + 2 * padding;
      }
    }
  }

  if (pixels.empty())
    throw std::runtime_error("Empty font atlas");

  const int height = static_cast<int>(pixels.size() / width);
  const glm::vec4 dimensions(width, height, width, height);
  for (auto &[name, family] : m_fontFamilies)
    for (auto &[weight, style] : family.styles)
      for (auto &[codepoint, ch] : style.characters)
        ch.AtlasCoords /= dimensions;

  if (!m_atlasTextureID)
    glGenTextures(1, &m_atlasTextureID);
  glBindTexture(GL_TEXTURE_2D, m_atlasTextureID);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, width, height, 0, GL_RED,
               GL_UNSIGNED_BYTE, pixels.data());
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, maxMip);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER,
                  GL_LINEAR_MIPMAP_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glGenerateMipmap(GL_TEXTURE_2D);
  glBindTexture(GL_TEXTURE_2D, 0);
  return true;
}

void TextRenderer::BuildAtlas() {
  if (!m_atlasNeedsRebuild)
    return;

  FT_Library ft;
  if (FT_Init_FreeType(&ft) != 0)
    throw std::runtime_error("Could not initialize FreeType");
  std::unique_ptr<FT_LibraryRec_, decltype(&FT_Done_FreeType)> library(
      ft, FT_Done_FreeType);

  GLint limit = 0;
  glGetIntegerv(GL_MAX_TEXTURE_SIZE, &limit);
  // Canvas sizes labels by cap height in framebuffer pixels. Increasing the
  // raster resolution here improves detail without enlarging the UI.
  for (unsigned scale : {4u, 2u, 1u}) {
    if (BuildAtlasAtScale(ft, std::min(limit, 4096), limit, scale)) {
      m_atlasNeedsRebuild = false;
      return;
    }
  }
  throw std::runtime_error("Font atlas exceeds the GPU texture limit");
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
    currentX += ch.Advance * scale;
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

void TextRenderer::RenderCenteredIcon(const glm::mat4 &projection,
                                      const std::string &icon, glm::vec2 center,
                                      float size, const glm::vec4 &color) {
  if (m_atlasNeedsRebuild)
    BuildAtlas();
  auto family = m_fontFamilies.find("FontAwesome");
  if (family == m_fontFamilies.end() || icon.empty())
    return;
  const auto &glyphs = family->second.styles.at(FontWeight::REGULAR).characters;
  auto it = icon.begin();
  auto glyph = glyphs.find(DecodeUTF8(it, icon.end()));
  if (glyph == glyphs.end())
    return;

  // Icon bearings differ considerably (e.g. plus and minus). Center the ink.
  const auto &ch = glyph->second;
  float scale = size / std::max({1, ch.Size.x, ch.Size.y});
  const auto offset =
      glm::vec2(ch.Bearing) + glm::vec2(.5f, -.5f) * glm::vec2(ch.Size);
  const auto origin = glm::round(center - scale * offset);
  RenderText("FontAwesome", projection, icon, origin.x, origin.y, scale, color);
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
      totalWidth += ch.Advance * scale;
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
    SDL_Log("OpenGL error after %s: 0x%X", operation.c_str(), error);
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
