#define MINIAUDIO_IMPLEMENTATION
#include "AudioManager.h"
#include <iostream>

AudioManager::AudioManager() {
  // Constructor is intentionally light
}

AudioManager::~AudioManager() { Shutdown(); }

bool AudioManager::Initialize() {
  if (m_isInitialized) {
    return true;
  }

  ma_engine_config engineConfig = ma_engine_config_init();
  if (ma_engine_init(&engineConfig, &m_engine) != MA_SUCCESS) {
    std::cerr << "Failed to initialize miniaudio engine" << std::endl;
    return false;
  }

  // Initialize sound groups
  ma_sound_group_init(&m_engine, 0, nullptr, &m_masterGroup);
  ma_sound_group_init(&m_engine, 0, &m_masterGroup, &m_musicGroup);
  ma_sound_group_init(&m_engine, 0, &m_masterGroup, &m_sfxGroup);

  LoadAudioFiles();

  m_isInitialized = true;
  std::cout << "Audio initialized successfully" << std::endl;
  return true;
}

void AudioManager::LoadAudioFiles() {
  std::cout << "Loading audio files..." << std::endl;
  // SFX
  LoadSound(SFX_ID::Move, "data/Audios/SFX/move_in_sideways.wav");
  LoadSound(SFX_ID::Rotate, "data/Audios/SFX/rotate_piece.wav");
  LoadSound(SFX_ID::Lock, "data/Audios/SFX/lock.wav");
  LoadSound(SFX_ID::SoftDrop, "data/Audios/SFX/soft_drop.wav");
  LoadSound(SFX_ID::HardDrop, "data/Audios/SFX/hard_drop.wav");
  LoadSound(SFX_ID::SingleLine, "data/Audios/SFX/single_line_clear_sound.wav");
  LoadSound(SFX_ID::Tetris, "data/Audios/SFX/bonus.wav");
  LoadSound(SFX_ID::Hold, "data/Audios/SFX/hold_piece_spawn.wav");
  LoadSound(SFX_ID::HoldFail, "data/Audios/SFX/ALERT_Error.wav");
  LoadSound(SFX_ID::Pause, "data/Audios/SFX/pause.wav");
  LoadSound(SFX_ID::Resume, "data/Audios/SFX/remuse.wav");
  LoadSound(SFX_ID::LevelUp, "data/Audios/SFX/level_up.wav");
  LoadSound(SFX_ID::GameOver, "data/Audios/SFX/game_over.wav");
  LoadSound(SFX_ID::PerfectClear, "data/Audios/SFX/perfect_clear.wav");
  LoadSound(SFX_ID::MenuSelect, "data/Audios/SFX/MENU__Select.wav");
  LoadSound(SFX_ID::MenuBack, "data/Audios/SFX/MENU__Back.wav");
  LoadSound(SFX_ID::MenuClick, "data/Audios/SFX/menu_click.wav");
  LoadSound(SFX_ID::Countdown, "data/Audios/SFX/counting..1..2..3.wav");
  LoadSound(SFX_ID::Error, "data/Audios/SFX/ALERT_Error.wav");

  // Music
  LoadMusic(Music_ID::GameBGM, "data/Audios/BGM/gameBGM.mp3");
}

bool AudioManager::LoadSound(SFX_ID id, const std::string &path) {
  auto sound = std::make_unique<ma_sound>();
  ma_result result =
      ma_sound_init_from_file(&m_engine, path.c_str(), MA_SOUND_FLAG_DECODE,
                              &m_sfxGroup, nullptr, sound.get());
  if (result != MA_SUCCESS) {
    std::cerr << "AUDIO ERROR: Failed to load sound " << path << " (Error code: " << static_cast<int>(result) << ")" << std::endl;
    return false;
  }
  m_sfx[id] = std::move(sound);
  return true;
}

bool AudioManager::LoadMusic(Music_ID id, const std::string &path) {
  auto music = std::make_unique<ma_sound>();
  // Load music as a stream to save memory
  ma_result result =
      ma_sound_init_from_file(&m_engine, path.c_str(), MA_SOUND_FLAG_STREAM,
                              &m_musicGroup, nullptr, music.get());
  if (result != MA_SUCCESS) {
    std::cerr << "AUDIO ERROR: Failed to load sound " << path << " (Error code: " << static_cast<int>(result) << ")" << std::endl;
    return false;
  }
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
  ma_sound_group_set_volume(&m_masterGroup, volume);
}

void AudioManager::SetMusicVolume(float volume) {
  if (!m_isInitialized) {
    return;
  }
  ma_sound_group_set_volume(&m_musicGroup, volume);
}

void AudioManager::SetSfxVolume(float volume) {
  if (!m_isInitialized) {
    return;
  }
  ma_sound_group_set_volume(&m_sfxGroup, volume);
}