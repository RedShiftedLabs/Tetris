#include "MainMenuState.h"
#include "GameStateManager.h"
#include "GameplayState.h"
#include "GuideState.h"
#include "HighScoreManager.h"
#include "Icons.h"
#include "Keys.h"
#include "OnlineClient.h"
#include "Paths.h"
#include "RenderUtils.h"
#include "Seasonal/WinterWorld.h"
#include "SettingsState.h"
#include "VersusState.h"
#include <SDL3/SDL_timer.h>
#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>
#include <random>

namespace {
float MenuScale(glm::vec2 screen) { return Theme::Fit(screen, 610, 760); }
float RecordsPanelWidth(glm::vec2 screen, float s) {
  return std::clamp(screen.x / std::max(0.1f, s) - 44.f, 520.f, 700.f);
}
std::string FormatCommaInt(int64_t val) {
  const bool neg = val < 0;
  std::string raw = std::to_string(neg ? -val : val);
  std::string out;
  out.reserve(raw.size() + raw.size() / 3 + 1);
  for (size_t i = 0; i < raw.size(); ++i) {
    if (i > 0 && (raw.size() - i) % 3 == 0) {
      out.push_back(',');
    }
    out.push_back(raw[i]);
  }
  return neg ? ("-" + out) : out;
}
std::string FormatShortDuration(int64_t ms) {
  const int64_t totalSec = std::max<int64_t>(0, ms / 1000);
  const int64_t hours = totalSec / 3600;
  const int64_t mins = (totalSec % 3600) / 60;
  const int64_t secs = totalSec % 60;
  if (hours > 0) {
    return std::to_string(hours) + "h " + std::to_string(mins) + "m";
  }
  if (mins > 0) {
    return std::to_string(mins) + "m " + std::to_string(secs) + "s";
  }
  return std::to_string(secs) + "s";
}
std::string FormatUtcDate(int64_t unixMs) {
  if (unixMs <= 0) {
    return "----";
  }
  using namespace std::chrono;
  const sys_days dp{floor<days>(milliseconds{unixMs})};
  const year_month_day ymd{dp};
  if (!ymd.ok()) {
    return "----";
  }
  auto two = [](unsigned v) {
    return (v < 10 ? "0" : "") + std::to_string(v);
  };
  return std::to_string(int(ymd.year())) + "-" +
         two(unsigned(ymd.month())) + "-" + two(unsigned(ymd.day()));
}
bool HitRect(glm::vec2 p, glm::vec2 center, glm::vec2 size) {
  return std::abs(p.x - center.x) <= size.x * 0.5f &&
         std::abs(p.y - center.y) <= size.y * 0.5f;
}
struct RecordsGeometry {
  float panelW = 680.f;
  glm::vec2 cardCenter{};
  glm::vec2 cardSize{};
  std::array<std::pair<glm::vec2, glm::vec2>, 3> scopeTabRects{};
  std::array<std::pair<glm::vec2, glm::vec2>, 5> modeTabRects{};
  std::array<std::pair<glm::vec2, glm::vec2>, 4> periodTabRects{};
  std::array<std::pair<glm::vec2, glm::vec2>, 3> sprintTargetRects{};
  std::array<std::pair<glm::vec2, glm::vec2>, 10> rowRects{};
  std::array<std::pair<glm::vec2, glm::vec2>, 8> achCardRects{};
  std::pair<glm::vec2, glm::vec2> refreshRect{};
  std::pair<glm::vec2, glm::vec2> prevPageRect{};
  std::pair<glm::vec2, glm::vec2> nextPageRect{};
  std::pair<glm::vec2, glm::vec2> renamePillRect{};
  std::pair<glm::vec2, glm::vec2> playPillRect{};
  std::pair<glm::vec2, glm::vec2> watchPillRect{};
  std::pair<glm::vec2, glm::vec2> raceGhostPillRect{};
};

RecordsGeometry ComputeRecordsGeometry(glm::vec2 screen, float s) {
  RecordsGeometry g;
  g.panelW = RecordsPanelWidth(screen, s);
  auto at = [&](float x, float y) {
    return screen * 0.5f + glm::vec2(x, y) * s;
  };
  g.cardCenter = at(0.f, 14.f);
  g.cardSize = glm::vec2(g.panelW, 380.f) * s;

  const float scopeW = std::min(g.panelW, 420.f);
  constexpr float scopeGap = 8.f;
  const float scopePillW = (scopeW - 2.f * scopeGap) / 3.f;
  for (size_t i = 0; i < 3; ++i) {
    const float cx =
        -scopeW * 0.5f + scopePillW * 0.5f + static_cast<float>(i) * (scopePillW + scopeGap);
    g.scopeTabRects[i] = {at(cx, 304.f), glm::vec2(scopePillW, 26.f) * s};
  }

  const float barW = std::min(g.panelW, 640.f);
  constexpr float gap = 8.f;
  const float pillW = (barW - 4.f * gap) / 5.f;
  for (size_t i = 0; i < 5; ++i) {
    const float cx =
        -barW * 0.5f + pillW * 0.5f + static_cast<float>(i) * (pillW + gap);
    g.modeTabRects[i] = {at(cx, 268.f), glm::vec2(pillW, 32.f) * s};
  }

  const float periodW = std::min(g.panelW, 520.f);
  constexpr float periodGap = 8.f;
  const float periodPillW = (periodW - 3.f * periodGap) / 4.f;
  for (size_t i = 0; i < 4; ++i) {
    const float cx = -periodW * 0.5f + periodPillW * 0.5f +
                     static_cast<float>(i) * (periodPillW + periodGap);
    g.periodTabRects[i] = {at(cx, 231.f), glm::vec2(periodPillW, 24.f) * s};
  }

  for (size_t i = 0; i < 3; ++i) {
    const float cx = -g.panelW * 0.5f + 128.f + static_cast<float>(i) * 48.f;
    g.sprintTargetRects[i] = {at(cx, 182.f), glm::vec2(44.f, 22.f) * s};
  }

  const float cardRight = (g.panelW - 28.f) * 0.5f;
  g.refreshRect = {at(cardRight - 166.f, 182.f), glm::vec2(52.f, 22.f) * s};
  g.prevPageRect = {at(cardRight - 112.f, 182.f), glm::vec2(48.f, 22.f) * s};
  g.nextPageRect = {at(cardRight - 25.f, 182.f), glm::vec2(48.f, 22.f) * s};

  for (size_t i = 0; i < 10; ++i) {
    const float rowY = 124.f - 25.4f * static_cast<float>(i);
    g.rowRects[i] = {at(0.f, rowY),
                     glm::vec2(g.panelW - 24.f, 22.6f) * s};
  }

  const float achCardW = (g.panelW - 42.f) * 0.5f;
  for (size_t i = 0; i < 8; ++i) {
    const int col = static_cast<int>(i % 2);
    const int row = static_cast<int>(i / 2);
    const float cx =
        (col == 0 ? -1.f : 1.f) * (achCardW * 0.5f + 7.f);
    const float cy = 106.f - static_cast<float>(row) * 69.f;
    g.achCardRects[i] = {at(cx, cy), glm::vec2(achCardW, 60.f) * s};
  }

  g.playPillRect = {at(g.panelW * 0.5f - 56.f, -150.f),
                    glm::vec2(88.f, 26.f) * s};
  g.renamePillRect = {at(g.panelW * 0.5f - 156.f, -150.f),
                      glm::vec2(96.f, 26.f) * s};
  g.raceGhostPillRect = {at(g.panelW * 0.5f - 152.f, -150.f),
                         glm::vec2(92.f, 26.f) * s};
  g.watchPillRect = {at(g.panelW * 0.5f - 244.f, -150.f),
                     glm::vec2(76.f, 26.f) * s};
  return g;
}

constexpr std::array descriptions{
    "Clear lines as the speed increases",
    "Clear a target line count as fast as possible",
    "Score as much as you can in two minutes",
    "No gravity or lock timer. Hard drop to place.",
    "A shared sequence that changes at midnight UTC",
    "Battle or race an AI opponent across six skill tiers",
    "Battle or race on one keyboard or two controllers",
    "Host or join over LAN discovery or IPv4:port",
    "Return to the main menu"};
constexpr std::array kSprintTargets{20, 40, 100};

struct OnlinePillView {
  std::string label;
  const char *icon = ICON_FA_USER;
  glm::vec4 accent = Theme::Edge;
  bool active = false;
};

std::string RunSlotKey(GameMode mode) {
  switch (mode) {
  case GameMode::Marathon:
    return "run-marathon";
  case GameMode::Sprint:
    return "run-sprint";
  case GameMode::Ultra:
    return "run-ultra";
  case GameMode::Zen:
    return "run-zen";
  case GameMode::Daily:
    return "run-daily";
  default:
    return {};
  }
}

std::optional<Online::SyncConflict>
FindSlotConflict(const Application *app, GameMode mode) {
  const Online::OnlineClient *online = app ? app->Online() : nullptr;
  if (!online) {
    return std::nullopt;
  }
  const std::string key = RunSlotKey(mode);
  if (key.empty()) {
    return std::nullopt;
  }
  for (const auto &c : online->PendingConflicts()) {
    if (c.slotKey == key) {
      return c;
    }
  }
  return std::nullopt;
}

std::string FormatConflictSummary(const Online::SyncCheckpointSummary &s) {
  if (s.mode == GameMode::Sprint) {
    std::string out = FormatTime(s.elapsedMs) + " · " +
                      std::to_string(s.lines) + "L · Lv" +
                      std::to_string(s.level);
    if (s.score > 0) {
      out += " · " + FormatCommaInt(s.score) + " pts";
    }
    return out;
  }
  return FormatCommaInt(s.score) + " pts · " + std::to_string(s.lines) +
         "L · Lv" + std::to_string(s.level) + " · " + FormatTime(s.elapsedMs);
}

OnlinePillView BuildOnlinePillView(const Application *app) {
  OnlinePillView view;
  const Online::OnlineClient *online = app ? app->Online() : nullptr;
  if (!online || !online->IsConfigured()) {
    view.label = "Offline";
    view.icon = ICON_FA_USER;
    view.accent = Theme::Edge;
    view.active = false;
    return view;
  }

  const auto status = online->Status();
  const auto sync = online->SyncStatus();
  const auto conflicts = online->PendingConflicts();

  if (status == Online::OnlineStatus::Connecting) {
    view.label = "Connecting...";
    view.icon = ICON_FA_WIFI;
    view.accent = Theme::Blue;
    view.active = true;
    return view;
  }
  if (status == Online::OnlineStatus::Syncing || sync.syncing ||
      sync.phase == Online::SyncPhase::Syncing) {
    view.label = "Syncing...";
    view.icon = ICON_FA_WIFI;
    view.accent = Theme::Blue;
    view.active = true;
    return view;
  }
  if (!conflicts.empty() || sync.conflictCount > 0 ||
      sync.phase == Online::SyncPhase::Conflict) {
    view.label = "Conflict!";
    view.icon = ICON_FA_BELL;
    view.accent = Theme::HolidayGold;
    view.active = true;
    return view;
  }
  if (status == Online::OnlineStatus::QuotaShed ||
      sync.phase == Online::SyncPhase::QuotaShed) {
    view.label = "Quota limit";
    view.icon = ICON_FA_WIFI;
    view.accent = Theme::HolidayGold;
    view.active = true;
    return view;
  }
  if (status == Online::OnlineStatus::Error ||
      sync.phase == Online::SyncPhase::Error) {
    view.label = "Online error";
    view.icon = ICON_FA_WIFI;
    view.accent = Theme::Cherry;
    view.active = true;
    return view;
  }
  if (online->IsAuthenticated()) {
    const auto user = online->CurrentUser();
    view.label = user ? ("@" + user->handle) : std::string("Online");
    view.icon = ICON_FA_USER;
    view.accent = Theme::Lime;
    view.active = true;
    return view;
  }

  view.label = "Offline · Sign in";
  view.icon = ICON_FA_USER;
  view.accent = Theme::Blue;
  view.active = false;
  return view;
}

std::pair<glm::vec2, glm::vec2>
ComputeOnlineStatusPillRect(const Application *app, glm::vec2 screen,
                            float s) {
  const auto view = BuildOnlinePillView(app);
  const float textH = 12.f * s;
  float textPx = 68.f * s;
  if (app && app->GetTextRenderer()) {
    const float capH =
        std::max(1.f, app->GetTextRenderer()->MeasureText("Default", "H", 1.f).y);
    const float fontScale = textH / capH;
    textPx =
        app->GetTextRenderer()->MeasureText("Default", view.label, fontScale).x;
  }
  const float pillW = std::clamp(textPx + 48.f * s, 118.f * s, 218.f * s);
  const float pillH = 30.f * s;
  const float marginX = 20.f * s;
  const float marginY = 18.f * s;
  const glm::vec2 center{screen.x - marginX - pillW * 0.5f,
                         screen.y - marginY - pillH * 0.5f};
  return {center, glm::vec2(pillW, pillH)};
}
} // namespace

MainMenuState::~MainMenuState() {
  if (m_alive) {
    *m_alive = false;
  }
}

void MainMenuState::OnEnter(Application *app) {
  m_app = app;
  if (!m_alive) {
    m_alive = std::make_shared<bool>(true);
  } else {
    *m_alive = true;
  }
  m_observedSyncApplyEpoch = app->SyncApplyEpoch();
  m_resolvingConflict = false;
  m_conflictNotice.clear();
  m_runs = app->runs.List(app->GetAudioManager());
  m_pageAnim = Theme::ReducedMotion ? 1.f : 0.f;
  app->GetAudioManager()->Play(app->MenuMusicTrack(), true, true);
  Layout();
}

void MainMenuState::OnExit() {
  ++m_dailyFetchToken;
  ++m_onlineQueryToken;
  ++m_replayDownloadToken;
  if (m_alive) {
    *m_alive = false;
  }
  if (m_editingSeed || m_editingRecordName) {
    m_editingSeed = false;
    m_editingRecordName = false;
    if (m_app && m_app->GetWindow()) {
      SDL_StopTextInput(m_app->GetWindow());
    }
  }
}

void MainMenuState::RefreshSetupReplays() {
  const auto dir = Paths::HighScores().parent_path();
  m_bestReplay = ReplayData::Load(
      ReplayData::BestPath(dir, m_soloConfig.mode, m_soloConfig.targetLines));
  m_lastReplay = ReplayData::Load(ReplayData::LastPath(dir));
  if (m_lastReplay && m_lastReplay->mode != m_soloConfig.mode) {
    m_lastReplay.reset();
  }
}

void MainMenuState::Open(Page page, SFX_ID cue, int selected) {
  m_app->GetAudioManager()->Play(cue);
  m_page = page;
  m_selected = selected;
  m_pageAnim = Theme::ReducedMotion ? 1.f : 0.f;
  m_recordAnim = Theme::ReducedMotion ? 1.f : 0.f;
  m_selectedRecordRow = 0;
  m_hoveredRecordRow = -1;
  m_hoveredAchCard = -1;
  m_onlinePillHovered = false;
  if (m_editingSeed || m_editingRecordName) {
    m_editingSeed = false;
    m_editingRecordName = false;
    SDL_StopTextInput(m_app->GetWindow());
  }
  if (page == Page::SoloSetup) {
    RefreshSetupReplays();
    if (m_soloConfig.mode == GameMode::Daily) {
      StartDailySeedFetch(m_soloConfig.dailyDate ? m_soloConfig.dailyDate
                                                 : DailySeed());
    } else {
      ++m_dailyFetchToken;
      m_dailySeedStatus = DailySeedStatus::None;
    }
  } else if (page == Page::Records) {
    m_replayDownloadBusy = false;
    m_replayDownloadStatus.clear();
    m_replayDownloadError.clear();
    ++m_replayDownloadToken;
    const auto dir = Paths::HighScores().parent_path();
    const auto mode = static_cast<GameMode>(m_record);
    m_bestReplay = ReplayData::Load(
        ReplayData::BestPath(dir, mode, m_recordSprintTarget));
    if (m_recordScope != RecordScope::Local) {
      RefreshOnlineRecords(false);
    }
  }
  Layout();
}

