#include "BinarySave.h"
#include "RunStore.h"
#include "TetrisGame.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
  namespace fs = std::filesystem;
  void Check(bool condition, const char *message) {
    if (!condition) {
      throw std::runtime_error(message);
    }
  }

  void SameBoard(const TetrisGame &a, const TetrisGame &b) {
    const auto &p = a.Current(), &q = b.Current();
    Check(a.Mode() == b.Mode() && a.Seed() == b.Seed(), "Mode or seed lost");
    Check(a.CanAct() == b.CanAct() && a.CanHold() == b.CanHold(),
          "Clearing or hold state lost");
    Check(p.GetType() == q.GetType() && p.GetRotation() == q.GetRotation() &&
          p.GetX() == q.GetX() && p.GetY() == q.GetY(),
          "Active piece lost");
    Check(a.GetHeldPiece().has_value() == b.GetHeldPiece().has_value(),
          "Hold slot lost");
    if (a.GetHeldPiece())
      Check(a.GetHeldPiece()->GetType() == b.GetHeldPiece()->GetType(),
            "Wrong held piece");
    Check(a.GetScore() == b.GetScore() && a.ElapsedMs() == b.ElapsedMs() &&
          a.GetLevel() == b.GetLevel() &&
          a.GetLinesCleared() == b.GetLinesCleared() &&
          a.GetComboCount() == b.GetComboCount() &&
          a.Pieces() == b.Pieces() && a.BestCombo() == b.BestCombo() &&
          a.Spins() == b.Spins() && a.Quads() == b.Quads() &&
          a.PerfectClears() == b.PerfectClears(),
          "Counters changed");
    for (int i = 0; i < 5; i++)
      Check(a.GetNextPiece(i).GetType() == b.GetNextPiece(i).GetType(),
            "Preview changed");
    for (int y = 0; y < Grid::ACTUAL_HEIGHT; y++)
      for (int x = 0; x < Grid::WIDTH; x++)
        Check(a.GetGrid().getCell(x, y) == b.GetGrid().getCell(x, y),
              "Grid changed");
  }

  void Slots(const RunStore &store) {
    for (auto mode : {
           GameMode::Marathon, GameMode::Sprint, GameMode::Ultra,
           GameMode::Zen, GameMode::Daily
         }) {
      TetrisGame original(mode, nullptr, 20240101);
      for (int i = 0; i < 6; i++) {
        if (i % 2 == 0) {
          original.HoldPiece();
        }
        if (i % 2) {
          original.MoveLeft();
        } else {
          original.MoveRight();
        }
        original.Drop();
        original.Update(.31f);
      }
      original.HoldPiece();
      original.MoveDown();
      original.Rotate(false);
      original.Update(.237f);
      Check(store.Save(original), "Save failed");
      auto copy = store.Load(mode);
      Check(copy != nullptr, "Could not load valid save");
      SameBoard(original, *copy);
      copy->HoldPiece();
      SameBoard(original, *copy);
      for (int i = 0; i < 4; ++i) {
        copy->Update(.68f);
        original.Update(.68f);
        copy->Drop();
        original.Drop();
        SameBoard(original, *copy);
      }
    }
    Check(store.List(nullptr).size() == 5, "One mode replaced another");
    for (auto mode : {
           GameMode::Online, GameMode::Local
         }) {
      TetrisGame race(mode);
      Check(!store.Save(race) && !store.Load(mode), "Saved a versus match");
    }
    Check(store.Remove(GameMode::Sprint) && !store.Load(GameMode::Sprint) &&
          store.List(nullptr).size() == 4,
          "Removed the wrong checkpoint");
  }

  void Timers(const RunStore &store) {
    TetrisGame game;
    for (int i = 0; i < 25; i++) {
      game.MoveDown();
    }
    game.Update(.482f);
    Check(store.Save(game), "Grounded save");
    auto resumed = store.Load(game.Mode());
    Check(resumed && !resumed->Update(.01f).locked &&
          resumed->Update(.01f).locked,
          "Lock countdown changed");
    TetrisGame ultra(GameMode::Ultra);
    ultra.Update(119.75f);
    Check(store.Save(ultra), "Ultra save");
    resumed = store.Load(GameMode::Ultra);
    Check(resumed && resumed->ElapsedMs() == 119750, "Ultra clock changed");
    resumed->Update(.25f);
    Check(resumed->Completed() && !store.Save(*resumed),
          "Expired Ultra could be saved");

    TetrisGame customSprint(GameMode::Sprint, nullptr, 777, false, 10, 100);
    Check(store.Save(customSprint), "Custom sprint save");
    auto loadedCustom = store.Load(GameMode::Sprint);
    Check(loadedCustom && loadedCustom->StartLevel() == 10 &&
          loadedCustom->GetLevel() == 10 &&
          loadedCustom->GoalLines() == 100,
          "Custom start level or goal lines lost across RunStore reload");
    Check(store.Remove(GameMode::Sprint), "Cleanup custom sprint failed");
  }

  void Clear(const RunStore &store) {
    uint32_t seed = 0;
    while (PieceGenerator(seed).peek() != TetrominoType::I) {
      ++seed;
    }
    TetrisGame game(GameMode::Marathon, nullptr, seed);
    game.Rotate();
    int gap = game.Current().GetX() + game.Current().GetBlocks()[0].x;
    for (int y = Grid::ACTUAL_HEIGHT - 4; y < Grid::ACTUAL_HEIGHT; y++)
      for (int x = 0; x < Grid::WIDTH; x++)
        if (x != gap) {
          game.GetGrid().setCell(x, y, 1);
        }
    Check(game.Drop().perfect, "Clear fixture failed");
    game.Update(.21f);
    Check(store.Save(game), "Cannot save flashing rows");
    auto copy = store.Load(game.Mode());
    Check(copy && !copy->CanAct(), "Clear lost");
    SameBoard(game, *copy);
    copy->Update(.08f);
    Check(!copy->CanAct(), "Rows collapsed early");
    copy->Update(.02f);
    game.Update(.10f);
    Check(copy->CanAct(), "Rows did not collapse on time");
    SameBoard(game, *copy);
    Check(store.Save(*copy), "Save after collapse failed");
    copy = store.Load(game.Mode());
    Check(bool(copy), "Save after a finished clear could not be loaded");
    SameBoard(game, *copy);
    for (int y = 18; y < 22; y++)
      for (int x = 0; x < 10; x++) {
        copy->GetGrid().setCell(x, y, 1);
      }
    auto clear = copy->Drop();
    Check(clear.backToBack && clear.points == 1500, "Back-to-back chain lost");
  }

  void FailedWrite(const fs::path &dir, const RunStore &store) {
    auto old = store.Load(GameMode::Daily);
    Check(old && old->Seed() == 20240101,
          "Daily did not retain its original date");
    // Block creation of the temporary file and check the old run survives.
    const auto staging = dir / "run-daily.tsav.tmp";
    fs::create_directory(staging);
    TetrisGame next(GameMode::Daily, nullptr, 20240102);
    Check(!store.Save(next), "Failed write reported success");
    auto recovered = store.Load(GameMode::Daily);
    Check(bool(recovered), "Lost the previous save after a failed write");
    SameBoard(*old, *recovered);
    fs::remove(staging);
    Check(store.Save(next), "Replacing a valid checkpoint failed");
    auto updated = store.Load(GameMode::Daily);
    Check(bool(updated), "Could not load replacement");
    SameBoard(next, *updated);
    Check(BinarySave::PeekKind(dir / "run-daily.tsav") ==
          BinarySave::SaveKind::RunCheckpoint,
          "PeekKind did not recognize RunCheckpoint");
    auto direct = RunStore::LoadFromFile(dir / "run-daily.tsav");
    Check(bool(direct), "LoadFromFile failed on valid checkpoint");
    SameBoard(*updated, *direct);
  }

  void DamagedFile(const fs::path &dir, const RunStore &store) {
    const auto path = dir / "run-zen.tsav";
    std::ifstream in(path, std::ios::binary);
    std::string valid((std::istreambuf_iterator<char>(in)), {});
    in.close();
    Check(valid.size() > 140, "Missing Zen fixture");
    auto reject = [&](const std::string & data) {
      std::ofstream(path, std::ios::binary | std::ios::trunc) << data;
      Check(!store.Load(GameMode::Zen), "Loaded a damaged save");
    };
    reject("TSAV");
    reject("RUN2 0 1 1 40");
    reject(valid.substr(0, valid.size() - 8));
    reject(valid + "x");
    reject(std::string(5000, '0'));
    std::string flipped = valid;
    flipped[flipped.size() - 5] ^= 0x01;
    reject(flipped);
    std::string badGrid = valid;
    badGrid[badGrid.size() - 2] = static_cast<char>(0x99);
    reject(badGrid);
    Check(bool(store.Load(GameMode::Daily)), "Bad save broke another mode");
    Check(!RunStore{}.Save(TetrisGame()),
          "Empty save path wrote to working directory");
  }
} // namespace

int main() {
  auto dir = fs::temp_directory_path() /
             ("tetris-checkpoint-" +
              std::to_string(
                std::chrono::steady_clock::now().time_since_epoch().count()));
  if (!fs::create_directory(dir)) {
    return 1;
  }
  int result = 0;
  try {
    RunStore store(dir);
    Slots(store);
    Timers(store);
    Clear(store);
    FailedWrite(dir, store);
    DamagedFile(dir, store);
  } catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    result = 1;
  }
  fs::remove_all(dir);
  return result;
}
