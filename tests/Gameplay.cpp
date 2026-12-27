#include "BinarySave.h"
#include "BotPlayer.h"
#include "Controls.h"
#include "Graphics/ParticleSystem.h"
#include "HighScoreManager.h"
#include "InputManager.h"
#include "Race.h"
#include "Replay.h"
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <set>
#include <stdexcept>

namespace {
  void Check(bool condition, const char *message) {
    if (!condition) {
      throw std::runtime_error(message);
    }
  }

  uint32_t SeedFor(TetrominoType type) {
    for (uint32_t seed = 0; seed < 1000; ++seed)
      if (PieceGenerator(seed).peek() == type) {
        return seed;
      }
    throw std::runtime_error("Could not find test piece");
  }

  void QueueAndHold() {
    PieceGenerator generator(20261221);
    for (int bag = 0; bag < 20; bag++) {
      std::set<TetrominoType> types;
      for (int i = 0; i < 7; i++) {
        auto fifth = generator.peek(4);
        types.insert(generator.getNext());
        Check(fifth == generator.peek(3), "Preview skipped across a bag");
      }
      Check(types.size() == 7, "Bag contains a duplicate");
    }
    TetrisGame g(GameMode::Daily);
    auto seed = g.Seed();
    auto initial = g.Current().GetType(), second = g.GetNextPiece().GetType();
    g.HoldPiece();
    g.HoldPiece();
    Check(!g.CanHold() && g.Current().GetType() == second &&
          g.GetHeldPiece()->GetType() == initial,
          "Double hold on first move");
    g.Drop();
    Check(g.CanHold(), "Hold stayed locked after placement");
    g.HoldPiece();
    Check(g.Current().GetType() == initial, "Hold did not swap");
    g.Reset(seed);
    TetrisGame fresh(GameMode::Daily, nullptr, seed);
    Check(!g.GetHeldPiece() && g.CanHold() && g.Pieces() == 0 &&
          g.GetScore() == 0 && g.Current().GetType() == initial,
          "Restart leaked state");
    for (int i = 0; i < 5; i++)
      Check(g.GetNextPiece(i).GetType() == fresh.GetNextPiece(i).GetType(),
            "Stale queue on restart");
  }

  void LockAndScore() {
    TetrisGame g(GameMode::Marathon, nullptr, SeedFor(TetrominoType::I));
    auto distance = g.GetGhostPiece().GetY() - g.Current().GetY();
    g.MoveDown();
    g.Drop();
    Check(g.GetScore() == 1 + 2 * (distance - 1), "Drop distance points");
    g.Reset(SeedFor(TetrominoType::O));
    for (int i = 0; i < 30; i++) {
      g.MoveDown();
    }
    Check(!g.Update(.45f).locked, "Missing lock delay");
    g.MoveLeft();
    Check(!g.Update(.45f).locked && g.Update(.06f).locked,
          "Moving on the ground must reset lock delay");
    g.Reset(SeedFor(TetrominoType::O));
    for (int i = 0; i < 30; i++) {
      g.MoveDown();
    }
    for (int i = 0; i < 16; i++) {
      if (i % 2) {
        g.MoveRight();
      } else {
        g.MoveLeft();
      }
      g.Update(.27f);
    }
    Check(g.Pieces() == 1, "Unlimited lock delay resets");
    g.Reset(SeedFor(TetrominoType::T));
    for (int i = 0; i < 30; i++) {
      g.MoveDown();
    }
    int x = static_cast<int8_t>(g.Current().GetX()) + 0,
        y = static_cast<int8_t>(g.Current().GetY()) + 0;
    for (int dx : {
           -1, 1
         })
      for (int dy : {
             -1, 1
           })
        g.GetGrid().setCell(x + dx, y + dy, 1);
    g.Rotate(false);
    Check(g.Current().GetRotation() == 3, "Counterclockwise rotation");
    auto spin = g.Drop();
    Check(spin.tSpin && spin.points == 400 && g.Spins() == 1,
          "Three-corner spin");
  }

  void FillAroundGhost(TetrisGame &g) {
    auto ghost = g.GetGhostPiece();
    for (auto block : ghost.GetBlocks()) {
      for (int x = 0; x < Grid::WIDTH; x++) {
        g.GetGrid().setCell(x, ghost.GetY() + block.y, 1);
      }
    }
    for (auto block : ghost.GetBlocks()) {
      g.GetGrid().setCell(ghost.GetX() + block.x, ghost.GetY() + block.y, 0);
    }
  }

  void Lines() {
    TetrisGame g(GameMode::Sprint, nullptr, SeedFor(TetrominoType::I));
    g.Rotate();
    FillAroundGhost(g);
    auto result = g.Drop();
    Check(result.linesCleared == 4 && result.perfect && result.points == 2800 &&
          !g.CanAct(),
          "Four-line perfect clear");
    auto position = g.Current().GetPosition();
    auto next = g.GetNextPiece().GetType();
    int score = g.GetScore();
    g.HoldPiece();
    g.MoveLeft();
    g.MoveDown();
    g.Rotate();
    Check(!g.Drop().locked && !g.GetHeldPiece() &&
          g.Current().GetX() == position.x && g.GetScore() == score,
          "Accepted input during collapse");
    g.Update(.29f);
    Check(!g.CanAct(), "Early spawn");
    g.Update(.02f);
    Check(g.CanAct() && g.Current().GetType() == next &&
          g.GetGrid().isEmpty(0, 21),
          "Spawn before collapse");
    // Inject a complete four-row stack below the second piece.
    for (int y = 18; y < 22; y++)
      for (int x = 0; x < 10; x++) {
        g.GetGrid().setCell(x, y, 1);
      }
    auto second = g.Drop();
    Check(second.backToBack && second.points == 1500 && g.BestCombo() == 2,
          "Back-to-back and combo multipliers");
    g.Update(.31f);
    g.GetGrid().clear();
    for (int i = 0; i < 45 && !g.IsGameOver(); i++) {
      // A complete row underneath the stack must collapse once per turn.
      for (int x = 0; x < 10; x++) {
        g.GetGrid().setCell(x, 21, 1);
      }
      g.Drop();
      g.Update(.31f);
      g.GetGrid().clear();
    }
    Check(g.Completed() && g.GetLinesCleared() == 40 && !g.Drop().locked,
          "Sprint must stop at 40 lines");
  }