bool MainMenuState::Back() {
  if (m_editingSeed) {
    m_editingSeed = false;
    SDL_StopTextInput(m_app->GetWindow());
    Layout();
    return true;
  }
  if (m_editingRecordName) {
    m_editingRecordName = false;
    SDL_StopTextInput(m_app->GetWindow());
    m_app->GetAudioManager()->Play(SFX_ID::MenuBack);
    return true;
  }
  if (m_page == Page::Home)
    return false;
  if (m_page == Page::Replace)
    Open(Page::Saved, SFX_ID::MenuBack, 1);
  else if (m_page == Page::SoloSetup)
    Open(Page::Play, SFX_ID::MenuBack, int(m_soloConfig.mode));
  else if (m_page == Page::Saved) {
    if (m_fromPlay)
      Open(Page::Play, SFX_ID::MenuBack, int(m_runs[m_slot]->Mode()));
    else
      Open(Page::Home, SFX_ID::MenuBack);
  } else if (m_page == Page::Stats || m_page == Page::Achievements)
    Open(Page::Records, SFX_ID::MenuBack, 2);
  else {
    const int offset = int(!m_runs.empty()) + (m_page == Page::Play ? 0 : 1);
    Open(Page::Home, SFX_ID::MenuBack, offset);
  }
  return true;
}

void MainMenuState::SwitchRun(int direction) {
  int count = int(m_runs.size());
  if (count < 2)
    return;
  m_slot = (m_slot + count + direction) % count;
  m_conflictNotice.clear();
  m_app->GetAudioManager()->Play(SFX_ID::MenuTab);
  if (m_page == Page::Saved) {
    Layout();
  }
}

void MainMenuState::StartDailySeedFetch(uint32_t targetDate) {
  const uint32_t date = (targetDate == 0) ? DailySeed() : targetDate;
  m_soloConfig.dailyDate = date;
  m_soloConfig.seed = date;
  m_soloConfig.dailyServerVerified = false;
  ++m_dailyFetchToken;

  auto *online = m_app ? m_app->Online() : nullptr;
  if (!online || !online->IsConfigured()) {
    m_dailySeedStatus = DailySeedStatus::Fallback;
    return;
  }

  m_dailySeedStatus = DailySeedStatus::Loading;
  const uint64_t token = m_dailyFetchToken;
  auto cb = [this, alive = m_alive, token, expectedDate = date](
                Online::DailyChallengeInfo info, Online::OnlineNotice) {
    if (!*alive || token != m_dailyFetchToken) {
      return;
    }
    if (m_soloConfig.mode != GameMode::Daily ||
        m_soloConfig.dailyDate != expectedDate) {
      return;
    }
    m_dailyInfo = info;
    m_soloConfig.seed = info.seed;
    m_soloConfig.dailyServerVerified =
        (!info.isFallback && expectedDate == DailySeed());
    m_dailySeedStatus = info.isFallback ? DailySeedStatus::Fallback
                                        : DailySeedStatus::Verified;
    Layout();
  };

  if (date == DailySeed()) {
    online->Leaderboards().FetchDailyToday(std::move(cb));
  } else {
    online->Leaderboards().FetchDailySeed(date, std::move(cb));
  }
}

void MainMenuState::SelectRecordMode(int modeIndex) {
  const int target = ((modeIndex % 5) + 5) % 5;
  if (target == m_record && m_page == Page::Records) {
    return;
  }
  if (m_editingRecordName) {
    m_editingRecordName = false;
    SDL_StopTextInput(m_app->GetWindow());
  }
  m_record = target;
  m_recordOffset = 0;
  m_selectedRecordRow = 0;
  m_hoveredRecordRow = -1;
  m_onlineRecordsPage.reset();
  m_onlineRecordsNotice.reset();
  m_replayDownloadBusy = false;
  m_replayDownloadStatus.clear();
  m_replayDownloadError.clear();
  ++m_replayDownloadToken;
  m_recordAnim = Theme::ReducedMotion ? 1.f : 0.f;
  m_app->GetAudioManager()->Play(SFX_ID::MenuTab);
  const auto dir = Paths::HighScores().parent_path();
  m_bestReplay = ReplayData::Load(
      ReplayData::BestPath(dir, GameMode(m_record), m_recordSprintTarget));
  if (m_recordScope != RecordScope::Local) {
    RefreshOnlineRecords(false);
  }
  Layout();
}

void MainMenuState::SelectSprintTarget(int targetLines) {
  if (m_recordSprintTarget == targetLines) {
    return;
  }
  if (m_editingRecordName) {
    m_editingRecordName = false;
    SDL_StopTextInput(m_app->GetWindow());
  }
  m_recordSprintTarget = targetLines;
  m_recordOffset = 0;
  m_selectedRecordRow = 0;
  m_hoveredRecordRow = -1;
  m_onlineRecordsPage.reset();
  m_onlineRecordsNotice.reset();
  m_replayDownloadBusy = false;
  m_replayDownloadStatus.clear();
  m_replayDownloadError.clear();
  ++m_replayDownloadToken;
  m_recordAnim = Theme::ReducedMotion ? 1.f : 0.f;
  m_app->GetAudioManager()->Play(SFX_ID::MenuClick);
  const auto dir = Paths::HighScores().parent_path();
  m_bestReplay = ReplayData::Load(
      ReplayData::BestPath(dir, GameMode::Sprint, m_recordSprintTarget));
  if (m_recordScope != RecordScope::Local &&
      GameMode(m_record) == GameMode::Sprint) {
    RefreshOnlineRecords(false);
  }
  Layout();
}

void MainMenuState::SelectRecordScope(RecordScope scope) {
  if (m_recordScope == scope) {
    return;
  }
  if (m_editingRecordName) {
    m_editingRecordName = false;
    SDL_StopTextInput(m_app->GetWindow());
  }
  m_recordScope = scope;
  m_recordOffset = 0;
  m_selectedRecordRow = 0;
  m_hoveredRecordRow = -1;
  m_onlineRecordsPage.reset();
  m_onlineRecordsNotice.reset();
  m_replayDownloadBusy = false;
  m_replayDownloadStatus.clear();
  m_replayDownloadError.clear();
  ++m_replayDownloadToken;
  m_recordAnim = Theme::ReducedMotion ? 1.f : 0.f;
  m_app->GetAudioManager()->Play(SFX_ID::MenuTab);
  if (m_recordScope != RecordScope::Local) {
    RefreshOnlineRecords(false);
  }
  Layout();
}

void MainMenuState::SelectRecordPeriod(Online::LeaderboardPeriod period) {
  if (m_recordPeriod == period) {
    return;
  }
  m_recordPeriod = period;
  m_recordOffset = 0;
  m_selectedRecordRow = 0;
  m_hoveredRecordRow = -1;
  m_onlineRecordsPage.reset();
  m_onlineRecordsNotice.reset();
  m_replayDownloadBusy = false;
  m_replayDownloadStatus.clear();
  m_replayDownloadError.clear();
  ++m_replayDownloadToken;
  m_recordAnim = Theme::ReducedMotion ? 1.f : 0.f;
  m_app->GetAudioManager()->Play(SFX_ID::MenuClick);
  if (m_recordScope != RecordScope::Local) {
    RefreshOnlineRecords(false);
  }
}

void MainMenuState::RefreshOnlineRecords(bool bypassCache) {
  ++m_onlineQueryToken;
  m_onlineRecordsLoading = false;
  m_onlineRecordsNotice.reset();
  const auto mode = GameMode(m_record);
  if (m_recordScope == RecordScope::Local || mode == GameMode::Zen) {
    return;
  }
  auto *online = m_app ? m_app->Online() : nullptr;
  if (!online || !online->IsConfigured()) {
    return;
  }
  if (m_recordScope == RecordScope::Friends && !online->IsAuthenticated()) {
    return;
  }

  if (mode == GameMode::Daily && !m_dailyInfo) {
    const uint32_t today = DailySeed();
    online->Leaderboards().FetchDailyToday(
        [this, alive = m_alive, today](Online::DailyChallengeInfo info,
                                       Online::OnlineNotice) {
          if (!*alive) {
            return;
          }
          if (info.yyyymmdd == today && !info.isFallback) {
            m_dailyInfo = std::move(info);
          }
        });
  }

  Online::LeaderboardQuery q;
  q.scope = (m_recordScope == RecordScope::Friends)
                ? Online::LeaderboardScope::Friends
                : Online::LeaderboardScope::Global;
  q.period = m_recordPeriod;
  q.mode = mode;
  q.subKey = (mode == GameMode::Sprint)
                 ? static_cast<uint32_t>(m_recordSprintTarget)
                 : 0u;
  q.limit = kOnlineRecordsPageSize;
  q.offset = std::max(0, m_recordOffset);

  m_onlineRecordsLoading = true;
  const uint64_t token = m_onlineQueryToken;
  online->Leaderboards().Query(
      q,
      [this, alive = m_alive, token](bool ok, Online::LeaderboardPage page,
                                     Online::OnlineNotice notice) {
        if (!*alive || token != m_onlineQueryToken) {
          return;
        }
        m_onlineRecordsLoading = false;
        if (ok) {
          m_onlineRecordsPage = std::move(page);
          m_onlineRecordsNotice.reset();
          if (m_onlineRecordsPage->entries.empty()) {
            m_selectedRecordRow = 0;
          } else {
            m_selectedRecordRow = std::clamp(
                m_selectedRecordRow, 0,
                static_cast<int>(m_onlineRecordsPage->entries.size()) - 1);
          }
          m_hoveredRecordRow = -1;
          m_recordAnim = Theme::ReducedMotion ? 1.f : 0.f;
        } else {
          m_onlineRecordsNotice = std::move(notice);
        }
      },
      bypassCache);
}

void MainMenuState::ChangeOnlineRecordsPage(int delta) {
  if (m_recordScope == RecordScope::Local || m_onlineRecordsLoading) {
    return;
  }
  int nextOffset = m_recordOffset + delta * kOnlineRecordsPageSize;
  if (delta < 0) {
    if (m_recordOffset <= 0) {
      return;
    }
    nextOffset = std::max(0, nextOffset);
  } else if (delta > 0) {
    if (!m_onlineRecordsPage ||
        m_recordOffset + kOnlineRecordsPageSize >=
            m_onlineRecordsPage->totalCount) {
      return;
    }
  } else {
    return;
  }
  m_recordOffset = nextOffset;
  m_selectedRecordRow = 0;
  m_hoveredRecordRow = -1;
  m_replayDownloadBusy = false;
  m_replayDownloadStatus.clear();
  m_replayDownloadError.clear();
  ++m_replayDownloadToken;
  m_app->GetAudioManager()->Play(SFX_ID::MenuClick);
  RefreshOnlineRecords(false);
}

void MainMenuState::DownloadAndLaunchRecordReplay(bool asGhost) {
  if (!m_app || m_recordScope == RecordScope::Local || m_replayDownloadBusy ||
      !m_onlineRecordsPage || m_onlineRecordsPage->entries.empty()) {
    return;
  }
  auto *online = m_app->Online();
  if (!online || !online->IsConfigured()) {
    return;
  }
  const size_t sel = std::min(
      static_cast<size_t>(std::max(0, m_selectedRecordRow)),
      m_onlineRecordsPage->entries.size() - 1);
  const auto entry = m_onlineRecordsPage->entries[sel];
  if (entry.replayId.empty()) {
    m_replayDownloadError = "Replay unavailable for this entry";
    m_app->GetAudioManager()->Play(SFX_ID::Error);
    return;
  }

  m_replayDownloadBusy = true;
  m_replayDownloadError.clear();
  m_replayDownloadStatus = "Downloading replay...";
  const uint64_t token = ++m_replayDownloadToken;
  m_app->GetAudioManager()->Play(SFX_ID::MenuClick);

  online->Replays().FetchReplay(
      entry.replayId, entry.replaySha256,
      [this, alive = m_alive, token, entry, asGhost](
          bool ok, std::optional<ReplayData> replay, bool,
          Online::OnlineNotice notice) {
        if (!*alive || token != m_replayDownloadToken) {
          return;
        }
        m_replayDownloadBusy = false;
        m_replayDownloadStatus.clear();
        if (!ok || !replay || replay->Empty()) {
          m_replayDownloadError =
              notice.IsQuotaShed()
                  ? "Quota limit reached — try again later"
                  : (notice.message.empty() ? "Replay download failed"
                                            : notice.message);
          m_app->GetAudioManager()->Play(SFX_ID::Error);
          return;
        }
        m_app->GetAudioManager()->Play(SFX_ID::MenuSelect);
        if (!asGhost) {
          m_app->GetStateManager()->ChangeState(
              std::make_unique<GameplayState>(std::move(*replay)));
          return;
        }
        std::string ghostLabel =
            !entry.handle.empty()
                ? ("@" + entry.handle)
                : (!entry.playerName.empty() ? entry.playerName : "GHOST");
        if (ghostLabel.size() > 16) {
          ghostLabel.resize(16);
        }
        uint32_t dailyDate = 0;
        bool dailyServerVerified = false;
        if (replay->mode == GameMode::Daily) {
          const uint32_t today = DailySeed();
          dailyDate = today;
          if (m_dailyInfo && !m_dailyInfo->isFallback &&
              m_dailyInfo->yyyymmdd == today &&
              m_dailyInfo->seed == replay->seed) {
            dailyServerVerified = true;
          }
        }
        RunConfig cfg(replay->mode, replay->startLevel, replay->targetLines,
                      replay->seed, true, dailyDate, dailyServerVerified,
                      std::make_shared<const ReplayData>(std::move(*replay)),
                      std::move(ghostLabel));
        m_app->GetStateManager()->ChangeState(
            std::make_unique<GameplayState>(std::move(cfg)));
      });
}

void MainMenuState::BeginRenameRecord() {
  if (m_page != Page::Records || !m_app) {
    return;
  }
  const auto mode = GameMode(m_record);
  const auto &scores =
      m_app->GetHighScoreManager(mode, 0, m_recordSprintTarget)->GetScores();
  if (scores.empty()) {
    return;
  }
  const size_t sel = std::min(static_cast<size_t>(std::max(0, m_selectedRecordRow)),
                              scores.size() - 1);
  m_selectedRecordRow = static_cast<int>(sel);
  m_recordNameDraft = scores[sel].name;
  m_editingRecordName = true;
  SDL_StartTextInput(m_app->GetWindow());
  m_app->GetAudioManager()->Play(SFX_ID::MenuClick);
}

void MainMenuState::CommitRenameRecord() {
  if (!m_editingRecordName || !m_app) {
    return;
  }
  const auto mode = GameMode(m_record);
  auto *mgr = m_app->GetHighScoreManager(mode, 0, m_recordSprintTarget);
  const auto &scores = mgr->GetScores();
  if (!scores.empty()) {
    const int pos = std::clamp(m_selectedRecordRow + 1, 1,
                               static_cast<int>(scores.size()));
    const std::string clean = HighScoreManager::SanitizeTag(m_recordNameDraft);
    if (mgr->RenameEntry(pos, clean)) {
      mgr->Save();
      if (m_app->Online()) {
        m_app->Online()->Sync().NotifyRecordsChanged(false, false);
      }
    }
  }
  m_editingRecordName = false;
  SDL_StopTextInput(m_app->GetWindow());
  m_app->GetAudioManager()->Play(SFX_ID::MenuSelect);
}

