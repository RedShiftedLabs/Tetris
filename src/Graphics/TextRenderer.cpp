#include "TextRenderer.h"
#include "Paths.h"
#include <SDL3/SDL_log.h>
#include <algorithm>
#include <fstream>
#include <stdexcept>

TextRenderer::~TextRenderer() { Shutdown(); }

void TextRenderer::Initialize(Renderer *renderer) {
  if (m_isInitialized) {
    return;
  }
  if (renderer == nullptr) {
    throw std::runtime_error("TextRenderer requires a valid Renderer");
  }
  m_renderer = renderer;
  m_isInitialized = true;
}

bool TextRenderer::LoadFont(const std::string &fontFamilyName,
                            FontWeight weight, const std::string &fontPath,
                            FontType type, uint32_t fontSize) {
  if (!m_isInitialized) {
    throw std::runtime_error("TextRenderer not initialized");
  }
  auto &family = m_fontFamilies[fontFamilyName];
  if (family.styles.contains(weight)) {
    return true;
  }

  family.name = fontFamilyName;
  family.type = type;

  FontStyleData styleData;
  std::ifstream file(Paths::Asset(fontPath.c_str()),
                     std::ios::binary | std::ios::ate);
  if (!file || file.tellg() <= 0) {
    return false;
  }
  styleData.bytes.resize(static_cast<size_t>(file.tellg()));
  file.seekg(0);
  if (!file.read(reinterpret_cast<char *>(styleData.bytes.data()),
                 static_cast<std::streamsize>(styleData.bytes.size()))) {
    return false;
  }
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
  constexpr int maxMip = 3;
  constexpr int padding = 1 << maxMip;
  int x = padding;
  int y = padding;
  int rowHeight = 0;
  std::vector<uint8_t> pixels;

  for (auto &[name, family] : m_fontFamilies) {
    const auto factor =
        family.type == FontType::ICON ? std::min(scale, 2u) : scale;
    const auto [first, last] = GetCharacterRange(family.type);
    for (auto &[weight, style] : family.styles) {
      FT_Face rawFace;
      if (FT_New_Memory_Face(ft, style.bytes.data(),
                             static_cast<FT_Long>(style.bytes.size()), 0,
                             &rawFace) != 0) {
        throw std::runtime_error("Invalid font data for " + name);
      }
      std::unique_ptr<FT_FaceRec, decltype(&FT_Done_Face)> face(rawFace,
                                                                FT_Done_Face);
      if (FT_Set_Pixel_Sizes(face.get(), 0, style.defaultSize * factor) != 0) {
        throw std::runtime_error("Cannot size font " + name);
      }

      style.characters.clear();
      for (uint32_t c = first; c <= last; ++c) {
        const auto index = FT_Get_Char_Index(face.get(), c);
        if (!index || FT_Load_Glyph(face.get(), index,
                                    FT_LOAD_RENDER | FT_LOAD_NO_HINTING)) {
          continue;
        }

        const auto glyph = face->glyph;
        const auto &bitmap = glyph->bitmap;
        const int w = static_cast<int>(bitmap.width);
        const int h = static_cast<int>(bitmap.rows);
        if (w + 2 * padding > width) {
          return false;
        }
        if (x + w + padding > width) {
          x = padding;
          y += rowHeight + 2 * padding;
          rowHeight = 0;
        }
        rowHeight = std::max(rowHeight, h);
        const int bottom = y + rowHeight + padding;
        if (bottom > maxHeight) {
          return false;
        }

        pixels.resize(static_cast<size_t>(width) * bottom);
        for (int row = 0; row < h; ++row) {
          std::copy_n(bitmap.buffer + row * bitmap.pitch, w,
                      pixels.data() + (y + row) * width + x);
        }

        auto &ch = style.characters[c];
        ch.Size = {w, h};
        ch.Bearing = {glyph->bitmap_left, glyph->bitmap_top};
        ch.Advance = static_cast<float>(glyph->advance.x) / 64.f;
        ch.AtlasCoords = glm::vec4(x, y, w, h);
        x += w + 2 * padding;
      }
    }
  }

  if (pixels.empty()) {
    throw std::runtime_error("Empty font atlas");
  }

  const int height = static_cast<int>(pixels.size() / width);
  const glm::vec4 dimensions(width, height, width, height);
  for (auto &[name, family] : m_fontFamilies) {
    for (auto &[weight, style] : family.styles) {
      for (auto &[codepoint, ch] : style.characters) {
        ch.AtlasCoords /= dimensions;
      }
    }
  }

  if (!m_renderer->UploadFontAtlas(width, height, maxMip + 1, pixels.data())) {
    return false;
  }
  m_atlasBuilt = true;
  return true;
}

