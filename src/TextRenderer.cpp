// TextRenderer.cpp
#include "TextRenderer.h"
#include <ft2build.h>
#include FT_FREETYPE_H
#include <iostream>

static const char *textVertexShaderSrc = R"(
    #version 410 core
    layout (location = 0) in vec4 vertex; // <vec2 pos, vec2 tex>
    out vec2 TexCoords;

    uniform mat4 projection;

    void main() {
        gl_Position = projection * vec4(vertex.xy, 0.0, 1.0);
        TexCoords = vertex.zw;
    }
)";
static const char *textFragmentShaderSrc = R"(
    #version 410 core
    in vec2 TexCoords;
    out vec4 color;
    uniform sampler2D text;
    uniform vec4 textColor;

    void main() {    
        // The texture from FreeType is a 1-channel (red) bitmap.
        // We sample it to get the alpha value for the character.
        vec4 sampled = vec4(1.0, 1.0, 1.0, texture(text, TexCoords).r);
        color = textColor * sampled;
    }
)";

TextRenderer::TextRenderer() : m_VAO(0), m_VBO(0) {}
TextRenderer::~TextRenderer() { Shutdown(); }

bool TextRenderer::LoadFont(const std::string &fontPath, GLuint fontSize) {
  if (!TextShader.LoadFromSource(textVertexShaderSrc, textFragmentShaderSrc)) {
    std::cerr << "ERROR::TEXTRENDERER: Failed to load text shader" << std::endl;
    return false;
  }

  FT_Library ft;
  if (FT_Init_FreeType(&ft) != 0) {
    std::cerr << "ERROR::FREETYPE: Could not init FreeType Library"
              << std::endl;
    return false;
  }

  FT_Face face;
  if (FT_New_Face(ft, fontPath.c_str(), 0, &face) != 0) {
    std::cerr << "ERROR::FREETYPE: Failed to load font: " << fontPath
              << std::endl;
    FT_Done_FreeType(ft);
    return false;
  }

  // Set size to load glyphs as
  FT_Set_Pixel_Sizes(face, 0, fontSize);

  // Disable byte-alignment restriction for pixel uploads
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

  // Load first 128 characters of ASCII set
  for (unsigned char c = 0; c < 128; c++) {
    if (FT_Load_Char(face, c, FT_LOAD_RENDER) != 0) {
      std::cerr << "ERROR::FREETYTPE: Failed to load Glyph for character: " << c
                << std::endl;
      continue;
    }

    GLuint texture;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RED, face->glyph->bitmap.width,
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
    m_characters.insert(std::pair<char, Character>(c, character));
  }
  glBindTexture(GL_TEXTURE_2D, 0);

  FT_Done_Face(face);
  FT_Done_FreeType(ft);

  // Configure VAO/VBO for texture quads
  glGenVertexArrays(1, &m_VAO);
  glGenBuffers(1, &m_VBO);
  glBindVertexArray(m_VAO);
  glBindBuffer(GL_ARRAY_BUFFER, m_VBO);
  glBufferData(GL_ARRAY_BUFFER, sizeof(float) * 6 * 4, NULL, GL_DYNAMIC_DRAW);
  glEnableVertexAttribArray(0);
  glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 4 * sizeof(float), 0);
  glBindBuffer(GL_ARRAY_BUFFER, 0);
  glBindVertexArray(0);

  return true;
}

void TextRenderer::RenderText(const glm::mat4 &projection,
                              const std::string &text, GLfloat x, GLfloat y,
                              GLfloat scale, const glm::vec4 &color) {
  TextShader.Use();
  TextShader.SetVec4("textColor", color);

  TextShader.SetMat4("projection", projection);

  glActiveTexture(GL_TEXTURE0);
  glBindVertexArray(m_VAO);

  std::string::const_iterator c;
  for (c = text.begin(); c != text.end(); c++) {
    Character ch = m_characters[*c];

    GLfloat xpos = x + (ch.Bearing.x * scale);
    GLfloat ypos = y - ((ch.Size.y - ch.Bearing.y) * scale);
    GLfloat w = ch.Size.x * scale;
    GLfloat h = ch.Size.y * scale;

    // Update VBO for each character
    float vertices[6][4] = {
        {xpos, ypos + h, 0.0f, 0.0f}, {xpos, ypos, 0.0f, 1.0f},
        {xpos + w, ypos, 1.0f, 1.0f}, {xpos, ypos + h, 0.0f, 0.0f},
        {xpos + w, ypos, 1.0f, 1.0f}, {xpos + w, ypos + h, 1.0f, 0.0f}};

    glBindTexture(GL_TEXTURE_2D, ch.TextureID);
    glBindBuffer(GL_ARRAY_BUFFER, m_VBO);
    glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(vertices), vertices);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    x += (ch.Advance >> 6) * scale;
  }
  glBindVertexArray(0);
  glBindTexture(GL_TEXTURE_2D, 0);
}

void TextRenderer::Shutdown() {
  for (auto const &[key, val] : m_characters) {
    glDeleteTextures(1, &val.TextureID);
  }
  if (m_VAO != 0) {
    glDeleteVertexArrays(1, &m_VAO);
    m_VAO = 0;
  }
  if (m_VBO != 0) {
    glDeleteBuffers(1, &m_VBO);
    m_VBO = 0;
  }
}