void MainMenuState::LaunchRecordMode() {
  if (!m_app) {
    return;
  }
  const auto mode = GameMode(m_record);
  m_app->GetAudioManager()->Play(SFX_ID::MenuSelect);
  m_soloConfig = {mode, 1, m_recordSprintTarget,
                  mode == GameMode::Daily
                      ? std::optional<uint32_t>{DailySeed()}
                      : std::nullopt,
                  true,
                  mode == GameMode::Daily ? DailySeed() : 0u};
  Open(Page::SoloSetup);
}

void MainMenuState::SwitchRecord(int direction) {
  SelectRecordMode(m_record + direction);
}

void MainMenuState::SwitchAchievementPage(int direction) {
  constexpr int perPage = 8;
  constexpr int totalPages =
      static_cast<int>((kAchievementCount + perPage - 1) / perPage);
  m_achPage = (m_achPage + direction + totalPages) % totalPages;
  m_hoveredAchCard = -1;
  m_recordAnim = Theme::ReducedMotion ? 1.f : 0.f;
  m_app->GetAudioManager()->Play(SFX_ID::MenuTab);
  Layout();
}

void MainMenuState::AdjustSoloSetup(int row, int dir) {
  if (row == 1) {
    if (m_soloConfig.mode == GameMode::Marathon ||
        m_soloConfig.mode == GameMode::Ultra) {
      int next = m_soloConfig.startLevel + dir;
      if (next > 20)
        next = 1;
      if (next < 1)
        next = 20;
      m_soloConfig.startLevel = next;
      m_app->GetAudioManager()->Play(SFX_ID::MenuClick);
    } else if (m_soloConfig.mode == GameMode::Sprint) {
      auto it = std::find(kSprintTargets.begin(), kSprintTargets.end(),
                          m_soloConfig.targetLines);
      int idx = it == kSprintTargets.end()
                    ? 1
                    : static_cast<int>(it - kSprintTargets.begin());
      idx = (idx + dir + int(kSprintTargets.size())) % int(kSprintTargets.size());
      m_soloConfig.targetLines = kSprintTargets[idx];
      RefreshSetupReplays();
      m_app->GetAudioManager()->Play(SFX_ID::MenuClick);
    } else if (m_soloConfig.mode == GameMode::Daily) {
      const uint32_t current =
          m_soloConfig.dailyDate ? m_soloConfig.dailyDate : DailySeed();
      const uint32_t nextDate = ShiftDailySeed(current, dir);
      StartDailySeedFetch(nextDate);
      m_app->GetAudioManager()->Play(SFX_ID::MenuClick);
    }
  } else if (row == 2 && m_soloConfig.mode == GameMode::Sprint) {
    m_soloConfig.ghostRacer = !m_soloConfig.ghostRacer;
    m_app->GetAudioManager()->Play(SFX_ID::MenuClick);
  } else {
    // Toggle Random vs custom entered seed
    if (m_editingSeed) {
      m_editingSeed = false;
      SDL_StopTextInput(m_app->GetWindow());
      m_soloConfig.seed =
          m_seedInput.empty()
              ? std::nullopt
              : std::optional<uint32_t>{static_cast<uint32_t>(std::min<unsigned long long>(
                    std::stoull(m_seedInput), UINT32_MAX))};
    } else {
      m_editingSeed = true;
      m_seedInput =
          m_soloConfig.seed ? std::to_string(*m_soloConfig.seed) : "";
      SDL_StartTextInput(m_app->GetWindow());
    }
    m_app->GetAudioManager()->Play(SFX_ID::MenuClick);
  }
  Layout();
}

void MainMenuState::TextInput(const char *text) {
  if (m_page == Page::SoloSetup && m_editingSeed) {
    for (; *text && m_seedInput.size() < 9; ++text) {
      if (*text >= '0' && *text <= '9') {
        m_seedInput.push_back(*text);
      }
    }
    Layout();
    return;
  }
  if (m_page == Page::Records && m_editingRecordName) {
    HighScoreManager::AppendTagInput(m_recordNameDraft, text);
  }
}

void MainMenuState::HandleInput(Application *app) {
  auto *input = app->GetInputManager();
  if (m_page == Page::SoloSetup && m_editingSeed) {
    if (input->IsKeyJustPressed(SDL_SCANCODE_BACKSPACE) &&
        !m_seedInput.empty()) {
      m_seedInput.pop_back();
      Layout();
      return;
    }
    if (input->IsKeyJustPressed(SDL_SCANCODE_V) &&
        (SDL_GetModState() & (SDL_KMOD_CTRL | SDL_KMOD_GUI))) {
      if (auto *clipboard = SDL_GetClipboardText()) {
        TextInput(clipboard);
        SDL_free(clipboard);
      }
    }
    if (input->IsKeyJustPressed(SDL_SCANCODE_RETURN)) {
      m_soloConfig.seed =
          m_seedInput.empty()
              ? std::nullopt
              : std::optional<uint32_t>{static_cast<uint32_t>(std::min<unsigned long long>(
                    std::stoull(m_seedInput), UINT32_MAX))};
      m_editingSeed = false;
      SDL_StopTextInput(m_app->GetWindow());
      app->GetAudioManager()->Play(SFX_ID::MenuSelect);
      Layout();
      return;
    }
  }
  if (m_page == Page::Records && m_editingRecordName) {
    if (input->IsKeyJustPressed(SDL_SCANCODE_BACKSPACE) &&
        !m_recordNameDraft.empty()) {
      m_recordNameDraft.pop_back();
      return;
    }
    if (input->IsKeyJustPressed(SDL_SCANCODE_V) &&
        (SDL_GetModState() & (SDL_KMOD_CTRL | SDL_KMOD_GUI))) {
      if (auto *clipboard = SDL_GetClipboardText()) {
        TextInput(clipboard);
        SDL_free(clipboard);
      }
      return;
    }
    if (input->IsKeyJustPressed(SDL_SCANCODE_RETURN)) {
      CommitRenameRecord();
      return;
    }
    if (input->IsKeyJustPressed(SDL_SCANCODE_ESCAPE)) {
      m_editingRecordName = false;
      SDL_StopTextInput(app->GetWindow());
      app->GetAudioManager()->Play(SFX_ID::MenuBack);
      return;
    }
    return;
  }
  if (input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_EAST)) {
    if (!Back())
      app->ToggleExitPrompt();
    return;
  }
  if (m_page == Page::Home) {
    const glm::vec2 win = app->GetWindowDimensions();
    const glm::vec2 fb = app->GetFramebufferDimensions();
    const float s = MenuScale(fb);
    const glm::vec2 mouse = input->GetMousePositionInFramebuffer(win, fb);
    const auto pillRect = ComputeOnlineStatusPillRect(app, fb, s);
    if (input->MouseMoved() ||
        input->IsMouseButtonJustPressed(MouseButtons::LEFT)) {
      m_onlinePillHovered = HitRect(mouse, pillRect.first, pillRect.second);
    }
    if (input->IsMouseButtonJustPressed(MouseButtons::LEFT) &&
        HitRect(mouse, pillRect.first, pillRect.second)) {
      app->GetAudioManager()->Play(SFX_ID::MenuSelect);
      app->GetStateManager()->PushState(SettingsState::OpenAccount());
      return;
    }
  }
  if (m_page == Page::Records || m_page == Page::Achievements) {
    const glm::vec2 win = app->GetWindowDimensions();
    const glm::vec2 fb = app->GetFramebufferDimensions();
    const float s = MenuScale(fb);
    const glm::vec2 mouse = input->GetMousePositionInFramebuffer(win, fb);
    const auto geo = ComputeRecordsGeometry(fb, s);
    const bool clicked = input->IsMouseButtonJustPressed(MouseButtons::LEFT);
    const bool moved = input->MouseMoved();

    if (m_page == Page::Records) {
      const auto mode = GameMode(m_record);
      const bool isLocal = (m_recordScope == RecordScope::Local);
      const auto &scores =
          app->GetHighScoreManager(mode, 0, m_recordSprintTarget)->GetScores();
      const size_t onlineCount =
          (!isLocal && mode != GameMode::Zen && m_onlineRecordsPage)
              ? std::min<size_t>(m_onlineRecordsPage->entries.size(), 10)
              : 0;
      const size_t rowCount =
          isLocal ? std::min<size_t>(scores.size(), 10) : onlineCount;

      if (moved || clicked) {
        m_hoveredRecordRow = -1;
        for (size_t i = 0; i < rowCount; ++i) {
          if (HitRect(mouse, geo.rowRects[i].first, geo.rowRects[i].second)) {
            m_hoveredRecordRow = static_cast<int>(i);
            break;
          }
        }
      }
      if (clicked) {
        constexpr std::array scopes{RecordScope::Local, RecordScope::Global,
                                    RecordScope::Friends};
        for (size_t i = 0; i < scopes.size(); ++i) {
          if (HitRect(mouse, geo.scopeTabRects[i].first,
                      geo.scopeTabRects[i].second)) {
            SelectRecordScope(scopes[i]);
            return;
          }
        }
        for (size_t i = 0; i < 5; ++i) {
          if (HitRect(mouse, geo.modeTabRects[i].first,
                      geo.modeTabRects[i].second)) {
            SelectRecordMode(static_cast<int>(i));
            return;
          }
        }
        if (!isLocal) {
          constexpr std::array periods{
              Online::LeaderboardPeriod::AllTime,
              Online::LeaderboardPeriod::Seasonal,
              Online::LeaderboardPeriod::Weekly,
              Online::LeaderboardPeriod::Daily};
          for (size_t i = 0; i < periods.size(); ++i) {
            if (HitRect(mouse, geo.periodTabRects[i].first,
                        geo.periodTabRects[i].second)) {
              SelectRecordPeriod(periods[i]);
              return;
            }
          }
        }
        if (mode == GameMode::Sprint) {
          for (size_t i = 0; i < kSprintTargets.size(); ++i) {
            if (HitRect(mouse, geo.sprintTargetRects[i].first,
                        geo.sprintTargetRects[i].second)) {
              SelectSprintTarget(kSprintTargets[i]);
              return;
            }
          }
        }
        if (!isLocal && mode != GameMode::Zen) {
          if (HitRect(mouse, geo.refreshRect.first, geo.refreshRect.second)) {
            app->GetAudioManager()->Play(SFX_ID::MenuClick);
            RefreshOnlineRecords(true);
            return;
          }
          if (HitRect(mouse, geo.prevPageRect.first,
                      geo.prevPageRect.second)) {
            ChangeOnlineRecordsPage(-1);
            return;
          }
          if (HitRect(mouse, geo.nextPageRect.first,
                      geo.nextPageRect.second)) {
            ChangeOnlineRecordsPage(1);
            return;
          }
        }
        if (HitRect(mouse, geo.playPillRect.first, geo.playPillRect.second)) {
          LaunchRecordMode();
          return;
        }
        if (isLocal) {
          if (!scores.empty() &&
              HitRect(mouse, geo.renamePillRect.first,
                      geo.renamePillRect.second)) {
            BeginRenameRecord();
            return;
          }
          for (size_t i = 0; i < rowCount; ++i) {
            if (HitRect(mouse, geo.rowRects[i].first, geo.rowRects[i].second)) {
              const int idx = static_cast<int>(i);
              if (m_selectedRecordRow == idx &&
                  mouse.x >=
                      geo.rowRects[i].first.x + geo.rowRects[i].second.x * 0.14f &&
                  mouse.x <=
                      geo.rowRects[i].first.x + geo.rowRects[i].second.x * 0.36f) {
                BeginRenameRecord();
              } else {
                m_selectedRecordRow = idx;
                app->GetAudioManager()->Play(SFX_ID::MenuClick);
              }
              return;
            }
          }
        } else if (onlineCount > 0) {
          const size_t sel = std::min(
              static_cast<size_t>(std::max(0, m_selectedRecordRow)),
              onlineCount - 1);
          const bool hasReplay =
              !m_onlineRecordsPage->entries[sel].replayId.empty();
          if (hasReplay &&
              HitRect(mouse, geo.watchPillRect.first,
                      geo.watchPillRect.second)) {
            DownloadAndLaunchRecordReplay(false);
            return;
          }
          if (hasReplay &&
              HitRect(mouse, geo.raceGhostPillRect.first,
                      geo.raceGhostPillRect.second)) {
            DownloadAndLaunchRecordReplay(true);
            return;
          }
          for (size_t i = 0; i < onlineCount; ++i) {
            if (HitRect(mouse, geo.rowRects[i].first, geo.rowRects[i].second)) {
              m_selectedRecordRow = static_cast<int>(i);
              m_replayDownloadError.clear();
              app->GetAudioManager()->Play(SFX_ID::MenuClick);
              return;
            }
          }
        }
      }
      if (input->IsKeyJustPressed(SDL_SCANCODE_TAB)) {
        const int nextScope = (static_cast<int>(m_recordScope) + 1) % 3;
        SelectRecordScope(static_cast<RecordScope>(nextScope));
        return;
      }
      if (isLocal &&
          (input->IsKeyJustPressed(SDL_SCANCODE_E) ||
           input->IsKeyJustPressed(SDL_SCANCODE_F2)) &&
          !scores.empty()) {
        BeginRenameRecord();
        return;
      }
      if (!isLocal && mode != GameMode::Zen) {
        if (input->IsKeyJustPressed(SDL_SCANCODE_LEFTBRACKET) ||
            input->IsKeyJustPressed(SDL_SCANCODE_PAGEUP)) {
          ChangeOnlineRecordsPage(-1);
          return;
        }
        if (input->IsKeyJustPressed(SDL_SCANCODE_RIGHTBRACKET) ||
            input->IsKeyJustPressed(SDL_SCANCODE_PAGEDOWN)) {
          ChangeOnlineRecordsPage(1);
          return;
        }
        if (input->IsKeyJustPressed(SDL_SCANCODE_R)) {
          app->GetAudioManager()->Play(SFX_ID::MenuClick);
          RefreshOnlineRecords(true);
          return;
        }
        if (input->IsKeyJustPressed(SDL_SCANCODE_W) && onlineCount > 0) {
          DownloadAndLaunchRecordReplay(false);
          return;
        }
        if (input->IsKeyJustPressed(SDL_SCANCODE_G) && onlineCount > 0) {
          DownloadAndLaunchRecordReplay(true);
          return;
        }
      }
    } else if (m_page == Page::Achievements && (moved || clicked)) {
      m_hoveredAchCard = -1;
      for (size_t i = 0; i < 8; ++i) {
        if (HitRect(mouse, geo.achCardRects[i].first,
                    geo.achCardRects[i].second)) {
          m_hoveredAchCard = static_cast<int>(i);
          break;
        }
      }
    }
  }
  if (m_page == Page::Records || m_page == Page::Saved ||
      m_page == Page::Achievements) {
    int change =
        int(input->IsKeyJustPressed(SDL_SCANCODE_RIGHT) ||
            input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_DPAD_RIGHT)) -
        int(input->IsKeyJustPressed(SDL_SCANCODE_LEFT) ||
            input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_DPAD_LEFT));
    if (change) {
      if (m_page == Page::Saved)
        SwitchRun(change);
      else if (m_page == Page::Achievements)
        SwitchAchievementPage(change);
      else
        SwitchRecord(change);
      return;
    }
  }
  if (m_page == Page::SoloSetup) {
    int change =
        int(input->IsKeyJustPressed(SDL_SCANCODE_RIGHT) ||
            input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_DPAD_RIGHT)) -
        int(input->IsKeyJustPressed(SDL_SCANCODE_LEFT) ||
            input->IsGamepadButtonJustPressed(SDL_GAMEPAD_BUTTON_DPAD_LEFT));
    if (change != 0 && m_selected >= 1 && m_selected <= 3) {
      if (!(m_soloConfig.mode == GameMode::Zen && m_selected > 1)) {
        AdjustSoloSetup(m_selected, change);
        return;
      }
    }
  }
  app->HandleMenuNavigation(m_buttons, m_selected);
}

