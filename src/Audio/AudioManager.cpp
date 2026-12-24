#include "AudioManager.h"
#include "Paths.h"
#include <SDL3/SDL_log.h>
#include <algorithm>
#include <cmath>

namespace {
// Simultaneous drops and clears can sum past full scale in local versus.
// Leave normal hits untouched and round off only the loudest peaks.
void LimitPeaks(void *user, float *samples, ma_uint64 frames) {
  if (!samples)
    return;
  const auto count =
      frames * ma_engine_get_channels(static_cast<ma_engine *>(user));
  constexpr float threshold = .85f;
  constexpr float room = 1.f - threshold;
  for (ma_uint64 i = 0; i < count; ++i) {
    const float excess = std::abs(samples[i]) - threshold;
    if (excess > 0)
      samples[i] = std::copysign(threshold + room * excess / (room + excess),
                                 samples[i]);
  }
}

bool LoadAudio(ma_engine *engine, ma_sound_group *group, ma_sound *sound,
               const std::string &file, ma_uint32 flags) {
  const auto path = Paths::Asset(file.c_str());
#ifdef _WIN32
  const auto result = ma_sound_init_from_file_w(engine, path.c_str(), flags,
                                                group, nullptr, sound);
#else
  const auto result = ma_sound_init_from_file(engine, path.c_str(), flags,
                                              group, nullptr, sound);
#endif
  if (result != MA_SUCCESS)
    SDL_Log("Failed to load %s (audio error %d)", file.c_str(), int(result));
  return result == MA_SUCCESS;
}
} // namespace

AudioManager::AudioManager() = default;

AudioManager::~AudioManager() { Shutdown(); }

bool AudioManager::Initialize(const ma_engine_config &config) {
  if (m_isInitialized) {
    return true;
  }

  auto engineConfig = config;
  if (!engineConfig.onProcess) {
    engineConfig.onProcess = LimitPeaks;
    engineConfig.pProcessUserData = &m_engine;
  }
  if (ma_engine_init(&engineConfig, &m_engine) != MA_SUCCESS) {
    return false;
  }

  if (ma_sound_group_init(&m_engine, 0, nullptr, &m_masterGroup) !=
      MA_SUCCESS) {
    ma_engine_uninit(&m_engine);
    return false;
  }
  if (ma_sound_group_init(&m_engine, 0, &m_masterGroup, &m_musicGroup) !=
      MA_SUCCESS) {
    ma_sound_group_uninit(&m_masterGroup);
    ma_engine_uninit(&m_engine);
    return false;
  }
  if (ma_sound_group_init(&m_engine, 0, &m_masterGroup, &m_sfxGroup) !=
      MA_SUCCESS) {
    ma_sound_group_uninit(&m_musicGroup);
    ma_sound_group_uninit(&m_masterGroup);
    ma_engine_uninit(&m_engine);
    return false;
  }

  LoadAudioFiles();

  m_isInitialized = true;
  return true;
}

bool AudioManager::Mix(float *output, ma_uint64 frames) {
  return m_isInitialized && !ma_engine_get_device(&m_engine) &&
         ma_engine_read_pcm_frames(&m_engine, output, frames, nullptr) ==
             MA_SUCCESS;
}

