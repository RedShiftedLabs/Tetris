-- Refresh tokens are sealed with a Worker secret, never returned to clients.
CREATE TABLE drive_grants (
  user_id TEXT PRIMARY KEY REFERENCES users(id) ON DELETE CASCADE,
  subject TEXT NOT NULL UNIQUE, sealed_token TEXT NOT NULL
);
CREATE TABLE drive_pending (
  user_id TEXT NOT NULL REFERENCES drive_grants(user_id) ON DELETE CASCADE,
  slot_key TEXT NOT NULL, retry_at INTEGER NOT NULL DEFAULT 0,
  PRIMARY KEY(user_id,slot_key)
);
CREATE INDEX drive_pending_due ON drive_pending(retry_at);
CREATE TABLE drive_cleanup (
  file_id TEXT PRIMARY KEY, user_id TEXT NOT NULL REFERENCES drive_grants(user_id) ON DELETE CASCADE,
  retry_at INTEGER NOT NULL DEFAULT 0
);
CREATE INDEX drive_cleanup_due ON drive_cleanup(retry_at);
CREATE TRIGGER drive_backfill AFTER INSERT ON drive_grants
BEGIN
  INSERT OR IGNORE INTO drive_pending(user_id,slot_key)
    SELECT user_id,slot_key FROM sync_manifests WHERE user_id=NEW.user_id AND r2_key GLOB 'd1:*';
END;
CREATE TRIGGER drive_first AFTER INSERT ON sync_manifests
WHEN NEW.r2_key GLOB 'd1:*' AND EXISTS(SELECT 1 FROM drive_grants WHERE user_id=NEW.user_id)
BEGIN
  INSERT OR IGNORE INTO drive_pending(user_id,slot_key) VALUES(NEW.user_id,NEW.slot_key);
END;
CREATE TRIGGER drive_update AFTER UPDATE OF r2_key ON sync_manifests
WHEN NEW.r2_key GLOB 'd1:*' AND EXISTS(SELECT 1 FROM drive_grants WHERE user_id=NEW.user_id)
BEGIN
  INSERT OR IGNORE INTO drive_pending(user_id,slot_key) VALUES(NEW.user_id,NEW.slot_key);
END;
CREATE TRIGGER drive_replaced AFTER UPDATE OF r2_key ON sync_manifests
WHEN OLD.r2_key GLOB 'drive:*' AND OLD.r2_key<>NEW.r2_key
BEGIN
  INSERT INTO drive_cleanup(file_id,user_id) VALUES(substr(OLD.r2_key,7),OLD.user_id);
END;
