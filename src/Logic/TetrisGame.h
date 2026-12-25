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
                      std::optional<uint32_t> seed = {},
                      bool endlessVersus = false,
                      int startLevel = 1,
                      int targetLines = 0);
  void Reset(std::optional<uint32_t> seed = {});
  PlaceResult Update(float deltaTime);
  void Render(Renderer *renderer, bool reducedMotion = false,
              bool showGhost = true, bool showDropTrail = false);
  void MoveLeft();
  void MoveRight();
  void MoveDown();
  void Rotate(bool clockwise = true);
  void Rotate180();
  void HoldPiece();
  bool SonicDrop();
  PlaceResult Drop();
  bool ApplyGarbage(int count, int holeX);
  void QueueInitialInput(bool hold, int rot);
  void RecordManualPress(int count = 1) { m_piecePresses += count; }
  [[nodiscard]] float FallInterval() const;
  [[nodiscard]] float EffectiveLockDelay() const;
  [[nodiscard]] int AttackPower(const PlaceResult &result) const;
  [[nodiscard]] bool HasLineGoal() const { return m_hasLineGoal; }
  [[nodiscard]] bool IsClearingLines() const { return m_clearingLines; }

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
  [[nodiscard]] bool IsGrounded() const {
    return CanAct() && Grounded();
  }
  [[nodiscard]] float LockProgress() const;
  [[nodiscard]] int LockResetsRemaining() const {
    return std::max(0, MAX_LOCK_RESETS - m_lockResets);
  }
  [[nodiscard]] float DangerLevel() const;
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
  [[nodiscard]] int Doubles() const { return m_doubles; }
  [[nodiscard]] int Triples() const { return m_triples; }
  [[nodiscard]] int TSpinMinis() const { return m_tSpinMinis; }
  [[nodiscard]] int TSpinSingles() const { return m_tSpinSingles; }
  [[nodiscard]] int TSpinDoubles() const { return m_tSpinDoubles; }
  [[nodiscard]] int TSpinTriples() const { return m_tSpinTriples; }
  [[nodiscard]] int B2Bs() const { return m_b2bs; }
  [[nodiscard]] int MaxB2BStreak() const { return m_maxB2BStreak; }
  [[nodiscard]] int Holds() const { return m_holds; }
  [[nodiscard]] int HardDrops() const { return m_hardDrops; }
  [[nodiscard]] int Flips180() const { return m_flips180; }
  [[nodiscard]] int Flip180Clears() const { return m_flip180Clears; }
  [[nodiscard]] int BufferedActions() const { return m_bufferedActions; }
  [[nodiscard]] bool DangerRecovered() const { return m_dangerRecovered; }
  [[nodiscard]] bool ClutchLock() const { return m_clutchLock; }
  [[nodiscard]] bool B2BActive() const {
    return m_difficult;
  }
  [[nodiscard]] int StartLevel() const {
    return m_startLevel;
  }
  [[nodiscard]] int GoalLines() const {
    return m_targetLines;
  }
  [[nodiscard]] int TotalAttack() const {
    return m_totalAttack;
  }
  [[nodiscard]] int FinesseFaults() const {
    return m_finesseFaults;
  }
  [[nodiscard]] double PiecesPerSec() const;
  [[nodiscard]] double LinesPerMin() const;
  [[nodiscard]] double AttackPerMin() const;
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
  [[nodiscard]] const Tetromino &LastLockedPiece() const {
    return m_lastLockedPiece;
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
       m_rotated = false, m_difficult = false, m_hasLineGoal = false;
  int m_score = 0, m_startLevel = 1, m_level = 1, m_targetLines = 40,
      m_totalLinesCleared = 0, m_comboCount = 0;
  int m_pieces = 0, m_bestCombo = 0, m_spins = 0, m_perfects = 0, m_quads = 0;
  int m_doubles = 0, m_triples = 0, m_tSpinMinis = 0, m_tSpinSingles = 0,
      m_tSpinDoubles = 0, m_tSpinTriples = 0;
  int m_b2bs = 0, m_b2bStreak = 0, m_maxB2BStreak = 0;
  int m_holds = 0, m_hardDrops = 0, m_flips180 = 0, m_flip180Clears = 0,
      m_bufferedActions = 0;
  bool m_flippedThisPiece = false, m_wasInDanger = false,
       m_dangerRecovered = false, m_clutchLock = false;
  int m_totalAttack = 0, m_finesseFaults = 0, m_piecePresses = 0;
  double m_elapsed = 0;
  float m_fallTimer = 0, m_lockTimer = 0;
  int m_lockResets = 0;
  int m_lastKickIndex = 0;
  bool m_clearingLines = false;
  bool m_queuedHold = false;
  int m_queuedRot = 0;
  float m_clearAnimationTimer = 0;
  std::vector<int> m_linesToClear;
  struct DropBeam {
    struct Column {
      int x = 0;
      int topY = 0;
      int bottomY = 0;
    };
    std::array<Column, 4> columns{};
    int columnCount = 0;
    glm::vec4 color{1.0f};
    float timer = 0.0f;
    float duration = 0.18f;
  };
  std::vector<DropBeam> m_dropBeams;
  std::array<Position, Tetromino::BLOCKS_PER_PIECE> m_lastLockedCells{};
  Tetromino m_lastLockedPiece{TetrominoType::I};
  float m_lockFlashTimer = 0.0f;
  float m_garbageFlashTimer = 0.0f;
  float m_spawnAnimTimer = 0.0f;
  float m_rotateAnimTimer = 0.0f;
  int m_garbageFlashRows = 0;
  static constexpr float CLEAR_ANIMATION_DURATION = 0.3f;
  static constexpr float LOCK_DELAY = 0.5f;
  static constexpr int MAX_LOCK_RESETS = 15;
  static constexpr float DROP_BEAM_DURATION = 0.18f;
  static constexpr float LOCK_FLASH_DURATION = 0.13f;
  static constexpr float GARBAGE_FLASH_DURATION = 0.24f;
  static constexpr float SPAWN_ANIM_DURATION = 0.13f;
  static constexpr float ROTATE_ANIM_DURATION = 0.095f;

  void UpdateVisualEffects(float deltaTime);

  [[nodiscard]] bool Fits(const Tetromino &piece) const;
  [[nodiscard]] bool Grounded() const;
  void Reposition(Tetromino piece, bool rotated, int kickIndex = 0);
  void Shift(int dx);
  bool Fall();
  PlaceResult Lock();
  void Spawn(TetrominoType type);
  void Score(PlaceResult &result);
};