void AudioManager::LoadAudioFiles() {
  // Keep repeated actions behind the melodic cues. Intervals use the audio
  // clock so key repeat, frame rate and network catch-up cannot flood the mix.
  LoadSound(SFX_ID::Move, "game/move.wav", .36f, 65);
  LoadSound(SFX_ID::Rotate, "game/rotate.wav", .52f, 45);
  LoadSound(SFX_ID::Lock, "game/lock.wav", .82f);
  LoadSound(SFX_ID::SoftDrop, "chimes/step.wav", .30f, 85);
  LoadSound(SFX_ID::HardDrop, "game/hard_drop.wav", .72f);
  LoadSound(SFX_ID::Hold, "game/hold.wav", .54f);
  LoadSound(SFX_ID::Swap, "game/swap.wav", .56f);
  LoadSound(SFX_ID::HoldFail, "chimes/denied.wav", .44f, 180);

  LoadSound(SFX_ID::SingleLine, "chimes/clear1.wav", .64f);
  LoadSound(SFX_ID::DoubleLine, "chimes/clear2.wav", .68f);
  LoadSound(SFX_ID::TripleLine, "chimes/clear3.wav", .72f);
  LoadSound(SFX_ID::Tetris, "chimes/clear4.wav", .76f);
  LoadSound(SFX_ID::Spin, "chimes/spin.wav", .72f);
  LoadSound(SFX_ID::PerfectClear, "chimes/perfect.wav", .75f);
  LoadSound(SFX_ID::LevelUp, "game/level_up.wav", .62f);
  LoadSound(SFX_ID::GarbageSend, "game/attack.wav", .54f, 80);
  LoadSound(SFX_ID::GarbageHit, "game/garbage.wav", .68f, 120);

  LoadSound(SFX_ID::Countdown, "game/countdown.wav", .72f);
  LoadSound(SFX_ID::TimeWarning, "chimes/time_warn.wav", .52f);
  LoadSound(SFX_ID::Danger, "chimes/danger.wav", .44f, 2400);
  LoadSound(SFX_ID::Pause, "ui/pause.wav", .54f);
  LoadSound(SFX_ID::Resume, "ui/resume.wav", .58f);
  LoadSound(SFX_ID::GameOver, "game/game_over.wav", .68f);
  LoadSound(SFX_ID::Victory, "chimes/finish.wav", .72f);
  LoadSound(SFX_ID::Draw, "chimes/draw.wav", .62f);
  LoadSound(SFX_ID::PersonalBest, "game/personal_best.wav", .62f);
  LoadSound(SFX_ID::Unlock, "game/unlock.wav", .60f);

  LoadSound(SFX_ID::MenuMove, "ui/focus.wav", .44f, 55);
  LoadSound(SFX_ID::MenuSelect, "ui/select.wav", .60f);
  LoadSound(SFX_ID::MenuBack, "ui/back.wav", .52f);
  LoadSound(SFX_ID::MenuClick, "ui/click.wav", .48f, 40);
  LoadSound(SFX_ID::MenuTab, "ui/tab.wav", .52f, 60);
  LoadSound(SFX_ID::Error, "ui/error.wav", .56f, 350);
  LoadMusic(Music_ID::MenuBGM, "Audios/BGM/menuBGM.wav", .34f);
  LoadMusic(Music_ID::GameBGM, "Audios/BGM/gameBGM.mp3", .29f);
  LoadMusic(Music_ID::ArcadeBGM, "Audios/BGM/arcadeBGM.wav", .20f);
  LoadMusic(Music_ID::ZenBGM, "Audios/BGM/zenBGM.wav", .34f);
  LoadMusic(Music_ID::DailyBGM, "Audios/BGM/dailyBGM.wav", .32f);
  LoadMusic(Music_ID::VersusBGM, "Audios/BGM/versusBGM.wav", .30f);
  LoadMusic(Music_ID::KingBGM, "Audios/BGM/kingBGM.wav", .31f);
}

void AudioManager::LoadSound(SFX_ID id, const char *name, float gain,
                             unsigned intervalMs) {
  auto sound = std::make_unique<ma_sound>();
  if (!LoadAudio(&m_engine, &m_sfxGroup, sound.get(),
                 std::string("Audios/SFX/") + name, MA_SOUND_FLAG_DECODE))
    return;
  ma_sound_set_volume(sound.get(), gain);
  m_sfx[static_cast<size_t>(id)] = {std::move(sound), intervalMs};
}

bool AudioManager::LoadMusic(Music_ID id, const std::string &path, float gain) {
  auto music = std::make_unique<ma_sound>();
  // Load music as a stream to save memory
  if (!LoadAudio(&m_engine, &m_musicGroup, music.get(), path,
                 MA_SOUND_FLAG_STREAM))
    return false;
  // Leave headroom for impacts and score cues at full slider volume.
  ma_sound_set_volume(music.get(), gain);
  m_music[id] = std::move(music);
  return true;
}

void AudioManager::Shutdown() {
  if (!m_isInitialized) {
    return;
  }

  // Un-init sounds to free memory
  for (auto &effect : m_sfx) {
    if (effect.sound)
      ma_sound_uninit(effect.sound.get());
    effect = {};
  }
  for (auto const &[id, music] : m_music) {
    ma_sound_uninit(music.get());
  }
  m_music.clear();

  ma_sound_group_uninit(&m_sfxGroup);
  ma_sound_group_uninit(&m_musicGroup);
  ma_sound_group_uninit(&m_masterGroup);
  ma_engine_uninit(&m_engine);
  m_isInitialized = false;
  m_musicPlaying = false;
}

