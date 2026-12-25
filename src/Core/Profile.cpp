#include "Profile.h"
#include "HighScoreManager.h"
#include "TetrisGame.h"
#include <algorithm>
#include <fstream>
#include <set>

namespace {
  bool ValidBinding(int n, bool controller) {
    if (controller) {
      return n >= 0 && n < SDL_GAMEPAD_BUTTON_COUNT;
    }
    return n > 0 && n < SDL_SCANCODE_COUNT && n != SDL_SCANCODE_ESCAPE &&
           n != SDL_SCANCODE_F11;
  }
} // namespace
void Settings::Bind(int player, size_t action, int value, bool controller) {
  if (!ValidBinding(value, controller)) {
    return;
  }
  auto &target = players.at(player);
  int &slot = (controller ? target.pad : target.keys).at(action);
  for (auto &p : players) {
    if (controller && &p != &target) {
      continue;
    }
    auto &map = controller ? p.pad : p.keys;
    auto other = std::find(map.begin(), map.end(), value);
    if (other != map.end()) {
      std::swap(slot, *other);
      return;
    }
  }
  slot = value;
}

void Profile::Load(const std::filesystem::path &directory) {
  *this = Profile{};
  if (directory.empty()) {
    return;
  }
  m_file = directory / "profile.txt";
  std::ifstream file(m_file);
  Settings s;
  Statistics t;
  std::string version;
  if (!(file >> version) ||
      (version != "v1" && version != "v2" && version != "v3" &&
       version != "v4" && version != "v5")) {
    return;
  }
  const bool isV2Plus = (version != "v1");
  const bool isV3Plus = (version == "v3" || version == "v4" || version == "v5");
  const bool isV4Plus = (version == "v4" || version == "v5");
  const bool isV5 = (version == "v5");
  if (!(file >> s.master >> s.music >> s.effects >> s.vsync >> s.fullscreen >>
        s.reducedMotion >> s.palette >> s.delay >> s.rate)) {
    return;
  }
  if (isV2Plus && !(file >> s.sdf)) {
    return;
  }
  if (isV3Plus && !(file >> s.showGhost >> s.showGrid)) {
    return;
  }
  if (isV4Plus && !(file >> s.showDropTrail)) {
    return;
  }
  if (isV5 && !(file >> s.bloom)) {
    return;
  }
  if (isV3Plus && !(file >> s.playerName)) {
    return;
  }
  s.playerName = HighScoreManager::SanitizeTag(s.playerName);
  auto inRange = [](int value, int minimum, int maximum) {
    return value >= minimum && value <= maximum;
  };
  if (!inRange(s.master, 0, 10) || !inRange(s.music, 0, 10) ||
      !inRange(s.effects, 0, 10) || !inRange(s.palette, 0, 2) ||
      !inRange(s.delay, 0, 400) || !inRange(s.rate, 0, 150) ||
      !inRange(s.sdf, 0, 40) || !inRange(s.bloom, 0, 2)) {
    return;
  }
  const size_t savedActions = isV2Plus ? ActionCount : size_t(9);
  std::set<int> keys;
  for (auto &p : s.players) {
    std::set<int> buttons;
    for (size_t i = 0; i < savedActions; ++i) {
      int &n = p.keys[i];
      if (!(file >> n) || !ValidBinding(n, false) || !keys.insert(n).second) {
        return;
      }
    }
    if (!isV2Plus) {
      if (!keys.insert(p.keys[size_t(Action::Flip180)]).second) {
        p.keys[size_t(Action::Flip180)] = 0;
      }
    }
    for (size_t i = 0; i < savedActions; ++i) {
      int &n = p.pad[i];
      if (!(file >> n) || !ValidBinding(n, true) || !buttons.insert(n).second) {
        return;
      }
    }
  }
  if (!(file >> t.runs >> t.lines >> t.pieces >> t.quads >> t.spins >>
        t.perfects >> t.combo >> t.sprints >> t.wins >> t.timeMs)) {
    return;
  }
  for (int count : {
         t.runs, t.lines, t.pieces, t.quads, t.spins, t.perfects,
         t.combo, t.sprints, t.wins
       })
    if (count < 0 || count > 1000000000) {
      return;
    }
  if (t.timeMs < 0 || t.timeMs > 1000000000000000LL) {
    return;
  }
  settings = s;
  stats = t;
}
void Profile::Save() const {
  if (m_file.empty()) {
    return;
  }
  std::ofstream file(m_file);
  const auto &s = settings;
  const auto &t = stats;
  file << "v5\n"
       << s.master << ' ' << s.music << ' ' << s.effects << ' ' << s.vsync
       << ' ' << s.fullscreen << ' ' << s.reducedMotion << ' ' << s.palette
       << ' ' << s.delay << ' ' << s.rate << ' ' << s.sdf << ' '
       << s.showGhost << ' ' << s.showGrid << ' ' << s.showDropTrail << ' '
       << s.bloom << ' ' << HighScoreManager::SanitizeTag(s.playerName)
       << '\n';
  for (const auto &p : s.players) {
    for (int n : p.keys) {
      file << n << ' ';
    }
    for (int n : p.pad) {
      file << n << ' ';
    }
    file << '\n';
  }
  file << t.runs << ' ' << t.lines << ' ' << t.pieces << ' ' << t.quads << ' '
       << t.spins << ' ' << t.perfects << ' ' << t.combo << ' ' << t.sprints
       << ' ' << t.wins << ' ' << t.timeMs << '\n';
  file.close();
  if (!file) {
    SDL_Log("Could not save profile");
  }
}
void Profile::Finish(const TetrisGame &game, bool won) {
  ++stats.runs;
  stats.lines += game.GetLinesCleared();
  stats.pieces += game.Pieces();
  stats.quads += game.Quads();
  stats.spins += game.Spins();
  stats.perfects += game.PerfectClears();
  stats.combo = std::max(stats.combo, game.BestCombo());
  stats.sprints += game.Mode() == GameMode::Sprint && game.Completed();
  stats.wins += won;
  stats.timeMs += game.ElapsedMs();
  Save();
}