  void TimingAndInput() {
    TetrisGame g(GameMode::Ultra);
    g.Update(119.9f);
    Check(!g.IsGameOver(), "Early Ultra timeout");
    g.Update(.2f);
    Check(g.Completed() && !g.CanAct() && g.ElapsedMs() == 120000, "Ultra timer");
    TetrisGame zen(GameMode::Zen);
    for (int i = 0; i < 7; i++) {
      zen.Reset(SeedFor(TetrominoType(i)));
      int y = static_cast<int8_t>(zen.Current().GetY()) + 0;
      for (auto block : zen.Current().GetBlocks()) {
        Check(y + block.y >= Grid::BUFFER_ZONE, "Spawned a hidden piece");
      }
      zen.Update(300);
      Check(zen.Current().GetY() == y, "Zen gravity");
    }
    PlayerInput player;
    auto left = Controls::Mask(Action::Left);
    int x = static_cast<int8_t>(zen.Current().GetX()) + 0;
    player.Apply(zen, {left, left}, .01f, 150, 50);
    player.Apply(zen, {0, left}, .149f, 150, 50);
    Check(zen.Current().GetX() == x - 1,
          "Movement repeated during initial delay");
    player.Apply(zen, {0, left}, .052f, 150, 50);
    Check(zen.Current().GetX() == x - 3, "Movement did not repeat");
    InputManager input;
    SDL_Event event{};
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.scancode = SDL_SCANCODE_LEFT;
    input.HandleEvent(event);
    Settings s;
    Check(Controls::Read(input, s).Held(Action::Left) &&
          !Controls::Read(input, s, 0, true).Held(Action::Left) &&
          Controls::Read(input, s, 1, true).Held(Action::Left),
          "Shared keyboard conflict");
    event.type = SDL_EVENT_WINDOW_FOCUS_LOST;
    input.HandleEvent(event);
    Check(!Controls::Read(input, s).held, "Focus loss left input stuck");
  }

