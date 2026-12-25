#pragma once

#include <ft2build.h>
#include FT_FREETYPE_H
#include "Renderer.h"
#include <cstdint>
#include <glm/glm.hpp>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

struct Character {
  glm::ivec2 Size{0, 0};
  glm::ivec2 Bearing{0, 0};
  float Advance = 0;
  glm::vec4 AtlasCoords{0.0f, 0.0f, 0.0f, 0.0f};
};

enum class FontType { REGULAR, ICON };
enum class FontWeight { REGULAR, BOLD };

struct FontStyleData {
  std::vector<FT_Byte> bytes;
  uint32_t defaultSize = 0;
  std::map<uint32_t, Character> characters;
};

struct FontFamilyInfo {
  std::string name;
  FontType type = FontType::REGULAR;
  std::map<FontWeight, FontStyleData> styles;
};

class TextRenderer {
public:
  TextRenderer() = default;
  ~TextRenderer();
  TextRenderer(const TextRenderer &) = delete;
  TextRenderer &operator=(const TextRenderer &) = delete;

  void Initialize(Renderer *renderer);
  bool LoadFont(const std::string &fontFamilyName, FontWeight weight,
                const std::string &fontPath, FontType type, uint32_t fontSize);
  void BuildAtlas();

  void RenderText(const std::string &fontFamilyName,
                  const glm::mat4 &projection, const std::string &text,
                  float x, float y, float scale, const glm::vec4 &color,
                  FontWeight weight = FontWeight::REGULAR);

  void RenderCenteredIcon(const glm::mat4 &projection, const std::string &icon,
                          glm::vec2 center, float size, const glm::vec4 &color);

  [[nodiscard]] glm::vec2 MeasureText(const std::string &fontFamilyName,
                                      const std::string &text, float scale,
                                      FontWeight weight = FontWeight::REGULAR) const;

  [[nodiscard]] bool HasFont(const std::string &fontFamilyName) const;

private:
  Renderer *m_renderer = nullptr;
  std::unordered_map<std::string, FontFamilyInfo> m_fontFamilies;
  std::vector<Renderer::SpriteQuad> m_scratchQuads;
  bool m_isInitialized = false;
  bool m_atlasBuilt = false;
  bool m_atlasNeedsRebuild = false;

  void Shutdown();
  static std::pair<uint32_t, uint32_t> GetCharacterRange(FontType type);
  bool BuildAtlasAtScale(FT_Library ft, int width, int maxHeight,
                         unsigned scale);
  static uint32_t DecodeUTF8(std::string::const_iterator &it,
                             const std::string::const_iterator &end);
};
