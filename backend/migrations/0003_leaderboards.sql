-- Phase 3: Verified global/friends leaderboards, Daily Challenges, and replays

CREATE TABLE IF NOT EXISTS daily_challenges (
  day_key TEXT PRIMARY KEY,          -- 'YYYY-MM-DD' UTC
  seed INTEGER NOT NULL,             -- unsigned 32-bit PRNG seed (1..4294967295)
  ruleset INTEGER NOT NULL DEFAULT 0,
  starts_at INTEGER NOT NULL,        -- UTC midnight ms inclusive
  ends_at INTEGER NOT NULL           -- UTC 23:59:59.999 ms inclusive
);

CREATE TABLE IF NOT EXISTS replays (
  id TEXT PRIMARY KEY,               -- UUIDv4
  user_id TEXT NOT NULL REFERENCES users(id) ON DELETE CASCADE,
  mode INTEGER NOT NULL,             -- 0=Marathon, 1=Sprint, 2=Ultra, 4=Daily
  sub_key INTEGER NOT NULL DEFAULT 0,-- Sprint: 20|40|100; Daily: YYYYMMDD; others: 0
  seed INTEGER NOT NULL,             -- uint32 seed recorded in .tsav
  score INTEGER NOT NULL,            -- verified game.GetScore()
  lines INTEGER NOT NULL,            -- verified game.GetLinesCleared()
  duration_ms INTEGER NOT NULL,      -- verified game.ElapsedMs()
  sha256 TEXT NOT NULL,              -- lowercase hex SHA-256 of raw .tsav file
  size_bytes INTEGER NOT NULL,
  r2_key TEXT NOT NULL,              -- 'replays/{userId}/{replayId}.tsav'
  game_version INTEGER NOT NULL DEFAULT 1,
  verified INTEGER NOT NULL DEFAULT 1,
  created_at INTEGER NOT NULL
);

CREATE INDEX IF NOT EXISTS idx_replays_user_created
  ON replays (user_id, created_at DESC);

CREATE UNIQUE INDEX IF NOT EXISTS idx_replays_user_sha256
  ON replays (user_id, sha256);

CREATE TABLE IF NOT EXISTS leaderboard_entries (
  id TEXT PRIMARY KEY,
  user_id TEXT NOT NULL REFERENCES users(id) ON DELETE CASCADE,
  player_name TEXT NOT NULL,         -- Sanitized replay tag (max 20 chars)
  mode INTEGER NOT NULL,             -- 0=Marathon, 1=Sprint, 2=Ultra, 4=Daily
  sub_key INTEGER NOT NULL DEFAULT 0,-- Sprint: 20|40|100; others: 0
  start_level INTEGER NOT NULL DEFAULT 1,
  difficulty INTEGER NOT NULL DEFAULT 0,
  ruleset INTEGER NOT NULL DEFAULT 0,
  game_version INTEGER NOT NULL DEFAULT 1,
  period_type TEXT NOT NULL CHECK(period_type IN ('daily','weekly','seasonal','all_time')),
  period_key TEXT NOT NULL,          -- 'YYYY-MM-DD' | 'YYYY-Www' | 'YYYY-Qn' | 'all'
  score INTEGER NOT NULL,            -- verified points (game.GetScore())
  lines INTEGER NOT NULL,
  level INTEGER NOT NULL,
  duration_ms INTEGER NOT NULL,      -- verified ElapsedMs()
  replay_id TEXT NOT NULL REFERENCES replays(id) ON DELETE CASCADE,
  replay_sha256 TEXT NOT NULL,
  verified INTEGER NOT NULL DEFAULT 1,
  created_at INTEGER NOT NULL
);

-- One best entry per user per segmented bucket (prevents top-100 flooding)
CREATE UNIQUE INDEX IF NOT EXISTS idx_lb_user_bucket
  ON leaderboard_entries (
    user_id, mode, sub_key, difficulty, ruleset, game_version, period_type, period_key
  );

-- Score-ranked index (Marathon, Ultra, Daily)
CREATE INDEX IF NOT EXISTS idx_lb_rank_score
  ON leaderboard_entries (
    mode, sub_key, difficulty, ruleset, game_version, period_type, period_key,
    score DESC, duration_ms ASC, created_at ASC
  );

-- Time-ranked index (Sprint: lowest duration_ms wins, tie-break higher score)
CREATE INDEX IF NOT EXISTS idx_lb_rank_sprint
  ON leaderboard_entries (
    mode, sub_key, difficulty, ruleset, game_version, period_type, period_key,
    duration_ms ASC, score DESC, created_at ASC
  );
