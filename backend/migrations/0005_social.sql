-- Phase 5: Friendships, blocks, and social privacy support

CREATE TABLE IF NOT EXISTS friendships (
  user_id TEXT NOT NULL REFERENCES users(id) ON DELETE CASCADE,
  friend_id TEXT NOT NULL REFERENCES users(id) ON DELETE CASCADE,
  status TEXT NOT NULL CHECK(status IN ('pending', 'accepted', 'blocked')),
  requester_id TEXT NOT NULL REFERENCES users(id) ON DELETE CASCADE,
  created_at INTEGER NOT NULL,
  updated_at INTEGER NOT NULL,
  PRIMARY KEY (user_id, friend_id),
  CHECK (user_id < friend_id)
);

CREATE INDEX IF NOT EXISTS idx_friendships_user_status
  ON friendships (user_id, status);

CREATE INDEX IF NOT EXISTS idx_friendships_friend_status
  ON friendships (friend_id, status);

CREATE INDEX IF NOT EXISTS idx_users_handle_lower
  ON users (lower(handle));