void MainMenuState::Update(Application *app, float dt) {
  if (app) {
    const uint64_t epoch = app->SyncApplyEpoch();
    if (epoch != m_observedSyncApplyEpoch) {
      m_observedSyncApplyEpoch = epoch;
      m_runs = app->runs.List(app->GetAudioManager());
      if (m_runs.empty()) {
        m_slot = 0;
        if (m_page == Page::Saved || m_page == Page::Replace) {
          m_page = Page::Home;
        }
      } else {
        m_slot = std::clamp(m_slot, 0, static_cast<int>(m_runs.size()) - 1);
      }
      if (m_page == Page::SoloSetup) {
        RefreshSetupReplays();
      } else if (m_page == Page::Records) {
        const auto dir = Paths::HighScores().parent_path();
        m_bestReplay = ReplayData::Load(
            ReplayData::BestPath(dir, GameMode(m_record), m_recordSprintTarget));
      }
      Layout();
    } else if (m_page == Page::Saved && !m_runs.empty()) {
      const bool hasConflict =
          FindSlotConflict(app, m_runs[m_slot]->Mode()).has_value();
      if (hasConflict != m_observedSavedSlotConflict) {
        Layout();
      }
    }
  }
  UpdateButtons(m_buttons, m_selected, dt);
  m_pageAnim =
      Theme::ReducedMotion ? 1.f : std::min(1.f, m_pageAnim + dt / 0.18f);
  m_recordAnim =
      Theme::ReducedMotion ? 1.f : std::min(1.f, m_recordAnim + dt / 0.45f);
}

void MainMenuState::Layout() {
  using namespace Theme;
  auto screen = m_app->GetFramebufferDimensions();
  float s = MenuScale(screen);
  auto at = [&](float x, float y) {
    return screen * .5f + glm::vec2(x, y) * s;
  };
  m_buttons.clear();
  if (m_page == Page::Home) {
    const bool saved = !m_runs.empty();
    const float btnH = saved ? 50.0f : 57.0f;
    const float step = saved ? 64.0f : 73.0f;
    float curY = saved ? 20.0f : 2.0f;
    auto size = glm::vec2(322.0f, btnH) * s;
    auto pushBtn = [&](const char *label, std::function<void()> fn,
                       glm::vec4 accent, const char *icon) {
      m_buttons.emplace_back(label, at(0, curY), size, std::move(fn), accent,
                             icon);
      curY -= step;
    };

    if (saved) {
      pushBtn(
          "Continue",
          [this] {
            m_fromPlay = false;
            m_slot = 0;
            Open(Page::Saved);
          },
          Lime, ICON_FA_PLAY);
    }
    pushBtn("Play", [this] { Open(Page::Play); }, saved ? Blue : Lime,
            saved ? ICON_FA_GAMEPAD : ICON_FA_PLAY);
    pushBtn("Records", [this] { Open(Page::Records); }, Pink, ICON_FA_TROPHY);
    pushBtn(
        "Settings",
        [this] {
          m_app->GetAudioManager()->Play(SFX_ID::MenuSelect);
          m_app->GetStateManager()->PushState(
              std::make_unique<SettingsState>());
        },
        Blue, ICON_FA_COG);
    pushBtn("Quit", [this] { m_app->ToggleExitPrompt(); }, Cherry,
            ICON_FA_POWER_OFF);
    return;
  }
  if (m_page == Page::Saved) {
    const auto conflict = !m_runs.empty()
                              ? FindSlotConflict(m_app, m_runs[m_slot]->Mode())
                              : std::nullopt;
    m_observedSavedSlotConflict = conflict.has_value();

    if (conflict) {
      const std::string slotKey = conflict->slotKey;
      auto resolveInline = [this, slotKey](Online::ConflictResolution res,
                                           std::string busyMsg) {
        auto *online = m_app ? m_app->Online() : nullptr;
        if (!online || m_resolvingConflict) {
          return;
        }
        m_resolvingConflict = true;
        m_conflictNotice = std::move(busyMsg);
        m_app->GetAudioManager()->Play(SFX_ID::MenuClick);
        online->ResolveConflict(
            slotKey, res,
            [this, alive = m_alive](bool ok, Online::OnlineNotice notice) {
              if (!*alive) {
                return;
              }
              m_resolvingConflict = false;
              if (ok) {
                m_conflictNotice.clear();
                m_runs = m_app->runs.List(m_app->GetAudioManager());
                if (m_runs.empty()) {
                  Open(Page::Home, SFX_ID::MenuSelect);
                  return;
                }
                m_slot =
                    std::clamp(m_slot, 0, static_cast<int>(m_runs.size()) - 1);
                m_app->GetAudioManager()->Play(SFX_ID::MenuSelect);
              } else {
                m_conflictNotice = notice.message.empty()
                                       ? "Resolution failed"
                                       : notice.message;
                m_app->GetAudioManager()->Play(SFX_ID::Error);
              }
              Layout();
            });
      };

      m_buttons.emplace_back(
          "Keep Local", at(-150, -222), glm::vec2(142, 40) * s,
          [resolveInline] {
            resolveInline(Online::ConflictResolution::KeepLocal,
                          "Uploading local checkpoint...");
          },
          Lime);
      m_buttons.emplace_back(
          "Use Cloud", at(0, -222), glm::vec2(142, 40) * s,
          [resolveInline] {
            resolveInline(Online::ConflictResolution::UseCloud,
                          "Applying cloud checkpoint...");
          },
          Blue);
      m_buttons.emplace_back(
          "Account", at(150, -222), glm::vec2(142, 40) * s,
          [this] {
            m_app->GetAudioManager()->Play(SFX_ID::MenuSelect);
            m_app->GetStateManager()->PushState(SettingsState::OpenAccount());
          },
          HolidayGold, ICON_FA_USER);

      m_buttons.emplace_back(
          "Resume", at(-150, -274), glm::vec2(142, 44) * s,
          [this] {
            m_app->GetAudioManager()->Play(SFX_ID::MenuSelect);
            m_app->GetStateManager()->ChangeState(
                std::make_unique<GameplayState>(m_runs[m_slot]));
          },
          Lime, ICON_FA_PLAY);
      m_buttons.emplace_back(
          "Start over", at(0, -274), glm::vec2(142, 44) * s,
          [this] {
            m_replaceFailed = false;
            Open(Page::Replace);
          },
          Cherry);
      m_buttons.emplace_back(
          "Back", at(150, -274), glm::vec2(142, 44) * s, [this] { Back(); },
          Pink);
    } else {
      m_buttons.emplace_back(
          "Resume", at(0, -175), glm::vec2(426, 55) * s,
          [this] {
            m_app->GetAudioManager()->Play(SFX_ID::MenuSelect);
            m_app->GetStateManager()->ChangeState(
                std::make_unique<GameplayState>(m_runs[m_slot]));
          },
          Lime, ICON_FA_PLAY);
      m_buttons.emplace_back(
          "Start over", at(-111, -247), glm::vec2(204, 49) * s,
          [this] {
            m_replaceFailed = false;
            Open(Page::Replace);
          },
          Cherry);
      m_buttons.emplace_back(
          "Back", at(111, -247), glm::vec2(204, 49) * s, [this] { Back(); },
          Pink);
    }
    if (m_runs.size() > 1)
      for (int d : {-1, 1})
        m_buttons.emplace_back(
            "", at(static_cast<float>(d * 195), 244), glm::vec2(52, 42) * s,
            [this, d] { SwitchRun(d); }, Pink,
            d < 0 ? ICON_FA_ARROW_LEFT : ICON_FA_ARROW_RIGHT);
    return;
  }
  if (m_page == Page::Replace) {
    m_buttons.emplace_back(
        "Keep run", at(-110, -74), glm::vec2(201, 52) * s, [this] { Back(); },
        Lime);
    m_buttons.emplace_back(
        "Start over", at(110, -74), glm::vec2(201, 52) * s,
        [this] {
          auto mode = m_runs[m_slot]->Mode();
          if (!m_app->runs.Remove(mode)) {
            m_replaceFailed = true;
            m_app->GetAudioManager()->Play(SFX_ID::Error);
            return;
          }
          m_app->GetAudioManager()->Play(SFX_ID::MenuSelect);
          m_soloConfig = {mode, 1, 40,
                          mode == GameMode::Daily
                              ? std::optional<uint32_t>{DailySeed()}
                              : std::nullopt,
                          true,
                          mode == GameMode::Daily ? DailySeed() : 0u};
          Open(Page::SoloSetup);
        },
        Cherry);
    return;
  }
  if (m_page == Page::SoloSetup) {
    float y = 148.f;
    m_buttons.emplace_back(
        "Start run", at(0, y), glm::vec2(360, 50) * s,
        [this] {
          m_app->GetAudioManager()->Play(SFX_ID::MenuSelect);
          m_app->GetStateManager()->ChangeState(
              std::make_unique<GameplayState>(m_soloConfig));
        },
        Lime, ICON_FA_PLAY);
    y -= 64.f;
    if (m_soloConfig.mode == GameMode::Marathon ||
        m_soloConfig.mode == GameMode::Ultra) {
      const std::string lbl =
          "Start level: Lv " + std::to_string(m_soloConfig.startLevel) +
          (m_soloConfig.startLevel >= 20 ? " (20G)" : "");
      m_buttons.emplace_back(
          lbl.c_str(), at(0, y), glm::vec2(360, 46) * s,
          [this] { AdjustSoloSetup(1, 1); }, Pink);
      y -= 58.f;
    } else if (m_soloConfig.mode == GameMode::Sprint) {
      const std::string lbl =
          "Target: " + std::to_string(m_soloConfig.targetLines) + " lines";
      m_buttons.emplace_back(
          lbl.c_str(), at(0, y), glm::vec2(360, 46) * s,
          [this] { AdjustSoloSetup(1, 1); }, Pink);
      y -= 58.f;
      const std::string ghostLbl =
          std::string("PB Ghost: ") +
          (m_soloConfig.ghostRacer
               ? (m_bestReplay ? "On" : "On (no PB yet)")
               : "Off");
      m_buttons.emplace_back(
          ghostLbl.c_str(), at(0, y), glm::vec2(360, 46) * s,
          [this] { AdjustSoloSetup(2, 1); }, Blue);
      y -= 58.f;
    } else if (m_soloConfig.mode == GameMode::Daily) {
      const uint32_t date =
          m_soloConfig.dailyDate ? m_soloConfig.dailyDate : DailySeed();
      const std::string lbl = "Date: " + FormatDailyDate(date) + " UTC";
      m_buttons.emplace_back(
          lbl.c_str(), at(0, y), glm::vec2(360, 46) * s,
          [this] { AdjustSoloSetup(1, -1); }, Pink);
      y -= 58.f;
    }

    if (m_soloConfig.mode != GameMode::Daily) {
      const std::string seedLbl =
          m_editingSeed
              ? ("Seed: " + (m_seedInput.empty() ? "_" : m_seedInput + "_") +
                 "  [Enter]")
              : ("Seed: " + (m_soloConfig.seed
                                 ? std::to_string(*m_soloConfig.seed)
                                 : "Random"));
      m_buttons.emplace_back(
          seedLbl.c_str(), at(0, y), glm::vec2(360, 46) * s,
          [this] { AdjustSoloSetup(3, 1); },
          m_editingSeed ? Lime : Tint(Blue, .45f));
      y -= 58.f;
    }

    if (m_bestReplay) {
      m_buttons.emplace_back(
          "Watch PB replay", at(0, y), glm::vec2(360, 44) * s,
          [this] {
            m_app->GetAudioManager()->Play(SFX_ID::MenuSelect);
            m_app->GetStateManager()->ChangeState(
                std::make_unique<GameplayState>(*m_bestReplay));
          },
          Pink, ICON_FA_TROPHY);
      y -= 54.f;
    } else if (m_lastReplay) {
      m_buttons.emplace_back(
          "Watch last replay", at(0, y), glm::vec2(360, 44) * s,
          [this] {
            m_app->GetAudioManager()->Play(SFX_ID::MenuSelect);
            m_app->GetStateManager()->ChangeState(
                std::make_unique<GameplayState>(*m_lastReplay));
          },
          Blue, ICON_FA_PLAY);
      y -= 54.f;
    }

    m_buttons.emplace_back(
        "Back", at(0, -281), glm::vec2(218, 49) * s, [this] { Back(); },
        Cherry);
    return;
  }
  if (m_page == Page::Play) {
    for (size_t i = 0; i < ModeNames.size(); i++) {
      auto mode = GameMode(i);
      auto run =
          std::find_if(m_runs.begin(), m_runs.end(), [mode](const auto &game) {
            return game->Mode() == mode;
          });
      int slot = run == m_runs.end() ? -1 : int(run - m_runs.begin());
      m_buttons.emplace_back(
          ModeName(mode), at(0, static_cast<float>(212 - 57 * static_cast<int>(i))),
          glm::vec2(375, 45) * s,
          [this, mode, slot] {
            if (slot >= 0) {
              m_fromPlay = true;
              m_slot = slot;
              Open(Page::Saved);
              return;
            }
            if (IsVersus(mode)) {
              m_app->GetAudioManager()->Play(SFX_ID::MenuSelect);
              m_app->GetStateManager()->ChangeState(
                  std::make_unique<VersusState>(mode));
            } else {
              m_soloConfig = {mode, 1, 40,
                              mode == GameMode::Daily
                                  ? std::optional<uint32_t>{DailySeed()}
                                  : std::nullopt,
                              true,
                              mode == GameMode::Daily ? DailySeed() : 0u};
              Open(Page::SoloSetup);
            }
          },
          i < 4    ? Lime
          : i == 4 ? Pink
                   : Blue,
          slot >= 0 ? ICON_FA_SAVE : "");
    }
  } else {
    if (m_page == Page::Achievements) {
      for (int d : {-1, 1})
        m_buttons.emplace_back(
            "", at(static_cast<float>(244 * d), 266), glm::vec2(52, 36) * s,
            [this, d] { SwitchAchievementPage(d); }, Pink,
            d < 0 ? ICON_FA_ARROW_LEFT : ICON_FA_ARROW_RIGHT);
    }
    m_buttons.emplace_back(
        m_page == Page::Stats ? "Leaderboard" : "Statistics", at(-168, -218),
        glm::vec2(156, 44) * s,
        [this] {
          Open(m_page == Page::Stats ? Page::Records : Page::Stats,
               SFX_ID::MenuTab);
        },
        Blue);
    m_buttons.emplace_back(
        m_page == Page::Achievements ? "Leaderboard" : "Achievements",
        at(0, -218), glm::vec2(156, 44) * s,
        [this] {
          Open(m_page == Page::Achievements ? Page::Records
                                            : Page::Achievements,
               SFX_ID::MenuTab);
        },
        Pink);
    m_buttons.emplace_back(
        "Guide", at(168, -218), glm::vec2(156, 44) * s,
        [this] {
          m_app->GetAudioManager()->Play(SFX_ID::MenuSelect);
          m_app->GetStateManager()->PushState(std::make_unique<GuideState>());
        },
        Lime);
    if (m_page == Page::Records && m_recordScope == RecordScope::Local &&
        m_bestReplay) {
      m_buttons.emplace_back(
          "Watch PB", at(-132, -286), glm::vec2(190, 48) * s,
          [this] {
            m_app->GetAudioManager()->Play(SFX_ID::MenuSelect);
            m_app->GetStateManager()->ChangeState(
                std::make_unique<GameplayState>(*m_bestReplay));
          },
          Blue, ICON_FA_PLAY);
      m_buttons.emplace_back(
          "Back", at(132, -286), glm::vec2(190, 48) * s, [this] { Back(); },
          Cherry);
      return;
    }
  }
  m_buttons.emplace_back(
      "Back", at(0, -286), glm::vec2(218, 48) * s, [this] { Back(); }, Cherry);
}

