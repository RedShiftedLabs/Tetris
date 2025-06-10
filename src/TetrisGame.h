// TetrisGame.h
#pragma once
#include "GameState.h"
#include "PieceGenerator.h"
#include "Renderer.h"
#include "TetrisCell.h"
#include "Tetromino.h"
#include <array>
#include <cstdint>

class TetrisGame {
public:
  static constexpr int BOARD_WIDTH = 10;
  static constexpr int BOARD_HEIGHT = 20;
  static constexpr int SPAWN_X = 3; // this should be random
  static constexpr int SPAWN_Y = 0;

  // Constructor
  TetrisGame();

  // Core game functions
  void Update(float deltaTime);
  void Render(Renderer *renderer);

  // Input handling
  void HandleInput(int key, int action);

  // Game control
  void Reset();
  void Pause();
  void Resume();
  void SetGridOffset(float offsetX, float offsetY);

  // Getters
  bool IsGameOver() const { return m_gameState.IsGameOver(); }
  bool IsPaused() const { return m_gameState.IsPaused(); }

private:
  // Game state
  TetrisGameState m_gameState;
  PieceGenerator m_pieceGenerator;

  // Board and pieces
  std::array<std::array<TetrisCell::Color, BOARD_WIDTH>, BOARD_HEIGHT> m_board;
  Tetromino m_currentPiece;
  bool m_hasPiece;

  // Rendering
  TetrisCell m_cell;

  // Game timing
  float m_dropTimer;
  float m_dropSpeed;

  // Game logic
  void SpawnNewPiece();
  bool CanMovePiece(int deltaX, int deltaY, uint8_t rotation) const;
  void MovePiece(int deltaX, int deltaY);
  void RotatePiece();
  void DropPiece();
  void StoppedPieceCollided();

  // Rendering helpers
  void RenderBoard(Renderer *renderer);
  void RenderCurrentPiece(Renderer *renderer);

  // Board utilities
  static bool IsValidPosition(int x, int y);
  bool IsCellOccupied(int x, int y) const;
  //   void SetCell(int x, int y, TetrisCell::Color color);
  //   void ClearCell(int x, int y);
};