  void Persistence() {
    auto path = std::filesystem::current_path() / "profile-test";
    std::filesystem::create_directories(path);
    auto clearWelcome = [&] {
      std::filesystem::remove(path / "welcome" / "player-setup.local");
      std::filesystem::remove(path / "welcome" / "profile.tsav");
      std::filesystem::remove(BinarySave::BackupPath(path / "welcome" / "profile.tsav"));
      std::filesystem::remove(path / "welcome");
    };
    clearWelcome();
    std::filesystem::create_directories(path / "welcome");
    Profile welcome;
    welcome.Load(path / "welcome");
    Check(!welcome.SetupComplete() && !welcome.CompleteSetup("    ") &&
              !welcome.CompleteSetup("...") && !welcome.CompleteSetup("you"),
          "Guest and online setup require a real nickname");
    welcome.Save();
    Check(!welcome.SetupComplete(), "Autosave must not dismiss setup");
    Check(welcome.CompleteSetup("nova 7 "), "Save player setup");
    Profile returning;
    returning.Load(path / "welcome");
    Check(returning.SetupComplete() && returning.settings.playerName == "NOVA 7",
          "Keep nickname and skip welcome on relaunch");
    returning.settings.playerName = "RIVER";
    returning.Save();
    returning.Load(path / "welcome");
    Check(returning.SetupComplete(), "Renaming does not restart setup");
    clearWelcome();

    Profile p;
    Check(!p.settings.showDropTrail && p.settings.bloom == 0,
          "Drop trail should default off and bloom default full");
    p.Load(path);
    p.settings = {};
    p.stats = {};
    p.settings.Bind(0, 0, SDL_SCANCODE_DOWN, false);
    p.settings.Bind(1, 1, SDL_GAMEPAD_BUTTON_SOUTH, true);
    p.settings.music = 3;
    p.settings.palette = 2;
    p.settings.rate = 0;
    p.settings.sdf = 0;
    p.settings.bloom = 2;
    p.settings.showGhost = false;
    p.settings.showDropTrail = true;
    p.settings.showGrid = false;
    p.settings.playerName = "redshifted labs";
    p.settings.reducedMotion = true;
    p.settings.fullscreen = true;
    TetrisGame g;
    g.Drop();
    g.Update(.5f);
    p.Finish(g, true);
    Profile reload;
    reload.Load(path);
    auto &s = reload.settings;
    Check(s.players[1].keys[2] == SDL_SCANCODE_A &&
          s.players[0].keys[0] == SDL_SCANCODE_DOWN &&
          s.players[1].pad[3] == SDL_GAMEPAD_BUTTON_DPAD_RIGHT &&
          s.music == 3 && s.fullscreen && s.reducedMotion && s.palette == 2 &&
          s.rate == 0 && s.sdf == 0 && s.bloom == 2 && !s.showGhost &&
          s.showDropTrail && !s.showGrid &&
          s.playerName == "REDSHIFTED LABS",
          "Bindings or settings save");
    Check(reload.stats.wins == 1 && reload.stats.timeMs == 500 &&
          reload.stats.pieces == 1,
          "Profile statistics");
    // Save a second time so .bak retains the first snapshot, then test CRC
    // corruption fallback + complete rejection of invalid/legacy data.
    p.settings.playerName = "NEW 2";
    p.Save();
    {
      std::ifstream in(path / "profile.tsav", std::ios::binary);
      std::string raw((std::istreambuf_iterator<char>(in)), {});
      in.close();
      Check(raw.size() > 30, "Expected binary profile.tsav");
      raw.back() = static_cast<char>(static_cast<unsigned char>(raw.back()) ^ 0xFFu);
      std::ofstream out(path / "profile.tsav", std::ios::binary | std::ios::trunc);
      out.write(raw.data(), static_cast<std::streamsize>(raw.size()));
    }
    reload.Load(path);
    Check(reload.settings.playerName == "REDSHIFTED LABS" &&
          reload.settings.showDropTrail && reload.settings.bloom == 2,
          "Corrupt profile.tsav should recover from profile.tsav.bak");

    std::ofstream(path / "profile.tsav", std::ios::binary | std::ios::trunc)
        << "v5\n3 3 10 1 1 1 2 150 0 0 0 0 ACE9\n";
    std::filesystem::remove(BinarySave::BackupPath(path / "profile.tsav"));
    reload.Load(path);
    Check(reload.settings.master == 10 && reload.settings.music == 10 &&
          reload.settings.playerName == "YOU",
          "Bad/legacy profile should load defaults");

    HighScoreManager times(path / "times.tsav", true, 1, 40);
    for (int n = 20; n > 0; n--) {
      times.AddScore(n * 1000);
    }
    times.Save();
    HighScoreManager saved(path / "times.tsav", true, 1, 40);
    saved.Load();
    Check(saved.GetScores().size() == 10 &&
          saved.GetScores().front().score == 1000 &&
          saved.IsHighScore(1900) && !saved.IsHighScore(11000),
          "Sprint ranking");
    std::filesystem::remove(path / "profile.tsav");
    std::filesystem::remove(BinarySave::BackupPath(path / "profile.tsav"));
    std::filesystem::remove(path / "times.tsav");
    std::filesystem::remove(BinarySave::BackupPath(path / "times.tsav"));
    std::filesystem::remove(path);

    // Live mid-run achievement tracking across all 120 achievements.
    static_assert(kAchievementCount == 120);
    Statistics baseStats;
    baseStats.lines = 996;
    uint32_t seed = 0;
    while (PieceGenerator(seed).peek() != TetrominoType::I) {
      ++seed;
    }
    TetrisGame liveAch(GameMode::Marathon, nullptr, seed);
    liveAch.Rotate();
    int gap = liveAch.Current().GetX() + liveAch.Current().GetBlocks()[0].x;
    for (int y = Grid::ACTUAL_HEIGHT - 4; y < Grid::ACTUAL_HEIGHT; ++y)
      for (int x = 0; x < Grid::WIDTH; ++x)
        if (x != gap) {
          liveAch.GetGrid().setCell(x, y, 1);
        }
    Check(liveAch.Drop().perfect, "Live achievement fixture setup");
    const auto mid = baseStats.Evaluate(liveAch, AchievementContext{});
    Check(!mid[0] && mid[1] && mid[4] && mid[7],
          "Quad, Perfect Clear, and 1,000-line milestone should unlock live mid-run");
    AchievementContext kingCtx{};
    kingCtx.finished = true;
    kingCtx.won = true;
    kingCtx.isVersus = true;
    kingCtx.rules = VersusRules::Battle;
    kingCtx.botDiff = BotDifficulty::King;
    kingCtx.versusAttacksSent = 25;
    kingCtx.versusGarbageCanceled = 10;
    kingCtx.versusGarbageReceived = 0;
    const auto fin = baseStats.Evaluate(liveAch, kingCtx);
    Check(fin[0] && fin[6] && fin[104] && fin[105] && fin[106] && fin[107],
          "Versus King victory, attack, cancel, and clean-sheet bits should evaluate");

    const auto bitPath = std::filesystem::temp_directory_path() / "tetris-ach-bits";
    std::filesystem::create_directories(bitPath);
    Profile achProf;
    achProf.Load(bitPath);
    achProf.Finish(liveAch, true, &kingCtx);
    Profile achReload;
    achReload.Load(bitPath);
    const auto savedBits = achReload.stats.Unlocked();
    Check(savedBits[1] && savedBits[104] && savedBits[107],
          "High-index (>=64) achievement bits did not survive profile.tsav roundtrip");
    std::filesystem::remove_all(bitPath);
  }

  void LocalRace() {
    Race race(GameMode::Local, 90);
    RaceFrame pause;
    pause.controls.pressed = Controls::Mask(Action::Pause);
    race.Tick({}, pause);
    race.Tick({}, {});
    Check(race.Paused(), "P2 pause");
    race.Tick(pause, {});
    for (int i = 0; i < 180; i++)
      race.Tick({}, {});
    Check(!race.Countdown() && race.Board(0).Current().GetType() ==
          race.Board(1).Current().GetType(),
          "Versus countdown and seed");
    RaceFrame drop;
    drop.controls.pressed = Controls::Mask(Action::Drop);
    for (int i = 0; i < 30 && !race.Finished(); i++)
      race.Tick(drop, {});
    Check(race.Winner() == 1 && !race.Board(1).IsGameOver(), "Versus top out");
  }

