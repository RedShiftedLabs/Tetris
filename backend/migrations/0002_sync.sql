-- Phase 2: Cloud save manifests and deduplicated sync events

CREATE TABLE IF NOT EXISTS sync_manifests (
  user_id TEXT NOT NULL REFERENCES users(id) ON DELETE CASCADE,
  slot_key TEXT NOT NULL,
  revision INTEGER NOT NULL,
  sha256 TEXT NOT NULL,
  size_bytes INTEGER NOT NULL,
  r2_key TEXT NOT NULL,
  updated_at INTEGER NOT NULL,
  updated_device_id TEXT,
  PRIMARY KEY (user_id, slot_key)
);

CREATE TABLE IF NOT EXISTS sync_events (
  user_id TEXT NOT NULL REFERENCES users(id) ON DELETE CASCADE,
  event_id TEXT NOT NULL,
  kind TEXT NOT NULL,
  payload_json TEXT NOT NULL,
  created_at INTEGER NOT NULL,
  PRIMARY KEY (user_id, event_id)
);

CREATE INDEX IF NOT EXISTS idx_sync_events_user_created
  ON sync_events (user_id, created_at);