void MainMenuState::Records(const Theme::Canvas &ui, glm::vec2 screen,
                            float s) const {
  using namespace Theme;
  auto at = [&](float x, float y) {
    return screen * .5f + glm::vec2(x, y) * s;
  };
  const auto geo = ComputeRecordsGeometry(screen, s);
  const float panelW = geo.panelW;
  const float ticks =
      ReducedMotion ? 0.f
                    : static_cast<float>(SDL_GetTicks() % 3600000) / 1000.f;

  const bool board = (m_page == Page::Records);
  const bool stats = (m_page == Page::Stats);
  ui.Label(board   ? "Leaderboard"
           : stats ? "Statistics"
                   : "Achievements",
           at(0.f, 342.f), 31.f * s);

  if (board) {
    // Scope selector pills: Local | Global | Friends
    constexpr std::array scopeLabels{"Local", "Global", "Friends"};
    constexpr std::array scopes{RecordScope::Local, RecordScope::Global,
                                RecordScope::Friends};
    const std::array scopeColors{Lime, Blue, Pink};
    for (size_t i = 0; i < 3; ++i) {
      const auto &r = geo.scopeTabRects[i];
      const bool active = (m_recordScope == scopes[i]);
      const glm::vec4 col = scopeColors[i];
      const glm::vec4 fill = active ? Tint(col, 0.16f) : Alpha(Raised, 0.68f);
      const glm::vec4 border = active ? Tint(col, 0.55f) : Alpha(Edge, 0.45f);
      ui.renderer.DrawRoundedPanel(
          glm::round(r.first - r.second * 0.5f), glm::round(r.second), fill,
          8.f * s, std::max(1.f, (active ? 1.6f : 1.0f) * s), border,
          ui.projection);
      ui.Label(scopeLabels[i], r.first, (active ? 12.f : 11.f) * s,
               active ? OnAccent(fill) : Muted, "Title",
               r.second.x - 10.f * s);
    }

    // Interactive mode selector pills
    const std::array modeColors{Lime, Blue, Pink, Violet, HolidayGold};
    for (int i = 0; i < 5; ++i) {
      const auto &r = geo.modeTabRects[static_cast<size_t>(i)];
      const bool active = (i == m_record);
      const bool zenDisabled =
          (m_recordScope != RecordScope::Local && GameMode(i) == GameMode::Zen);
      const glm::vec4 col = zenDisabled ? Edge : modeColors[static_cast<size_t>(i)];
      const glm::vec4 fill =
          active ? Tint(col, 0.16f) : Alpha(Raised, zenDisabled ? 0.36f : 0.72f);
      const glm::vec4 border =
          active ? Tint(col, 0.55f) : Alpha(Edge, zenDisabled ? 0.25f : 0.55f);
      ui.renderer.DrawRoundedPanel(
          glm::round(r.first - r.second * 0.5f), glm::round(r.second), fill,
          9.f * s, std::max(1.f, (active ? 1.8f : 1.0f) * s), border,
          ui.projection, active && !ReducedMotion && !zenDisabled ? 0.45f : 0.f,
          std::fmod(ticks * 0.35f, 1.f));
      ui.Label(ModeName(GameMode(i)), r.first, (active ? 12.5f : 11.f) * s,
               active ? OnAccent(fill)
                      : (zenDisabled ? Alpha(Muted, 0.45f) : Muted),
               "Title", r.second.x - 10.f * s);
    }

    if (m_recordScope != RecordScope::Local) {
      constexpr std::array periodLabels{"All-Time", "Seasonal", "Weekly",
                                        "Daily"};
      constexpr std::array periods{
          Online::LeaderboardPeriod::AllTime,
          Online::LeaderboardPeriod::Seasonal,
          Online::LeaderboardPeriod::Weekly,
          Online::LeaderboardPeriod::Daily};
      for (size_t i = 0; i < 4; ++i) {
        const auto &r = geo.periodTabRects[i];
        const bool active = (m_recordPeriod == periods[i]);
        const glm::vec4 fill =
            active ? Tint(HolidayGold, 0.14f) : Alpha(Raised, 0.60f);
        const glm::vec4 border =
            active ? Tint(HolidayGold, 0.52f) : Alpha(Edge, 0.40f);
        ui.renderer.DrawRoundedPanel(
            glm::round(r.first - r.second * 0.5f), glm::round(r.second), fill,
            7.f * s, std::max(1.f, (active ? 1.5f : 0.9f) * s), border,
            ui.projection);
        ui.Label(periodLabels[i], r.first, (active ? 11.5f : 10.5f) * s,
                 active ? OnAccent(fill) : Muted, "Default",
                 r.second.x - 10.f * s);
      }
    }
  } else if (stats) {
    ui.Label("Career totals, ratios, and best feats", at(0.f, 266.f),
             13.5f * s, Muted, "Default", panelW * s);
  }

  // Main elevated Records Card
  ui.Panel(geo.cardCenter, geo.cardSize, s);

  if (board) {
    const auto mode = GameMode(m_record);
    const bool isLocal = (m_recordScope == RecordScope::Local);
    const float halfInner = (panelW - 28.f) * 0.5f;
    const float cardLeft = -halfInner;
    const float cardRight = halfInner;

    // Header band inside card
    ui.Icon(ICON_FA_TROPHY, at(cardLeft + 14.f, 182.f), 16.f * s, HolidayGold);
    ui.Label(ModeName(mode), at(cardLeft + 32.f, 182.f), 17.f * s, Paper,
             "Title", 145.f * s, 0.f);
    if (mode == GameMode::Sprint) {
      for (size_t i = 0; i < kSprintTargets.size(); ++i) {
        const auto &tr = geo.sprintTargetRects[i];
        const bool sel = (m_recordSprintTarget == kSprintTargets[i]);
        ui.Pill(tr.first, tr.second, std::to_string(kSprintTargets[i]) + "L",
                s, sel ? Blue : Edge, sel ? Paper : Muted);
      }
    } else {
      const char *subTag =
          isLocal ? "Top 10"
                  : (m_recordScope == RecordScope::Friends ? "Friends" : "Global");
      ui.Label(subTag, at(cardLeft + 144.f, 182.f), 11.5f * s, Muted, "Default",
               70.f * s, 0.f);
    }

    if (!isLocal) {
      if (mode != GameMode::Zen) {
        ui.Pill(geo.refreshRect.first, geo.refreshRect.second,
                m_onlineRecordsLoading ? "..." : "Refresh", s,
                m_onlineRecordsLoading ? Blue : Edge,
                m_onlineRecordsLoading ? Paper : Muted);
        const bool canPrev = (m_recordOffset > 0) && !m_onlineRecordsLoading;
        const int totalCount =
            m_onlineRecordsPage ? m_onlineRecordsPage->totalCount : 0;
        const bool canNext =
            m_onlineRecordsPage &&
            (m_recordOffset + kOnlineRecordsPageSize < totalCount) &&
            !m_onlineRecordsLoading;
        ui.Pill(geo.prevPageRect.first, geo.prevPageRect.second, "< Prev", s,
                canPrev ? Blue : Edge, canPrev ? Paper : Alpha(Muted, 0.45f));
        const int curPage = (m_recordOffset / kOnlineRecordsPageSize) + 1;
        const int totalPages =
            std::max(1, (totalCount + kOnlineRecordsPageSize - 1) /
                            kOnlineRecordsPageSize);
        ui.Label(std::to_string(curPage) + "/" + std::to_string(totalPages),
                 at(cardRight - 68.f, 182.f), 11.f * s, Muted, "Default",
                 40.f * s);
        ui.Pill(geo.nextPageRect.first, geo.nextPageRect.second, "Next >", s,
                canNext ? Blue : Edge, canNext ? Paper : Alpha(Muted, 0.45f));
      }

      // Column Header Strip
      const float innerW = panelW - 28.f;
      auto colX = [&](float frac) { return cardLeft + innerW * frac; };
      ui.Rect(at(0.f, 153.f), glm::vec2(panelW - 18.f, 20.f) * s,
              Alpha(Ink, 0.42f));
      ui.Label("#", at(colX(0.042f), 153.f), 10.5f * s, Muted, "Default");
      ui.Label(mode == GameMode::Sprint ? "TIME" : "SCORE",
               at(colX(0.105f), 153.f), 10.5f * s, Muted, "Default", 0.f, 0.f);
      ui.Label("PACE / STATS", at(colX(0.47f), 153.f), 10.5f * s, Muted,
               "Default");
      ui.Label("PLAYER", at(colX(0.775f), 153.f), 10.5f * s, Muted, "Default");
      ui.Label("DATE", at(colX(0.99f), 153.f), 10.5f * s, Muted, "Default", 0.f,
               1.f);
      ui.Rect(at(0.f, 141.f), glm::vec2(panelW - 18.f, 1.2f) * s,
              Alpha(Edge, 0.50f));

      const Online::OnlineClient *online = m_app ? m_app->Online() : nullptr;
      const bool configured = online && online->IsConfigured();
      const bool authed = online && online->IsAuthenticated();
      const auto currentUser = authed ? online->CurrentUser() : std::nullopt;
      const std::string myUserId = currentUser ? currentUser->id : std::string{};

      auto drawEmptyBanner = [&](const std::string &title,
                                 const std::string &sub, glm::vec4 accent) {
        ui.Label(title, at(0.f, 28.f), 18.f * s, accent, "Title",
                 (panelW - 60.f) * s);
        ui.Label(sub, at(0.f, -2.f), 12.f * s, Muted, "Default",
                 (panelW - 60.f) * s);
      };

      bool hasRows = false;
      if (mode == GameMode::Zen) {
        drawEmptyBanner("Zen is local-only",
                        "Select Marathon, Sprint, Ultra, or Daily for online leaderboards",
                        Violet);
      } else if (!configured) {
        drawEmptyBanner("Offline",
                        "Online server is not configured — switch to Local to view saved records",
                        Muted);
      } else if (m_recordScope == RecordScope::Friends && !authed) {
        drawEmptyBanner("Sign in for Friends",
                        "Open Settings -> Account to sign in and view your Friends leaderboard",
                        Blue);
      } else if (m_onlineRecordsLoading && !m_onlineRecordsPage) {
        drawEmptyBanner("Loading...",
                        "Fetching verified leaderboard standings", Blue);
      } else if (m_onlineRecordsNotice && !m_onlineRecordsPage) {
        if (m_onlineRecordsNotice->IsQuotaShed()) {
          drawEmptyBanner("Quota Limit (503)",
                          "Daily free-tier quota reached — please try again later",
                          HolidayGold);
        } else {
          drawEmptyBanner(
              "Error loading leaderboard",
              m_onlineRecordsNotice->message.empty()
                  ? "Unable to reach leaderboard server"
                  : m_onlineRecordsNotice->message,
              Cherry);
        }
      } else if (!m_onlineRecordsPage || m_onlineRecordsPage->entries.empty()) {
        drawEmptyBanner("No verified runs yet",
                        "Finish a ranked run while signed in to claim #1",
                        Muted);
      } else {
        hasRows = true;
        const auto &entries = m_onlineRecordsPage->entries;
        const int bestMetric =
            mode == GameMode::Sprint
                ? entries.front().durationMs
                : entries.front().score;
        const glm::vec4 silverBadge{0.82f, 0.88f, 0.98f, 1.0f};
        const glm::vec4 bronzeBadge{0.90f, 0.58f, 0.34f, 1.0f};

        for (size_t i = 0; i < 10; ++i) {
          const auto &rr = geo.rowRects[i];
          if (i >= entries.size()) {
            ui.renderer.DrawRoundedPanel(
                glm::round(rr.first - rr.second * 0.5f), glm::round(rr.second),
                Alpha(Ink, 0.24f), 6.f * s, std::max(1.f, 0.8f * s),
                Alpha(Edge, 0.18f), ui.projection);
            ui.Label(PaddedNumber(m_recordOffset + static_cast<int>(i) + 1, 2),
                     {at(colX(0.042f), 0.f).x, rr.first.y}, 10.5f * s,
                     Alpha(Muted, 0.42f), "Default");
            ui.Label("---", {at(colX(0.105f), 0.f).x, rr.first.y}, 10.5f * s,
                     Alpha(Muted, 0.35f), "Default", innerW * 0.55f * s, 0.f);
            continue;
          }

          const auto &ent = entries[i];
          const int rankNum = ent.rank > 0
                                  ? ent.rank
                                  : (m_recordOffset + static_cast<int>(i) + 1);
          const bool isTop = (rankNum == 1);
          const bool isMine = (!myUserId.empty() && ent.userId == myUserId);
          const bool isSelected = (static_cast<int>(i) == m_selectedRecordRow);
          const bool isHovered = (static_cast<int>(i) == m_hoveredRecordRow);

          const float rowDelay = static_cast<float>(i) * 0.025f;
          const float rowT =
              ReducedMotion
                  ? 1.f
                  : std::clamp((m_recordAnim - rowDelay) / 0.24f, 0.f, 1.f);
          const float invR = 1.f - rowT;
          const float rowEase = 1.f - invR * invR * invR;
          const float slidePx = (1.f - rowEase) * 16.f * s;

          const glm::vec4 medalAccent =
              (rankNum == 1)   ? HolidayGold
              : (rankNum == 2) ? silverBadge
              : (rankNum == 3) ? bronzeBadge
                               : (isMine ? Lime : (isSelected ? Pink : Blue));

          const glm::vec4 rowFill =
              isTop ? Alpha(glm::mix(Raised, HolidayGold, 0.16f),
                            isSelected || isHovered ? 0.92f : 0.72f)
                    : Alpha(Raised,
                            isSelected ? 0.85f
                            : isHovered ? 0.70f
                                        : (i % 2 == 0 ? 0.44f : 0.28f));
          const glm::vec4 rowBorder =
              isSelected ? Tint(medalAccent, 0.35f)
              : isMine   ? Alpha(Lime, 0.70f)
              : isHovered ? Alpha(medalAccent, 0.65f)
              : isTop     ? Alpha(HolidayGold, 0.55f)
                          : Alpha(Edge, 0.28f);

          const glm::vec2 rowCenter = rr.first + glm::vec2(slidePx, 0.f);
          ui.renderer.DrawRoundedPanel(
              glm::round(rowCenter - rr.second * 0.5f), glm::round(rr.second),
              rowFill, 6.5f * s,
              std::max(1.f, (isSelected || isTop || isMine ? 1.5f : 0.9f) * s),
              rowBorder, ui.projection,
              (isTop && !ReducedMotion) ? 0.45f : (isSelected ? 0.25f : 0.f),
              std::fmod(ticks * 0.32f, 1.f));

          const glm::vec2 badgeCenter{at(colX(0.042f), 0.f).x + slidePx,
                                      rr.first.y};
          if (rankNum <= 3) {
            const glm::vec2 bSz = glm::vec2(34.f, 17.5f) * s;
            ui.renderer.DrawRoundedPanel(
                glm::round(badgeCenter - bSz * 0.5f), glm::round(bSz),
                Alpha(medalAccent, 0.24f), 8.f * s, std::max(1.f, 1.2f * s),
                medalAccent, ui.projection);
            ui.Label("#" + std::to_string(rankNum), badgeCenter, 10.5f * s,
                     medalAccent, "Title", bSz.x - 4.f * s);
          } else {
            ui.Label(PaddedNumber(rankNum, 2), badgeCenter, 11.f * s,
                     isMine ? Lime : (isSelected ? Paper : Muted), "Default");
          }

          const int rawMetric =
              (mode == GameMode::Sprint) ? ent.durationMs : ent.score;
          const std::string valStr =
              (mode == GameMode::Sprint) ? FormatTime(ent.durationMs)
                                         : FormatCommaInt(ent.score);
          const glm::vec4 scoreCol =
              isTop ? HolidayGold : (isMine || isSelected ? Lime : Paper);
          ui.Label(valStr, {at(colX(0.105f), 0.f).x + slidePx, rr.first.y},
                   (isTop ? 14.5f : 13.f) * s, scoreCol,
                   isTop ? "Title" : "Default", innerW * 0.21f * s, 0.f);

          float ratio = 0.f;
          if (bestMetric > 0 && rawMetric > 0) {
            ratio = (mode == GameMode::Sprint)
                        ? std::clamp(static_cast<float>(bestMetric) /
                                         static_cast<float>(rawMetric),
                                     0.08f, 1.0f)
                        : std::clamp(static_cast<float>(rawMetric) /
                                         static_cast<float>(bestMetric),
                                     0.05f, 1.0f);
          }
          const float fillRatio = ratio * rowEase;
          const float barW = innerW * 0.23f * s;
          const float barH = 7.5f * s;
          const glm::vec2 trackPos{at(colX(0.34f), 0.f).x + slidePx,
                                   rr.first.y - barH * 0.5f};
          ui.renderer.DrawRoundedPanel(glm::round(trackPos),
                                       glm::round(glm::vec2(barW, barH)),
                                       Alpha(Ink, 0.58f), barH * 0.5f, 0.f, Ink,
                                       ui.projection);
          if (fillRatio > 0.01f) {
            const float fw = std::max(barH, barW * fillRatio);
            ui.renderer.DrawRoundedPanel(
                glm::round(trackPos), glm::round(glm::vec2(fw, barH)),
                Alpha(rankNum <= 3 ? medalAccent : Pink, 0.88f), barH * 0.5f,
                0.f, medalAccent, ui.projection);
          }

          const std::string metaStr = "Lv" + std::to_string(ent.level) +
                                      " · " + std::to_string(ent.lines) + "L";
          ui.Label(metaStr, {at(colX(0.592f), 0.f).x + slidePx, rr.first.y},
                   10.5f * s, isTop ? HolidayGold : Muted, "Default",
                   innerW * 0.10f * s, 0.f);

          const std::string playerStr =
              !ent.handle.empty()
                  ? ("@" + ent.handle)
                  : (!ent.playerName.empty() ? ent.playerName : "PLAYER");
          const glm::vec4 playerCol =
              isMine ? Lime : (isTop ? HolidayGold : (isSelected ? Paper : Pink));
          ui.Label(playerStr, {at(colX(0.775f), 0.f).x + slidePx, rr.first.y},
                   11.5f * s, playerCol, "Title", innerW * 0.165f * s);

          ui.Label(FormatUtcDate(ent.createdAtMs),
                   {at(colX(0.99f), 0.f).x + slidePx, rr.first.y}, 10.5f * s,
                   isSelected ? Paper : Muted, "Default", innerW * 0.145f * s,
                   1.f);
        }
      }

      // Online Footer
      ui.Rect(at(0.f, -124.f), glm::vec2(panelW - 18.f, 1.2f) * s,
              Alpha(Edge, 0.50f));
      std::string footerText;
      glm::vec4 footerCol = Muted;
      if (m_replayDownloadBusy) {
        footerText = m_replayDownloadStatus.empty() ? "Downloading replay..."
                                                    : m_replayDownloadStatus;
        footerCol = Tint(Blue, 0.35f);
      } else if (!m_replayDownloadError.empty()) {
        footerText = m_replayDownloadError;
        footerCol = Cherry;
      } else if (m_onlineRecordsPage && m_onlineRecordsPage->myRank &&
                 m_onlineRecordsPage->myBest) {
        const auto &my = *m_onlineRecordsPage->myBest;
        footerText =
            "You: #" + std::to_string(*m_onlineRecordsPage->myRank) + " · " +
            (mode == GameMode::Sprint ? FormatTime(my.durationMs)
                                      : (FormatCommaInt(my.score) + " pts"));
        if (*m_onlineRecordsPage->myRank > 1 &&
            !m_onlineRecordsPage->entries.empty() &&
            m_onlineRecordsPage->entries.front().rank == 1) {
          const auto &top = m_onlineRecordsPage->entries.front();
          if (mode == GameMode::Sprint) {
            footerText += "  (+" +
                          FormatTime(std::max(0, my.durationMs - top.durationMs)) +
                          " vs #1)";
          } else {
            footerText +=
                "  (-" + FormatCommaInt(std::max(0, top.score - my.score)) +
                " vs #1)";
          }
        }
        footerCol = Lime;
      } else if (mode == GameMode::Zen) {
        footerText = "Zen runs are stored locally only";
      } else if (!configured) {
        footerText = "Offline — switch to Local to view & rename local records";
      } else if (!authed) {
        footerText = "Sign in via Settings -> Account to track your rank";
      } else if (m_onlineRecordsNotice && m_onlineRecordsNotice->IsQuotaShed()) {
        footerText = "Quota Limit (503) — try again later";
        footerCol = HolidayGold;
      } else {
        footerText = "Select a row to Watch replay or Race Ghost";
      }

      bool showReplayActions = false;
      if (hasRows) {
        const size_t sel = std::min(
            static_cast<size_t>(std::max(0, m_selectedRecordRow)),
            m_onlineRecordsPage->entries.size() - 1);
        showReplayActions = !m_onlineRecordsPage->entries[sel].replayId.empty();
      }
      const float footerMaxW =
          (showReplayActions ? (panelW - 310.f) : (panelW - 130.f)) * s;
      ui.Label(footerText, at(cardLeft + 4.f, -150.f), 11.f * s, footerCol,
               "Default", footerMaxW, 0.f);
      if (showReplayActions) {
        ui.Pill(geo.watchPillRect.first, geo.watchPillRect.second,
                m_replayDownloadBusy ? "..." : "Watch", s,
                m_replayDownloadBusy ? Edge : Blue,
                m_replayDownloadBusy ? Muted : Paper);
        ui.Pill(geo.raceGhostPillRect.first, geo.raceGhostPillRect.second,
                "Race Ghost", s, m_replayDownloadBusy ? Edge : Pink,
                m_replayDownloadBusy ? Muted : Paper);
      }
      ui.Pill(geo.playPillRect.first, geo.playPillRect.second, "Play Mode", s,
              Lime, Paper);
      return;
    }

    const auto &scores =
        m_app->GetHighScoreManager(mode, 0, m_recordSprintTarget)->GetScores();

    // Right-hand summary chips inside header (Local)
    if (!scores.empty()) {
      const std::string bestStr =
          mode == GameMode::Sprint
              ? ("PB " + FormatTime(scores.front().score))
              : ("PB " + FormatCommaInt(scores.front().score));
      const float chipX = m_bestReplay ? (cardRight - 146.f) : (cardRight - 46.f);
      ui.Pill(at(chipX, 182.f), glm::vec2(108.f, 22.f) * s, bestStr, s,
              Lime, Paper);
      if (m_bestReplay) {
        ui.Pill(at(cardRight - 42.f, 182.f), glm::vec2(84.f, 22.f) * s,
                "Replay", s, Blue, Paper);
      }
    } else {
      ui.Pill(at(cardRight - 48.f, 182.f), glm::vec2(96.f, 22.f) * s,
              "No runs yet", s, Edge, Muted);
    }

    // Column Header Strip
    const float innerW = panelW - 28.f;
    auto colX = [&](float frac) { return cardLeft + innerW * frac; };
    ui.Rect(at(0.f, 153.f), glm::vec2(panelW - 18.f, 20.f) * s,
            Alpha(Ink, 0.42f));
    ui.Label("#", at(colX(0.042f), 153.f), 10.5f * s, Muted, "Default");
    ui.Label(mode == GameMode::Sprint ? "TIME" : "SCORE",
             at(colX(0.105f), 153.f), 10.5f * s, Muted, "Default", 0.f, 0.f);
    ui.Label("PACE / VS PB", at(colX(0.47f), 153.f), 10.5f * s, Muted,
             "Default");
    ui.Label("PLAYER", at(colX(0.775f), 153.f), 10.5f * s, Muted, "Default");
    ui.Label("DATE", at(colX(0.99f), 153.f), 10.5f * s, Muted, "Default", 0.f,
             1.f);
    ui.Rect(at(0.f, 141.f), glm::vec2(panelW - 18.f, 1.2f) * s,
            Alpha(Edge, 0.50f));

    const glm::vec4 silverBadge{0.82f, 0.88f, 0.98f, 1.0f};
    const glm::vec4 bronzeBadge{0.90f, 0.58f, 0.34f, 1.0f};
    const int bestScore = scores.empty() ? 0 : scores.front().score;

    for (size_t i = 0; i < 10; ++i) {
      const auto &rr = geo.rowRects[i];
      if (i >= scores.size()) {
        // Subtle open placeholder slot so 10-row card stays cohesive
        ui.renderer.DrawRoundedPanel(
            glm::round(rr.first - rr.second * 0.5f), glm::round(rr.second),
            Alpha(Ink, 0.24f), 6.f * s, std::max(1.f, 0.8f * s),
            Alpha(Edge, 0.18f), ui.projection);
        ui.Label(PaddedNumber(static_cast<int>(i + 1), 2),
                 {at(colX(0.042f), 0.f).x, rr.first.y}, 10.5f * s,
                 Alpha(Muted, 0.42f), "Default");
        ui.Label(i == scores.size() ? "Play to claim this slot" : "---",
                 {at(colX(0.105f), 0.f).x, rr.first.y}, 10.5f * s,
                 Alpha(Muted, 0.35f), "Default", innerW * 0.55f * s, 0.f);
        continue;
      }

      const float rowDelay = static_cast<float>(i) * 0.032f;
      const float rowT =
          ReducedMotion
              ? 1.f
              : std::clamp((m_recordAnim - rowDelay) / 0.24f, 0.f, 1.f);
      const float invR = 1.f - rowT;
      const float rowEase = 1.f - invR * invR * invR;
      const float slidePx = (1.f - rowEase) * 18.f * s;

      const bool isFirst = (i == 0);
      const bool isSelected = (static_cast<int>(i) == m_selectedRecordRow);
      const bool isHovered = (static_cast<int>(i) == m_hoveredRecordRow);

      const glm::vec4 medalAccent =
          (i == 0) ? HolidayGold
          : (i == 1) ? silverBadge
          : (i == 2) ? bronzeBadge
                     : (isSelected ? Pink : Blue);

      const glm::vec4 rowFill =
          isFirst ? Alpha(glm::mix(Raised, HolidayGold, 0.16f),
                          isSelected || isHovered ? 0.92f : 0.72f)
                  : Alpha(Raised,
                          isSelected ? 0.85f
                          : isHovered ? 0.70f
                                      : (i % 2 == 0 ? 0.44f : 0.28f));
      const glm::vec4 rowBorder =
          isSelected ? Tint(medalAccent, 0.35f)
          : isHovered ? Alpha(medalAccent, 0.65f)
          : isFirst ? Alpha(HolidayGold, 0.55f)
                    : Alpha(Edge, 0.28f);

      const glm::vec2 rowCenter = rr.first + glm::vec2(slidePx, 0.f);
      const float sheen =
          (isFirst && !ReducedMotion) ? 0.45f : (isSelected ? 0.25f : 0.f);
      ui.renderer.DrawRoundedPanel(
          glm::round(rowCenter - rr.second * 0.5f), glm::round(rr.second),
          rowFill, 6.5f * s, std::max(1.f, (isSelected || isFirst ? 1.5f : 0.9f) * s),
          rowBorder, ui.projection, sheen, std::fmod(ticks * 0.32f, 1.f));

      // Rank pill
      const glm::vec2 badgeCenter{at(colX(0.042f), 0.f).x + slidePx, rr.first.y};
      if (i < 3) {
        const glm::vec2 bSz = glm::vec2(34.f, 17.5f) * s;
        ui.renderer.DrawRoundedPanel(
            glm::round(badgeCenter - bSz * 0.5f), glm::round(bSz),
            Alpha(medalAccent, 0.24f), 8.f * s, std::max(1.f, 1.2f * s),
            medalAccent, ui.projection);
        ui.Label("#" + std::to_string(i + 1), badgeCenter, 10.5f * s,
                 medalAccent, "Title", bSz.x - 4.f * s);
      } else {
        ui.Label(PaddedNumber(static_cast<int>(i + 1), 2), badgeCenter,
                 11.f * s, isSelected ? Paper : Muted, "Default");
      }

      // Count-up animated Score / Time
      const int shownVal =
          static_cast<int>(std::lround(static_cast<double>(scores[i].score) *
                                       static_cast<double>(rowEase)));
      const std::string valStr =
          mode == GameMode::Sprint ? FormatTime(shownVal)
                                   : FormatCommaInt(shownVal);
      const glm::vec4 scoreCol =
          isFirst ? HolidayGold : (isSelected ? Lime : Paper);
      ui.Label(valStr, {at(colX(0.105f), 0.f).x + slidePx, rr.first.y},
               (isFirst ? 14.5f : 13.f) * s, scoreCol,
               isFirst ? "Title" : "Default", innerW * 0.21f * s, 0.f);

      // Relative progress bar + run details (Lv/Lines or % of PB)
      float ratio = 0.f;
      if (bestScore > 0 && scores[i].score > 0) {
        ratio = mode == GameMode::Sprint
                    ? std::clamp(static_cast<float>(bestScore) /
                                     static_cast<float>(scores[i].score),
                                 0.08f, 1.0f)
                    : std::clamp(static_cast<float>(scores[i].score) /
                                     static_cast<float>(bestScore),
                                 0.05f, 1.0f);
      }
      const float fillRatio = ratio * rowEase;
      const float barW = innerW * 0.23f * s;
      const float barH = 7.5f * s;
      const glm::vec2 trackPos{at(colX(0.34f), 0.f).x + slidePx,
                               rr.first.y - barH * 0.5f};
      ui.renderer.DrawRoundedPanel(glm::round(trackPos),
                                   glm::round(glm::vec2(barW, barH)),
                                   Alpha(Ink, 0.58f), barH * 0.5f, 0.f, Ink,
                                   ui.projection);
      if (fillRatio > 0.01f) {
        const float fw = std::max(barH, barW * fillRatio);
        ui.renderer.DrawRoundedPanel(
            glm::round(trackPos), glm::round(glm::vec2(fw, barH)),
            Alpha(i < 3 ? medalAccent : Pink, 0.88f), barH * 0.5f, 0.f,
            medalAccent, ui.projection);
      }

      std::string metaStr;
      if (scores[i].level > 0 || scores[i].lines > 0) {
        metaStr = "Lv" + std::to_string(scores[i].level) + " · " +
                  std::to_string(scores[i].lines) + "L";
      } else {
        const int pct = static_cast<int>(std::lround(ratio * 100.f));
        metaStr = std::to_string(pct) + "%";
      }
      ui.Label(metaStr,
               {at(colX(0.592f), 0.f).x + slidePx, rr.first.y}, 10.5f * s,
               isFirst ? HolidayGold : Muted, "Default", innerW * 0.10f * s,
               0.f);

      // Player Tag (live editable highlight if currently renaming)
      const bool editingThis =
          m_editingRecordName && isSelected;
      const std::string tagText =
          editingThis
              ? (m_recordNameDraft.empty() ? "_" : m_recordNameDraft + "_")
              : scores[i].name;
      const glm::vec4 tagCol =
          editingThis ? Lime
          : isFirst   ? HolidayGold
          : isSelected ? Paper
                       : Pink;
      ui.Label(tagText,
               {at(colX(0.775f), 0.f).x + slidePx, rr.first.y}, 12.f * s,
               tagCol, "Title", innerW * 0.165f * s);

      // Date
      ui.Label(scores[i].date,
               {at(colX(0.99f), 0.f).x + slidePx, rr.first.y}, 11.f * s,
               isSelected ? Paper : Muted, "Default", innerW * 0.145f * s, 1.f);
    }

    // Inspector & Quick Actions Footer inside Card
    ui.Rect(at(0.f, -124.f), glm::vec2(panelW - 18.f, 1.2f) * s,
            Alpha(Edge, 0.50f));
    if (!scores.empty()) {
      const size_t sel = std::min(
          static_cast<size_t>(std::max(0, m_selectedRecordRow)),
          scores.size() - 1);
      const auto &ent = scores[sel];
      std::string detail = "#" + PaddedNumber(static_cast<int>(sel + 1), 2) +
                           "  " + ent.name + "  ·  ";
      detail += (mode == GameMode::Sprint ? FormatTime(ent.score)
                                          : (FormatCommaInt(ent.score) + " pts"));
      if (sel == 0) {
        detail += "  ·  Personal Best";
      } else if (mode == GameMode::Sprint) {
        detail += "  (+" + FormatTime(ent.score - scores[0].score) + ")";
      } else {
        detail += "  (-" + FormatCommaInt(scores[0].score - ent.score) + ")";
      }
      if (ent.lines > 0 || ent.level > 0) {
        detail += "  ·  Lv " + std::to_string(ent.level) + ", " +
                  std::to_string(ent.lines) + " lines";
        if (ent.durationMs > 0 && mode != GameMode::Sprint) {
          detail += " (" + FormatShortDuration(ent.durationMs) + ")";
        }
      }
      if (m_editingRecordName) {
        detail = "Type name (A-Z / 0-9)   /   Enter saves   /   Esc cancels";
      }
      ui.Label(detail, at(cardLeft + 4.f, -150.f), 11.2f * s,
               m_editingRecordName ? Lime : Muted, "Default",
               (panelW - 246.f) * s, 0.f);
      ui.Pill(geo.renamePillRect.first, geo.renamePillRect.second,
              m_editingRecordName ? "Save Tag" : "Edit Name", s,
              m_editingRecordName ? Lime : Pink, Paper);
    } else {
      ui.Label("Finish a run to record scores & unlock PB ghost replays",
               at(cardLeft + 4.f, -150.f), 11.5f * s, Muted, "Default",
               (panelW - 140.f) * s, 0.f);
    }
    ui.Pill(geo.playPillRect.first, geo.playPillRect.second, "Play Mode", s,
            Lime, Paper);
    return;
  }

  const auto &t = m_app->profile.stats;
  if (stats) {
    const float invR = 1.f - m_recordAnim;
    const float animEase = ReducedMotion ? 1.f : (1.f - invR * invR * invR);
    const float halfInner = (panelW - 32.f) * 0.5f;
    const float kpiW = ((panelW - 32.f) - 3.f * 10.f) / 4.f;
    struct KpiDef {
      const char *icon;
      const char *title;
      std::string value;
      glm::vec4 accent;
    };
    const std::array<KpiDef, 4> kpis{{
        {ICON_FA_GAMEPAD, "GAMES",
         FormatCommaInt(static_cast<int64_t>(
             std::llround(static_cast<double>(t.runs) * static_cast<double>(animEase)))),
         Lime},
        {ICON_FA_CLOCK, "PLAYTIME",
         FormatShortDuration(static_cast<int64_t>(
             std::llround(static_cast<double>(t.timeMs) * static_cast<double>(animEase)))),
         Blue},
        {ICON_FA_LAYER_GROUP, "LINES",
         FormatCommaInt(static_cast<int64_t>(
             std::llround(static_cast<double>(t.lines) * static_cast<double>(animEase)))),
         Pink},
        {ICON_FA_TROPHY, "VS WINS",
         FormatCommaInt(static_cast<int64_t>(
             std::llround(static_cast<double>(t.wins) * static_cast<double>(animEase)))),
         HolidayGold},
    }};
    for (size_t k = 0; k < 4; ++k) {
      const float cx = -halfInner + kpiW * 0.5f +
                       static_cast<float>(k) * (kpiW + 10.f);
      const glm::vec2 c = at(cx, 152.f);
      const glm::vec2 sz = glm::vec2(kpiW, 82.f) * s;
      ui.renderer.DrawRoundedPanel(
          glm::round(c - sz * 0.5f), glm::round(sz),
          Alpha(Raised, 0.72f), 10.f * s, std::max(1.f, 1.3f * s),
          Alpha(kpis[k].accent, 0.55f), ui.projection);
      ui.Icon(kpis[k].icon, at(cx, 175.f), 17.f * s, kpis[k].accent);
      ui.Label(kpis[k].value, at(cx, 146.f), 19.f * s, Paper, "Title",
               sz.x - 14.f * s);
      ui.Label(kpis[k].title, at(cx, 122.f), 9.5f * s, Muted, "Default",
               sz.x - 12.f * s);
    }

    const int64_t avgLines = t.runs > 0 ? (t.lines / t.runs) : 0;
    struct StatCardDef {
      std::string label;
      std::string value;
      float meterFrac;
      glm::vec4 accent;
    };
    const int64_t maxClears =
        std::max<int64_t>({1, t.doubles, t.triples, t.quads, t.spins});
    const std::array<StatCardDef, 6> cards{{
        {"Pieces placed", FormatCommaInt(t.pieces),
         std::min(1.f, static_cast<float>(t.pieces) / 2500.f), Blue},
        {"Four-line Quads", FormatCommaInt(t.quads),
         static_cast<float>(t.quads) / static_cast<float>(maxClears), Lime},
        {"T-Spins  (" + std::to_string(t.tSpinDoubles) + " TSD)",
         FormatCommaInt(t.spins),
         static_cast<float>(t.spins) / static_cast<float>(maxClears), Pink},
        {"Perfect clears", FormatCommaInt(t.perfects),
         std::min(1.f, static_cast<float>(t.perfects) / 10.f), HolidayGold},
        {"Longest combo", std::to_string(t.combo) + " chain",
         std::min(1.f, static_cast<float>(t.combo) / 12.f), Cherry},
        {"Avg lines / game",
         std::to_string(avgLines) + "  (" + std::to_string(t.sprints) +
             " sprints)",
         std::min(1.f, static_cast<float>(avgLines) / 60.f), Violet},
    }};
    const float colW = ((panelW - 32.f) - 12.f) * 0.5f;
    for (size_t idx = 0; idx < cards.size(); ++idx) {
      const int col = static_cast<int>(idx % 2);
      const int row = static_cast<int>(idx / 2);
      const float cx = (col == 0 ? -1.f : 1.f) * (colW * 0.5f + 6.f);
      const float cy = 62.f - static_cast<float>(row) * 66.f;
      const glm::vec2 c = at(cx, cy);
      const glm::vec2 sz = glm::vec2(colW, 56.f) * s;
      ui.renderer.DrawRoundedPanel(
          glm::round(c - sz * 0.5f), glm::round(sz),
          Alpha(Raised, 0.44f), 8.5f * s, std::max(1.f, 1.0f * s),
          Alpha(Edge, 0.45f), ui.projection);
      ui.Label(cards[idx].label, at(cx - colW * 0.5f + 12.f, cy + 10.f),
               11.5f * s, Muted, "Default", colW * 0.56f * s, 0.f);
      ui.Label(cards[idx].value, at(cx + colW * 0.5f - 12.f, cy + 10.f),
               12.5f * s, Paper, "Title", colW * 0.40f * s, 1.f);
      const float trackW = (colW - 24.f) * s;
      const float trackH = 6.5f * s;
      const glm::vec2 tp = at(cx - colW * 0.5f + 12.f, cy - 12.f);
      ui.renderer.DrawRoundedPanel(
          glm::round(tp), glm::round(glm::vec2(trackW, trackH)),
          Alpha(Ink, 0.55f), trackH * 0.5f, 0.f, Ink, ui.projection);
      const float fw = trackW * std::clamp(cards[idx].meterFrac, 0.f, 1.f) * animEase;
      if (fw > 1.f) {
        ui.renderer.DrawRoundedPanel(
            glm::round(tp),
            glm::round(glm::vec2(std::max(trackH, fw), trackH)),
            Alpha(cards[idx].accent, 0.90f), trackH * 0.5f, 0.f,
            cards[idx].accent, ui.projection);
      }
    }

    ui.Rect(at(0.f, -123.f), glm::vec2(panelW - 18.f, 1.2f) * s,
            Alpha(Edge, 0.50f));
    const std::string careerNote =
        "Doubles: " + FormatCommaInt(t.doubles) +
        "   ·   Triples: " + FormatCommaInt(t.triples) +
        "   ·   180° Flips: " + FormatCommaInt(t.flips180) +
        "   ·   Holds: " + FormatCommaInt(t.holds);
    ui.Label(careerNote, at(0.f, -146.f), 11.5f * s, Muted, "Default",
             (panelW - 28.f) * s);
  } else {
    // Achievements Page
    const auto unlocked = t.Unlocked();
    const size_t unlockedCount = static_cast<size_t>(
        std::count(unlocked.begin(), unlocked.end(), true));
    constexpr size_t perPage = 8;
    const size_t totalPages = (kAchievementCount + perPage - 1) / perPage;
    const size_t page =
        std::min<size_t>(static_cast<size_t>(std::max(0, m_achPage)),
                         totalPages - 1);
    const float invR = 1.f - m_recordAnim;
    const float animEase = ReducedMotion ? 1.f : (1.f - invR * invR * invR);

    // Top overall progress meter above main card
    const float pctFrac =
        static_cast<float>(unlockedCount) / static_cast<float>(kAchievementCount);
    const int pctInt = static_cast<int>(std::lround(pctFrac * 100.f));
    const std::string header =
        std::to_string(unlockedCount) + " / " +
        std::to_string(kAchievementCount) + " Unlocked  (" +
        std::to_string(pctInt) + "%)   ·   Page " +
        std::to_string(page + 1) + "/" + std::to_string(totalPages);
    ui.Label(header, at(0.f, 275.f), 13.f * s, Paper, "Title", 380.f * s);
    const float barW = 360.f * s;
    const float barH = 9.f * s;
    const glm::vec2 barPos = at(-180.f, 251.f);
    ui.renderer.DrawRoundedPanel(glm::round(barPos),
                                 glm::round(glm::vec2(barW, barH)),
                                 Alpha(Raised, 0.85f), barH * 0.5f,
                                 std::max(1.f, s), Alpha(Edge, 0.55f),
                                 ui.projection);
    if (pctFrac > 0.005f) {
      ui.renderer.DrawRoundedPanel(
          glm::round(barPos),
          glm::round(glm::vec2(std::max(barH, barW * pctFrac * animEase), barH)),
          HolidayGold, barH * 0.5f, 0.f, HolidayGold, ui.projection);
    }

    ui.Label("Achievement Gallery", at(-panelW * 0.5f + 22.f, 186.f), 16.f * s,
             Paper, "Title", 260.f * s, 0.f);
    ui.Label("Hover a badge to inspect   ·   Left / Right flips page",
             at(panelW * 0.5f - 22.f, 186.f), 11.f * s, Muted, "Default",
             280.f * s, 1.f);
    ui.Rect(at(0.f, 162.f), glm::vec2(panelW - 18.f, 1.2f) * s,
            Alpha(Edge, 0.45f));

    const size_t beginIdx = page * perPage;
    const size_t endIdx = std::min(beginIdx + perPage, kAchievementCount);
    for (size_t i = beginIdx; i < endIdx; ++i) {
      const size_t slot = i - beginIdx;
      const auto &cr = geo.achCardRects[slot];
      const bool done = unlocked[i];
      const bool hovered = (static_cast<int>(slot) == m_hoveredAchCard);
      const float delay = static_cast<float>(slot) * 0.03f;
      const float ct =
          ReducedMotion ? 1.f : std::clamp((m_recordAnim - delay) / 0.25f, 0.f, 1.f);
      const float ce = 1.f - (1.f - ct) * (1.f - ct) * (1.f - ct);
      const glm::vec2 c = cr.first + glm::vec2((1.f - ce) * 14.f * s, 0.f);
      const glm::vec4 cardAccent = done ? HolidayGold : Edge;
      const glm::vec4 fill =
          done ? Alpha(glm::mix(Raised, HolidayGold, 0.14f), hovered ? 0.92f : 0.72f)
               : Alpha(Raised, hovered ? 0.52f : 0.26f);
      const glm::vec4 border =
          hovered ? Tint(cardAccent, 0.3f) : Alpha(cardAccent, done ? 0.6f : 0.35f);
      ui.renderer.DrawRoundedPanel(
          glm::round(c - cr.second * 0.5f), glm::round(cr.second), fill,
          8.f * s, std::max(1.f, (done || hovered ? 1.4f : 0.9f) * s), border,
          ui.projection, done && !ReducedMotion ? 0.35f : 0.f,
          std::fmod(ticks * 0.3f, 1.f));

      const float leftX = c.x - cr.second.x * 0.5f + 24.f * s;
      const glm::vec2 iconBg{leftX, c.y};
      const glm::vec2 iconSz = glm::vec2(30.f, 30.f) * s;
      ui.renderer.DrawRoundedPanel(
          glm::round(iconBg - iconSz * 0.5f), glm::round(iconSz),
          Alpha(done ? HolidayGold : Ink, done ? 0.22f : 0.55f), 8.f * s, 0.f,
          Edge, ui.projection);
      ui.Icon(done ? ICON_FA_TROPHY : ICON_FA_LOCK, iconBg, 15.f * s,
              done ? HolidayGold : Alpha(Muted, 0.55f));

      const float textLeft = leftX + 24.f * s;
      const float titleW = cr.second.x - 62.f * s;
      ui.Label(kAchievementDefs[i].title, {textLeft, c.y + 9.f * s}, 12.f * s,
               done ? Paper : Muted, "Title", titleW, 0.f);
      ui.Label(std::string(kAchievementDefs[i].category) +
                   (done ? "   ·   Unlocked" : "   ·   Locked"),
               {textLeft, c.y - 10.f * s}, 10.f * s,
               done ? Lime : Alpha(Muted, 0.72f), "Default", titleW, 0.f);
    }

    ui.Rect(at(0.f, -123.f), glm::vec2(panelW - 18.f, 1.2f) * s,
            Alpha(Edge, 0.50f));
    std::string achFooter =
        std::to_string(unlockedCount) + " of " +
        std::to_string(kAchievementCount) +
        " milestones unlocked across Solo, Skill, Versus & Winter";
    if (m_hoveredAchCard >= 0 &&
        beginIdx + static_cast<size_t>(m_hoveredAchCard) < endIdx) {
      const size_t hi = beginIdx + static_cast<size_t>(m_hoveredAchCard);
      achFooter = std::string(kAchievementDefs[hi].category) + " Milestone: " +
                  kAchievementDefs[hi].title +
                  (unlocked[hi] ? "  [Completed]" : "  [Keep playing to unlock]");
    }
    ui.Label(achFooter, at(0.f, -146.f), 11.2f * s, Muted, "Default",
             (panelW - 28.f) * s);
  }
}

