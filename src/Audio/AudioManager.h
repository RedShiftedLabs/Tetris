#pragma once

#include "AudioID.h"
#include "GameMode.h"
#include "Profile.h"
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
  // For an engine configured with noDevice. The caller supplies interleaved PCM.
  bool Mix(float *output, ma_uint64 frames);
  void Shutdown();
  void Update(float dt);

  void Play(SFX_ID id, float pitch = 1.f);
  void PlaySpatial(SFX_ID id, float normX = 0.5f, float pitch = 1.f,
                   float gain = 1.f);
  void Play(Music_ID id, bool loop = true, bool crossfade = false);
  void StartRun(int countdown, Music_ID track = Music_ID::GameBGM);
  static Music_ID TrackForMode(GameMode mode);
  static Music_ID TrackForMode(GameMode mode, bool seasonalActive,
                               MusicMode musicMode);
  void PlayCountdown(int seconds);
  void SetPaused(bool paused);
  void SetMusicIntensity(float pitch);
  void StopMusic();

  void SetMasterVolume(float volume);
  void SetMusicVolume(float volume);
  void SetSfxVolume(float volume);
  void SetAmbienceVolume(float volume);
  void SetEnvSfxVolume(float volume);

  // Adaptive seasonal ambience, hybrid sleigh stem, plow hum & ducking
  void SetSeasonalContext(bool seasonalActive, MusicMode mode);
  void SetWinterAmbience(bool active, float intensityNorm, float windNorm);
  void SetPlowEngine(bool active, float normX, bool struggling);
  void TriggerDuck(float strength = 0.35f, float holdSec = 0.30f);

  [[nodiscard]] float GetMasterVolume() const { return m_masterVolume; }
  [[nodiscard]] float GetMusicVolume() const { return m_musicVolume; }
  [[nodiscard]] float GetSfxVolume() const { return m_sfxVolume; }
  [[nodiscard]] float GetAmbienceVolume() const { return m_ambienceVolume; }
  [[nodiscard]] float GetEnvSfxVolume() const { return m_envSfxVolume; }
  [[nodiscard]] float GetMusicPitch() const { return m_musicPitch; }
  [[nodiscard]] bool IsMusicPlaying() const { return m_musicPlaying; }

private:
  void LoadAudioFiles();
  void LoadSound(SFX_ID id, const char *name, float gain,
                 unsigned intervalMs = 0, bool envGroup = false);
  bool LoadMusic(Music_ID id, const std::string &path, float gain);
  void ApplyMusicGroupGain();

  ma_engine m_engine{};
  ma_sound_group m_masterGroup{};
  ma_sound_group m_musicGroup{};
  ma_sound_group m_sfxGroup{};
  ma_sound_group m_ambienceGroup{};
  ma_sound_group m_envSfxGroup{};

  float m_masterVolume = 1.0f;
  float m_musicVolume = 1.0f;
  float m_sfxVolume = 1.0f;
  float m_ambienceVolume = 0.8f;
  float m_envSfxVolume = 0.9f;
  float m_musicPitch = 1.0f;

  float m_duckLevel = 0.0f;
  float m_duckHold = 0.0f;
  bool m_paused = false;
  bool m_seasonalActive = false;
  MusicMode m_musicMode = MusicMode::Seasonal;

  bool m_isInitialized = false;
  bool m_musicPlaying = false;

  struct Effect {
    std::unique_ptr<ma_sound> sound;
    float baseGain = 1.0f;
    unsigned intervalMs = 0;
    ma_uint64 nextPlayMs = 0;
  };
  std::array<Effect, static_cast<size_t>(SFX_ID::Count)> m_sfx;
  std::map<Music_ID, std::unique_ptr<ma_sound>> m_music;
  std::map<Music_ID, float> m_musicGains;
  std::map<Music_ID, ma_uint64> m_resumeCursorPcm;
  Music_ID m_currentMusic = Music_ID::GameBGM;

  // Dedicated continuous seasonal loops
  std::unique_ptr<ma_sound> m_ambienceLoop;
  std::unique_ptr<ma_sound> m_plowLoop;
  bool m_ambiencePlaying = false;
  bool m_plowPlaying = false;
  bool m_hybridStemActive = false;
};
