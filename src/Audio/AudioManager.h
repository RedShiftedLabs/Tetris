#pragma once

#include "AudioID.h"
#include <map>
#include <memory>
#include <miniaudio/miniaudio.h>
#include <string>

class AudioManager {
public:
  AudioManager();
  ~AudioManager();

  AudioManager(const AudioManager &) = delete;
  AudioManager &operator=(const AudioManager &) = delete;

  bool Initialize();
  void Shutdown();

  void Play(SFX_ID id);
  void Play(Music_ID id, bool loop = true);
  void StopMusic();

  void SetMasterVolume(float volume);
  void SetMusicVolume(float volume);
  void SetSfxVolume(float volume);

private:
  void LoadAudioFiles();
  bool LoadSound(SFX_ID id, const std::string &path);
  bool LoadMusic(Music_ID id, const std::string &path);

  ma_engine m_engine;
  ma_sound_group m_masterGroup;
  ma_sound_group m_musicGroup;
  ma_sound_group m_sfxGroup;

  bool m_isInitialized = false;

  std::map<SFX_ID, std::unique_ptr<ma_sound>> m_sfx;
  std::map<Music_ID, std::unique_ptr<ma_sound>> m_music;
  Music_ID m_currentMusic = Music_ID::GameBGM;
};