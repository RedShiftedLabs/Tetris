#include "Race.h"

Race::Race(GameMode mode, uint32_t seed, AudioManager *audio, int localPlayer)
    : m_boards{TetrisGame(mode,
                          localPlayer == 0 || mode == GameMode::Local ? audio
                                                                      : nullptr,
                          seed),
               TetrisGame(mode,
                          localPlayer == 1 || mode == GameMode::Local ? audio
                                                                      : nullptr,
                          seed)} {}

void Race::Tick(const RaceFrame &first, const RaceFrame &second) {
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
  auto play = [&](int i, const RaceFrame &frame) {
    auto &game = m_boards[i];
    m_input[i].Apply(game, frame.controls, Step, frame.delay, frame.rate);
    game.Update(Step);
    return game.Completed() ? 1 : game.IsGameOver() ? -1 : 0;
  };
  // Finish the same tick on both boards before declaring a winner.
  int a = play(0, first);
  int b = play(1, second);
  if (a || b)
    m_winner = a == b ? 2 : a > b ? 0 : 1;
}
