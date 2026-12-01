import crypto from "node:crypto";

const AUTH_URL = "https://apis.roblox.com/oauth/v1/authorize";
const TOKEN_URL = "https://apis.roblox.com/oauth/v1/token";
const INFO_URL = "https://apis.roblox.com/oauth/v1/userinfo";
const b64u = (buf) => Buffer.from(buf).toString("base64url");

export const allowedOrigins = () => (process.env.ALLOWED_ORIGINS || "").split(",").map((s) => s.trim().replace(/\/$/, "")).filter((s) => s && s !== "*");
export const publicUrl = () => (process.env.PUBLIC_URL || (process.env.RAILWAY_PUBLIC_DOMAIN ? "https://" + process.env.RAILWAY_PUBLIC_DOMAIN : "")).replace(/\/$/, "");

// return_to phải thuộc một origin trong ALLOWED_ORIGINS, nếu không token đăng nhập có thể bị gửi tới trang lạ
function safeReturnTo(raw) {
  try {
    const u = new URL(raw);
    if (!allowedOrigins().includes(u.origin)) return null;
    u.hash = ""; u.search = "";
    return u.toString();
  } catch { return null; }
}
const back = (returnTo, params) => returnTo + "#" + new URLSearchParams(params).toString();

export function makeAuth(db) {
  const bearer = (req) => { const m = /^Bearer\s+(.+)$/i.exec(req.headers.authorization || ""); return m ? m[1].trim() : ""; };

  async function requireAuth(req, res, next) {
    try {
      const token = bearer(req);
      const user = token ? await db.userBySession(token) : null;
      if (!user) return res.status(401).json({ error: "Cần đăng nhập Roblox" });
      req.user = user; req.sessionToken = token; next();
    } catch (e) { next(e); }
  }

  function register(app) {
    app.get("/api/auth/roblox/login", async (req, res, next) => {
      try {
        const cid = process.env.ROBLOX_CLIENT_ID, base = publicUrl();
        if (!cid || !process.env.ROBLOX_CLIENT_SECRET) return res.status(500).json({ error: "Server chưa cấu hình ROBLOX_CLIENT_ID / ROBLOX_CLIENT_SECRET" });
        if (!base) return res.status(500).json({ error: "Server chưa có PUBLIC_URL" });
        if (!allowedOrigins().length) return res.status(500).json({ error: "Server chưa cấu hình ALLOWED_ORIGINS" });
        const returnTo = safeReturnTo(String(req.query.return_to || ""));
        if (!returnTo) return res.status(400).json({ error: "return_to không nằm trong ALLOWED_ORIGINS" });
        const verifier = b64u(crypto.randomBytes(48)), state = b64u(crypto.randomBytes(24)), nonce = b64u(crypto.randomBytes(16));
        await db.putState(state, verifier, returnTo);
        const q = new URLSearchParams({
          client_id: cid, redirect_uri: base + "/api/auth/roblox/callback", scope: "openid profile", response_type: "code",
          code_challenge: b64u(crypto.createHash("sha256").update(verifier).digest()), code_challenge_method: "S256", state, nonce
        });
        res.redirect(AUTH_URL + "?" + q);
      } catch (e) { next(e); }
    });

    app.get("/api/auth/roblox/callback", async (req, res) => {
      const st = req.query.state ? await db.takeState(String(req.query.state)).catch(() => null) : null;
      if (!st) return res.status(400).send("Phiên đăng nhập hết hạn hoặc không hợp lệ. Quay lại trang web và đăng nhập lại.");
      const fail = (msg) => res.redirect(back(st.returnTo, { auth_error: msg }));
      try {
        if (req.query.error) return fail(String(req.query.error_description || req.query.error));
        const tr = await fetch(TOKEN_URL, {
          method: "POST", headers: { "Content-Type": "application/x-www-form-urlencoded" },
          body: new URLSearchParams({
            grant_type: "authorization_code", code: String(req.query.code || ""), code_verifier: st.verifier,
            client_id: process.env.ROBLOX_CLIENT_ID, client_secret: process.env.ROBLOX_CLIENT_SECRET, redirect_uri: publicUrl() + "/api/auth/roblox/callback"
          })
        });
        const tj = await tr.json().catch(() => ({}));
        if (!tr.ok || !tj.access_token) return fail(tj.error_description || tj.error || "Roblox từ chối đổi mã (HTTP " + tr.status + ")");
        const ur = await fetch(INFO_URL, { headers: { Authorization: "Bearer " + tj.access_token } });
        if (!ur.ok) return fail("Không lấy được thông tin tài khoản (HTTP " + ur.status + ")");
        const info = await ur.json();
        if (!info.sub) return fail("Roblox không trả về ID người dùng");
        const user = { id: String(info.sub), name: info.preferred_username || info.name || String(info.sub), displayName: info.nickname || info.name || info.preferred_username || String(info.sub), picture: info.picture || "" };
        await db.upsertUser(user);
        const ttl = Math.max(1, Number(process.env.SESSION_DAYS) || 30) * 86400_000;
        const session = await db.createSession(user.id, ttl);
        res.redirect(back(st.returnTo, { session }));
      } catch (e) { console.error("oauth callback:", e.message); fail("Lỗi server khi đăng nhập"); }
    });

    app.get("/api/auth/me", requireAuth, (req, res) => res.json({ user: req.user }));
    app.post("/api/auth/logout", requireAuth, async (req, res, next) => {
      try { await db.deleteSession(req.sessionToken); res.json({ ok: true }); } catch (e) { next(e); }
    });
  }
  return { requireAuth, register };
}
