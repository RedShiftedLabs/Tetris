#include "Profile.h"
#include "BinarySave.h"
#include "BotPlayer.h"
#include "HighScoreManager.h"
#include "TetrisGame.h"
#include <algorithm>
#include <bit>
#include <fstream>
#include <set>

namespace {
constexpr uint32_t kMaxProfileBytes = 16u * 1024u;
constexpr uint32_t kProfileExtMagic = 0x574E5431u; // "WNT1"
constexpr uint16_t kProfileExtVersion = 2u;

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

void Statistics::SyncFromCounters() {
  auto mark = [&](size_t idx, bool cond) {
    if (cond) {
      SetAchievement(idx);
    }
  };
  mark(0, runs > 0);
  mark(1, quads > 0);
  mark(2, spins > 0);
  mark(3, combo >= 3);
  mark(4, perfects > 0);
  mark(5, sprints > 0);
  mark(6, wins > 0);
  mark(7, lines >= 1000);
  mark(8, runs >= 5);
  mark(9, runs >= 25);
  mark(10, runs >= 50);
  mark(11, runs >= 100);
  mark(12, timeMs >= 10LL * 60000);
  mark(13, timeMs >= 60LL * 60000);
  mark(14, timeMs >= 300LL * 60000);
  mark(15, pieces >= 250);
  mark(16, pieces >= 2500);
  mark(17, pieces >= 10000);
  mark(18, lines >= 50);
  mark(19, lines >= 250);
  mark(20, lines >= 500);
  mark(21, lines >= 2500);
  mark(22, lines >= 5000);
  mark(23, lines >= 10000);
  mark(28, quads >= 5);
  mark(29, quads >= 25);
  mark(30, quads >= 100);
  mark(31, quads >= 250);
  mark(36, triples >= 25);
  mark(37, doubles >= 100);
  mark(38, spins >= 5);
  mark(39, spins >= 25);
  mark(40, spins >= 100);
  mark(47, tSpinDoubles >= 10);
  mark(48, combo >= 4);
  mark(49, combo >= 5);
  mark(50, combo >= 7);
  mark(51, combo >= 10);
  mark(52, combo >= 12);
  mark(56, perfects >= 3);
  mark(57, perfects >= 10);
  mark(67, holds >= 200);
  mark(75, drops >= 500);
  mark(76, flips180 >= 25);
  mark(96, holds >= 1000);
  mark(97, drops >= 2500);
  mark(98, wins >= 5);
  mark(99, wins >= 25);
  mark(106, garbageCanceled >= 10);
}

std::array<bool, kAchievementCount> Statistics::Unlocked() const {
  Statistics copy = *this;
  copy.SyncFromCounters();
  std::array<bool, kAchievementCount> out{};
  for (size_t i = 0; i < kAchievementCount; ++i) {
    out[i] = copy.HasAchievement(i);
  }
  return out;
}

std::array<bool, kAchievementCount>
Statistics::Evaluate(const TetrisGame &game,
                     const AchievementContext &ctx) const {
  std::array<bool, kAchievementCount> out = Unlocked();

  const int effRuns = runs + (ctx.finished ? 1 : 0);
  const int effLines = lines + game.GetLinesCleared();
  const int effPieces = pieces + game.Pieces();
  const int effQuads = quads + game.Quads();
  const int effDoubles = doubles + game.Doubles();
  const int effTriples = triples + game.Triples();
  const int effSpins = spins + game.Spins();
  const int effTDoubles = tSpinDoubles + game.TSpinDoubles();
  const int effPerfects = perfects + game.PerfectClears();
  const int effCombo = std::max(combo, game.BestCombo());
  const int effSprints =
      sprints +
      ((game.Mode() == GameMode::Sprint && game.Completed()) ? 1 : 0);
  const int effWins = wins + (ctx.won ? 1 : 0);
  const int64_t effTimeMs = timeMs + game.ElapsedMs();
  const int effHolds = holds + game.Holds();
  const int effDrops = drops + game.HardDrops();
  const int effFlips = flips180 + game.Flips180();
  const int effCanceled = garbageCanceled + ctx.versusGarbageCanceled;

  auto unlock = [&](size_t i, bool cond) {
    if (cond) {
      out[i] = true;
    }
  };

  // 0..7 Core
  unlock(0, effRuns > 0);
  unlock(1, effQuads > 0);
  unlock(2, effSpins > 0);
  unlock(3, effCombo >= 3);
  unlock(4, effPerfects > 0);
  unlock(5, effSprints > 0);
  unlock(6, effWins > 0);
  unlock(7, effLines >= 1000);

  // 8..17 Career
  unlock(8, effRuns >= 5);
  unlock(9, effRuns >= 25);
  unlock(10, effRuns >= 50);
  unlock(11, effRuns >= 100);
  unlock(12, effTimeMs >= 10LL * 60000);
  unlock(13, effTimeMs >= 60LL * 60000);
  unlock(14, effTimeMs >= 300LL * 60000);
  unlock(15, effPieces >= 250);
  unlock(16, effPieces >= 2500);
  unlock(17, effPieces >= 10000);

  // 18..27 Lines
  unlock(18, effLines >= 50);
  unlock(19, effLines >= 250);
  unlock(20, effLines >= 500);
  unlock(21, effLines >= 2500);
  unlock(22, effLines >= 5000);
  unlock(23, effLines >= 10000);
  unlock(24, game.GetLinesCleared() >= 50);
  unlock(25, game.GetLinesCleared() >= 100);
  unlock(26, game.GetLinesCleared() >= 150);
  unlock(27, game.GetLinesCleared() >= 200);

  // 28..37 Quads & Multi-line
  unlock(28, effQuads >= 5);
  unlock(29, effQuads >= 25);
  unlock(30, effQuads >= 100);
  unlock(31, effQuads >= 250);
  unlock(32, game.Quads() >= 3);
  unlock(33, game.Quads() >= 6);
  unlock(34, game.Quads() >= 12);
  unlock(35, game.Triples() >= 5);
  unlock(36, effTriples >= 25);
  unlock(37, effDoubles >= 100);

  // 38..47 T-Spin
  unlock(38, effSpins >= 5);
  unlock(39, effSpins >= 25);
  unlock(40, effSpins >= 100);
  unlock(41, game.Spins() >= 3);
  unlock(42, game.Spins() >= 7);
  unlock(43, game.TSpinMinis() > 0);
  unlock(44, game.TSpinSingles() > 0);
  unlock(45, game.TSpinDoubles() > 0);
  unlock(46, game.TSpinTriples() > 0);
  unlock(47, effTDoubles >= 10);

  // 48..57 Chains & B2B
  unlock(48, effCombo >= 4);
  unlock(49, effCombo >= 5);
  unlock(50, effCombo >= 7);
  unlock(51, effCombo >= 10);
  unlock(52, effCombo >= 12);
  unlock(53, game.B2Bs() > 0);
  unlock(54, game.MaxB2BStreak() >= 3);
  unlock(55, game.MaxB2BStreak() >= 6);
  unlock(56, effPerfects >= 3);
  unlock(57, effPerfects >= 10);

  // 58..67 Score & Speed
  unlock(58, game.GetScore() >= 10000);
  unlock(59, game.GetScore() >= 25000);
  unlock(60, game.GetScore() >= 50000);
  unlock(61, game.GetScore() >= 100000);
  unlock(62, game.GetScore() >= 250000);
  unlock(63, game.GetScore() >= 500000);
  unlock(64, game.Pieces() >= 30 && game.PiecesPerSec() >= 2.0);
  unlock(65, game.Pieces() >= 30 && game.PiecesPerSec() >= 3.0);
  unlock(66, game.Pieces() >= 30 && game.PiecesPerSec() >= 4.0);
  unlock(67, effHolds >= 200);

  // 68..77 Levels & 180
  unlock(68, game.GetLevel() >= 5);
  unlock(69, game.GetLevel() >= 10);
  unlock(70, game.GetLevel() >= 15);
  unlock(71, game.GetLevel() >= 20);
  unlock(72, game.GetLevel() >= 25);
  unlock(73,
         ctx.finished && game.StartLevel() >= 10 && game.GetLinesCleared() >= 20);
  unlock(74, game.GetLevel() >= 15 && game.GetLinesCleared() >= 20 &&
                 game.ElapsedMs() >= 60000);
  unlock(75, effDrops >= 500);
  unlock(76, effFlips >= 25);
  unlock(77, game.Flip180Clears() > 0);

  // 78..87 Modes
  const bool sprintWin = game.Mode() == GameMode::Sprint && game.Completed();
  unlock(78, sprintWin && game.GoalLines() == 20);
  unlock(79, sprintWin && game.GoalLines() == 100);
  unlock(80, sprintWin && game.GoalLines() == 40 && game.ElapsedMs() <= 120000);
  unlock(81, sprintWin && game.GoalLines() == 40 && game.ElapsedMs() <= 60000);
  unlock(82, sprintWin && game.GoalLines() == 40 && game.ElapsedMs() <= 45000);
  unlock(83, game.Mode() == GameMode::Ultra && game.GetScore() >= 15000);
  unlock(84, game.Mode() == GameMode::Ultra && game.GetScore() >= 40000);
  unlock(85, game.Mode() == GameMode::Zen && game.GetLinesCleared() >= 50);
  unlock(86, game.Mode() == GameMode::Daily && ctx.finished &&
                 game.GetLinesCleared() >= 10);
  unlock(87, game.Mode() == GameMode::Daily && game.GetScore() >= 30000);

  // 88..97 Skill & Precision
  unlock(88, ctx.finished && game.Pieces() >= 20 && game.FinesseFaults() == 0);
  unlock(89, sprintWin && game.GoalLines() == 40 && game.FinesseFaults() == 0);
  unlock(90, game.Pieces() >= 50 &&
                 game.FinesseFaults() <= game.Pieces() / 10);
  unlock(91, game.Mode() == GameMode::Marathon && game.Holds() == 0 &&
                 game.GetLinesCleared() >= 20);
  unlock(92, game.DangerRecovered());
  unlock(93, game.ClutchLock());
  unlock(94, game.BufferedActions() >= 3);
  unlock(95, game.Holds() >= 10);
  unlock(96, effHolds >= 1000);
  unlock(97, effDrops >= 2500);

  // 98..107 Versus
  unlock(98, effWins >= 5);
  unlock(99, effWins >= 25);
  unlock(100, ctx.won && ctx.botDiff == BotDifficulty::Easy);
  unlock(101, ctx.won && ctx.botDiff == BotDifficulty::Normal);
  unlock(102, ctx.won && ctx.botDiff == BotDifficulty::Hard);
  unlock(103, ctx.won && ctx.botDiff == BotDifficulty::Master);
  unlock(104, ctx.won && ctx.botDiff == BotDifficulty::King);
  unlock(105, ctx.isVersus && ctx.versusAttacksSent >= 25);
  unlock(106, effCanceled >= 10);
  unlock(107, ctx.isVersus && ctx.won && ctx.rules == VersusRules::Battle &&
                  ctx.versusGarbageReceived == 0);

  // 108..119 Winter Seasonal Experience feats
  unlock(108, ctx.snowmenCount >= 1);
  unlock(109, ctx.maxSnowmanParts >= 3);
  unlock(110, ctx.honkedPlow);
  unlock(111, (ctx.easterEggMask & (1u << 3)) != 0);
  unlock(112, (ctx.easterEggMask & (1u << 4)) != 0);
  unlock(113, ctx.snowmenCount >= 3);
  unlock(114, ctx.winterActive && game.Spins() >= 1);
  unlock(115, ctx.winterActive && game.Quads() >= 1);
  unlock(116, ctx.crystalLineCleared);
  unlock(117, std::popcount(ctx.easterEggMask & 0xFFu) >= 3);
  unlock(118, ctx.winterActive && ctx.seasonalDate.month == 12 &&
                  ctx.seasonalDate.day == 25);
  unlock(119, ctx.winterActive && ctx.seasonalDate.month == 1 &&
                  ctx.seasonalDate.day == 1);

  return out;
}

void Profile::Load(const std::filesystem::path &directory) {
  *this = Profile{};
  if (directory.empty()) {
    return;
  }
  m_file = directory / "profile.tsav";
  const auto packet = BinarySave::ReadFile(
      m_file, BinarySave::SaveKind::Profile, kMaxProfileBytes, true);
  if (!packet) {
    return;
  }

  BinarySave::Reader r(packet->payload);
  Settings s;
  Statistics t;
  uint8_t master = 0, music = 0, effects = 0, flags = 0, palette = 0, bloom = 0;
  uint16_t delay = 0, rate = 0, sdf = 0;
  std::string playerName;
  if (!r.ReadU8(master) || !r.ReadU8(music) || !r.ReadU8(effects) ||
      !r.ReadU8(flags) || !r.ReadU8(palette) || !r.ReadU8(bloom) ||
      !r.ReadU16(delay) || !r.ReadU16(rate) || !r.ReadU16(sdf) ||
      !r.ReadString(playerName, 32)) {
    return;
  }
  if ((flags & ~0x3Fu) != 0) {
    return;
  }

  s.master = master;
  s.music = music;
  s.effects = effects;
  s.vsync = (flags & 0x01u) != 0;
  s.fullscreen = (flags & 0x02u) != 0;
  s.reducedMotion = (flags & 0x04u) != 0;
  s.showGhost = (flags & 0x08u) != 0;
  s.showGrid = (flags & 0x10u) != 0;
  s.showDropTrail = (flags & 0x20u) != 0;
  s.palette = palette;
  s.bloom = bloom;
  s.delay = delay;
  s.rate = rate;
  s.sdf = sdf;
  s.playerName = HighScoreManager::SanitizeTag(playerName);

  auto inRange = [](int value, int minimum, int maximum) {
    return value >= minimum && value <= maximum;
  };
  if (!inRange(s.master, 0, 10) || !inRange(s.music, 0, 10) ||
      !inRange(s.effects, 0, 10) || !inRange(s.palette, 0, 2) ||
      !inRange(s.delay, 0, 400) || !inRange(s.rate, 0, 150) ||
      !inRange(s.sdf, 0, 40) || !inRange(s.bloom, 0, 2)) {
    return;
  }

  std::set<int> keys;
  for (auto &p : s.players) {
    std::set<int> buttons;
    for (size_t i = 0; i < ActionCount; ++i) {
      int32_t v = 0;
      if (!r.ReadI32(v) || !ValidBinding(v, false) || !keys.insert(v).second) {
        return;
      }
      p.keys[i] = v;
    }
    for (size_t i = 0; i < ActionCount; ++i) {
      int32_t v = 0;
      if (!r.ReadI32(v) || !ValidBinding(v, true) || !buttons.insert(v).second) {
        return;
      }
      p.pad[i] = v;
    }
  }

  int32_t runs = 0, lines = 0, pieces = 0, quads = 0, spins = 0, perfects = 0,
          combo = 0, sprints = 0, wins = 0;
  int32_t doubles = 0, triples = 0, tSpinDoubles = 0, holds = 0, drops = 0,
          flips180 = 0, garbageCanceled = 0;
  int64_t timeMs = 0;
  uint64_t bitsLo = 0, bitsHi = 0;
  if (!r.ReadI32(runs) || !r.ReadI32(lines) || !r.ReadI32(pieces) ||
      !r.ReadI32(quads) || !r.ReadI32(spins) || !r.ReadI32(perfects) ||
      !r.ReadI32(combo) || !r.ReadI32(sprints) || !r.ReadI32(wins) ||
      !r.ReadI32(doubles) || !r.ReadI32(triples) || !r.ReadI32(tSpinDoubles) ||
      !r.ReadI32(holds) || !r.ReadI32(drops) || !r.ReadI32(flips180) ||
      !r.ReadI32(garbageCanceled) || !r.ReadI64(timeMs) ||
      !r.ReadU64(bitsLo) || !r.ReadU64(bitsHi)) {
    return;
  }
  if (!r.AtEnd()) {
    uint32_t extMagic = 0;
    uint16_t extVer = 0;
    uint8_t appearance = 0, boardStyle = 0, seasonalMode = 0, snowIntensity = 0;
    uint8_t musicMode = 0, fpsCap = 0, winterFlags = 0, ambienceVol = 0;
    uint8_t envSfxVol = 0, uiScalePct = 100;
    if (!r.ReadU32(extMagic) || extMagic != kProfileExtMagic ||
        !r.ReadU16(extVer) || (extVer != 1 && extVer != kProfileExtVersion) ||
        !r.ReadU8(appearance) || !r.ReadU8(boardStyle) ||
        !r.ReadU8(seasonalMode) || !r.ReadU8(snowIntensity) ||
        !r.ReadU8(musicMode) || !r.ReadU8(fpsCap) ||
        !r.ReadU8(winterFlags) || !r.ReadU8(ambienceVol) ||
        !r.ReadU8(envSfxVol) || !r.ReadU8(uiScalePct) ||
        (extVer >= 2 && (!r.ReadU8(s.avatar) || !r.ReadU8(s.avatarFrame) ||
                         s.avatar >= Settings::kAvatarCount ||
                         s.avatarFrame >= Settings::kFrameCount)) || !r.AtEnd()) {
      return;
    }
    if (appearance > 2 || boardStyle > 2 || seasonalMode > 2 ||
        snowIntensity > 3 || musicMode > 2 || fpsCap > 8 ||
        (winterFlags & ~0x7Fu) != 0 || ambienceVol > 10 ||
        envSfxVol > 10 || uiScalePct < 85 || uiScalePct > 125) {
      return;
    }
    s.appearance = static_cast<AppearanceMode>(appearance);
    s.boardStyle = static_cast<BoardStyle>(boardStyle);
    s.seasonalMode = static_cast<SeasonalMode>(seasonalMode);
    s.snowIntensity = static_cast<SnowIntensity>(snowIntensity);
    s.musicMode = static_cast<MusicMode>(musicMode);
    s.fpsCap = static_cast<FpsCapMode>(fpsCap);
    s.interactiveSnow = (winterFlags & 0x01u) != 0;
    s.snowAccumulation = (winterFlags & 0x02u) != 0;
    s.snowplowEnabled = (winterFlags & 0x04u) != 0;
    s.decorationsEnabled = (winterFlags & 0x08u) != 0;
    s.crystalPieces = (winterFlags & 0x10u) != 0;
    s.spatialAudio = (winterFlags & 0x20u) != 0;
    s.adaptiveQuality = (winterFlags & 0x40u) != 0;
    s.ambienceVol = ambienceVol;
    s.envSfxVol = envSfxVol;
    s.uiScalePct = uiScalePct;
  }
  for (int count : {runs, lines, pieces, quads, spins, perfects, combo, sprints,
                    wins, doubles, triples, tSpinDoubles, holds, drops,
                    flips180, garbageCanceled}) {
    if (count < 0 || count > 1000000000) {
      return;
    }
  }
  if (timeMs < 0 || timeMs > 1000000000000000LL) {
    return;
  }
  t.runs = runs;
  t.lines = lines;
  t.pieces = pieces;
  t.quads = quads;
  t.spins = spins;
  t.perfects = perfects;
  t.combo = combo;
  t.sprints = sprints;
  t.wins = wins;
  t.doubles = doubles;
  t.triples = triples;
  t.tSpinDoubles = tSpinDoubles;
  t.holds = holds;
  t.drops = drops;
  t.flips180 = flips180;
  t.garbageCanceled = garbageCanceled;
  t.timeMs = timeMs;
  t.unlockedBits = {bitsLo, bitsHi};
  t.SyncFromCounters();

  settings = s;
  stats = t;
}

bool Profile::ValidNickname(const std::string &name) {
  const auto tag = HighScoreManager::SanitizeTag(name);
  return tag != "YOU" &&
         tag.find_first_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789") !=
             std::string::npos;
}

// The welcome screen belongs to this installation, outside synced save slots.
bool Profile::SetupComplete() const {
  if (m_file.empty() || !ValidNickname(settings.playerName))
    return false;
  std::ifstream marker(m_file.parent_path() / "player-setup.local");
  std::string version;
  return std::getline(marker, version) && version == "v1";
}

bool Profile::CompleteSetup(const std::string &name) {
  if (m_file.empty() || !ValidNickname(name))
    return false;
  const auto previous = settings.playerName;
  settings.playerName = HighScoreManager::SanitizeTag(name);
  if (!Save()) {
    settings.playerName = previous;
    return false;
  }
  std::ofstream marker(m_file.parent_path() / "player-setup.local");
  marker << "v1\n";
  marker.close();
  return marker.good();
}

bool Profile::Save() const {
  if (m_file.empty()) {
    return false;
  }
  BinarySave::Writer w;
  w.Reserve(320);
  const auto &s = settings;
  const auto &t = stats;
  const uint8_t flags =
      (s.vsync ? 0x01u : 0u) | (s.fullscreen ? 0x02u : 0u) |
      (s.reducedMotion ? 0x04u : 0u) | (s.showGhost ? 0x08u : 0u) |
      (s.showGrid ? 0x10u : 0u) | (s.showDropTrail ? 0x20u : 0u);
  w.WriteU8(static_cast<uint8_t>(s.master));
  w.WriteU8(static_cast<uint8_t>(s.music));
  w.WriteU8(static_cast<uint8_t>(s.effects));
  w.WriteU8(flags);
  w.WriteU8(static_cast<uint8_t>(s.palette));
  w.WriteU8(static_cast<uint8_t>(s.bloom));
  w.WriteU16(static_cast<uint16_t>(s.delay));
  w.WriteU16(static_cast<uint16_t>(s.rate));
  w.WriteU16(static_cast<uint16_t>(s.sdf));
  w.WriteString(HighScoreManager::SanitizeTag(s.playerName));

  for (const auto &p : s.players) {
    for (int n : p.keys) {
      w.WriteI32(n);
    }
    for (int n : p.pad) {
      w.WriteI32(n);
    }
  }
  w.WriteI32(t.runs);
  w.WriteI32(t.lines);
  w.WriteI32(t.pieces);
  w.WriteI32(t.quads);
  w.WriteI32(t.spins);
  w.WriteI32(t.perfects);
  w.WriteI32(t.combo);
  w.WriteI32(t.sprints);
  w.WriteI32(t.wins);
  w.WriteI32(t.doubles);
  w.WriteI32(t.triples);
  w.WriteI32(t.tSpinDoubles);
  w.WriteI32(t.holds);
  w.WriteI32(t.drops);
  w.WriteI32(t.flips180);
  w.WriteI32(t.garbageCanceled);
  w.WriteI64(t.timeMs);
  w.WriteU64(t.unlockedBits[0]);
  w.WriteU64(t.unlockedBits[1]);

  const uint8_t winterFlags =
      (s.interactiveSnow ? 0x01u : 0u) | (s.snowAccumulation ? 0x02u : 0u) |
      (s.snowplowEnabled ? 0x04u : 0u) | (s.decorationsEnabled ? 0x08u : 0u) |
      (s.crystalPieces ? 0x10u : 0u) | (s.spatialAudio ? 0x20u : 0u) |
      (s.adaptiveQuality ? 0x40u : 0u);
  w.WriteU32(kProfileExtMagic);
  w.WriteU16(kProfileExtVersion);
  w.WriteU8(static_cast<uint8_t>(s.appearance));
  w.WriteU8(static_cast<uint8_t>(s.boardStyle));
  w.WriteU8(static_cast<uint8_t>(s.seasonalMode));
  w.WriteU8(static_cast<uint8_t>(s.snowIntensity));
  w.WriteU8(static_cast<uint8_t>(s.musicMode));
  w.WriteU8(static_cast<uint8_t>(s.fpsCap));
  w.WriteU8(winterFlags);
  w.WriteU8(static_cast<uint8_t>(std::clamp(s.ambienceVol, 0, 10)));
  w.WriteU8(static_cast<uint8_t>(std::clamp(s.envSfxVol, 0, 10)));
  w.WriteU8(static_cast<uint8_t>(std::clamp(s.uiScalePct, 85, 125)));
  w.WriteU8(s.avatar);
  w.WriteU8(s.avatarFrame);

  if (!BinarySave::WriteFile(m_file, BinarySave::SaveKind::Profile, w.Data(),
                             true)) {
    SDL_Log("Could not save profile");
    return false;
  }
  return true;
}

void Profile::Finish(const TetrisGame &game, bool won,
                     const AchievementContext *ctx) {
  AchievementContext finalCtx = ctx ? *ctx : AchievementContext{};
  finalCtx.finished = true;
  finalCtx.won = won;
  const auto unlocked = stats.Evaluate(game, finalCtx);
  for (size_t i = 0; i < kAchievementCount; ++i) {
    if (unlocked[i]) {
      stats.SetAchievement(i);
    }
  }
  ++stats.runs;
  stats.lines += game.GetLinesCleared();
  stats.pieces += game.Pieces();
  stats.quads += game.Quads();
  stats.doubles += game.Doubles();
  stats.triples += game.Triples();
  stats.spins += game.Spins();
  stats.tSpinDoubles += game.TSpinDoubles();
  stats.perfects += game.PerfectClears();
  stats.combo = std::max(stats.combo, game.BestCombo());
  stats.sprints += game.Mode() == GameMode::Sprint && game.Completed();
  stats.wins += won;
  stats.holds += game.Holds();
  stats.drops += game.HardDrops();
  stats.flips180 += game.Flips180();
  stats.garbageCanceled += finalCtx.versusGarbageCanceled;
  stats.timeMs += game.ElapsedMs();
  stats.SyncFromCounters();
  Save();
}
