// Offline artwork export. Uses the same SDL_GPU renderer, shapes, shaders,
// highlights, and palette as the game. It never loads a saved game or settings.
#include "Paths.h"
#include "Renderer.h"
#include "Tetromino.h"
#include "Theme.h"
#include <SDL3/SDL.h>
#include <SDL3/SDL_gpu.h>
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

void DrawStar(Renderer &r, float x, float y, float step, glm::vec4 color) {
  for (int i = -2; i <= 2; i++) {
    float width =
        static_cast<float>(i == 0 ? 5 : (i == 1 || i == -1 ? 3 : 1)) * step;
    r.DrawQuad({x - width * .5f, y + (static_cast<float>(i) - .5f) * step, 0},
               {width, step}, color);
  }
  r.DrawQuad({x - step * .5f, y - step * .5f, 0}, {step, step}, Paper);
}

void DrawHeroPiece(Renderer &r, TetrominoType type, glm::vec2 center,
                   float pitch, float width, float tiltDeg, glm::vec4 tint,
                   glm::vec4 rimShade, float depthScale = 1.0f) {
  const Tetromino piece(type);
  const auto face = r.GetOrCreateBlockTexture(tint);
  auto basis = glm::translate(glm::mat4(1), {center.x, center.y, 0});
  basis = glm::rotate(basis, glm::radians(tiltDeg), {0, 0, 1});
  for (int layer = 2; layer >= 0; --layer) {
    for (auto block : piece.GetBlocks()) {
      auto tile = glm::translate(
          basis, {pitch * static_cast<float>(block.x),
                  -pitch * static_cast<float>(block.y), 0});
      auto strip = [&](float y, float height, glm::vec4 col) {
        r.DrawQuad(
            glm::scale(glm::translate(tile, {0, y, 0}), {width, height, 1}),
            col);
      };
      if (layer == 2)
        strip(-56 * depthScale, width, Alpha(Ink, .83f));
      else if (layer == 1)
        strip(-36 * depthScale, width, glm::mix(rimShade, Ink, .26f));
      else {
        r.DrawTexturedQuad(glm::scale(tile, {width, -width, 1}), glm::vec4(1),
                           face, true);
        strip(width * .5f - 7 * depthScale, 14 * depthScale, Alpha(Paper, .47f));
        strip(-width * .5f + 9 * depthScale, 18 * depthScale,
              Alpha(rimShade, .44f));
      }
    }
  }
}

void DrawAppIcon(Renderer &r, bool small) {
  const auto projection = glm::ortho(0.f, 1024.f, 0.f, 1024.f);
  r.BeginFrame(projection);
  r.DrawBackdrop({768, 768}, Blue * 2.55f, Violet * 2.3f, 0, true);

  if (!small) {
    DrawStar(r, 206, 837, 13, Tint(Blue, .63f));
    DrawStar(r, 816, 445, 14, Tint(Pink, .48f));
    DrawStar(r, 302, 391, 8, Tint(Blue, .61f));
  }

  const std::array colors{Blue, Blue, Blue, Cherry, Cherry, Lime, Lime, Lime};
  constexpr int heights[]{3, 2, 1, 1, 1, 1, 2, 3};
  for (int col = 0; col < 8; col++) {
    auto color = colors[col];
    for (int row = heights[col] - 1; row >= 0; --row) {
      float x = (static_cast<float>(col) - 3.5f) * 129.f + 512.f,
            y = static_cast<float>(row) * 132.f + 44.f;
      r.DrawQuad({x - 61, y - 80, 0}, {122, 118}, glm::mix(color, Ink, .5f));
      auto face = glm::translate(glm::mat4(1), {x, y, 0});
      face = glm::scale(face, {122, -118, 1});
      if (row == heights[col] - 1 && !small)
        r.DrawTexturedQuad(face, glm::vec4(1), r.GetOrCreateBlockTexture(color),
                           true);
      else
        r.DrawQuad(face,
                   glm::mix(color, Ink, row == heights[col] - 1 ? 0.f : .14f));
      r.DrawQuad({x - 61, y + 54, 0}, {122, 5}, Alpha(Paper, .42f));
      r.DrawQuad({x - 61, y - 59, 0}, {122, 9}, Alpha(Ink, .14f));
    }
  }

  DrawHeroPiece(r, TetrominoType::T, {505, 671}, small ? 274.f : 254.f,
                small ? 244.f : 238.f, small ? 8.f : 11.f,
                TetrisCell::GetColor(Tetromino(TetrominoType::T).GetColor()),
                Violet, 1.0f);
  r.EndFrame();
}