  void Indicators() {
    TetrisGame g(GameMode::Marathon, nullptr, SeedFor(TetrominoType::O));
    Check(!g.IsGrounded() && g.LockProgress() == 0.f &&
          g.LockResetsRemaining() == 15 && g.DangerLevel() == 0.f,
          "Initial indicator state should be calm");
    for (int i = 0; i < 30; ++i) {
      g.MoveDown();
    }
    Check(g.IsGrounded() && g.LockProgress() == 0.f, "Expected grounded piece");
    g.Update(.25f);
    Check(std::abs(g.LockProgress() - 0.5f) < .01f,
          "Lock progress did not track lock timer");
    g.MoveLeft();
    Check(g.LockProgress() == 0.f && g.LockResetsRemaining() == 14,
          "Ground move did not reset lock progress or decrement reset budget");

    TetrisGame zen(GameMode::Zen, nullptr, SeedFor(TetrominoType::O));
    for (int i = 0; i < 30; ++i) {
      zen.MoveDown();
    }
    Check(zen.LockProgress() == 0.f, "Zen mode should not show lock progress");

    g.GetGrid().setCell(0, 7, 1); // visible row 5
    Check(std::abs(g.DangerLevel() - 0.25f) < .01f, "Low danger warning");
    g.GetGrid().setCell(4, 5, 1); // spawn zone threat at visible row 3
    Check(g.DangerLevel() >= 0.75f, "Spawn-lane danger boost missing");
    g.GetGrid().setCell(4, 4, 1); // visible row 2
    Check(g.DangerLevel() == 1.f, "Critical top-out danger missing");
  }

  void BattleGarbageAndAttack() {
    // Battle mode continues past 40 lines; 40-Line Race finishes at 40 lines.
    TetrisGame battle(GameMode::Local, nullptr, SeedFor(TetrominoType::O), true);
    TetrisGame sprint(GameMode::Local, nullptr, SeedFor(TetrominoType::O), false);
    auto clearSingleBottomLine = [](TetrisGame & g) {
      g.GetGrid().clear();
      const auto ghost = g.GetGhostPiece();
      std::array<bool, Grid::WIDTH> hole{};
      for (const auto b : ghost.GetBlocks()) {
        const auto pos = ghost.GetPosition() + b;
        if (pos.y == Grid::ACTUAL_HEIGHT - 1 && pos.x >= 0 &&
            pos.x < Grid::WIDTH) {
          hole[pos.x] = true;
        }
      }
      for (int x = 0; x < Grid::WIDTH; ++x) {
        if (!hole[x]) {
          g.GetGrid().setCell(x, Grid::ACTUAL_HEIGHT - 1, 1);
        }
      }
      const PlaceResult r = g.Drop();
      for (int t = 0; t < 10 && !g.IsGameOver(); ++t) {
        g.Update(0.05f);
      }
      return r;
    };
    for (int i = 0; i < 40; ++i) {
      clearSingleBottomLine(battle);
      clearSingleBottomLine(sprint);
    }
    Check(battle.GetLinesCleared() == 40 && !battle.Completed() &&
          !battle.IsGameOver(),
          "Battle mode should not end at 40 lines");
    Check(sprint.GetLinesCleared() == 40 && sprint.Completed() &&
          sprint.IsGameOver(),
          "40-Line Race should complete at 40 lines");

    // Back-to-Back Tetris and Perfect Clear attack power on a Battle board.
    TetrisGame b2b(GameMode::Local, nullptr, SeedFor(TetrominoType::I), true);
    auto setupAndDropTetris = [&](TetrisGame & g, bool allowPerfect = false) {
      g.GetGrid().clear();
      if (!allowPerfect) {
        g.GetGrid().setCell(0, Grid::ACTUAL_HEIGHT - 5, 2);
      }
      for (int row = Grid::ACTUAL_HEIGHT - 4; row < Grid::ACTUAL_HEIGHT; ++row)
        for (int col = 0; col < 9; ++col) {
          g.GetGrid().setCell(col, row, 1);
        }
      g.Rotate();
      for (int i = 0; i < 8; ++i) {
        g.MoveRight();
      }
      return g.Drop();
    };
    const PlaceResult pcTetris = setupAndDropTetris(b2b, true);
    Check(pcTetris.linesCleared == 4 && pcTetris.perfect &&
          pcTetris.attackSent == 9,
          "Perfect Clear Tetris should send 4 + 5 garbage lines");
    for (int t = 0; t < 10; ++t) {
      b2b.Update(0.05f);
    }
    while (b2b.Current().GetType() != TetrominoType::I) {
      b2b.GetGrid().clear();
      b2b.Drop(); // Drop non-I pieces without clearing lines to keep B2B alive.
      for (int t = 0; t < 10; ++t) {
        b2b.Update(0.05f);
      }
    }
    const PlaceResult secondTetris = setupAndDropTetris(b2b, false);
    Check(secondTetris.linesCleared == 4 && !secondTetris.perfect &&
          secondTetris.backToBack && secondTetris.attackSent == 5,
          "Back-to-Back Tetris should grant +1 attack bonus");

    // Test Race(Battle) attack queueing, FIFO cancellation, and delayed rise.
    Race race(GameMode::Local, SeedFor(TetrominoType::I), nullptr, 0,
              VersusRules::Battle);
    for (int i = 0; i < 180; ++i)
      race.Tick({}, {});
    Check(!race.Countdown(), "Battle race countdown should finish");

    // Fill rows for a non-PC 4-line Tetris on P0 while leaving P1 clean.
    race.Board(0).GetGrid().setCell(0, Grid::ACTUAL_HEIGHT - 5, 2);
    for (int row = Grid::ACTUAL_HEIGHT - 4; row < Grid::ACTUAL_HEIGHT; ++row)
      for (int col = 0; col < 9; ++col) {
        race.Board(0).GetGrid().setCell(col, row, 1);
      }
    RaceFrame rot;
    rot.controls.pressed = Controls::Mask(Action::Clockwise);
    race.Tick(rot, {});
    RaceFrame right;
    right.controls.pressed = Controls::Mask(Action::Right);
    for (int i = 0; i < 6; ++i)
      race.Tick(right, {});
    RaceFrame drop;
    drop.controls.pressed = Controls::Mask(Action::Drop);
    race.Tick(drop, {});

    Check(race.AttacksSent(0) == 4 && race.PendingGarbage(1) == 4 &&
          race.ReadyGarbage(1) == 0,
          "Tetris attack should queue 4 delayed garbage lines on opponent");

    // Have P1 score a non-PC Double (1 attack) before delay expires to cancel 1 line.
    for (int t = 0; t < 10; ++t)
      race.Tick({}, {});
    race.Board(1).GetGrid().setCell(0, Grid::ACTUAL_HEIGHT - 3, 2);
    for (int row = Grid::ACTUAL_HEIGHT - 2; row < Grid::ACTUAL_HEIGHT; ++row)
      for (int col = 0; col < 9; ++col) {
        race.Board(1).GetGrid().setCell(col, row, 2);
      }
    // Rotate P1's I piece vertically and push to col 9.
    race.Tick({}, rot);
    for (int i = 0; i < 6; ++i)
      race.Tick({}, right);
    race.Tick({}, drop);
    Check(race.LastResult(1).linesCleared == 2 &&
          race.LastResult(1).garbageCanceled == 1 &&
          race.PendingGarbage(1) == 3 && race.AttacksSent(1) == 0,
          "Line clear should cancel queued incoming garbage before sending");

    // Advance past 45-tick garbage travel delay and lock a non-clearing piece on P1.
    for (int t = 0; t < 50; ++t)
      race.Tick({}, {});
    Check(race.ReadyGarbage(1) == 3, "Queued garbage should become ready");
    // Move next piece left cleanly away from anything and drop without clearing.
    race.Board(1).GetGrid().clear();
    race.Tick({}, drop);
    Check(race.LastGarbageApplied(1) == 3 && race.GarbageReceived(1) == 3 &&
          race.PendingGarbage(1) == 0,
          "Ready garbage should rise onto P1 board after non-clearing lock");
    int garbageCellsBottomRow = 0;
    for (int x = 0; x < Grid::WIDTH; ++x)
      garbageCellsBottomRow +=
        (race.Board(1).GetGrid().getCell(x, Grid::ACTUAL_HEIGHT - 1) ==
         Grid::CELL_GARBAGE);
    Check(garbageCellsBottomRow == 9,
          "Garbage row should have 9 solid garbage cells and 1 hole");

    // Verify top-out detection on garbage overflow.
    Grid overflow;
    overflow.setCell(0, 0, 1);
    Check(!overflow.pushGarbage(1, 0),
          "Garbage push into occupied top buffer row should signal top-out");

    // 40-Line Race must suppress attack outputs and queue zero garbage.
    Race raceOnly(GameMode::Local, SeedFor(TetrominoType::I), nullptr, 0,
                  VersusRules::Race);
    for (int t = 0; t < 180; ++t)
      raceOnly.Tick({}, {});
    raceOnly.Board(0).GetGrid().setCell(0, Grid::ACTUAL_HEIGHT - 5, 2);
    for (int row = Grid::ACTUAL_HEIGHT - 4; row < Grid::ACTUAL_HEIGHT; ++row)
      for (int col = 0; col < 9; ++col) {
        raceOnly.Board(0).GetGrid().setCell(col, row, 1);
      }
    raceOnly.Tick(rot, {});
    for (int i = 0; i < 6; ++i)
      raceOnly.Tick(right, {});
    raceOnly.Tick(drop, {});
    Check(raceOnly.LastResult(0).linesCleared == 4 &&
          raceOnly.LastResult(0).attackSent == 0 &&
          raceOnly.LastResult(0).garbageCanceled == 0 &&
          raceOnly.AttacksSent(0) == 0 && raceOnly.PendingGarbage(1) == 0,
          "40-Line Race should emit zero attacks or garbage");
  }

