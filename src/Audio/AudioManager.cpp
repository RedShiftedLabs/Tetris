#include "AudioManager.h"
#include "Paths.h"
#include <SDL3/SDL_log.h>
#include <algorithm>
#include <cmath>

namespace {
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
  auto path = Paths::Asset(file.c_str());
#ifdef TETRIS_COMPACT_AUDIO
  // miniaudio decodes packaged tracks on demand, without temporary WAVs.
  if (path.extension() == ".wav") {
    path.replace_extension(file.starts_with("Audios/BGM/") ? ".mp3" : ".flac");
  }
#endif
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

bool IsSeasonalTrack(Music_ID id) {
  return id == Music_ID::WinterMenuBGM || id == Music_ID::WinterArcadeBGM ||
         id == Music_ID::WinterZenBGM || id == Music_ID::WinterKingBGM ||
         id == Music_ID::WinterSleighStem;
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

  auto cleanGroup = [&](ma_sound_group &g, ma_sound_group *parent) {
    return ma_sound_group_init(&m_engine, 0, parent, &g) == MA_SUCCESS;
  };
  if (!cleanGroup(m_masterGroup, nullptr) ||
      !cleanGroup(m_musicGroup, &m_masterGroup) ||
      !cleanGroup(m_sfxGroup, &m_masterGroup) ||
      !cleanGroup(m_ambienceGroup, &m_masterGroup) ||
      !cleanGroup(m_envSfxGroup, &m_masterGroup)) {
    Shutdown();
    return false;
  }

  ma_sound_group_set_volume(&m_ambienceGroup, m_ambienceVolume);
  ma_sound_group_set_volume(&m_envSfxGroup, m_envSfxVolume);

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
  // Core Tetris SFX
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

  // Seasonal Winter Spatial SFX (routed cleanly into EnvSFX group)
  LoadSound(SFX_ID::SnowCrunch, "winter/snow_crunch.wav", .54f, 65, true);
  LoadSound(SFX_ID::SnowScatter, "winter/snow_scatter.wav", .56f, 70, true);
  LoadSound(SFX_ID::SnowballThrow, "winter/snowball_throw.wav", .56f, 80, true);
  LoadSound(SFX_ID::SnowballShatter, "winter/snowball_shatter.wav", .62f, 65,
            true);
  LoadSound(SFX_ID::IceCrack, "winter/ice_crack.wav", .64f, 80, true);
  LoadSound(SFX_ID::PlowHorn, "winter/plow_horn.wav", .68f, 220, true);
  LoadSound(SFX_ID::FestiveChime, "winter/festive_chime.wav", .65f, 120, true);
  LoadSound(SFX_ID::OrnamentClink, "winter/ornament_clink.wav", .48f, 160,
            true);
  LoadSound(SFX_ID::GiftPop, "winter/gift_pop.wav", .68f, 150, true);
  LoadSound(SFX_ID::WinterFanfare, "winter/winter_fanfare.wav", .72f, 500, true);
  LoadSound(SFX_ID::DistantBells, "winter/distant_bells.wav", .52f, 500, true);

  // Continuous Seasonal Loops
  auto amb = std::make_unique<ma_sound>();
  if (LoadAudio(&m_engine, &m_ambienceGroup, amb.get(),
                "Audios/SFX/winter/winter_ambience.wav", MA_SOUND_FLAG_STREAM)) {
    ma_sound_set_looping(amb.get(), MA_TRUE);
    ma_sound_set_volume(amb.get(), 0.25f);
    m_ambienceLoop = std::move(amb);
  }
  auto plow = std::make_unique<ma_sound>();
  if (LoadAudio(&m_engine, &m_envSfxGroup, plow.get(),
                "Audios/SFX/winter/plow_engine.wav", MA_SOUND_FLAG_STREAM)) {
    ma_sound_set_looping(plow.get(), MA_TRUE);
    ma_sound_set_volume(plow.get(), 0.30f);
    m_plowLoop = std::move(plow);
  }

  // Original + Winter BGM Catalog
  LoadMusic(Music_ID::MenuBGM, "Audios/BGM/menuBGM.wav", .34f);
  LoadMusic(Music_ID::GameBGM, "Audios/BGM/gameBGM.mp3", .29f);
  LoadMusic(Music_ID::ArcadeBGM, "Audios/BGM/arcadeBGM.wav", .20f);
  LoadMusic(Music_ID::ZenBGM, "Audios/BGM/zenBGM.wav", .34f);
  LoadMusic(Music_ID::DailyBGM, "Audios/BGM/dailyBGM.wav", .32f);
  LoadMusic(Music_ID::VersusBGM, "Audios/BGM/versusBGM.wav", .30f);
  LoadMusic(Music_ID::KingBGM, "Audios/BGM/kingBGM.wav", .31f);

  LoadMusic(Music_ID::WinterMenuBGM, "Audios/BGM/winterMenuBGM.wav", .33f);
  LoadMusic(Music_ID::WinterArcadeBGM, "Audios/BGM/winterArcadeBGM.wav", .26f);
  LoadMusic(Music_ID::WinterZenBGM, "Audios/BGM/winterZenBGM.wav", .33f);
  LoadMusic(Music_ID::WinterKingBGM, "Audios/BGM/winterKingBGM.wav", .31f);
  LoadMusic(Music_ID::WinterSleighStem, "Audios/BGM/winterSleighStem.wav",
            .20f);
}

void AudioManager::LoadSound(SFX_ID id, const char *name, float gain,
                             unsigned intervalMs, bool envGroup) {
  auto sound = std::make_unique<ma_sound>();
  ma_sound_group *grp = envGroup ? &m_envSfxGroup : &m_sfxGroup;
  if (!LoadAudio(&m_engine, grp, sound.get(), std::string("Audios/SFX/") + name,
                 MA_SOUND_FLAG_DECODE))
    return;
  ma_sound_set_volume(sound.get(), gain);
  m_sfx[static_cast<size_t>(id)] = {std::move(sound), gain, intervalMs, 0};
}

bool AudioManager::LoadMusic(Music_ID id, const std::string &path, float gain) {
  auto music = std::make_unique<ma_sound>();
  if (!LoadAudio(&m_engine, &m_musicGroup, music.get(), path,
                 MA_SOUND_FLAG_STREAM))
    return false;
  ma_sound_set_volume(music.get(), gain);
  m_musicGains[id] = gain;
  m_music[id] = std::move(music);
  return true;
}

void AudioManager::Shutdown() {
  if (!m_isInitialized) {
    return;
  }
  if (m_ambienceLoop) {
    ma_sound_uninit(m_ambienceLoop.get());
    m_ambienceLoop.reset();
  }
  if (m_plowLoop) {
    ma_sound_uninit(m_plowLoop.get());
    m_plowLoop.reset();
  }
  for (auto &effect : m_sfx) {
    if (effect.sound)
      ma_sound_uninit(effect.sound.get());
    effect = {};
  }
  for (auto const &[id, music] : m_music) {
    ma_sound_uninit(music.get());
  }
  m_music.clear();
  m_musicGains.clear();
  m_resumeCursorPcm.clear();

  ma_sound_group_uninit(&m_envSfxGroup);
  ma_sound_group_uninit(&m_ambienceGroup);
  ma_sound_group_uninit(&m_sfxGroup);
  ma_sound_group_uninit(&m_musicGroup);
  ma_sound_group_uninit(&m_masterGroup);
  ma_engine_uninit(&m_engine);
  m_isInitialized = false;
  m_musicPlaying = false;
  m_ambiencePlaying = false;
  m_plowPlaying = false;
  m_hybridStemActive = false;
}

void AudioManager::Play(SFX_ID id, float pitch) {
  PlaySpatial(id, 0.5f, pitch, 1.0f);
}

void AudioManager::PlaySpatial(SFX_ID id, float normX, float pitch,
                               float gain) {
  const auto index = static_cast<size_t>(id);
  if (!m_isInitialized || index >= m_sfx.size())
    return;
  auto &effect = m_sfx[index];
  const auto now = ma_engine_get_time_in_milliseconds(&m_engine);
  if (!effect.sound || now < effect.nextPlayMs)
    return;
  effect.nextPlayMs = now + effect.intervalMs;
  auto *sound = effect.sound.get();
  const float pan = std::clamp(normX * 2.0f - 1.0f, -0.85f, 0.85f);
  ma_sound_set_fade_in_milliseconds(sound, 1.f, 1.f, 0);
  ma_sound_set_pan(sound, pan);
  ma_sound_set_volume(sound, effect.baseGain * std::clamp(gain, 0.0f, 1.35f));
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

Music_ID AudioManager::TrackForMode(GameMode mode, bool seasonalActive,
                                     MusicMode musicMode) {
  if (!seasonalActive || musicMode == MusicMode::Original ||
      musicMode == MusicMode::Hybrid) {
    return TrackForMode(mode);
  }
  switch (mode) {
  case GameMode::Zen:
    return Music_ID::WinterZenBGM;
  case GameMode::Daily:
  case GameMode::Marathon:
  case GameMode::Bot:
  case GameMode::Local:
  case GameMode::Online:
  case GameMode::Sprint:
  case GameMode::Ultra:
    return Music_ID::WinterArcadeBGM;
  }
  return Music_ID::WinterArcadeBGM;
}

void AudioManager::StartRun(int countdown, Music_ID track) {
  for (auto id : {SFX_ID::GameOver, SFX_ID::Victory, SFX_ID::Draw,
                  SFX_ID::PersonalBest, SFX_ID::Unlock, SFX_ID::PerfectClear}) {
    auto *sound = m_sfx[static_cast<size_t>(id)].sound.get();
    if (sound && ma_sound_is_playing(sound))
      ma_sound_set_fade_in_milliseconds(sound, -1.f, 0.f, 20);
  }
  StopMusic();
  m_paused = false;
  Play(track, true, false);
  PlayCountdown(countdown);
}

void AudioManager::PlayCountdown(int seconds) {
  if (seconds > 0) {
    static constexpr float pitches[] = {1.12f, 1.f, .89f};
    Play(SFX_ID::Countdown, seconds <= 3 ? pitches[seconds - 1] : 1.f);
  }
}

void AudioManager::ApplyMusicGroupGain() {
  if (!m_isInitialized) {
    return;
  }
  const float pauseMult = m_paused ? 0.28f : 1.0f;
  const float duckMult = 1.0f - m_duckLevel * 0.42f;
  ma_sound_group_set_volume(&m_musicGroup,
                            m_musicVolume * pauseMult * duckMult);
}

void AudioManager::SetPaused(bool paused) {
  if (!m_isInitialized)
    return;
  m_paused = paused;
  ApplyMusicGroupGain();
  Play(paused ? SFX_ID::Pause : SFX_ID::Resume);
}

void AudioManager::SetMusicIntensity(float pitch) {
  if (!m_isInitialized)
    return;
  m_musicPitch = std::clamp(pitch, 1.f, 1.15f);
  if (m_musicPlaying && m_music.contains(m_currentMusic))
    ma_sound_set_pitch(m_music[m_currentMusic].get(), m_musicPitch);
}

void AudioManager::Play(Music_ID id, bool loop, bool crossfade) {
  if (!m_isInitialized || !m_music.contains(id)) {
    return;
  }
  if (m_musicPlaying && id == m_currentMusic) {
    return;
  }

  if (m_musicPlaying && m_music.contains(m_currentMusic)) {
    ma_sound *prev = m_music[m_currentMusic].get();
    ma_uint64 cursor = 0;
    if (ma_sound_get_cursor_in_pcm_frames(prev, &cursor) == MA_SUCCESS) {
      m_resumeCursorPcm[m_currentMusic] = cursor;
    }
    ma_sound_stop(prev);
    ma_sound_set_pitch(prev, 1.f);
  }

  m_paused = false;
  ApplyMusicGroupGain();
  m_currentMusic = id;
  m_musicPitch = 1.f;
  ma_sound *pMusic = m_music[m_currentMusic].get();
  ma_sound_set_pitch(pMusic, 1.f);
  const float targetGain = m_musicGains.count(id) ? m_musicGains[id] : 0.30f;
  ma_sound_set_volume(pMusic, targetGain);
  if (crossfade) {
    ma_sound_set_fade_in_milliseconds(pMusic, 0.0f, 1.0f, 420);
  } else {
    ma_sound_set_fade_in_milliseconds(pMusic, 1.0f, 1.0f, 0);
  }
  const ma_uint64 resumeAt =
      m_resumeCursorPcm.count(id) ? m_resumeCursorPcm[id] : 0;
  ma_sound_seek_to_pcm_frame(pMusic, resumeAt);
  ma_sound_set_looping(pMusic, static_cast<ma_bool32>(loop));
  ma_sound_start(pMusic);
  m_musicPlaying = true;
  SetSeasonalContext(m_seasonalActive, m_musicMode);
}

void AudioManager::StopMusic() {
  if (!m_isInitialized) {
    return;
  }
  if (m_music.contains(m_currentMusic)) {
    ma_sound *pMusic = m_music[m_currentMusic].get();
    ma_sound_stop(pMusic);
    ma_sound_set_pitch(pMusic, 1.f);
    m_resumeCursorPcm.erase(m_currentMusic);
  }
  if (m_hybridStemActive && m_music.contains(Music_ID::WinterSleighStem)) {
    ma_sound_stop(m_music[Music_ID::WinterSleighStem].get());
    m_hybridStemActive = false;
  }
  m_musicPitch = 1.f;
  m_musicPlaying = false;
}

void AudioManager::SetSeasonalContext(bool seasonalActive, MusicMode mode) {
  m_seasonalActive = seasonalActive;
  m_musicMode = mode;
  if (!m_isInitialized) {
    return;
  }
  const bool wantStem =
      m_seasonalActive && m_musicMode == MusicMode::Hybrid && m_musicPlaying &&
      !IsSeasonalTrack(m_currentMusic);
  if (m_music.contains(Music_ID::WinterSleighStem)) {
    ma_sound *stem = m_music[Music_ID::WinterSleighStem].get();
    if (wantStem && !m_hybridStemActive) {
      ma_sound_set_looping(stem, MA_TRUE);
      ma_sound_set_volume(stem, 0.22f);
      ma_sound_set_fade_in_milliseconds(stem, 0.0f, 1.0f, 450);
      ma_sound_start(stem);
      m_hybridStemActive = true;
    } else if (!wantStem && m_hybridStemActive) {
      ma_sound_stop(stem);
      m_hybridStemActive = false;
    }
  }
}

void AudioManager::SetWinterAmbience(bool active, float intensityNorm,
                                     float windNorm) {
  if (!m_isInitialized || !m_ambienceLoop) {
    return;
  }
  if (!active || m_ambienceVolume <= 0.001f) {
    if (m_ambiencePlaying) {
      ma_sound_stop(m_ambienceLoop.get());
      m_ambiencePlaying = false;
    }
    return;
  }
  if (!m_ambiencePlaying) {
    ma_sound_start(m_ambienceLoop.get());
    m_ambiencePlaying = true;
  }
  const float vol =
      std::clamp(0.16f + 0.34f * intensityNorm + 0.22f * windNorm, 0.12f, 0.65f);
  ma_sound_set_volume(m_ambienceLoop.get(), vol * (1.0f - m_duckLevel * 0.35f));
  ma_sound_set_pitch(m_ambienceLoop.get(),
                     std::clamp(0.88f + 0.22f * windNorm, 0.80f, 1.18f));
}

void AudioManager::SetPlowEngine(bool active, float normX, bool struggling) {
  if (!m_isInitialized || !m_plowLoop) {
    return;
  }
  if (!active || m_envSfxVolume <= 0.001f) {
    if (m_plowPlaying) {
      ma_sound_stop(m_plowLoop.get());
      m_plowPlaying = false;
    }
    return;
  }
  if (!m_plowPlaying) {
    ma_sound_start(m_plowLoop.get());
    m_plowPlaying = true;
  }
  const float pan = std::clamp(normX * 2.0f - 1.0f, -0.82f, 0.82f);
  ma_sound_set_pan(m_plowLoop.get(), pan);
  ma_sound_set_volume(m_plowLoop.get(), struggling ? 0.34f : 0.22f);
  ma_sound_set_pitch(m_plowLoop.get(), struggling ? 1.24f : 0.96f);
}

void AudioManager::TriggerDuck(float strength, float holdSec) {
  m_duckLevel = std::max(m_duckLevel, std::clamp(strength, 0.0f, 1.0f));
  m_duckHold = std::max(m_duckHold, holdSec);
  ApplyMusicGroupGain();
}

void AudioManager::Update(float dt) {
  if (!m_isInitialized || dt <= 0.0f) {
    return;
  }
  if (m_duckHold > 0.0f) {
    m_duckHold -= dt;
  } else if (m_duckLevel > 0.0f) {
    m_duckLevel = std::max(0.0f, m_duckLevel - dt * 2.2f);
    ApplyMusicGroupGain();
  }
}

void AudioManager::SetMasterVolume(float volume) {
  if (!m_isInitialized)
    return;
  m_masterVolume = volume;
  ma_sound_group_set_volume(&m_masterGroup, volume);
}

void AudioManager::SetMusicVolume(float volume) {
  if (!m_isInitialized)
    return;
  m_musicVolume = volume;
  ApplyMusicGroupGain();
}

void AudioManager::SetSfxVolume(float volume) {
  if (!m_isInitialized)
    return;
  m_sfxVolume = volume;
  ma_sound_group_set_volume(&m_sfxGroup, volume);
}

void AudioManager::SetAmbienceVolume(float volume) {
  if (!m_isInitialized)
    return;
  m_ambienceVolume = std::clamp(volume, 0.0f, 1.0f);
  ma_sound_group_set_volume(&m_ambienceGroup, m_ambienceVolume);
}

void AudioManager::SetEnvSfxVolume(float volume) {
  if (!m_isInitialized)
    return;
  m_envSfxVolume = std::clamp(volume, 0.0f, 1.0f);
  ma_sound_group_set_volume(&m_envSfxGroup, m_envSfxVolume);
}