void DrawSaveIcon(Renderer &r, bool small) {
  const auto projection = glm::ortho(0.f, 1024.f, 0.f, 1024.f);
  r.BeginFrame(projection);
  r.DrawSaveIconBackdrop(Lime, Tint(Blue, 0.35f), small);

  // Foundation row inside bottom of the document matrix window.
  if (!small) {
    const std::array rowColors{Blue, Blue, Lime, Lime, Cherry};
    for (size_t i = 0; i < rowColors.size(); ++i) {
      const float x = 512.f + (static_cast<float>(i) - 2.f) * 84.f;
      const float y = 304.f;
      const auto c = rowColors[i];
      r.DrawQuad({x - 37, y - 41, 0}, {74, 72}, glm::mix(c, Ink, .5f));
      auto face = glm::translate(glm::mat4(1), {x, y, 0});
      face = glm::scale(face, {74, -70, 1});
      r.DrawTexturedQuad(face, glm::vec4(1), r.GetOrCreateBlockTexture(c), true);
      r.DrawQuad({x - 37, y + 31, 0}, {74, 4}, Alpha(Paper, .36f));
    }
  }

  // Central glowing Tetris save piece hovering inside the matrix window.
  const float pitch = small ? 156.f : 128.f;
  const float width = small ? 144.f : 118.f;
  const glm::vec2 center = small ? glm::vec2(506.f, 504.f) : glm::vec2(510.f, 558.f);
  DrawHeroPiece(r, TetrominoType::T, center, pitch, width, small ? 6.f : 9.f,
                TetrisCell::GetColor(Tetromino(TetrominoType::T).GetColor()),
                Violet, 0.56f);

  // Bottom save-file indicator bar inside the document margin.
  if (!small) {
    r.DrawRoundedPanel({292.f, 148.f}, {440.f, 40.f}, Alpha(Raised, 0.92f),
                       16.f, 4.f, Lime, projection);
    r.DrawQuad({316.f, 160.f, 0.f}, {168.f, 16.f}, Tint(Lime, 0.25f));
    r.DrawQuad({508.f, 160.f, 0.f}, {92.f, 16.f}, Tint(Blue, 0.35f));
    r.DrawQuad({624.f, 160.f, 0.f}, {84.f, 16.f}, Pink);
  }
  r.EndFrame();
}

enum class IconStyle { AppRounded, AppSquare, SaveDocument };

