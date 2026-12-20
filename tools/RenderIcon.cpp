// Offline artwork export. This uses the same GL renderer, shapes, highlights
// and palette as the main menu. It never loads a saved game or user settings.
#include "Renderer.h"
#include "Tetromino.h"
#include "Theme.h"
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <glm/gtc/matrix_transform.hpp>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using namespace Theme;
using Surface = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>;
namespace fs = std::filesystem;

void Require(bool ok, const char *message) {
  if (!ok)
    throw std::runtime_error(message);
}

void DrawIcon(Renderer &r, bool small) {
  const auto projection = glm::ortho(0.f, 1024.f, 0.f, 1024.f);
  r.BeginFrame(projection);
  r.DrawBackdrop({768, 768}, Blue * 2.55f, Violet * 2.3f, 0, true);

  auto star = [&](float x, float y, float step, glm::vec4 color) {
    for (int i = -2; i <= 2; i++) {
      float width = (i == 0 ? 5 : i == 1 || i == -1 ? 3 : 1) * step;
      r.DrawQuad({x - width * .5f, y + (i - .5f) * step, 0}, {width, step},
                 color);
    }
    r.DrawQuad({x - step * .5f, y - step * .5f, 0}, {step, step}, Paper);
  };
  if (!small) {
    star(206, 837, 13, Tint(Blue, .63f));
    star(816, 445, 14, Tint(Pink, .48f));
    star(302, 391, 8, Tint(Blue, .61f));
  }

  // Keep the original pixel glints sharp even when a block fills 200+ pixels.
  auto texture = [&](glm::vec4 color) {
    auto id = r.GetOrCreateBlockTexture(color);
    glBindTexture(GL_TEXTURE_2D, id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    return id;
  };

  // Shaded rows follow the stepped bottom of the menu backdrop.
  constexpr std::array colors{Blue,   Blue, Blue, Cherry,
                              Cherry, Lime, Lime, Lime};
  constexpr int heights[]{3, 2, 1, 1, 1, 1, 2, 3};
  for (int col = 0; col < 8; col++) {
    auto color = colors[col];
    for (int row = heights[col] - 1; row >= 0; --row) {
      float x = (col - 3.5f) * 129 + 512, y = row * 132 + 44;
      r.DrawQuad({x - 61, y - 80, 0}, {122, 118}, glm::mix(color, Ink, .5f));
      auto face = glm::translate(glm::mat4(1), {x, y, 0});
      face = glm::scale(face, {122, -118, 1});
      if (row == heights[col] - 1 && !small)
        r.DrawTexturedQuad(face, glm::vec4(1), texture(color));
      else
        r.DrawQuad(face,
                   glm::mix(color, Ink, row == heights[col] - 1 ? 0.f : .14f));
      r.DrawQuad({x - 61, y + 54, 0}, {122, 5}, Alpha(Paper, .42f));
      r.DrawQuad({x - 61, y - 59, 0}, {122, 9}, Alpha(Ink, .14f));
    }
  }

  const Tetromino piece(TetrominoType::T);
  const auto color = TetrisCell::GetColor(piece.GetColor());
  const auto face = texture(color);
  const float pitch = small ? 274 : 254;
  float width = small ? 244 : 238;
  auto basis = glm::translate(glm::mat4(1), {505, 671, 0});
  basis = glm::rotate(basis, glm::radians(small ? 8.f : 11.f), {0, 0, 1});
  for (int layer = 2; layer >= 0; --layer) {
    for (auto block : piece.GetBlocks()) {
      auto tile = glm::translate(basis, {pitch * block.x, -pitch * block.y, 0});
      auto strip = [&](float y, float height, glm::vec4 tint) {
        r.DrawQuad(
            glm::scale(glm::translate(tile, {0, y, 0}), {width, height, 1}),
            tint);
      };
      if (layer == 2)
        strip(-56, width, Alpha(Ink, .83f));
      else if (layer == 1)
        strip(-36, width, glm::mix(Violet, Ink, .26f));
      else {
        r.DrawTexturedQuad(glm::scale(tile, {width, -width, 1}), glm::vec4(1),
                           face);
        strip(width * .5f - 7, 14, Alpha(Paper, .47f));
        strip(-width * .5f + 9, 18, Alpha(Violet, .44f));
      }
    }
  }
  r.EndFrame();
}

Surface Render(Renderer &r, int pixels, bool mac) {
  // Supersample the edges, with extra breathing room for a macOS Dock tile.
  int scale = std::max(2, 1024 / pixels);
  int size = pixels * scale;
  int pad = mac ? int(size * .098f) : 0;
  GLuint fbo, buffer;
  glGenFramebuffers(1, &fbo);
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glGenRenderbuffers(1, &buffer);
  glBindRenderbuffer(GL_RENDERBUFFER, buffer);
  glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, size, size);
  glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                            GL_RENDERBUFFER, buffer);
  Require(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE,
          "Icon framebuffer incomplete");
  glViewport(pad, pad, size - 2 * pad, size - 2 * pad);
  glClearColor(0, 0, 0, 0);
  glClear(GL_COLOR_BUFFER_BIT);
  glEnable(GL_BLEND);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
  DrawIcon(r, pixels <= 48);
  std::vector<Uint8> rgba(size * size * 4);
  glReadPixels(0, 0, size, size, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
  glDeleteRenderbuffers(1, &buffer);
  glDeleteFramebuffers(1, &fbo);
  Require(glGetError() == GL_NO_ERROR, "Could not render icon");
  Surface output(SDL_CreateSurface(pixels, pixels, SDL_PIXELFORMAT_RGBA32),
                 SDL_DestroySurface);
  Require(bool(output), "Could not allocate icon surface");
  SDL_memset(output->pixels, 0, output->pitch * pixels);

  const float half = size * .5f - pad, radius = half * .54f;
  for (int y = 0; y < pixels; y++) {
    auto dest =
        static_cast<Uint8 *>(output->pixels) + (pixels - 1 - y) * output->pitch;
    for (int x = 0; x < pixels; x++, dest += 4) {
      int red = 0, green = 0, blue = 0, count = 0;
      for (int i = y * scale; i < (y + 1) * scale; i++)
        for (int j = x * scale; j < (x + 1) * scale; j++) {
          float dx =
              std::max(0.f, std::abs(j + .5f - size * .5f) - half + radius) /
              radius;
          float dy =
              std::max(0.f, std::abs(i + .5f - size * .5f) - half + radius) /
              radius;
          if (dx * dx * std::sqrt(dx) + dy * dy * std::sqrt(dy) > 1)
            continue;
          auto sample = &rgba[(i * size + j) * 4];
          red += sample[0];
          green += sample[1];
          blue += sample[2];
          ++count;
        }
      if (count) {
        dest[0] = red / count;
        dest[1] = green / count;
        dest[2] = blue / count;
        dest[3] = (count * 255 + scale * scale / 2) / (scale * scale);
      }
    }
  }
  return output;
}