  void BotVersusGameplay() {
    BotPlayer defBot;
    Check(defBot.Difficulty() == BotDifficulty::Novice &&
          std::string(BotDifficultyName(defBot.Difficulty())) == "Novice" &&
          int(BotDifficulty::Novice) < int(BotDifficulty::Easy) &&
          int(BotDifficulty::Master) < int(BotDifficulty::King) &&
          std::string(BotDifficultyName(BotDifficulty::King)) == "King",
          "Difficulty ordering should run Novice -> ... -> Ace -> King");

    // Novice vs Hard stability test
    {
      Race race(GameMode::Bot, 20260401, nullptr, 0, VersusRules::Battle);
      BotPlayer p0(BotDifficulty::Hard, 101);
      BotPlayer p1(BotDifficulty::Novice, 202);
      for (int t = 0; t < 180; ++t)
        race.Tick({}, {});
      for (int t = 0; t < 600 && !race.Finished(); ++t) {
        const RaceFrame f0 =
          p0.Think(race.Board(0), race.PendingGarbage(0), Race::Step);
        const RaceFrame f1 =
          p1.Think(race.Board(1), race.PendingGarbage(1), Race::Step);
        race.Tick(f0, f1);
      }
      Check(race.Board(0).Pieces() >= 4 && race.Board(1).Pieces() >= 4,
            "Bots should continuously place pieces without stalling");
    }

    // Unbeatable King speed, attack, and dominance test vs Master ("Ace")
    {
      Race race(GameMode::Bot, 20261225, nullptr, 0, VersusRules::Battle);
      BotPlayer ace(BotDifficulty::Master, 303);
      BotPlayer king(BotDifficulty::King, 404);
      for (int t = 0; t < 180; ++t)
        race.Tick({}, {});
      for (int t = 0; t < 720 && !race.Finished(); ++t) {
        const RaceFrame f0 =
          ace.Think(race.Board(0), race.PendingGarbage(0), Race::Step);
        const RaceFrame f1 =
          king.Think(race.Board(1), race.PendingGarbage(1), Race::Step);
        race.Tick(f0, f1);
      }
      Check(race.Board(1).Pieces() > race.Board(0).Pieces() &&
            race.Board(1).Pieces() >= 60 &&
            race.AttacksSent(1) > race.AttacksSent(0),
            "King should vastly outpace Ace in PPS and attack output");
    }
  }