Surface Render(Renderer &r, int pixels, IconStyle style) {
  const int scale = std::max(2, 1024 / pixels);
  const int size = pixels * scale;
  const int pad =
      (style == IconStyle::AppRounded) ? int(static_cast<float>(size) * .098f)
                                       : 0;
  Require(r.BeginSceneCapture(size, size, {0, 0, 0, 0}, pad),
          "Could not start icon capture");
  const bool small = pixels <= 48;
  if (style == IconStyle::SaveDocument) {
    DrawSaveIcon(r, small);
  } else {
    DrawAppIcon(r, small);
  }
  std::vector<Uint8> rgba;
  Require(r.EndSceneAndReadbackRGBA(rgba,
                                    style == IconStyle::SaveDocument && !small,
                                    0.22f, 0.68f),
          "Could not render icon");

  Surface output(SDL_CreateSurface(pixels, pixels, SDL_PIXELFORMAT_RGBA32),
                 SDL_DestroySurface);
  Require(bool(output), "Could not allocate icon surface");
  SDL_memset(output->pixels, 0, output->pitch * pixels);

  const float half = static_cast<float>(size) * .5f - static_cast<float>(pad),
              radius = half * .54f;
  for (int y = 0; y < pixels; y++) {
    auto dest = static_cast<Uint8 *>(output->pixels) + y * output->pitch;
    for (int x = 0; x < pixels; x++, dest += 4) {
      if (style == IconStyle::SaveDocument) {
        uint64_t red = 0, green = 0, blue = 0, alphaSum = 0;
        const uint64_t samples = static_cast<uint64_t>(scale) * scale;
        for (int i = y * scale; i < (y + 1) * scale; i++) {
          for (int j = x * scale; j < (x + 1) * scale; j++) {
            const auto *s = &rgba[(i * size + j) * 4];
            const uint64_t a = s[3];
            red += static_cast<uint64_t>(s[0]) * a;
            green += static_cast<uint64_t>(s[1]) * a;
            blue += static_cast<uint64_t>(s[2]) * a;
            alphaSum += a;
          }
        }
        if (alphaSum > 0) {
          dest[0] = static_cast<Uint8>(
              std::min<uint64_t>(255, (red + alphaSum / 2) / alphaSum));
          dest[1] = static_cast<Uint8>(
              std::min<uint64_t>(255, (green + alphaSum / 2) / alphaSum));
          dest[2] = static_cast<Uint8>(
              std::min<uint64_t>(255, (blue + alphaSum / 2) / alphaSum));
          dest[3] = static_cast<Uint8>(
              std::min<uint64_t>(255, (alphaSum + samples / 2) / samples));
        }
        continue;
      }

      int red = 0, green = 0, blue = 0, count = 0;
      for (int i = y * scale; i < (y + 1) * scale; i++) {
        for (int j = x * scale; j < (x + 1) * scale; j++) {
          float dx = std::max(0.f, std::abs(static_cast<float>(j) + .5f -
                                            static_cast<float>(size) * .5f) -
                                       half + radius) /
                     radius;
          float dy = std::max(0.f, std::abs(static_cast<float>(i) + .5f -
                                            static_cast<float>(size) * .5f) -
                                       half + radius) /
                     radius;
          if (dx * dx * std::sqrt(dx) + dy * dy * std::sqrt(dy) > 1)
            continue;
          const auto *sample = &rgba[(i * size + j) * 4];
          red += sample[0];
          green += sample[1];
          blue += sample[2];
          ++count;
        }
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

void WriteWindowsIcon(Renderer &r, const char *filename, IconStyle style) {
  constexpr std::array sizes{16, 24, 32, 48, 64, 128, 256};
  std::unique_ptr<SDL_IOStream, decltype(&SDL_CloseIO)> stream(
      SDL_IOFromFile(filename, "wb"), SDL_CloseIO);
  auto *out = stream.get();
  Require(out && SDL_WriteU16LE(out, 0) && SDL_WriteU16LE(out, 1) &&
              SDL_WriteU16LE(out, static_cast<Uint16>(sizes.size())),
          "Cannot write ICO header");
  Sint64 offset = 6 + 16 * static_cast<Sint64>(sizes.size());
  for (size_t i = 0; i < sizes.size(); ++i) {
    auto icon = Render(r, sizes[i], style);
    Require(SDL_SeekIO(out, offset, SDL_IO_SEEK_SET) == offset &&
                SDL_SavePNG_IO(icon.get(), out, false),
            "Cannot write ICO image");
    const Sint64 end = SDL_TellIO(out);
    const auto side = static_cast<Uint8>(sizes[i]);
    Require(end > offset &&
                SDL_SeekIO(out, 6 + 16 * static_cast<Sint64>(i),
                           SDL_IO_SEEK_SET) >= 0 &&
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

void WriteIconset(Renderer &r, const std::string &dirName, IconStyle style) {
  fs::create_directories(dirName);
  for (int side : {16, 32, 128, 256, 512}) {
    const auto n = std::to_string(side);
    std::string base = dirName;
    base += "/icon_";
    base += n;
    base += 'x';
    base += n;
    for (int scale : {1, 2}) {
      std::string file = base;
      file += (scale == 2 ? "@2x.png" : ".png");
      Require(SDL_SavePNG(Render(r, side * scale, style).get(), file.c_str()),
              "Cannot write macOS icon");
    }
  }
}

void Export(Renderer &r) {
  WriteWindowsIcon(r, "Tetris.ico", IconStyle::AppSquare);
  Require(SDL_SavePNG(Render(r, 512, IconStyle::AppSquare).get(), "Tetris.png"),
          "Cannot write Linux icon");
  Require(SDL_SaveBMP(Render(r, 128, IconStyle::AppSquare).get(), "icon.bmp"),
          "Cannot write window icon");
  WriteIconset(r, "Tetris.iconset", IconStyle::AppRounded);

  WriteWindowsIcon(r, "TetrisSave.ico", IconStyle::SaveDocument);
  Require(
      SDL_SavePNG(Render(r, 512, IconStyle::SaveDocument).get(), "TetrisSave.png"),
      "Cannot write Linux save icon");
  WriteIconset(r, "TetrisSave.iconset", IconStyle::SaveDocument);
}
} // namespace

int main(int, char **) {
  if (!SDL_Init(SDL_INIT_VIDEO))
    return 1;
  SDL_GPUShaderFormat formats =
      SDL_GPU_SHADERFORMAT_MSL | SDL_GPU_SHADERFORMAT_SPIRV;
  std::error_code ec;
  if (fs::exists(Paths::Asset("shaders/dxil/sprite.vert.dxil"), ec)) {
    formats |= SDL_GPU_SHADERFORMAT_DXIL;
  }
  if (fs::exists(Paths::Asset("shaders/dxbc/sprite.vert.dxbc"), ec)) {
    formats |= SDL_GPU_SHADERFORMAT_DXBC;
  }
  SDL_GPUDevice *device = SDL_CreateGPUDevice(formats, false, nullptr);
  int result = 0;
  try {
    Require(device != nullptr, "Could not create an SDL_GPU device");
    Renderer renderer;
    Require(renderer.Initialize(device, nullptr),
            "Renderer failed to initialize");
    Export(renderer);
  } catch (const std::exception &e) {
    SDL_Log("%s. %s", e.what(), SDL_GetError());
    result = 1;
  }
  if (device) {
    SDL_DestroyGPUDevice(device);
  }
  SDL_Quit();
  return result;
}
