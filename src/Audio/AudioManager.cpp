#include "AudioManager.h"
#include "Paths.h"
#include <SDL3/SDL_log.h>
#include <algorithm>

namespace {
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

bool AudioManager::Initialize() {
  if (m_isInitialized) {
    return true;
  }

  ma_engine_config engineConfig = ma_engine_config_init();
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

void AudioManager::LoadAudioFiles() {
  // SFX
  LoadSound(SFX_ID::Move, "Audios/SFX/move_in_sideways.wav");
  LoadSound(SFX_ID::Rotate, "Audios/SFX/rotate_piece.wav");
  LoadSound(SFX_ID::Lock, "Audios/SFX/lock.wav");
  LoadSound(SFX_ID::SoftDrop, "Audios/SFX/soft_drop.wav");
  LoadSound(SFX_ID::HardDrop, "Audios/SFX/hard_drop.wav");
  LoadSound(SFX_ID::SingleLine, "Audios/SFX/single_line_clear_sound.wav");
  LoadSound(SFX_ID::Tetris, "Audios/SFX/bonus.wav");
  LoadSound(SFX_ID::Hold, "Audios/SFX/hold_piece_spawn.wav");
  LoadSound(SFX_ID::HoldFail, "Audios/SFX/ALERT_Error.wav");
  LoadSound(SFX_ID::Pause, "Audios/SFX/pause.wav");
  LoadSound(SFX_ID::Resume, "Audios/SFX/remuse.wav");
  LoadSound(SFX_ID::LevelUp, "Audios/SFX/level_up.wav");
  LoadSound(SFX_ID::GameOver, "Audios/SFX/game_over.wav");
  LoadSound(SFX_ID::PerfectClear, "Audios/SFX/perfect_clear.wav");
  LoadSound(SFX_ID::MenuSelect, "Audios/SFX/MENU__Select.wav");
  LoadSound(SFX_ID::MenuBack, "Audios/SFX/MENU__Back.wav");
  LoadSound(SFX_ID::MenuClick, "Audios/SFX/menu_click.wav");
  LoadSound(SFX_ID::Countdown, "Audios/SFX/counting..1..2..3.wav");
  LoadSound(SFX_ID::Error, "Audios/SFX/ALERT_Error.wav");

  // Music
  LoadMusic(Music_ID::GameBGM, "Audios/BGM/gameBGM.mp3");
}

bool AudioManager::LoadSound(SFX_ID id, const std::string &path) {
  auto sound = std::make_unique<ma_sound>();
  if (!LoadAudio(&m_engine, &m_sfxGroup, sound.get(), path,
                 MA_SOUND_FLAG_DECODE))
    return false;
  m_sfx[id] = std::move(sound);
  return true;
}

bool AudioManager::LoadMusic(Music_ID id, const std::string &path) {
  auto music = std::make_unique<ma_sound>();
  // Load music as a stream to save memory
  if (!LoadAudio(&m_engine, &m_musicGroup, music.get(), path,
                 MA_SOUND_FLAG_STREAM))
    return false;
  m_music[id] = std::move(music);
  return true;
}

void AudioManager::Shutdown() {
  if (!m_isInitialized) {
    return;
  }

  // Un-init sounds to free memory
  for (auto const &[id, sound] : m_sfx) {
    ma_sound_uninit(sound.get());
  }
  m_sfx.clear();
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

void AudioManager::Play(SFX_ID id) {
  if (!m_isInitialized || !m_sfx.contains(id)) {
    return;
  }
  ma_sound_seek_to_pcm_frame(m_sfx[id].get(), 0);
  ma_sound_start(m_sfx[id].get());
}

void AudioManager::PlayWithPitch(SFX_ID id, float pitch) {
  if (!m_isInitialized || !m_sfx.contains(id)) {
    return;
  }

  // Clamp pitch to reasonable range (0.5x to 2.0x)
  float clampedPitch = std::clamp(pitch, 0.5f, 2.0f);

  ma_sound *sound = m_sfx[id].get();
  ma_sound_set_pitch(sound, clampedPitch);
  ma_sound_seek_to_pcm_frame(sound, 0);
  ma_sound_start(sound);

  // Reset pitch to normal after playing
  // (will be set again next time if needed)
  ma_sound_set_pitch(sound, 1.0f);
}

void AudioManager::Play(Music_ID id, bool loop) {
  if (!m_isInitialized || !m_music.contains(id)) {
    return;
  }

  StopMusic(); // Stop any currently playing music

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