  void ModernMechanics() {
    // 1. 0 ms ARR instant wall-to-wall movement & Dedicated Soft Drop Factor (SDF).
    {
      TetrisGame zen(GameMode::Zen, nullptr, SeedFor(TetrominoType::O));
      PlayerInput player;
      const uint16_t left = Controls::Mask(Action::Left);
      const int startX = static_cast<int8_t>(zen.Current().GetX()) + 0;
      player.Apply(zen, {left, left}, 0.01f, 120, 0, 20);
      Check(zen.Current().GetX() == startX - 1,
            "Initial press with DAS > 0 should step 1 cell before wall slam");
      player.Apply(zen, {0, left}, 0.13f, 120, 0, 20);
      Check(zen.Current().GetX() == 0,
            "0 ms ARR after DAS expiry should slam instantaneously to wall");

      // Instant (20G / sdf == 0) soft drop drops to bottom without locking.
      const int startY = static_cast<int8_t>(zen.Current().GetY()) + 0;
      const int ghostY = zen.GetGhostPiece().GetY();
      const uint16_t soft = Controls::Mask(Action::Soft);
      player.Apply(zen, {soft, soft}, 0.016f, 120, 0, 0);
      Check(zen.Current().GetY() == ghostY && zen.Current().GetY() > startY &&
            zen.CanAct() && zen.GetScore() == ghostY - startY,
            "Instant SDF should sonic drop to surface without locking");

      // 0 ms DAS + 0 ms ARR slams to wall on the very first press.
      TetrisGame wallTest(GameMode::Zen, nullptr, SeedFor(TetrominoType::O));
      PlayerInput instantPlayer;
      instantPlayer.Apply(wallTest, {Controls::Mask(Action::Right),
                                     Controls::Mask(Action::Right)
                                    },
                          0.016f, 0, 0, 20);
      Check(wallTest.Current().GetX() == Grid::WIDTH - 2,
            "0 ms DAS + 0 ms ARR should reach right wall in 1 frame");
    }

    // 2. DAS preserved across line clear + IRS & IHS buffering.
    {
      uint32_t seedITJ = 0;
      for (uint32_t s = 0; s < 5000; ++s) {
        PieceGenerator pg(s);
        if (pg.peek(0) == TetrominoType::I && pg.peek(1) != TetrominoType::O &&
            pg.peek(2) == TetrominoType::T) {
          seedITJ = s;
          break;
        }
      }
      TetrisGame g(GameMode::Marathon, nullptr, seedITJ);
      const TetrominoType secondType = g.GetNextPiece(0).GetType();
      const TetrominoType thirdType = g.GetNextPiece(1).GetType();
      Check(g.Current().GetType() == TetrominoType::I &&
            thirdType == TetrominoType::T,
            "Unexpected seed layout");
      FillAroundGhost(g);
      PlayerInput input;
      const uint16_t drop = Controls::Mask(Action::Drop);
      input.Apply(g, {drop, 0}, 0.016f, 100, 0, 20);
      Check(g.IsClearingLines() && !g.CanAct(), "Expected line clear state");

      // Hold Left past 100 ms DAS during collapse + press Hold (IHS) + Flip180 (IRS).
      const uint16_t left = Controls::Mask(Action::Left);
      const uint16_t hold = Controls::Mask(Action::Hold);
      const uint16_t flip180 = Controls::Mask(Action::Flip180);
      input.Apply(g, {static_cast<uint16_t>(left | hold | flip180), left}, 0.05f,
                  100, 0, 20);
      g.Update(0.05f);
      input.Apply(g, {0, left}, 0.11f, 100, 0, 20);
      g.Update(0.26f); // Completes 0.30s clear animation -> spawns with IHS + IRS!
      Check(g.CanAct() && g.GetHeldPiece().has_value() &&
            g.GetHeldPiece()->GetType() == secondType &&
            g.Current().GetType() == thirdType &&
            g.Current().GetRotation() == 2,
            "IHS + IRS failed to hold and 180-rotate on spawn");

      // First active tick after spawn must still have DAS charged (no fresh 100 ms wait).
      input.Apply(g, {0, left}, 0.016f, 100, 0, 20);
      Check(g.Current().GetX() == 1,
            "Horizontal DAS was wiped across line clear instead of staying charged");
    }

    // 3. 180-degree rotation & wall kick + T-Spin Mini vs Full T-Spin distinction.
    {
      TetrisGame rotTest(GameMode::Zen, nullptr, SeedFor(TetrominoType::T));
      rotTest.Rotate180();
      Check(rotTest.Current().GetRotation() == 2, "Flip180 did not set rot=2");

      // Occupy BOTH back corners and ONE front corner -> T-Spin Mini!
      TetrisGame mini(GameMode::Zen, nullptr, SeedFor(TetrominoType::T));
      mini.Rotate(false); // rot 3
      for (int i = 0; i < 20; ++i) {
        mini.MoveDown();
      }
      const int tx = static_cast<int8_t>(mini.Current().GetX()) + 0;
      const int fy = static_cast<int8_t>(mini.Current().GetY()) + 0;
      Check(fy == Grid::ACTUAL_HEIGHT - 2, "T did not reach bottom row");
      mini.GetGrid().setCell(tx - 1, fy - 1, 1); // back-left
      mini.GetGrid().setCell(tx + 1, fy - 1, 1); // back-right
      mini.GetGrid().setCell(tx - 1, fy + 1, 1); // front-left
      mini.Rotate(); // 3 -> 0 cleanly at (tx, fy)
      Check(mini.Current().GetRotation() == 0 && mini.Current().GetY() == fy,
            "T should fit cleanly in Mini corner slot");
      const PlaceResult miniRes = mini.Drop();
      Check(miniRes.tSpinMini && !miniRes.tSpin && miniRes.points == 100,
            "1 front + 2 back T corners without fin kick should score T-Spin Mini");
    }

    // 4. Master gravity ramp (> Level 10 -> Level 20 20G) & Guideline Lock-Out.
    {
      TetrisGame fast(GameMode::Marathon, nullptr, SeedFor(TetrominoType::I));
      const float lv1 = fast.FallInterval();
      for (int i = 0; i < 140; ++i) {
        fast.GetGrid().clear();
        for (int x = 0; x < Grid::WIDTH; ++x) {
          fast.GetGrid().setCell(x, Grid::ACTUAL_HEIGHT - 1, 1);
        }
        fast.Drop();
        fast.Update(0.31f);
      }
      Check(fast.GetLevel() == 15 && fast.FallInterval() < 0.02f &&
            fast.FallInterval() < lv1,
            "Master gravity curve should continue accelerating past Level 10");

      for (int i = 0; i < 50; ++i) {
        fast.GetGrid().clear();
        for (int x = 0; x < Grid::WIDTH; ++x) {
          fast.GetGrid().setCell(x, Grid::ACTUAL_HEIGHT - 1, 1);
        }
        fast.Drop();
        fast.Update(0.31f);
      }
      Check(fast.GetLevel() == 20 && fast.FallInterval() == 0.f &&
            fast.Current().GetY() == fast.GetGhostPiece().GetY(),
            "Level 20 should engage 20G instant gravity on spawn");

      // Guideline Lock-Out vs poking buffer zone:
      TetrisGame bufPoke(GameMode::Zen, nullptr, SeedFor(TetrominoType::I));
      bufPoke.Rotate(); // vertical I spans 4 rows in col = X + 1
      for (int i = 0; i < 4; ++i) {
        bufPoke.MoveLeft();  // push safely to col 1, clear of cols 3..6 spawn box
      }
      for (int y = 4; y < Grid::ACTUAL_HEIGHT; ++y) {
        bufPoke.GetGrid().setCell(bufPoke.Current().GetX() + 1, y, 1);
      }
      bufPoke.Drop();
      Check(!bufPoke.IsGameOver(),
            "Locking partly into buffer zone should NOT trigger immediate top-out");

      // Locking completely inside buffer zone (all 4 blocks y < 2) MUST trigger Lock-Out.
      TetrisGame lockOut(GameMode::Zen, nullptr, SeedFor(TetrominoType::I));
      lockOut.MoveLeft(); // horizontal I occupies cols 2..5 at y = 2
      lockOut.GetGrid().setCell(3, 3, 1);
      lockOut.ApplyGarbage(1, 9); // shifts cell (3,3)->(3,2), lifting I to y = 1
      lockOut.Drop();
      Check(lockOut.IsGameOver(),
            "Locking all 4 blocks above visible top should trigger Lock-Out");
    }
  }

