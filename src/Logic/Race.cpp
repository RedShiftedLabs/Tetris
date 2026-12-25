#include "Race.h"
#include "AudioManager.h"
#include <algorithm>

Race::Race(GameMode mode, uint32_t seed, AudioManager *audio, int localPlayer,
           VersusRules rules)
    : m_mode(mode), m_rules(rules), m_audio(audio), m_localPlayer(localPlayer),
      m_garbageRng(seed ^ 0x9e3779b9u),
      m_boards{
          TetrisGame(mode,
                     localPlayer == 0 || mode == GameMode::Local ? audio
                                                                 : nullptr,
                     seed, rules == VersusRules::Battle),
          TetrisGame(mode,
                     localPlayer == 1 || mode == GameMode::Local ? audio
                                                                 : nullptr,
                     seed, rules == VersusRules::Battle)} {}

int Race::PendingGarbage(int player) const {
  int total = 0;
  for (const auto &batch : m_garbageQueue.at(player)) {
    total += batch.lines;
  }
  return total;
}

int Race::ReadyGarbage(int player) const {
  int total = 0;
  for (const auto &batch : m_garbageQueue.at(player)) {
    if (batch.delayTicks <= 0) {
      total += batch.lines;
    }
  }
  return total;
}

void Race::Tick(const RaceFrame &first, const RaceFrame &second) {
  m_lastResults = {};
  m_lastGarbageApplied = {};
  m_lastHardDrops = {};
  m_lastDropDistances = {};

  if (Finished())
    return;
  if (first.forcePause || second.forcePause ||
      first.controls.Pressed(Action::Pause) ||
      second.controls.Pressed(Action::Pause)) {
    m_paused = first.forcePause || second.forcePause || !m_paused;
    m_input = {};
    return;
  }
  if (m_paused)
    return;
  if (m_countdown) {
    --m_countdown;
    return;
  }

  for (auto &queue : m_garbageQueue) {
    for (auto &batch : queue) {
      if (batch.delayTicks > 0) {
        --batch.delayTicks;
      }
    }
  }

  const std::array<RaceFrame, 2> frames{first, second};
  for (int i = 0; i < 2; ++i) {
    auto &game = m_boards[i];
    const auto &frame = frames[i];
    std::optional<Tetromino> pendingGhost;
    int pendingDistance = 0;
    if (game.CanAct() && frame.controls.Pressed(Action::Drop) &&
        !frame.controls.Pressed(Action::Hold)) {
      pendingGhost = game.GetGhostPiece();
      pendingDistance = pendingGhost->GetY() - game.Current().GetY();
    }
    const PlaceResult applyRes = m_input[i].Apply(
        game, frame.controls, Step, frame.delay, frame.rate, frame.sdf);
    const PlaceResult updateRes = game.Update(Step);
    m_lastResults[i] = applyRes.locked ? applyRes : updateRes;
    if (applyRes.locked && pendingGhost) {
      m_lastHardDrops[i] = pendingGhost;
      m_lastDropDistances[i] = pendingDistance;
    }
  }

  if (m_rules != VersusRules::Battle) {
    for (int i = 0; i < 2; ++i) {
      m_lastResults[i].attackSent = 0;
      m_lastResults[i].garbageCanceled = 0;
    }
  } else {
    constexpr int kGarbageTravelTicks = 45;
    constexpr int kMaxRisePerLock = 8;

    for (int i = 0; i < 2; ++i) {
      if (!m_lastResults[i].locked) {
        continue;
      }
      int attack = m_lastResults[i].attackSent;
      int canceled = 0;
      while (attack > 0 && !m_garbageQueue[i].empty()) {
        auto &front = m_garbageQueue[i].front();
        const int take = std::min(attack, front.lines);
        front.lines -= take;
        attack -= take;
        canceled += take;
        if (front.lines == 0) {
          m_garbageQueue[i].pop_front();
        }
      }
      m_lastResults[i].garbageCanceled = canceled;
      m_garbageCanceled[i] += canceled;
      m_lastResults[i].attackSent = attack;
      if (attack > 0) {
        const int hole = static_cast<int>(m_garbageRng() % Grid::WIDTH);
        m_garbageQueue[1 - i].push_back({attack, kGarbageTravelTicks, hole});
        m_attacksSent[i] += attack;
        if (m_audio && (i == m_localPlayer || m_mode == GameMode::Local)) {
          m_audio->Play(SFX_ID::GarbageSend);
        }
      } else if (m_lastResults[i].linesCleared == 0 &&
                 !m_boards[i].IsGameOver()) {
        int applied = 0;
        while (!m_garbageQueue[i].empty() &&
               m_garbageQueue[i].front().delayTicks <= 0 &&
               applied < kMaxRisePerLock) {
          auto &front = m_garbageQueue[i].front();
          const int take = std::min(front.lines, kMaxRisePerLock - applied);
          m_boards[i].ApplyGarbage(take, front.holeX);
          front.lines -= take;
          applied += take;
          if (front.lines == 0) {
            m_garbageQueue[i].pop_front();
          }
          if (m_boards[i].IsGameOver()) {
            break;
          }
        }
        m_lastGarbageApplied[i] = applied;
        m_garbageReceived[i] += applied;
      }
    }
  }

  auto status = [&](int i) {
    return m_boards[i].Completed() ? 1 : m_boards[i].IsGameOver() ? -1 : 0;
  };
  // Finish the same tick on both boards before declaring a winner.
  const int a = status(0);
  const int b = status(1);
  if (a || b)
    m_winner = a == b ? 2 : a > b ? 0 : 1;
}
