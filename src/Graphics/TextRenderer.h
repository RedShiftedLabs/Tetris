#pragma once

#include <ft2build.h>
#include FT_FREETYPE_H
#include "glm/fwd.hpp"
#include <glad/glad.h>
#include <glm/glm.hpp>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

class Shader;

struct Character {
  glm::ivec2 Size{0, 0};
  glm::ivec2 Bearing{0, 0};
  GLuint Advance = 0;
  glm::vec4 AtlasCoords{0.0f, 0.0f, 0.0f, 0.0f};
};

enum class FontType { REGULAR, ICON };
enum class FontWeight { REGULAR, BOLD };

// Holds data for a specific font style (e.g., a single .ttf file)
struct FontStyleData {
  std::vector<FT_Byte> bytes;
  GLuint defaultSize;
  std::map<uint32_t, Character> characters;
};

// Represents a font family that can contain multiple weights/styles
struct FontFamilyInfo {
  std::string name;
  FontType type;
  std::map<FontWeight, FontStyleData> styles;
};

class TextRenderer {
public:
  TextRenderer();
  ~TextRenderer();
  TextRenderer(const TextRenderer &) = delete;
  TextRenderer &operator=(const TextRenderer &) = delete;

  void Initialize();
  bool LoadFont(const std::string &fontFamilyName, FontWeight weight,
                const std::string &fontPath, FontType type, GLuint fontSize);
  void BuildAtlas();

  void RenderText(const std::string &fontFamilyName,
                  const glm::mat4 &projection, const std::string &text,
                  GLfloat x, GLfloat y, GLfloat scale, const glm::vec4 &color,
                  FontWeight weight = FontWeight::REGULAR);

  void RenderCenteredIcon(const glm::mat4 &projection, const std::string &icon,
                          glm::vec2 center, float size, const glm::vec4 &color);

  glm::vec2 MeasureText(const std::string &fontFamilyName,
                        const std::string &text, float scale,
                        FontWeight weight = FontWeight::REGULAR) const;

  bool HasFont(const std::string &fontFamilyName) const;

private:
  std::unordered_map<std::string, FontFamilyInfo> m_fontFamilies;
  std::unique_ptr<Shader> m_shader;
  GLuint m_VAO = 0;
  GLuint m_VBO = 0;
  GLuint m_atlasTextureID = 0;
  bool m_isInitialized = false;
  bool m_atlasNeedsRebuild = false;

  void Shutdown();
  static std::pair<uint32_t, uint32_t> GetCharacterRange(FontType type);
  static void UpdateAtlasLayout(int glyphWidth, int glyphHeight, int atlasWidth,
                                int &currentX, int &currentY,
                                int &maxRowHeight);
  int CalculateAtlasHeight(FT_Library ft, int atlasWidth);
  void CreateAtlasTexture(int atlasWidth, int atlasHeight);
  void PopulateAtlasData(FT_Library ft, int atlasWidth, float invAtlasWidth,
                         float invAtlasHeight);
  static uint32_t DecodeUTF8(std::string::const_iterator &it,
                             const std::string::const_iterator &end);
  static void CheckGLError(const std::string &operation);
};
