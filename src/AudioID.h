#pragma once

enum class SFX_ID {
  Move,
  Rotate,
  Lock,
  SoftDrop,
  HardDrop,
  SingleLine,
  Tetris, // We'll reuse bonus for this for now
  Hold,
  HoldFail, // We can reuse the error sound
  Pause,
  Resume,
  LevelUp,
  GameOver,
  PerfectClear,
  MenuSelect,
  MenuBack,
  MenuClick,
  Countdown,
  Error
};

enum class Music_ID { GameBGM };