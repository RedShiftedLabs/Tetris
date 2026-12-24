#pragma once

#include "AudioID.h"
#include "GameMode.h"
#include <array>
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

  bool Initialize(const ma_engine_config &config = ma_engine_config_init());
  // For an engine configured with noDevice. The caller supplies interleaved
  // PCM.
  bool Mix(float *output, ma_uint64 frames);
  void Shutdown();

  void Play(SFX_ID id, float pitch = 1.f);
  void Play(Music_ID id, bool loop = true);
  void StartRun(int countdown, Music_ID track = Music_ID::GameBGM);
  static Music_ID TrackForMode(GameMode mode);
  void PlayCountdown(int seconds);
  void SetPaused(bool paused);
  void SetMusicIntensity(float pitch);
  void StopMusic();

  void SetMasterVolume(float volume);
  void SetMusicVolume(float volume);
  void SetSfxVolume(float volume);

  float GetMasterVolume() const { return m_masterVolume; }
  float GetMusicVolume() const { return m_musicVolume; }
  float GetSfxVolume() const { return m_sfxVolume; }
  float GetMusicPitch() const { return m_musicPitch; }
  bool IsMusicPlaying() const { return m_musicPlaying; }

private:
  void LoadAudioFiles();
  void LoadSound(SFX_ID id, const char *name, float gain,
                 unsigned intervalMs = 0);
  bool LoadMusic(Music_ID id, const std::string &path, float gain);

  ma_engine m_engine;
  ma_sound_group m_masterGroup;
  ma_sound_group m_musicGroup;
  ma_sound_group m_sfxGroup;

  float m_masterVolume = 1.0f;
  float m_musicVolume = 1.0f;
  float m_sfxVolume = 1.0f;
  float m_musicPitch = 1.0f;

  bool m_isInitialized = false;
  bool m_musicPlaying = false;

  struct Effect {
    std::unique_ptr<ma_sound> sound;
    unsigned intervalMs = 0;
    ma_uint64 nextPlayMs = 0;
  };
  std::array<Effect, static_cast<size_t>(SFX_ID::Count)> m_sfx;
  std::map<Music_ID, std::unique_ptr<ma_sound>> m_music;
  Music_ID m_currentMusic = Music_ID::GameBGM;
};
