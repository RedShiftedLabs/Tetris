#include "Controls.h"
#include "HighScoreManager.h"
#include "InputManager.h"
#include "Race.h"
#include <fstream>
#include <iostream>
#include <set>
#include <stdexcept>

namespace {
void Check(bool condition, const char *message) {
  if (!condition)
    throw std::runtime_error(message);
}

uint32_t SeedFor(TetrominoType type) {
  for (uint32_t seed = 0; seed < 1000; ++seed)
    if (PieceGenerator(seed).peek() == type)
      return seed;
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
  for (int i = 0; i < 30; i++)
    g.MoveDown();
  Check(!g.Update(.45f).locked, "Missing lock delay");
  g.MoveLeft();
  Check(!g.Update(.45f).locked && g.Update(.06f).locked,
        "Moving on the ground must reset lock delay");
  g.Reset(SeedFor(TetrominoType::O));
  for (int i = 0; i < 30; i++)
    g.MoveDown();
  for (int i = 0; i < 16; i++) {
    if (i % 2)
      g.MoveRight();
    else
      g.MoveLeft();
    g.Update(.27f);
  }
  Check(g.Pieces() == 1, "Unlimited lock delay resets");
  g.Reset(SeedFor(TetrominoType::T));
  for (int i = 0; i < 30; i++)
    g.MoveDown();
  int x = g.Current().GetX(), y = g.Current().GetY();
  for (int dx : {-1, 1})
    for (int dy : {-1, 1})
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
    for (int x = 0; x < Grid::WIDTH; x++)
      g.GetGrid().setCell(x, ghost.GetY() + block.y, 1);
  }
  for (auto block : ghost.GetBlocks())
    g.GetGrid().setCell(ghost.GetX() + block.x, ghost.GetY() + block.y, 0);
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
    for (int x = 0; x < 10; x++)
      g.GetGrid().setCell(x, y, 1);
  auto second = g.Drop();
  Check(second.backToBack && second.points == 1500 && g.BestCombo() == 2,
        "Back-to-back and combo multipliers");
  g.Update(.31f);
  g.GetGrid().clear();
  for (int i = 0; i < 45 && !g.IsGameOver(); i++) {
    // A complete row underneath the stack must collapse once per turn.
    for (int x = 0; x < 10; x++)
      g.GetGrid().setCell(x, 21, 1);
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
    int y = zen.Current().GetY();
    for (auto block : zen.Current().GetBlocks())
      Check(y + block.y >= Grid::BUFFER_ZONE, "Spawned a hidden piece");
    zen.Update(300);
    Check(zen.Current().GetY() == y, "Zen gravity");
  }
  PlayerInput player;
  auto left = Controls::Mask(Action::Left);
  int x = zen.Current().GetX();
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
  Profile p;
  p.Load(path);
  p.settings = {};
  p.stats = {};
  p.settings.Bind(0, 0, SDL_SCANCODE_DOWN, false);
  p.settings.Bind(1, 1, SDL_GAMEPAD_BUTTON_SOUTH, true);
  p.settings.music = 3;
  p.settings.palette = 2;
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
            s.music == 3 && s.fullscreen && s.reducedMotion && s.palette == 2,
        "Bindings or settings save");
  Check(reload.stats.wins == 1 && reload.stats.timeMs == 500 &&
            reload.stats.pieces == 1,
        "Profile statistics");
  std::ofstream(path / "profile.txt") << "v1 100 0";
  reload.Load(path);
  Check(reload.settings.master == 10 && reload.settings.music == 10,
        "Bad settings should load defaults");
  HighScoreManager times(path / "times.txt", true);
  for (int n = 20; n > 0; n--)
    times.AddScore(n * 1000);
  times.Save();
  HighScoreManager saved(path / "times.txt", true);
  saved.Load();
  Check(saved.GetScores().size() == 10 &&
            saved.GetScores().front().score == 1000 &&
            saved.IsHighScore(1900) && !saved.IsHighScore(11000),
        "Sprint ranking");
  std::filesystem::remove(path / "profile.txt");
  std::filesystem::remove(path / "times.txt");
  std::filesystem::remove(path);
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
} // namespace
int main() {
  try {
    QueueAndHold();
    LockAndScore();
    Lines();
    TimingAndInput();
    Persistence();
    LocalRace();
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