void MainMenuState::Render(Application *app, Renderer *renderer) {
  using namespace Theme;
  auto screen = app->GetFramebufferDimensions();
  float s = MenuScale(screen);
  auto at = [&](float x, float y) {
    return screen * .5f + glm::vec2(x, y) * s;
  };
  const Canvas bgUi{*renderer, *app->GetTextRenderer(),
                    RenderUtils::CreateUIProjection(screen)};
  renderer->BeginFrame(bgUi.projection);
  bgUi.Background(screen, true);
  app->RenderWinterBackdrop(screen);
  if (m_page == Page::Replace) {
    app->RenderWinterForeground(bgUi);
  }
  const float inv = 1.f - m_pageAnim;
  const float ease = ReducedMotion ? 1.f : (1.f - inv * inv * inv);
  const float slideY = ReducedMotion ? 0.f : -(1.f - ease) * 16.f * s;
  const Canvas ui{
      *renderer, *app->GetTextRenderer(),
      glm::translate(bgUi.projection, glm::vec3(0.f, slideY, 0.f))};
  if (m_page == Page::Home) {
    {
      const auto pillView = BuildOnlinePillView(app);
      const auto pillRect = ComputeOnlineStatusPillRect(app, screen, s);
      const glm::vec2 pos = glm::round(pillRect.first - pillRect.second * 0.5f);
      const glm::vec2 sz = glm::round(pillRect.second);
      const glm::vec4 fill =
          m_onlinePillHovered
              ? Alpha(glm::mix(Raised, pillView.accent, 0.22f), 0.94f)
              : Alpha(Surface, 0.84f);
      const glm::vec4 border =
          m_onlinePillHovered
              ? Tint(pillView.accent, 0.32f)
              : Alpha(pillView.accent, pillView.active ? 0.86f : 0.62f);
      ui.renderer.DrawRoundedPanel(
          pos, sz, fill, sz.y * 0.5f,
          std::max(1.f, (m_onlinePillHovered ? 1.6f : 1.2f) * s), border,
          ui.projection);
      const float iconX = pos.x + 17.f * s;
      const glm::vec4 iconCol =
          pillView.active ? pillView.accent
                          : (m_onlinePillHovered ? Paper : Muted);
      ui.Icon(pillView.icon, {iconX, pillRect.first.y}, 13.f * s, iconCol);
      const float textLeft = pos.x + 31.f * s;
      const float textMaxW = std::max(40.f * s, sz.x - 42.f * s);
      const glm::vec4 textCol =
          (m_onlinePillHovered || pillView.active) ? Paper : Muted;
      ui.Label(pillView.label, {textLeft, pillRect.first.y}, 12.f * s, textCol,
               "Default", textMaxW, 0.0f);
    }
    ui.Logo(at(0, 205), 500 * s);
    auto &scores = app->GetHighScoreManager()->GetScores();
    ui.Icon(ICON_FA_TROPHY, at(-95, 87), 20 * s, Pink);
    ui.Label("BEST", at(-47, 87), 13 * s, Muted, "Default");
    ui.Label(PaddedNumber(scores.empty() ? 0 : scores.front().score, 6),
             at(50, 87), 16 * s, Paper, "Title", 114 * s);
    for (int sign : {-1, 1}) {
      ui.Rect(at(static_cast<float>(sign * 151), 87), {55 * s, 2 * s}, Edge);
      ui.Rect(at(static_cast<float>(sign * 123), 87), glm::vec2(5 * s), Pink);
    }
    if (app->GetInputManager()->UsingGamepad()) {
      ui.Key("D-PAD", at(-115, -303), 68, s);
      ui.Label("Navigate", at(-42, -303), 11 * s, Muted, "Default");
      ui.Key(app->GetInputManager()->GamepadButtonName(
                 SDL_GAMEPAD_BUTTON_SOUTH, 0, true),
             at(48, -303), 58, s);
      ui.Label("Select", at(112, -303), 11 * s, Muted, "Default");
    } else {
      ui.Key(ICON_FA_ARROW_UP, at(-137, -303), 25, s, true);
      ui.Key(ICON_FA_ARROW_DOWN, at(-107, -303), 25, s, true);
      ui.Label("Navigate", at(-44, -303), 11 * s, Muted, "Default");
      ui.Key("ENTER", at(44, -303), 61, s);
      ui.Label("Select", at(112, -303), 11 * s, Muted, "Default");
    }
  } else if (m_page == Page::Play) {
    ui.Label("Choose mode", at(0, 322), 34 * s);
    ui.Label(descriptions[m_selected], at(0, 269), 14 * s, Muted, "Default",
             535 * s);
  } else if (m_page == Page::SoloSetup) {
    ui.Label(ModeName(m_soloConfig.mode), at(0, 286), 32 * s);
    ui.Label(m_editingSeed ? "Type digits (0-9)   /   Enter saves (empty = random)"
                           : "Left / right to customize   /   Enter starts",
             at(0, 232), 13 * s, Muted, "Default", 520 * s);
    if (m_soloConfig.mode == GameMode::Daily) {
      std::string seedStatus;
      glm::vec4 statusCol = Muted;
      const bool isToday =
          (m_soloConfig.dailyDate == 0 || m_soloConfig.dailyDate == DailySeed());
      switch (m_dailySeedStatus) {
      case DailySeedStatus::Loading:
        seedStatus = "Daily seed: Fetching...";
        statusCol = Tint(Blue, 0.35f);
        break;
      case DailySeedStatus::Verified:
        seedStatus = isToday ? "Daily seed: Server Verified"
                             : "Daily seed: Server Verified (Past date · Local only)";
        statusCol = isToday ? Lime : Tint(Blue, 0.35f);
        break;
      case DailySeedStatus::Fallback:
      case DailySeedStatus::None:
        seedStatus = "Daily seed: Offline Fallback";
        statusCol = HolidayGold;
        break;
      }
      ui.Label(seedStatus, at(0, 202), 11.5f * s, statusCol, "Default", 520 * s);
    }
  } else if (m_page == Page::Saved || m_page == Page::Replace)
    Saved(ui, screen, s);
  else
    Records(ui, screen, s);
  DrawButtons(ui, m_buttons, m_selected);
  if (m_page != Page::Replace) {
    app->RenderWinterForeground(bgUi);
  }
  renderer->EndFrame();
}