void AudioManager::Play(SFX_ID id, float pitch) {
  const auto index = static_cast<size_t>(id);
  if (!m_isInitialized || index >= m_sfx.size())
    return;
  auto &effect = m_sfx[index];
  const auto now = ma_engine_get_time_in_milliseconds(&m_engine);
  if (!effect.sound || now < effect.nextPlayMs)
    return;
  effect.nextPlayMs = now + effect.intervalMs;
  auto *sound = effect.sound.get();
  ma_sound_set_fade_in_milliseconds(sound, 1.f, 1.f, 0);
  ma_sound_set_pitch(sound, std::clamp(pitch, .5f, 2.f));
  ma_sound_seek_to_pcm_frame(sound, 0);
  ma_sound_start(sound);
}

Music_ID AudioManager::TrackForMode(GameMode mode) {
  switch (mode) {
  case GameMode::Zen:
    return Music_ID::ZenBGM;
  case GameMode::Daily:
    return Music_ID::DailyBGM;
  case GameMode::Bot:
  case GameMode::Local:
  case GameMode::Online:
    return Music_ID::VersusBGM;
  case GameMode::Sprint:
  case GameMode::Ultra:
    return Music_ID::ArcadeBGM;
  case GameMode::Marathon:
    return Music_ID::GameBGM;
  }
  return Music_ID::GameBGM;
}

void AudioManager::StartRun(int countdown, Music_ID track) {
  // A fast restart can arrive while the previous result is still ringing.
  for (auto id : {SFX_ID::GameOver, SFX_ID::Victory, SFX_ID::Draw,
                  SFX_ID::PersonalBest, SFX_ID::Unlock, SFX_ID::PerfectClear}) {
    auto *sound = m_sfx[static_cast<size_t>(id)].sound.get();
    if (sound && ma_sound_is_playing(sound))
      ma_sound_set_fade_in_milliseconds(sound, -1.f, 0.f, 20);
  }
  StopMusic();
  Play(track);
  PlayCountdown(countdown);
}

void AudioManager::PlayCountdown(int seconds) {
  if (seconds > 0) {
    static constexpr float pitches[] = {1.12f, 1.f, .89f};
    Play(SFX_ID::Countdown, seconds <= 3 ? pitches[seconds - 1] : 1.f);
  }
}

void AudioManager::SetPaused(bool paused) {
  if (!m_isInitialized)
    return;
  ma_sound_group_set_fade_in_milliseconds(&m_musicGroup, -1.f,
                                          paused ? .28f : 1.f, 160);
  Play(paused ? SFX_ID::Pause : SFX_ID::Resume);
}

void AudioManager::SetMusicIntensity(float pitch) {
  if (!m_isInitialized)
    return;
  m_musicPitch = std::clamp(pitch, 1.f, 1.15f);
  if (m_musicPlaying && m_music.contains(m_currentMusic))
    ma_sound_set_pitch(m_music[m_currentMusic].get(), m_musicPitch);
}

void AudioManager::Play(Music_ID id, bool loop) {
  if (!m_isInitialized || !m_music.contains(id)) {
    return;
  }

  if (m_musicPlaying && id == m_currentMusic) {
    return;
  }

  if (m_musicPlaying)
    StopMusic();

  ma_sound_group_set_fade_in_milliseconds(&m_musicGroup, 1.f, 1.f, 0);
  m_currentMusic = id;
  m_musicPitch = 1.f;
  ma_sound *pMusic = m_music[m_currentMusic].get();
  ma_sound_set_pitch(pMusic, 1.f);
  ma_sound_seek_to_pcm_frame(pMusic, 0);
  ma_sound_set_looping(pMusic, static_cast<ma_bool32>(loop));
  ma_sound_start(pMusic);
  m_musicPlaying = true;
}

void AudioManager::StopMusic() {
  if (!m_isInitialized || !m_music.contains(m_currentMusic)) {
    return;
  }
  ma_sound *pMusic = m_music[m_currentMusic].get();
  ma_sound_stop(pMusic);
  ma_sound_set_pitch(pMusic, 1.f);
  m_musicPitch = 1.f;
  m_musicPlaying = false;
}

void AudioManager::SetMasterVolume(float volume) {
  if (!m_isInitialized) {
    return;
  }
  m_masterVolume = volume;
  ma_sound_group_set_volume(&m_masterGroup, volume);
}

void AudioManager::SetMusicVolume(float volume) {
  if (!m_isInitialized) {
    return;
  }
  m_musicVolume = volume;
  ma_sound_group_set_volume(&m_musicGroup, volume);
}

void AudioManager::SetSfxVolume(float volume) {
  if (!m_isInitialized) {
    return;
  }
  m_sfxVolume = volume;
  ma_sound_group_set_volume(&m_sfxGroup, volume);
}
