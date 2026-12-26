-- Phase 4: Online multiplayer match results and participant history

CREATE TABLE IF NOT EXISTS matches (
  id TEXT PRIMARY KEY,               -- UUIDv4
  room_code TEXT NOT NULL,
  rules INTEGER NOT NULL CHECK(rules IN (0, 1)), -- 0=Battle, 1=Race
  seed INTEGER NOT NULL,             -- uint32 deterministic seed
  winner_seat INTEGER NOT NULL CHECK(winner_seat IN (0, 1, 2)), -- 0/1 seat, 2=draw
  end_reason TEXT NOT NULL,          -- 'completed' | 'forfeit_disconnect' | 'forfeit_leave' | 'draw'
  duration_ms INTEGER NOT NULL,
  validated INTEGER NOT NULL DEFAULT 1,
  started_at INTEGER NOT NULL,
  ended_at INTEGER NOT NULL
);

CREATE INDEX IF NOT EXISTS idx_matches_ended_at
  ON matches (ended_at DESC);

CREATE TABLE IF NOT EXISTS match_participants (
  match_id TEXT NOT NULL REFERENCES matches(id) ON DELETE CASCADE,
  user_id TEXT NOT NULL REFERENCES users(id) ON DELETE CASCADE,
  seat INTEGER NOT NULL CHECK(seat IN (0, 1)),
  handle TEXT NOT NULL,
  score INTEGER NOT NULL DEFAULT 0,
  lines INTEGER NOT NULL DEFAULT 0,
  attacks_sent INTEGER NOT NULL DEFAULT 0,
  result TEXT NOT NULL CHECK(result IN ('win', 'loss', 'draw')),
  PRIMARY KEY (match_id, user_id)
);

CREATE INDEX IF NOT EXISTS idx_match_participants_user
  ON match_participants (user_id, match_id);