void MainMenuState::GatherWinterObstacles(Seasonal::WinterWorld &world) const {
  if (!m_app || m_page == Page::Replace) {
    return;
  }
  const glm::vec2 screen = m_app->GetFramebufferDimensions();
  const float s = MenuScale(screen);
  auto at = [&](float x, float y) {
    return screen * .5f + glm::vec2(x, y) * s;
  };
  uint32_t id = 1;
  float halfW = (m_page == Page::Home) ? 210.0f * s : 265.0f * s;
  if (m_page == Page::Home) {
    const auto pillRect = ComputeOnlineStatusPillRect(m_app, screen, s);
    world.RegisterObstacle(
        {pillRect.first, pillRect.second, true, true, false, id++});
  } else if (m_page == Page::Saved) {
    world.RegisterObstacle({at(0, 34), glm::vec2(452, 300) * s, true, true,
                            false, id++});
    if (!m_runs.empty() &&
        FindSlotConflict(m_app, m_runs[m_slot]->Mode()).has_value()) {
      world.RegisterObstacle({at(0, -159), glm::vec2(452, 72) * s, true, true,
                              false, id++});
    }
  } else if (m_page == Page::Records || m_page == Page::Stats ||
             m_page == Page::Achievements) {
    const auto geo = ComputeRecordsGeometry(screen, s);
    world.RegisterObstacle({geo.cardCenter, geo.cardSize, true, true,
                            false, id++});
    if (m_page == Page::Records) {
      const float scopeW = std::min(geo.panelW, 420.f);
      world.RegisterObstacle(
          {at(0.f, 304.f), glm::vec2(scopeW, 26.f) * s, true, true, false, id++});
      const float barW = std::min(geo.panelW, 640.f);
      world.RegisterObstacle(
          {at(0.f, 268.f), glm::vec2(barW, 32.f) * s, true, true, false, id++});
      if (m_recordScope != RecordScope::Local) {
        const float periodW = std::min(geo.panelW, 520.f);
        world.RegisterObstacle(
            {at(0.f, 231.f), glm::vec2(periodW, 24.f) * s, true, true, false, id++});
      }
    }
    halfW = geo.panelW * 0.52f * s;
  }
  for (const auto &b : m_buttons) {
    world.RegisterObstacle({b.center, b.size, true, true, false, id++});
  }
  world.ConfigureSceneDecor(m_page == Page::Home
                                ? Seasonal::DecorSceneKind::MenuHome
                                : Seasonal::DecorSceneKind::MenuSub,
                            screen, halfW);
}

