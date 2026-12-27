-- Logical quota covers current saves and ranked replays, regardless of codec
-- or bucket. Filtering by user_id uses the users PK and each existing user index.
CREATE VIEW user_storage AS
SELECT u.id AS user_id,
       (SELECT coalesce(sum(size_bytes), 0) FROM sync_manifests WHERE user_id = u.id) AS save_bytes,
       (SELECT coalesce(sum(size_bytes), 0) FROM replays WHERE user_id = u.id) AS replay_bytes,
       26214400 AS max_bytes
FROM users AS u;

-- Check the post-write state in the publishing transaction. This also covers
-- two different slots or a ranked submission racing a sync upload.
CREATE TRIGGER quota_save_insert AFTER INSERT ON sync_manifests
BEGIN
  SELECT RAISE(ABORT, 'storage_quota_exceeded') FROM user_storage
    WHERE user_id = NEW.user_id AND save_bytes + replay_bytes > max_bytes;
END;

CREATE TRIGGER quota_save_update AFTER UPDATE OF size_bytes, user_id ON sync_manifests
WHEN NEW.size_bytes > OLD.size_bytes OR NEW.user_id <> OLD.user_id
BEGIN
  SELECT RAISE(ABORT, 'storage_quota_exceeded') FROM user_storage
    WHERE user_id = NEW.user_id AND save_bytes + replay_bytes > max_bytes;
END;

CREATE TRIGGER quota_replay_insert AFTER INSERT ON replays
BEGIN
  SELECT RAISE(ABORT, 'storage_quota_exceeded') FROM user_storage
    WHERE user_id = NEW.user_id AND save_bytes + replay_bytes > max_bytes;
END;

CREATE TRIGGER quota_replay_update AFTER UPDATE OF size_bytes, user_id ON replays
WHEN NEW.size_bytes > OLD.size_bytes OR NEW.user_id <> OLD.user_id
BEGIN
  SELECT RAISE(ABORT, 'storage_quota_exceeded') FROM user_storage
    WHERE user_id = NEW.user_id AND save_bytes + replay_bytes > max_bytes;
END;
