-- The same game can appear in a sync slot and on the leaderboard. An r2
-- replay fits in one chunk. Bytes 1..6 hold its own timestamp. The remaining
-- bytes can be shared when they match exactly within the same account.
ALTER TABLE object_chunks ADD COLUMN replay_group TEXT;

-- The tail narrows the lookup. Always compare the entire body before sharing.
CREATE INDEX idx_replay_tail ON object_chunks(substr(payload, -12))
  WHERE object_key GLOB 'd1:r2:*' AND length(payload) >= 256;
CREATE INDEX idx_replay_group ON object_chunks(replay_group, length(payload))
  WHERE replay_group IS NOT NULL;

CREATE TRIGGER share_replay AFTER INSERT ON object_chunks
WHEN NEW.object_key GLOB 'd1:r2:*' AND length(NEW.payload) >= 256
BEGIN
  UPDATE object_chunks
  SET replay_group = coalesce(original.replay_group, original.object_key),
      payload = substr(NEW.payload, 1, 6)
  FROM object_chunks AS original
  WHERE object_chunks.rowid = NEW.rowid
    AND original.object_key GLOB 'd1:r2:*' AND length(original.payload) >= 256
    AND substr(original.payload, -12) = substr(NEW.payload, -12)
    AND original.user_id = NEW.user_id AND original.rowid <> NEW.rowid
    AND substr(original.payload, 7) = substr(NEW.payload, 7);

  -- On the first match, give the original the same stable group id.
  UPDATE object_chunks SET replay_group = object_key
  WHERE object_key = (SELECT replay_group FROM object_chunks WHERE rowid = NEW.rowid)
    AND replay_group IS NULL AND user_id = NEW.user_id;
END;

-- Move the shared body to one survivor before retention or a foreign-key
-- cascade removes its current owner. The group id survives the original key.
CREATE TRIGGER retain_replay BEFORE DELETE ON object_chunks
WHEN OLD.replay_group IS NOT NULL AND length(OLD.payload) > 6
BEGIN
  UPDATE object_chunks
  SET payload = CAST(payload || substr(OLD.payload, 7) AS BLOB)
  WHERE rowid = (
    SELECT rowid FROM object_chunks
    WHERE replay_group = OLD.replay_group AND user_id = OLD.user_id
      AND length(payload) = 6 LIMIT 1
  );
END;
