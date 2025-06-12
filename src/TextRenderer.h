#pragma once

#include <glad/glad.h>
#include <glm/glm.hpp>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

// Forward declarations
class Shader;

struct Character {
  GLuint TextureID = 0;
  glm::ivec2 Size{0, 0};
  glm::ivec2 Bearing{0, 0};
  GLuint Advance = 0;
};

enum class FontType {
  REGULAR, // JetBrains Mono or similar monospace font
  UI,      // System UI font
  ICON     // FontAwesome icons
};

struct FontInfo {
  std::string name;
  std::string path;
  FontType type;
  GLuint defaultSize;
  std::map<uint32_t, Character> characters;
  bool isLoaded = false;
};

class TextRenderer {
public:
  TextRenderer();
  ~TextRenderer();

  // Font management
  bool LoadFont(const std::string &fontName, const std::string &fontPath,
                FontType type, GLuint fontSize);
  bool LoadSystemFonts(); // Load default system fonts

  // Text rendering
  void RenderText(const std::string &fontName, const glm::mat4 &projection,
                  const std::string &text, GLfloat x, GLfloat y, GLfloat scale,
                  const glm::vec4 &color);

  void RenderIcon(const glm::mat4 &projection, const std::string &iconCode,
                  GLfloat x, GLfloat y, GLfloat scale, const glm::vec4 &color);

  // Text measurement
  glm::vec2 MeasureText(const std::string &fontName, const std::string &text,
                        float scale) const;
  glm::vec2 MeasureIcon(const std::string &iconCode, float scale) const;

  // Utility functions
  bool HasFont(const std::string &fontName) const;
  std::vector<std::string> GetAvailableFonts() const;

  // Cross-platform font paths
  static std::string GetSystemFontPath(const std::string &fontName);
  static std::vector<std::string> GetSystemFontDirectories();

private:
  std::unordered_map<std::string, FontInfo> m_fonts;
  std::unique_ptr<Shader> m_shader;
  GLuint m_VAO = 0;
  GLuint m_VBO = 0;
  bool m_isInitialized = false;
  std::string m_iconFontName = "FontAwesome";

  // Internal methods
  bool Initialize();
  void Shutdown();
  bool LoadFontInternal(FontInfo &fontInfo, GLuint fontSize);
  uint32_t DecodeUTF8(std::string::const_iterator &it,
                      const std::string::const_iterator &end) const;
  void RenderTextInternal(const FontInfo &font, const glm::mat4 &projection,
                          const std::string &text, GLfloat x, GLfloat y,
                          GLfloat scale, const glm::vec4 &color);

  // Platform-specific helpers
  std::string FindFontFile(const std::string &fontName) const;
  bool IsValidFontFile(const std::string &path) const;

  // Error checking
  void CheckGLError(const std::string &operation) const;
};