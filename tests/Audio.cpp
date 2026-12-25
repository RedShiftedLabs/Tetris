#include "AudioManager.h"
#include "Race.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
  void Check(bool condition, const char *message) {
    if (!condition) {
      throw std::runtime_error(message);
    }
  }

  float Peak(AudioManager &audio, int milliseconds) {
    std::array<float, 2 * 48 * 10> samples{};
    float peak = 0;
    for (int i = 0; i < milliseconds; i += 10) {
      Check(audio.Mix(samples.data(), samples.size() / 2), "Mix failed");
      for (float sample : samples) {
        Check(std::isfinite(sample), "Non-finite sample");
        peak = std::max(peak, std::abs(sample));
      }
    }
    return peak;
  }

  void Effects(AudioManager &audio) {
    for (int i = 0; i < static_cast<int>(SFX_ID::Count); i++) {
      audio.Play(static_cast<SFX_ID>(i));
      float peak = Peak(audio, 450);
      if (peak < .01f || peak >= 1.f)
        throw std::runtime_error("Unexpected peak for effect " +
                                 std::to_string(i));
      Peak(audio, 3600);
    }

    audio.SetMusicVolume(0);
    audio.Play(SFX_ID::MenuMove);
    const float full = Peak(audio, 100);
    Check(full > .01f, "Muting music muted the menu");
    audio.SetSfxVolume(.5f);
    audio.Play(SFX_ID::MenuMove);
    Check(std::abs(Peak(audio, 100) - full / 2) < .005f, "SFX slider");
    audio.SetSfxVolume(0);
    audio.PlayCountdown(3);
    Check(Peak(audio, 500) == 0, "Muted countdown");
    audio.SetMasterVolume(0);
    audio.SetSfxVolume(1);
    audio.Play(SFX_ID::Victory);
    Check(Peak(audio, 1000) == 0, "Master mute");
    audio.SetMasterVolume(1);

    for (int seconds : {
           3, 2, 1
         }) {
      audio.PlayCountdown(seconds);
      Check(Peak(audio, 50) > .01f, "Missing countdown beep");
      Check(Peak(audio, 950) < .001f, "Countdown beep lasted too long");
    }
    audio.PlayCountdown(0);
    Check(Peak(audio, 500) == 0, "Unexpected GO chime");

    audio.Play(SFX_ID::SoftDrop);
    Check(Peak(audio, 70) > .01f, "Missing first drop");
    audio.Play(SFX_ID::SoftDrop);
    Check(Peak(audio, 30) < .001f, "Rapid soft drops retriggered");
    audio.Play(SFX_ID::SoftDrop);
    Check(Peak(audio, 100) > .01f, "Cooldown never expired");

    audio.Play(SFX_ID::GameOver);
    Peak(audio, 100);
    audio.StartRun(3);
    Check(Peak(audio, 200) > .01f, "Countdown missing on restart");
    Check(Peak(audio, 400) < .001f, "Result leaked into the next countdown");
    audio.StopMusic();
    audio.Play(SFX_ID::GameOver);
    Check(Peak(audio, 1100) > .01f, "Previous fade silenced the next result");
  }

  void Landings(AudioManager &audio) {
    audio.Play(SFX_ID::SoftDrop);
    const float step = Peak(audio, 200);
    audio.Play(SFX_ID::Lock);
    const float lock = Peak(audio, 200);
    audio.Play(SFX_ID::HardDrop);
    audio.Play(SFX_ID::Lock);
    const float drop = Peak(audio, 200);

    for (bool soft : {
           false, true
         }) {
      TetrisGame game(GameMode::Marathon, &audio, 42);
      const int distance = game.GetGhostPiece().GetY() - game.Current().GetY();
      for (int row = 1; row < distance; ++row) {
        game.MoveDown();
      }
      Peak(audio, 250);

      if (soft) {
        game.MoveDown();
      } else {
        game.Update(.91f);
      }
      const float contact = Peak(audio, 200);
      Check(std::abs(contact - (soft ? step : 0.f)) < .005f && game.Pieces() == 0,
            "Unexpected impact before lock");
      game.MoveDown();
      Check(!game.Update(.45f).locked && Peak(audio, 200) == 0,
            "Grounded input replayed contact or locked early");
      Check(game.Update(.06f).locked, "Landing changed the lock delay");
      Check(std::abs(Peak(audio, 200) - lock) < .005f, "Expected only the lock");

      game.Drop();
      Check(std::abs(Peak(audio, 200) - drop) < .005f,
            "Expected the hard drop and lock together");
    }
  }

  void UltraAudio(AudioManager &audio) {
    TetrisGame game(GameMode::Ultra, &audio, 42);
    game.Update(114.75f);
    Peak(audio, 500); // Let the first placement finish.
    for (int seconds = 5; seconds > 0; --seconds) {
      game.Update(.25f);
      Check(game.ElapsedMs() == (120 - seconds) * 1000, "Ultra cue time");
      Check(Peak(audio, 100) > .01f, "Missing final seconds tick");
      game.Update(.75f);
      Check(Peak(audio, 100) == 0, "Repeated tick in the same second");
    }
    game.Update(.25f);
    Check(game.Completed() && Peak(audio, 100) == 0, "Tick after time expired");
  }

  void RaceAudio(AudioManager &audio) {
    Race race(GameMode::Online, 42, &audio, 1);
    for (int player : {
           0, 1
         }) {
      auto &board = race.Board(player);
      for (int x = 0; x < Grid::WIDTH; ++x) {
        board.GetGrid().setCell(x, Grid::ACTUAL_HEIGHT - 1, 1);
      }
      Check(board.Drop().linesCleared == 1, "Expected a single clear");
      float impact = Peak(audio, 160);
      float melody = Peak(audio, 60);
      if (player == 0) {
        Check(impact == 0 && melody == 0, "Remote board played locally");
      } else
        Check(impact > .01f && impact < 1 && melody > .01f,
              "Local race missing the clear melody after impact");
      Peak(audio, 200);
    }

    // Both local boards can score on exactly the same tick.
    audio.Play(SFX_ID::HardDrop);
    audio.Play(SFX_ID::Tetris);
    audio.Play(SFX_ID::Lock);
    audio.Play(SFX_ID::Spin);
    const float peak = Peak(audio, 500);
    Check(peak > .5f && peak < 1.f, "Simultaneous impacts overloaded the mix");
  }

  void MusicTracksAndDanger(AudioManager &audio) {
    Check(AudioManager::TrackForMode(GameMode::Zen) == Music_ID::ZenBGM,
          "Zen mode music mapping");
    Check(AudioManager::TrackForMode(GameMode::Daily) == Music_ID::DailyBGM,
          "Daily mode music mapping");
    Check(AudioManager::TrackForMode(GameMode::Local) == Music_ID::VersusBGM &&
          AudioManager::TrackForMode(GameMode::Bot) == Music_ID::VersusBGM &&
          AudioManager::TrackForMode(GameMode::Online) == Music_ID::VersusBGM,
          "Versus mode music mapping");
    Check(AudioManager::TrackForMode(GameMode::Sprint) == Music_ID::ArcadeBGM,
          "Sprint mode music mapping");
    Check(AudioManager::TrackForMode(GameMode::Marathon) == Music_ID::GameBGM,
          "Marathon mode music mapping");

    audio.SetSfxVolume(1);
    audio.SetMusicVolume(1);
    for (auto track : {
           Music_ID::MenuBGM, Music_ID::GameBGM, Music_ID::ArcadeBGM,
           Music_ID::ZenBGM, Music_ID::DailyBGM, Music_ID::VersusBGM,
           Music_ID::KingBGM, Music_ID::WinterMenuBGM,
           Music_ID::WinterArcadeBGM, Music_ID::WinterZenBGM,
           Music_ID::WinterKingBGM
         }) {
      audio.Play(track);
      Check(audio.IsMusicPlaying(), "Music track failed to start");
      const float peak = Peak(audio, 350);
      Check(peak > .01f && peak < 1.f, "Music track produced invalid peak");
    }

    // Seasonal track routing + Hybrid sleigh stem + spatial SFX panning
    Check(AudioManager::TrackForMode(GameMode::Zen, true, MusicMode::Seasonal) ==
          Music_ID::WinterZenBGM,
          "Winter Zen mode mapping");
    Check(AudioManager::TrackForMode(GameMode::Marathon, true,
                                     MusicMode::Original) == Music_ID::GameBGM,
          "Original music mode override");
    audio.SetSeasonalContext(true, MusicMode::Hybrid);
    audio.Play(Music_ID::ArcadeBGM);
    Check(Peak(audio, 300) > .01f, "Hybrid BGM + sleigh stem silent");

    // Verify stereo spatial panning weights left vs right channel
    {
      audio.SetMusicVolume(0);
      audio.SetEnvSfxVolume(1);
      audio.PlaySpatial(SFX_ID::SnowCrunch, 0.05f, 1.0f, 1.0f);
      std::array<float, 2 * 48 * 100> buf{};
      Check(audio.Mix(buf.data(), buf.size() / 2), "Spatial mix failed");
      float sumL = 0.0f, sumR = 0.0f;
      for (size_t i = 0; i + 1 < buf.size(); i += 2) {
        sumL += std::abs(buf[i]);
        sumR += std::abs(buf[i + 1]);
      }
      Check(sumL > sumR * 1.4f, "Left pan expected louder on L channel");
    }
    audio.SetMusicVolume(1);
    audio.SetMusicIntensity(1.10f);
    Check(std::abs(audio.GetMusicPitch() - 1.10f) < .001f,
          "Music pitch intensity not applied");
    audio.StartRun(3, Music_ID::ArcadeBGM);
    Check(std::abs(audio.GetMusicPitch() - 1.f) < .001f,
          "StartRun did not reset music pitch");
    audio.StopMusic();
    Check(!audio.IsMusicPlaying(), "StopMusic left track marked active");

    audio.SetMusicVolume(0);
    Peak(audio, 2500);
    audio.Play(SFX_ID::Danger);
    Check(Peak(audio, 350) > .01f, "Danger alert missing");
    audio.Play(SFX_ID::Danger);
    Check(Peak(audio, 100) == 0, "Danger alert bypassed cooldown");
  }
} // namespace

int main() {
  try {
    auto config = ma_engine_config_init();
    config.noDevice = MA_TRUE;
    config.channels = 2;
    config.sampleRate = 48000;
    AudioManager audio;
    Check(audio.Initialize(config), "Offline audio engine failed");
    Effects(audio);
    Landings(audio);
    UltraAudio(audio);
    RaceAudio(audio);
    MusicTracksAndDanger(audio);
  } catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
