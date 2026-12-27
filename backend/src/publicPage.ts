const home = `
<h1>RedShiftedLabs Tetris</h1>
<p>Play a quick sprint or settle in for a marathon. Track your personal best, compare scores with friends and pick up a saved game on another computer.</p>
<p><a class="button" href="https://github.com/RedShiftedLabs/Tetris/releases/latest">Download for Mac, Windows or Linux</a></p>
<h2>Take your progress with you</h2>
<p>Play as a guest or choose Google in the game's account settings. Google sign-in identifies your player profile. With your permission, the game uses its private Google Drive folder to save and restore progress, settings and replays across devices. It cannot browse your other Drive files.</p>`;

const privacy = `
<h1>Privacy policy</h1>
<p>RedShiftedLabs Tetris · 27 December 2026</p>
<h2>Playing online</h2>
<p>RedShiftedLabs uses Cloudflare to run online play and cloud sync. We process IP addresses for rate limiting and keep account and device identifiers, sessions, activity times, profile details, friends, scores and game data to provide these features. Other players can see your public profile, leaderboard entries and shared replays. Choose a nickname you are comfortable sharing.</p>
<h2>Google sign-in and Drive</h2>
<p>We request basic profile and email access to identify your account. We store your Google account identifier and a hash of your email address. We store an encrypted refresh token so the service can sync while you are away.</p>
<p>We use Google Drive only to create, read, update and delete game saves in this game's hidden app data folder. We cannot browse other Drive files. Saves include your game progress, settings, records and replays. We keep a copy in Cloudflare D1 until we download the Drive copy and verify it. Sync metadata, including file references and checksums, stays in D1.</p>
<p>We use Google user data only for account and save features. We do not sell it or use it for advertising. Google and Cloudflare process data to provide these services.</p>
<h2>Retention and deletion</h2>
<p>We keep linked account data while your account exists. To remove your online account and cloud saves, choose Delete account in Settings under Account while Drive is connected. Local saves remain on your device. You can <a href="https://myaccount.google.com/connections">revoke Google access</a> at any time. Revoking access stops Drive sync and may require reconnection to retrieve or delete saves.</p>
<p>Uninstalling leaves guest cloud saves and scores in place. After 90 days of inactivity, guest saves expire and verified scores remain under your nickname. Deleting a guest account in the game immediately removes both its cloud saves and leaderboard entries. Linking Google keeps scores and moves saves only after verification.</p>`;

export function publicPage(path: "/" | "/privacy", method: string, contact?: string) {
  const email = contact && /^[\w.+-]+@[\w.-]+$/.test(contact) ? contact : undefined;
  const html = `<!doctype html>
<html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>${path === "/" ? "" : "Privacy policy · "}RedShiftedLabs Tetris</title>
<style>
body{background:#0d0b23;color:#e1e1fa;font:1.1rem/1.65 system-ui;margin:auto;max-width:42rem;padding:6vh 6vw}
nav,footer{display:flex;flex-wrap:wrap;gap:1rem;justify-content:space-between;font-size:1rem}
h1,h2{color:white;line-height:1.1;margin-top:1.6em}h1{font-size:clamp(2rem,7vw,3.6rem);letter-spacing:-.04em}
a{color:#c6baff}nav a:first-child{color:#bcf95e;font-weight:bold}
.button{display:inline-block;background:#bcf95e;color:#15102a;padding:.8rem 1rem;border-radius:.65rem;text-decoration:none;font-weight:700}
footer{margin-top:3rem;border-top:1px solid #514c73;padding-top:1rem;overflow-wrap:anywhere}
</style><nav><a href="/">RedShiftedLabs Tetris</a><a href="/privacy">Privacy policy</a></nav>
<main>${path === "/" ? home : privacy}</main>
<footer>Support and privacy${email ? `<a href="mailto:${email}">${email}</a>` : '<a href="https://github.com/RedShiftedLabs/Tetris">Project page</a>'}</footer></html>`;
  return new Response(method === "HEAD" ? null : html, { headers: {
    "Content-Type": "text/html; charset=utf-8",
    "Content-Security-Policy": "default-src 'none'; style-src 'unsafe-inline'; frame-ancestors 'none'; base-uri 'none'",
    "Referrer-Policy": "no-referrer",
    "X-Content-Type-Options": "nosniff",
  } });
}
