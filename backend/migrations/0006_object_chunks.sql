-- The existing r2_key columns now hold either a legacy R2 path or a d1: key.
-- Only saves have revisions. Ranked replays follow the lifetime of their row.
CREATE TABLE object_chunks (
  object_key TEXT NOT NULL,
  part INTEGER NOT NULL CHECK (part >= 0),
  user_id TEXT NOT NULL REFERENCES users(id) ON DELETE CASCADE,
  slot_key TEXT,
  revision INTEGER,
  replay_id TEXT REFERENCES replays(id) ON DELETE CASCADE,
  codec TEXT NOT NULL CHECK (codec IN ('raw', 'deflate')),
  payload BLOB NOT NULL CHECK (length(payload) BETWEEN 1 AND 131072),
  PRIMARY KEY (object_key, part),
  CHECK ((slot_key IS NOT NULL AND revision IS NOT NULL AND replay_id IS NULL)
      OR (slot_key IS NULL AND revision IS NULL AND replay_id IS NOT NULL))
);
CREATE INDEX idx_chunks_slot ON object_chunks(user_id, slot_key, revision);
CREATE INDEX idx_chunks_replay ON object_chunks(replay_id) WHERE replay_id IS NOT NULL;
