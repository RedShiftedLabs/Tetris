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
  LoadSound(SFX_ID::Move, "move_in_sideways.wav", .33f, 70);
  LoadSound(SFX_ID::Rotate, "rotate_piece.wav", .55f, 45);
  LoadSound(SFX_ID::Lock, "lock.wav", 1.f);
  LoadSound(SFX_ID::SoftDrop, "chimes/step.wav", .25f, 85);
  LoadSound(SFX_ID::HardDrop, "retro-zap-sound.mp3", .82f);
  LoadSound(SFX_ID::Hold, "hold_piece_spawn.wav", .50f);
  LoadSound(SFX_ID::Swap, "hold_piece_taken.wav", .50f);
  LoadSound(SFX_ID::HoldFail, "chimes/denied.wav", .44f, 180);

  LoadSound(SFX_ID::SingleLine, "chimes/clear1.wav", .64f);
  LoadSound(SFX_ID::DoubleLine, "chimes/clear2.wav", .68f);
  LoadSound(SFX_ID::TripleLine, "chimes/clear3.wav", .72f);
  LoadSound(SFX_ID::Tetris, "chimes/clear4.wav", .76f);
  LoadSound(SFX_ID::Spin, "chimes/spin.wav", .72f);
  LoadSound(SFX_ID::PerfectClear, "chimes/perfect.wav", .75f);
  LoadSound(SFX_ID::LevelUp, "level_up.wav", .58f);

  LoadSound(SFX_ID::Countdown, "counting..1..2..3.wav", 1.f);
  LoadSound(SFX_ID::TimeWarning, "counting..1..2..3.wav", .72f);
  LoadSound(SFX_ID::Pause, "pause.wav", .42f);
  LoadSound(SFX_ID::Resume, "remuse.wav", .80f);
  LoadSound(SFX_ID::GameOver, "game_over.wav", .62f);
  LoadSound(SFX_ID::Victory, "chimes/finish.wav", .72f);
  LoadSound(SFX_ID::Draw, "chimes/draw.wav", .62f);
  LoadSound(SFX_ID::PersonalBest, "universfield-video-game-bonus-323603.mp3",
            .40f);
  LoadSound(SFX_ID::Unlock, "mixkit-unlock-game-notification-253.wav", .44f);

  LoadSound(SFX_ID::MenuMove, "chimes/focus.wav", .32f, 60);
  LoadSound(SFX_ID::MenuSelect, "juniorsoundays-ui-sound-95-532185.mp3", 1.25f);
  LoadSound(SFX_ID::MenuBack, "chimes/back.wav", .43f);
  LoadSound(SFX_ID::MenuClick, "back.wav", .33f, 40);
  LoadSound(SFX_ID::Error, "ALERT_Error.wav", .46f, 350);
  LoadMusic(Music_ID::GameBGM, "Audios/BGM/gameBGM.mp3");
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

bool AudioManager::LoadMusic(Music_ID id, const std::string &path) {
  auto music = std::make_unique<ma_sound>();
  // Load music as a stream to save memory
  if (!LoadAudio(&m_engine, &m_musicGroup, music.get(), path,
                 MA_SOUND_FLAG_STREAM))
    return false;
  // Leave headroom for impacts and score cues at full slider volume.
  ma_sound_set_volume(music.get(), .29f);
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

void AudioManager::StartRun(int countdown) {
  // A fast restart can arrive while the previous result is still ringing.
  for (auto id : {SFX_ID::GameOver, SFX_ID::Victory, SFX_ID::Draw,
                  SFX_ID::PersonalBest, SFX_ID::Unlock, SFX_ID::PerfectClear}) {
    auto *sound = m_sfx[static_cast<size_t>(id)].sound.get();
    if (sound && ma_sound_is_playing(sound))
      ma_sound_set_fade_in_milliseconds(sound, -1.f, 0.f, 20);
  }
  Play(Music_ID::GameBGM);
  PlayCountdown(countdown);
}

void AudioManager::PlayCountdown(int seconds) {
  if (seconds > 0)
    Play(SFX_ID::Countdown);
}

void AudioManager::SetPaused(bool paused) {
  if (!m_isInitialized)
    return;
  ma_sound_group_set_fade_in_milliseconds(&m_musicGroup, -1.f,
                                          paused ? .28f : 1.f, 160);
  Play(paused ? SFX_ID::Pause : SFX_ID::Resume);
}

void AudioManager::Play(Music_ID id, bool loop) {
  if (!m_isInitialized || !m_music.contains(id)) {
    return;
  }

  if (id != m_currentMusic)
    StopMusic();

  ma_sound_group_set_fade_in_milliseconds(&m_musicGroup, 1.f, 1.f, 0);
  m_currentMusic = id;
  ma_sound *pMusic = m_music[m_currentMusic].get();
  ma_sound_set_looping(pMusic, static_cast<ma_bool32>(loop));
  ma_sound_start(pMusic);
}

void AudioManager::StopMusic() {
  if (!m_isInitialized || !m_music.contains(m_currentMusic)) {
    return;
  }
  ma_sound_stop(m_music[m_currentMusic].get());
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