void TextRenderer::BuildAtlas() {
  if (!m_atlasNeedsRebuild) {
    return;
  }

  FT_Library ft;
  if (FT_Init_FreeType(&ft) != 0) {
    throw std::runtime_error("Could not initialize FreeType");
  }
  std::unique_ptr<FT_LibraryRec_, decltype(&FT_Done_FreeType)> library(
      ft, FT_Done_FreeType);

  constexpr int maxDim = 4096;
  for (unsigned scale : {4u, 2u, 1u}) {
    if (BuildAtlasAtScale(ft, maxDim, maxDim, scale)) {
      m_atlasNeedsRebuild = false;
      return;
    }
  }
  throw std::runtime_error("Font atlas exceeds the GPU texture limit");
}

void TextRenderer::RenderText(const std::string &fontFamilyName,
                              const glm::mat4 &projection,
                              const std::string &text, float x, float y,
                              float scale, const glm::vec4 &color,
                              FontWeight weight) {
  if (m_atlasNeedsRebuild) {
    BuildAtlas();
  }
  if (!m_atlasBuilt || text.empty() || m_renderer == nullptr) {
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

  m_scratchQuads.clear();
  m_scratchQuads.reserve(text.size());
  float currentX = x;

  std::string::const_iterator textIt = text.begin();
  while (textIt != text.end()) {
    const uint32_t charCode = DecodeUTF8(textIt, text.end());
    const auto charIt = characters.find(charCode);
    if (charIt == characters.end()) {
      continue;
    }

    const Character &ch = charIt->second;
    const float xpos = currentX + (static_cast<float>(ch.Bearing.x) * scale);
    const float ypos =
        y - (static_cast<float>(ch.Size.y - ch.Bearing.y) * scale);
    const float w = static_cast<float>(ch.Size.x) * scale;
    const float h = static_cast<float>(ch.Size.y) * scale;

    const float u0 = ch.AtlasCoords.x;
    const float v0 = ch.AtlasCoords.y;
    const float u1 = ch.AtlasCoords.x + ch.AtlasCoords.z;
    const float v1 = ch.AtlasCoords.y + ch.AtlasCoords.w;

    Renderer::SpriteQuad quad{};
    quad.v[0] = {{xpos, ypos + h}, {u0, v0}, color, 0.0f};
    quad.v[1] = {{xpos, ypos}, {u0, v1}, color, 0.0f};
    quad.v[2] = {{xpos + w, ypos}, {u1, v1}, color, 0.0f};
    quad.v[3] = {{xpos + w, ypos + h}, {u1, v0}, color, 0.0f};
    m_scratchQuads.push_back(quad);
    currentX += ch.Advance * scale;
  }

  if (!m_scratchQuads.empty()) {
    m_renderer->DrawTextQuads(projection, color, m_scratchQuads.data(),
                              m_scratchQuads.size());
  }
}

void TextRenderer::RenderCenteredIcon(const glm::mat4 &projection,
                                      const std::string &icon, glm::vec2 center,
                                      float size, const glm::vec4 &color) {
  if (m_atlasNeedsRebuild) {
    BuildAtlas();
  }
  auto family = m_fontFamilies.find("FontAwesome");
  if (family == m_fontFamilies.end() || icon.empty()) {
    return;
  }
  const auto &glyphs = family->second.styles.at(FontWeight::REGULAR).characters;
  auto it = icon.begin();
  auto glyph = glyphs.find(DecodeUTF8(it, icon.end()));
  if (glyph == glyphs.end()) {
    return;
  }

  const auto &ch = glyph->second;
  float scale =
      size / static_cast<float>(std::max({1, ch.Size.x, ch.Size.y}));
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

  std::string::const_iterator strIt = text.begin();
  while (strIt != text.end()) {
    const uint32_t charCode = DecodeUTF8(strIt, text.end());
    const auto charIt = characters.find(charCode);
    if (charIt != characters.end()) {
      const Character &ch = charIt->second;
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

bool TextRenderer::HasFont(const std::string &fontFamilyName) const {
  return m_fontFamilies.contains(fontFamilyName);
}

void TextRenderer::Shutdown() {
  m_fontFamilies.clear();
  m_scratchQuads.clear();
  m_renderer = nullptr;
  m_isInitialized = false;
  m_atlasBuilt = false;
  m_atlasNeedsRebuild = false;
}