  void ModesStatsAndReplays() {
    // 1. Custom Marathon starting level & custom Sprint target lines
    TetrisGame startLv20(GameMode::Marathon, nullptr, 1234, false, 20, 0);
    Check(startLv20.StartLevel() == 20 && startLv20.GetLevel() == 20 &&
          startLv20.FallInterval() == 0.f &&
          startLv20.Current().GetY() == startLv20.GetGhostPiece().GetY(),
          "Custom Lv 20 start should launch immediately in 20G");

    TetrisGame shortSprint(GameMode::Sprint, nullptr, SeedFor(TetrominoType::I),
                           false, 1, 20);
    Check(shortSprint.GoalLines() == 20, "Custom Sprint target not applied");
    for (int i = 0; i < 20; ++i) {
      shortSprint.GetGrid().clear();
      for (int x = 0; x < Grid::WIDTH; ++x) {
        shortSprint.GetGrid().setCell(x, Grid::ACTUAL_HEIGHT - 1, 1);
      }
      shortSprint.Drop();
      shortSprint.Update(0.31f);
    }
    Check(shortSprint.Completed() && shortSprint.GetLinesCleared() == 20,
          "Custom 20L Sprint did not complete at 20 lines");

    // 2. Daily date shifting across year boundaries
    Check(ShiftDailySeed(20260101, -1) == 20251231 &&
          FormatDailyDate(20251231) == "2025-12-31",
          "Daily date stepping across year boundary failed");

    // 3. Finesse fault tracking & rate telemetry
    {
      TetrisGame fin(GameMode::Marathon, nullptr, SeedFor(TetrominoType::T));
      PlayerInput pi;
      const uint16_t left = Controls::Mask(Action::Left);
      const uint16_t right = Controls::Mask(Action::Right);
      const uint16_t drop = Controls::Mask(Action::Drop);
      // Clean drop at spawn: 0 faults
      pi.Apply(fin, {drop, 0}, 1.f / 60.f, 150, 50, 20);
      Check(fin.FinesseFaults() == 0, "Spawn drop should incur 0 finesse faults");
      fin.Update(0.1f);
      // Wasted back-and-forth presses before locking should add finesse faults.
      pi.Apply(fin, {left, left}, 1.f / 60.f, 150, 50, 20);
      pi.Apply(fin, {right, right}, 1.f / 60.f, 150, 50, 20);
      pi.Apply(fin, {left, left}, 1.f / 60.f, 150, 50, 20);
      pi.Apply(fin, {right, right}, 1.f / 60.f, 150, 50, 20);
      pi.Apply(fin, {drop, 0}, 1.f / 60.f, 150, 50, 20);
      Check(fin.FinesseFaults() > 0 && fin.PiecesPerSec() > 0.0,
            "Extra manual presses should record finesse faults and PPS");
    }

    // 4. Deterministic Replay record -> save -> load -> exact playback parity
    {
      const auto replayPath = std::filesystem::current_path() / "replay-test.tsav";
      std::filesystem::remove(replayPath);
      constexpr uint32_t seed = 98765;
      TetrisGame live(GameMode::Marathon, nullptr, seed, false, 3, 0);
      PlayerInput liveInput;
      ReplayRecorder recorder;
      recorder.Begin(live, 120, 0, 20, "PLY1");

      constexpr float step = 1.f / 60.f;
      for (int tick = 0; tick < 240 && !live.IsGameOver(); ++tick) {
        Controls c{};
        if (tick % 17 == 1) {
          c.pressed |= Controls::Mask(Action::Clockwise);
        }
        if (tick % 23 < 10) {
          c.held |= Controls::Mask(Action::Left);
        }
        if (tick % 23 == 0) {
          c.pressed |= Controls::Mask(Action::Left);
        }
        if (tick % 19 == 0) {
          c.pressed |= Controls::Mask(Action::Drop);
        }
        if (tick == 40) {
          c.pressed |= Controls::Mask(Action::Hold);
        }
        recorder.RecordTick(c);
        liveInput.Apply(live, c, step, 120, 0, 20);
        live.Update(step);
      }
      const ReplayData saved = recorder.Finish(live);
      Check(!saved.Empty() && saved.Save(replayPath), "Replay save failed");
      Check(BinarySave::PeekKind(replayPath) == BinarySave::SaveKind::Replay,
            "PeekKind did not recognize binary Replay");

      auto loadedOpt = ReplayData::Load(replayPath);
      {
        std::ofstream corrupt(replayPath, std::ios::binary | std::ios::app);
        corrupt << '!';
      }
      Check(!ReplayData::Load(replayPath).has_value(),
            "Corrupted replay CRC should fail Load");
      std::filesystem::remove(replayPath);
      Check(loadedOpt.has_value() && loadedOpt->seed == seed &&
            loadedOpt->startLevel == 3 && loadedOpt->playerName == "PLY1",
            "Replay reload metadata mismatch");

      TetrisGame playback(loadedOpt->mode, nullptr, loadedOpt->seed, false,
                          loadedOpt->startLevel, loadedOpt->targetLines);
      PlayerInput playInput;
      ReplayReader reader;
      reader.Reset(*loadedOpt);
      Controls rc{};
      while (reader.NextTick(rc)) {
        playInput.Apply(playback, rc, step, loadedOpt->delay, loadedOpt->rate,
                        loadedOpt->sdf);
        playback.Update(step);
      }
      Check(playback.GetScore() == live.GetScore() &&
            playback.Pieces() == live.Pieces() &&
            playback.GetLinesCleared() == live.GetLinesCleared() &&
            playback.FinesseFaults() == live.FinesseFaults(),
            "Replay playback diverged in counters");
      for (int y = 0; y < Grid::ACTUAL_HEIGHT; ++y)
        for (int x = 0; x < Grid::WIDTH; ++x)
          Check(playback.GetGrid().getCell(x, y) == live.GetGrid().getCell(x, y),
                "Replay playback diverged in grid state");
    }
  }