// ICO has a six-byte header and one 16-byte directory entry per PNG.
void WriteWindowsIcon(Renderer &r) {
  constexpr std::array sizes{16, 24, 32, 48, 64, 128, 256};
  std::unique_ptr<SDL_IOStream, decltype(&SDL_CloseIO)> stream(
      SDL_IOFromFile("Tetris.ico", "wb"), SDL_CloseIO);
  auto *out = stream.get();
  Require(out && SDL_WriteU16LE(out, 0) && SDL_WriteU16LE(out, 1) &&
              SDL_WriteU16LE(out, sizes.size()),
          "Cannot write ICO header");
  Sint64 offset = 6 + 16 * sizes.size();
  for (size_t i = 0; i < sizes.size(); ++i) {
    auto icon = Render(r, sizes[i], false);
    Require(SDL_SeekIO(out, offset, SDL_IO_SEEK_SET) == offset &&
                SDL_SavePNG_IO(icon.get(), out, false),
            "Cannot write ICO image");
    const Sint64 end = SDL_TellIO(out);
    const auto side = static_cast<Uint8>(sizes[i]); // 0 encodes 256 pixels
    Require(end > offset && SDL_SeekIO(out, 6 + 16 * i, SDL_IO_SEEK_SET) >= 0 &&
                SDL_WriteU8(out, side) && SDL_WriteU8(out, side) &&
                SDL_WriteU16LE(out, 0) && SDL_WriteU16LE(out, 1) &&
                SDL_WriteU16LE(out, 32) &&
                SDL_WriteU32LE(out, Uint32(end - offset)) &&
                SDL_WriteU32LE(out, Uint32(offset)),
            "Cannot write ICO entry");
    offset = end;
  }
  Require(SDL_CloseIO(stream.release()), "Cannot finish ICO file");
}

void Export(Renderer &r) {
  WriteWindowsIcon(r);
  Require(SDL_SavePNG(Render(r, 512, false).get(), "Tetris.png"),
          "Cannot write Linux icon");
  // BMP keeps the game compatible with SDL 3.2, before native PNG loading.
  Require(SDL_SaveBMP(Render(r, 128, false).get(), "icon.bmp"),
          "Cannot write window icon");
  fs::create_directories("Tetris.iconset");
  for (int side : {16, 32, 128, 256, 512}) {
    const auto n = std::to_string(side);
    const auto base = "Tetris.iconset/icon_" + n + "x" + n;
    for (int scale : {1, 2}) {
      const auto file = base + (scale == 2 ? "@2x.png" : ".png");
      Require(SDL_SavePNG(Render(r, side * scale, true).get(), file.c_str()),
              "Cannot write macOS icon");
    }
  }
}
} // namespace

int main(int, char **) {
  if (!SDL_Init(SDL_INIT_VIDEO))
    return 1;
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
#ifdef __APPLE__
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 4);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS,
                      SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
#else
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
#endif
  auto *window = SDL_CreateWindow("Icon export", 32, 32,
                                  SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
  auto context = window ? SDL_GL_CreateContext(window) : nullptr;
  int result = 0;
  try {
    Require(context && gladLoadGLLoader([](const char *symbol) {
              return reinterpret_cast<void *>(SDL_GL_GetProcAddress(symbol));
            }),
            "Could not create an OpenGL context");
    Renderer renderer;
    Require(renderer.Initialize(), "Renderer failed to initialize");
    Export(renderer);
  } catch (const std::exception &e) {
    SDL_Log("%s. %s", e.what(), SDL_GetError());
    result = 1;
  }
  if (context)
    SDL_GL_DestroyContext(context);
  SDL_DestroyWindow(window);
  SDL_Quit();
  return result;
}
