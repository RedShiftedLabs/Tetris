#pragma once
#include "Grid.h"
#include "PieceGenerator.h"
#include "TetrisCell.h"
#include "Tetromino.h"
#include <optional>

class Application;

class TetrisGame {
public:
  TetrisGame(Application *app);
  ~TetrisGame();

  PlaceResult Update(float deltaTime);
  void Render(Renderer *renderer);

  void MoveLeft();
  void MoveRight();
  PlaceResult MoveDown();
  void Rotate(bool clockwise = true);
  void HoldPiece();
  PlaceResult Drop();

  void Reset();
  bool IsGameOver() const { return m_gameOver; }
  int GetScore() const { return m_score; }
  int GetLevel() const { return m_level; }
  int GetLinesCleared() const { return m_totalLinesCleared; }
  int GetComboCount() const { return m_comboCount; }
  void SetBoardLayout(glm::vec2 topLeft, float cellSize, Renderer *renderer);

  std::optional<Tetromino> GetHeldPiece() const { return m_heldPiece; }
  Tetromino GetNextPiece() const { return m_nextPiece; }
  const TetrisCell &GetCell() const { return m_cell; }
  Grid &GetGrid() { return m_grid; }
  const Grid &GetGrid() const { return m_grid; }
  Tetromino GetGhostPiece() const;

private:
  Application *m_app;
  Grid m_grid;
  TetrisCell m_cell;
  Tetromino m_currentPiece;
  Tetromino m_nextPiece;
  std::optional<Tetromino> m_heldPiece;

  bool m_gameOver;
  bool m_canSwap;
  int m_score;
  int m_level;
  int m_totalLinesCleared;

  float m_fallTimer;
  float m_fallSpeed;

  // Combo tracking
  int m_comboCount;
  float m_timeSinceLastClear;
  static constexpr float COMBO_TIMEOUT = 3.0f;

  // Line clear animation
  bool m_clearingLines = false;
  float m_clearAnimationTimer = 0.0f;
  std::vector<int> m_linesToClear;
  static constexpr float CLEAR_ANIMATION_DURATION = 0.3f;

  PieceGenerator m_pieceGenerator;

  bool CanPlacePiece(const Tetromino &piece) const;
  bool CanPlacePieceAt(const Tetromino &piece, int8_t x, int8_t y,
                       uint8_t rotation) const;
  PlaceResult PlacePiece(const Tetromino &piece);
  void SpawnNewPiece();
  Tetromino CreateRandomPiece();
  void CalculateScore(int linesCleared);
  void UpdateLevel();
  static float GetFallSpeedForLevel(int level);
  bool TryRotateWithWallKick(bool clockwise);
};