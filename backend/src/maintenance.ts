import { Env } from "./types";
import { invalidateLeaderboardCache } from "./leaderboards/routes";
import { drainDrive } from "./drive";

export const GUEST_LIFETIME = 90 * 86400000;

export async function maintainAccounts(env: Env, now = Date.now()) {
  // The D1-only staging deployment uses cascading deletes. Do not leave R2
  // objects behind if a future deployment switches to an external bucket.
  if (env.SAVE_STORAGE !== "r2" && !env.SAVES_BUCKET) {
    const removed = await env.DB.prepare(
      `DELETE FROM users WHERE is_guest=1 AND id IN (
          SELECT user_id FROM guest_activity WHERE seen_at<=? ORDER BY seen_at LIMIT 20
       ) AND NOT EXISTS (SELECT 1 FROM oauth_links WHERE user_id=users.id)`
    ).bind(now - GUEST_LIFETIME).run();
    if (removed.meta.changes) invalidateLeaderboardCache();
  }
  await drainDrive(env, now);
}
