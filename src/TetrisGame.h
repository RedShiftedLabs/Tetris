// TetrisGame.h
#pragma once
#include "Grid.h"
#include "PieceGenerator.h"
#include "TetrisCell.h"
#include "Tetromino.h"

struct PlaceResult {
  int linesCleared = 0;
  std::vector<int> clearedLineIndices;
};

class TetrisGame {
public:
  TetrisGame();
  ~TetrisGame();

  PlaceResult Update(float deltaTime);
  void Render(Renderer *renderer);

  void MoveLeft();
  void MoveRight();
  PlaceResult MoveDown();
  void Rotate(bool clockwise = true);
  PlaceResult Drop();

  void Reset();
  bool IsGameOver() const { return m_gameOver; }
  int GetScore() const { return m_score; }
  int GetLevel() const { return m_level; }
  int GetLinesCleared() const { return m_totalLinesCleared; }
  void SetCenterPosition(float windowWidth, float windowHeight,
                         Renderer *renderer);

  Tetromino GetNextPiece() const { return m_nextPiece; }
  const TetrisCell &GetCell() const { return m_cell; }

private:
  Grid m_grid;
  TetrisCell m_cell;
  Tetromino m_currentPiece;
  Tetromino m_nextPiece;

  bool m_gameOver;
  int m_score;
  int m_level;
  int m_totalLinesCleared;

  float m_fallTimer;
  float m_fallSpeed;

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

  Tetromino GetGhostPiece() const;
  GLuint m_gridVAO = 0;
  GLuint m_gridVBO = 0;
  uint32_t m_gridVertexCount = 0;
  void RebuildGridMesh();
};