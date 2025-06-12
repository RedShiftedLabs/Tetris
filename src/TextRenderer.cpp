#include "TextRenderer.h"
#include "Shader.h"

#include <ft2build.h>
#include FT_FREETYPE_H

#include <algorithm>
#include <filesystem>
#include <iostream>

// Platform-specific includes
#ifdef _WIN32
#include <shlobj.h>
#include <windows.h>
#elif __APPLE__
#include <CoreFoundation/CoreFoundation.h>
#include <CoreText/CoreText.h>
#elif __linux__
#include <fontconfig/fontconfig.h>
#endif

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
  // Constructor implementation
}

TextRenderer::~TextRenderer() { Shutdown(); }

bool TextRenderer::Initialize() {
  if (m_isInitialized) {
    return true;
  }

  // Create shader (assuming you have a Shader class)
  m_shader = std::make_unique<Shader>();
  if (!m_shader->LoadFromSource(textVertexShaderSrc, textFragmentShaderSrc)) {
    std::cerr << "ERROR::TEXTRENDERER: Failed to load text shader" << std::endl;
    return false;
  }

  // Configure VAO/VBO for texture quads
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

bool TextRenderer::LoadSystemFonts() {
  bool success = true;

  // Try to load JetBrains Mono for code/UI
  std::string jetbrainsPath = GetSystemFontPath("JetBrainsMono-Regular");
  if (!jetbrainsPath.empty()) {
    if (!LoadFont("JetBrainsMono", jetbrainsPath, FontType::REGULAR, 16)) {
      std::cout
          << "Warning: Could not load JetBrains Mono, trying alternatives..."
          << std::endl;
    }
  }

  // Fallback fonts for different platforms
  std::vector<std::pair<std::string, std::string>> fallbackFonts;

#ifdef _WIN32
  fallbackFonts = {{"Consolas", "consola.ttf"},
                   {"Courier New", "cour.ttf"},
                   {"Arial", "arial.ttf"}};
#elif __APPLE__
  fallbackFonts = {{"SF Mono", "SFMono-Regular.otf"},
                   {"Menlo", "Menlo-Regular.ttf"},
                   {"Monaco", "Monaco.ttf"},
                   {"Helvetica", "Helvetica.ttc"}};
#else // Linux
  fallbackFonts = {{"DejaVu Sans Mono", "DejaVuSansMono.ttf"},
                   {"Liberation Mono", "LiberationMono-Regular.ttf"},
                   {"Ubuntu Mono", "UbuntuMono-R.ttf"},
                   {"DejaVu Sans", "DejaVuSans.ttf"}};
#endif

  // Try to load a suitable monospace font
  bool monoFontLoaded = HasFont("JetBrainsMono");
  for (const auto &[fontName, fileName] : fallbackFonts) {
    if (monoFontLoaded) {
      break;
    }

    std::string fontPath = GetSystemFontPath(fileName);
    if (!fontPath.empty()) {
      if (LoadFont("DefaultMono", fontPath, FontType::REGULAR, 16)) {
        monoFontLoaded = true;
        std::cout << "Loaded fallback font: " << fontName << std::endl;
        break;
      }
    }
  }

  if (!monoFontLoaded) {
    std::cerr << "Warning: No suitable monospace font found!" << std::endl;
    success = false;
  }

  // Try to load FontAwesome for icons
  std::string faPath = GetSystemFontPath("FontAwesome");
  if (faPath.empty()) {
    faPath = GetSystemFontPath("fa-solid-900.ttf");
  }
  if (faPath.empty()) {
    faPath = "./fonts/FontAwesome.ttf"; // Local fallback
  }

  if (!faPath.empty() && LoadFont("FontAwesome", faPath, FontType::ICON, 16)) {
    std::cout << "Loaded FontAwesome icons" << std::endl;
  } else {
    std::cerr << "Warning: FontAwesome not found. Icons will not be available."
              << std::endl;
  }

  return success;
}

bool TextRenderer::LoadFont(const std::string &fontName,
                            const std::string &fontPath, FontType type,
                            GLuint fontSize) {
  if (!Initialize()) {
    return false;
  }

  // Check if font file exists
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

  // Disable byte-alignment restriction
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

  // Determine character set based on font type
  std::vector<uint32_t> charsToLoad;

  if (fontInfo.type == FontType::ICON) {
    // FontAwesome icon range
    for (uint32_t i = 0xf000; i <= 0xf8ff; ++i) {
      charsToLoad.push_back(i);
    }
    // Add some common Unicode symbols
    charsToLoad.insert(charsToLoad.end(), {0x2022, 0x25B6, 0x25BC, 0x2610,
                                           0x2611, 0x25CB, 0x25CF});
  } else {
    // Load printable ASCII + extended Latin
    for (uint32_t i = 32; i < 127; ++i) {
      charsToLoad.push_back(i);
    }
    // Add extended Latin characters
    for (uint32_t i = 0xA0; i <= 0xFF; ++i) {
      charsToLoad.push_back(i);
    }
    // Add some useful Unicode characters
    charsToLoad.insert(charsToLoad.end(), {0x2013, 0x2014, 0x2018, 0x2019,
                                           0x201C, 0x201D, 0x2026});
  }

  for (uint32_t c : charsToLoad) {
    if (FT_Load_Char(face, c, FT_LOAD_RENDER) != 0) {
      continue;
    }

    if (face->glyph->bitmap.width == 0 || face->glyph->bitmap.rows == 0) {
      Character character = {
          0,                // No Texture ID
          glm::ivec2(0, 0), // Zero size
          glm::ivec2(face->glyph->bitmap_left, face->glyph->bitmap_top),
          static_cast<GLuint>(face->glyph->advance.x)};
      fontInfo.characters.insert({c, character});
      continue; // Move to the next character
    }

    if (FT_Load_Char(face, c, FT_LOAD_RENDER) != 0) {
      continue; // Skip characters that don't exist
    }

    GLuint texture;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);

    // Use GL_R8 for better cross-platform compatibility
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, face->glyph->bitmap.width,
                 face->glyph->bitmap.rows, 0, GL_RED, GL_UNSIGNED_BYTE,
                 face->glyph->bitmap.buffer);

    // Set texture parameters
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
    // Try default font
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

    // --- FIX PART 2: Only draw if the character has a texture ---
    // A character like 'space' has no texture, so ch.TextureID will be 0.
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

    // Always advance the cursor, even for invisible characters like spaces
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

// Platform-specific font path resolution
std::string TextRenderer::GetSystemFontPath(const std::string &fontName) {
  std::vector<std::string> searchDirs = GetSystemFontDirectories();

  // Common font file extensions
  std::vector<std::string> extensions = {".ttf", ".otf", ".ttc"};

  for (const auto &dir : searchDirs) {
    for (const auto &ext : extensions) {
      std::string fullPath = dir + "/" + fontName + ext;
      if (std::filesystem::exists(fullPath)) {
        return fullPath;
      }

      // Try without extension (file might already have it)
      fullPath = dir + "/" + fontName;
      if (std::filesystem::exists(fullPath)) {
        return fullPath;
      }
    }
  }

  return "";
}

std::vector<std::string> TextRenderer::GetSystemFontDirectories() {
  std::vector<std::string> dirs;

#ifdef _WIN32
  // Windows font directories
  char winDir[MAX_PATH];
  if (GetWindowsDirectoryA(winDir, MAX_PATH)) {
    dirs.push_back(std::string(winDir) + "\\Fonts");
  }
  dirs.push_back("C:\\Windows\\Fonts");

#elif __APPLE__
  // macOS font directories
  dirs.push_back("/System/Library/Fonts");
  dirs.push_back("/Library/Fonts");
  dirs.push_back(std::string(getenv("HOME")) + "/Library/Fonts");

#else // Linux
  // Linux font directories
  dirs.push_back("/usr/share/fonts");
  dirs.push_back("/usr/local/share/fonts");
  dirs.push_back(std::string(getenv("HOME")) + "/.fonts");
  dirs.push_back(std::string(getenv("HOME")) + "/.local/share/fonts");

  // Try fontconfig if available
#ifdef HAVE_FONTCONFIG
  FcConfig *config = FcInitLoadConfigAndFonts();
  if (config) {
    FcStrList *fontDirs = FcConfigGetFontDirs(config);
    FcChar8 *dir;
    while ((dir = FcStrListNext(fontDirs))) {
      dirs.push_back(reinterpret_cast<char *>(dir));
    }
    FcStrListDone(fontDirs);
    FcConfigDestroy(config);
  }
#endif
#endif

  // Always check local fonts directory
  dirs.push_back("./fonts");
  dirs.push_back("../fonts");
  dirs.push_back("../../fonts");

  return dirs;
}

uint32_t
TextRenderer::DecodeUTF8(std::string::const_iterator &it,
                         const std::string::const_iterator &end) const {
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

void TextRenderer::CheckGLError(const std::string &operation) const {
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
  // Clean up font textures
  for (auto &[fontName, font] : m_fonts) {
    for (auto &[charCode, character] : font.characters) {
      if (character.TextureID != 0) {
        glDeleteTextures(1, &character.TextureID);
      }
    }
  }
  m_fonts.clear();

  // Clean up OpenGL resources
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