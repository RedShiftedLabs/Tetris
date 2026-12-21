#pragma once
#include "GameMode.h"
#include "Grid.h"
#include "PieceGenerator.h"
#include <algorithm>
#include <cmath>
#include <optional>

class AudioManager;

class TetrisGame {
public:
  explicit TetrisGame(GameMode mode = GameMode::Marathon,
                      AudioManager *audio = nullptr,
                      std::optional<uint32_t> seed = {});
  void Reset(std::optional<uint32_t> seed = {});
  PlaceResult Update(float deltaTime);
  void Render(Renderer *renderer, bool reducedMotion = false);
  void MoveLeft();
  void MoveRight();
  void MoveDown();
  void Rotate(bool clockwise = true);
  void HoldPiece();
  PlaceResult Drop();

  [[nodiscard]] bool IsGameOver() const {
    return m_gameOver;
  }
  [[nodiscard]] bool Completed() const {
    return m_completed;
  }
  [[nodiscard]] bool CanAct() const {
    return !m_gameOver && !m_clearingLines;
  }
  [[nodiscard]] bool CanHold() const {
    return CanAct() && m_canSwap;
  }
  [[nodiscard]] GameMode Mode() const {
    return m_mode;
  }
  [[nodiscard]] uint32_t Seed() const {
    return m_seed;
  }
  [[nodiscard]] int ElapsedMs() const {
    return static_cast<int>(std::lround(m_elapsed * 1000));
  }
  [[nodiscard]] int GetScore() const {
    return m_score;
  }
  [[nodiscard]] int GetLevel() const {
    return m_level;
  }
  [[nodiscard]] int GetLinesCleared() const {
    return m_totalLinesCleared;
  }
  [[nodiscard]] int GetComboCount() const {
    return m_comboCount;
  }
  [[nodiscard]] int ComboPercent() const {
    return 100 + 25 * std::clamp(m_comboCount - 1, 0, 8);
  }
  [[nodiscard]] int Pieces() const {
    return m_pieces;
  }
  [[nodiscard]] int BestCombo() const {
    return m_bestCombo;
  }
  [[nodiscard]] int Spins() const {
    return m_spins;
  }
  [[nodiscard]] int PerfectClears() const {
    return m_perfects;
  }
  [[nodiscard]] int Quads() const {
    return m_quads;
  }
  void SetBoardLayout(glm::vec2 topLeft, float cellSize, Renderer *renderer);
  [[nodiscard]] std::optional<Tetromino> GetHeldPiece() const {
    return m_heldPiece;
  }
  [[nodiscard]] Tetromino GetNextPiece(size_t ahead = 0) const {
    return {m_pieceGenerator.peek(ahead)};
  }
  [[nodiscard]] const Tetromino &Current() const {
    return m_currentPiece;
  }
  [[nodiscard]] const TetrisCell &GetCell() const {
    return m_cell;
  }
  Grid &GetGrid() {
    return m_grid;
  }
  [[nodiscard]] const Grid &GetGrid() const {
    return m_grid;
  }
  [[nodiscard]] Tetromino GetGhostPiece() const;

private:
  friend class RunStore;
  GameMode m_mode;
  AudioManager *m_audio;
  uint32_t m_seed;
  PieceGenerator m_pieceGenerator;
  Grid m_grid;
  TetrisCell m_cell;
  Tetromino m_currentPiece{TetrominoType::I};
  std::optional<Tetromino> m_heldPiece;
  bool m_gameOver = false, m_completed = false, m_canSwap = true,
       m_rotated = false, m_difficult = false;
  int m_score = 0, m_level = 1, m_totalLinesCleared = 0, m_comboCount = 0;
  int m_pieces = 0, m_bestCombo = 0, m_spins = 0, m_perfects = 0, m_quads = 0;
  double m_elapsed = 0;
  float m_fallTimer = 0, m_lockTimer = 0;
  int m_lockResets = 0;
  bool m_clearingLines = false;
  float m_clearAnimationTimer = 0;
  std::vector<int> m_linesToClear;
  static constexpr float CLEAR_ANIMATION_DURATION = 0.3f;
  static constexpr float LOCK_DELAY = 0.5f;
  static constexpr int MAX_LOCK_RESETS = 15;

  [[nodiscard]] bool Fits(const Tetromino &piece) const;
  [[nodiscard]] bool Grounded() const;
  void Reposition(Tetromino piece, bool rotated);
  void Shift(int dx);
  bool Fall();
  PlaceResult Lock();
  void Spawn(TetrominoType type);
  void Score(PlaceResult &result);
};