void MainMenuState::Saved(const Theme::Canvas &ui, glm::vec2 screen,
                          float s) const {
  using namespace Theme;
  auto at = [&](float x, float y) {
    return screen * .5f + glm::vec2(x, y) * s;
  };
  const auto &game = *m_runs[m_slot];
  auto mode = game.Mode();
  if (m_page == Page::Replace) {
    ui.Dialog(screen, glm::vec2(480, 282) * s, s);
    ui.Label("Start over?", at(0, 80), 30 * s, Paper);
    ui.Label(m_replaceFailed ? "Unable to remove this save."
                             : std::string("Your saved ") + ModeName(mode) +
                                   " run will be lost.",
             at(0, 12), 13 * s, Muted, "Default", 430 * s);
    return;
  }

  ui.Label("Saved runs", at(0, 320), 34 * s);
  ui.Label(ModeName(mode), at(0, 244), 22 * s, Pink, "Title", 302 * s);
  if (mode == GameMode::Daily) {
    auto date = std::to_string(game.Seed());
    if (date.size() == 8 && date.rfind("20", 0) == 0)
      date = date.substr(0, 4) + "-" + date.substr(4, 2) + "-" +
             date.substr(6) + " UTC";
    else
      date = "Seed #" + date;
    ui.Label(date, at(0, 207), 12 * s, Muted, "Default");
  } else if (m_runs.size() > 1) {
    for (int i = 0; i < int(m_runs.size()); ++i)
      ui.Rect(at((static_cast<float>(i) -
                  static_cast<float>(m_runs.size() - 1) * .5f) *
                     20.f,
                 206),
              glm::vec2(13, 4) * s, i == m_slot ? Lime : Edge);
  }
  ui.Panel(at(0, 34), glm::vec2(452, 300) * s, s);
  ui.Panel(at(-128, 34), glm::vec2(144, 272) * s, s, BoardWell, Edge);
  auto cell = [&](int x, int y, glm::vec4 color) {
    if (y >= Grid::BUFFER_ZONE)
      ui.Rect(at(-128.f + (static_cast<float>(x) - 4.5f) * 13.f,
                 34.f + (9.5f - static_cast<float>(y - Grid::BUFFER_ZONE)) * 13.f),
              glm::vec2(11.6f) * s, color);
  };
  for (int y = Grid::BUFFER_ZONE; y < Grid::ACTUAL_HEIGHT; ++y) {
    for (int x = 0; x < Grid::WIDTH; ++x) {
      int value = game.GetGrid().getCell(x, y);
      cell(x, y, value ? TetrisCell::PieceColor(Color(value - 1)) : Surface);
    }
  }
  if (game.CanAct()) {
    const auto &piece = game.Current();
    for (auto block : piece.GetBlocks())
      cell(piece.GetX() + block.x, piece.GetY() + block.y,
           TetrisCell::PieceColor(piece.GetColor()));
  }

  const auto ms = game.ElapsedMs();
  const bool ultra = mode == GameMode::Ultra;
  ui.Label("Score", at(82, 145), 13 * s, Lime);
  ui.Label(PaddedNumber(game.GetScore(), 6), at(82, 109), 26 * s, Paper,
           "Title", 220 * s);
  ui.Rect(at(82, 79), glm::vec2(214, 1.5f) * s, Edge);
  auto stat = [&](const char *label, const std::string &value, float y) {
    ui.Label(label, at(-23, y), 14 * s, Muted, "Default", 90 * s, 0);
    ui.Label(value, at(187, y), 15 * s, Paper, "Default", 111 * s, 1);
  };
  stat(ultra ? "Time left" : "Played", FormatTime(ultra ? 120000 - ms : ms),
       53);
  stat("Lines",
       std::to_string(game.GetLinesCleared()) +
           (mode == GameMode::Sprint
                ? (" / " + std::to_string(game.GoalLines()))
                : ""),
       18);
  stat("Level", std::to_string(game.GetLevel()), -17);
  ui.Rect(at(82, -43), glm::vec2(214, 1.5f) * s, Edge);
  ui.Label("Next", at(-23, -79), 12 * s, Pink, "Title", 48 * s, 0);
  for (int i = 0; i < 5; ++i)
    RenderUtils::RenderPiecePreview(&ui.renderer, game.GetNextPiece(i),
                                    at(static_cast<float>(50 + 31 * i), -79),
                                    7.4f * s);
  if (const auto conflict = FindSlotConflict(m_app, mode)) {
    const glm::vec2 bannerCenter = at(0, -159);
    const glm::vec2 bannerSize = glm::vec2(452, 72) * s;
    ui.renderer.DrawRoundedPanel(
        glm::round(bannerCenter - bannerSize * 0.5f), glm::round(bannerSize),
        Alpha(glm::mix(Raised, HolidayGold, 0.14f), 0.92f), 10.f * s,
        std::max(1.2f, 1.5f * s), Alpha(HolidayGold, 0.85f), ui.projection);
    ui.Icon(ICON_FA_BELL, at(-204, -139), 13.f * s, HolidayGold);
    const std::string title =
        m_conflictNotice.empty()
            ? "Cloud checkpoint conflict — choose version"
            : m_conflictNotice;
    ui.Label(title, at(-186, -139), 12.f * s, HolidayGold, "Title", 392.f * s,
             0.f);
    ui.Label("Local: " + FormatConflictSummary(conflict->local),
             at(-204, -158), 11.2f * s, Lime, "Default", 412.f * s, 0.f);
    ui.Label("Cloud: " + FormatConflictSummary(conflict->remote),
             at(-204, -176), 11.2f * s, Tint(Blue, 0.45f), "Default",
             412.f * s, 0.f);
    ui.Label(m_runs.size() > 1
                 ? "Left / right switches runs  ·  Keep Both in Settings -> Account"
                 : "Keep Both is also available in Settings -> Account",
             at(0, -322), 11.5f * s, Muted, "Default", 450.f * s);
  } else if (m_runs.size() > 1) {
    ui.Label("Left / right to switch runs", at(0, -319), 13 * s, Muted,
             "Default", 415 * s);
  }
}
