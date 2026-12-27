-- No account identifiers, friend IDs, replay hashes or payloads survive here.
CREATE TABLE retired_scores (
  id TEXT PRIMARY KEY, player_name TEXT NOT NULL, mode INTEGER NOT NULL,
  sub_key INTEGER NOT NULL, start_level INTEGER NOT NULL, difficulty INTEGER NOT NULL,
  ruleset INTEGER NOT NULL, game_version INTEGER NOT NULL, period_type TEXT NOT NULL,
  period_key TEXT NOT NULL, score INTEGER NOT NULL, lines INTEGER NOT NULL,
  level INTEGER NOT NULL, duration_ms INTEGER NOT NULL, created_at INTEGER NOT NULL
);
CREATE INDEX archived_score_rank ON retired_scores
  (mode,sub_key,difficulty,ruleset,game_version,period_type,period_key,score DESC,duration_ms,created_at);
CREATE INDEX archived_time_rank ON retired_scores
  (mode,sub_key,difficulty,ruleset,game_version,period_type,period_key,duration_ms,score DESC,created_at);

CREATE TRIGGER archive_guest BEFORE DELETE ON users WHEN OLD.is_guest = 1
BEGIN
  INSERT INTO retired_scores
    SELECT lower(hex(randomblob(16))),player_name,mode,sub_key,start_level,difficulty,
      ruleset,game_version,period_type,period_key,score,lines,level,duration_ms,created_at
    FROM leaderboard_entries WHERE user_id = OLD.id AND verified = 1;
END;

CREATE VIEW global_scores AS
  SELECT id,user_id,player_name,mode,sub_key,start_level,difficulty,ruleset,game_version,
    period_type,period_key,score,lines,level,duration_ms,created_at,replay_id,replay_sha256
  FROM leaderboard_entries
  UNION ALL
  SELECT id,'',player_name,mode,sub_key,start_level,difficulty,ruleset,game_version,
    period_type,period_key,score,lines,level,duration_ms,created_at,'','' FROM retired_scores;

-- Keep expiration indexed without scanning users or sessions on every tick.
CREATE TABLE guest_activity (
  user_id TEXT PRIMARY KEY REFERENCES users(id) ON DELETE CASCADE,
  seen_at INTEGER NOT NULL
);
CREATE INDEX guest_age ON guest_activity(seen_at);
INSERT INTO guest_activity
  SELECT u.id,max(u.created_at,coalesce(max(d.last_seen_at),0))
  FROM users u LEFT JOIN devices d ON d.user_id=u.id WHERE u.is_guest=1 GROUP BY u.id;
CREATE TRIGGER track_guest AFTER INSERT ON users WHEN NEW.is_guest=1
BEGIN
  INSERT INTO guest_activity VALUES(NEW.id,NEW.created_at);
END;
CREATE TRIGGER graduate_guest AFTER UPDATE OF is_guest ON users WHEN NEW.is_guest=0
BEGIN
  DELETE FROM guest_activity WHERE user_id=NEW.id;
END;
CREATE TRIGGER guest_refresh AFTER UPDATE OF last_seen_at ON devices
BEGIN
  UPDATE guest_activity SET seen_at=NEW.last_seen_at WHERE user_id=NEW.user_id AND seen_at<NEW.last_seen_at;
END;
CREATE TRIGGER forget_oauth_states BEFORE DELETE ON users
BEGIN
  DELETE FROM oauth_states WHERE authorized_user_id=OLD.id;
END;
CREATE INDEX oauth_authorized_user ON oauth_states(authorized_user_id);