  void VisualJuiceState() {
    TetrisGame g(GameMode::Marathon, nullptr, 1337u);
    const auto spawned = g.Current();
    const auto ghost = g.GetGhostPiece();
    const int expectedDrop = ghost.GetY() - spawned.GetY();
    Check(expectedDrop > 5, "Expected room to hard drop in fresh board");
    const auto res = g.Drop();
    Check(res.locked && g.LastLockedPiece().GetType() == spawned.GetType() &&
          g.LastLockedPiece().GetY() == ghost.GetY(),
          "LastLockedPiece should match landed drop pose");

    Race race(GameMode::Local, 777u, nullptr, 0, VersusRules::Battle);
    for (int t = 0; t < 185; ++t) {
      race.Tick({}, {});
    }
    RaceFrame f{};
    f.controls.pressed = Controls::Mask(Action::Drop);
    race.Tick(f, {});
    Check(race.LastHardDrop(0).has_value() && race.LastDropDistance(0) > 5,
          "Race should track hard drop pose and distance");

    ParticleSystem ps(64);
    TetrisCell cell;
    cell.SetSize(30.0f);
    cell.SetGridOffset(100.f, 80.f);
    ps.EmitHardDropBurst(cell, g.LastLockedPiece(), expectedDrop);
    ps.EmitTSpinBurst(cell, g.LastLockedPiece(), false, 2);
    ps.EmitGarbageSlamBurst(cell, 4);
    Check(ps.ActiveCount() > 0 && ps.ActiveCount() <= 64,
          "Particle bursts should allocate within pool");
    for (int i = 0; i < 40; ++i) {
      ps.Update(0.05f);
    }
    Check(ps.ActiveCount() == 0,
          "Particles must decay cleanly to zero active");
  }
} // namespace
int main() {
  try {
    QueueAndHold();
    LockAndScore();
    Lines();
    TimingAndInput();
    Persistence();
    LocalRace();
    Indicators();
    BattleGarbageAndAttack();
    BotVersusGameplay();
    ModernMechanics();
    ModesStatsAndReplays();
    VisualJuiceState();
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
