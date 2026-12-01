import crypto from "node:crypto";
import fs from "node:fs";
import path from "node:path";

const sha = (s) => crypto.createHash("sha256").update(s).digest("hex");
const newToken = () => crypto.randomBytes(32).toString("base64url");
export const isUuid = (s) => /^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$/i.test(String(s));

const projOut = (r, withTree) => ({
  id: r.id, name: r.name, createdAt: r.created_at, updatedAt: r.updated_at, ...(withTree ? { tree: r.tree } : {})
});
const userOut = (r) => r && ({ id: String(r.id), name: r.name, displayName: r.display_name, picture: r.picture || "" });
const invOut = (r) => ({ assetId: String(r.asset_id), name: r.name, creator: r.creator, thumbnail: r.thumbnail, addedAt: r.added_at });

export class ConflictError extends Error {}

/* ---------------------------- PostgreSQL ---------------------------- */
async function pgDb(url) {
  const pg = (await import("pg")).default;
  const local = /railway\.internal|localhost|127\.0\.0\.1/.test(url) || process.env.PGSSL === "disable";
  const pool = new pg.Pool({ connectionString: url, ssl: local ? false : { rejectUnauthorized: false }, max: 8 });
  await pool.query(`
    CREATE TABLE IF NOT EXISTS users (id BIGINT PRIMARY KEY, name TEXT NOT NULL, display_name TEXT, picture TEXT, created_at TIMESTAMPTZ DEFAULT now());
    CREATE TABLE IF NOT EXISTS sessions (token_hash TEXT PRIMARY KEY, user_id BIGINT NOT NULL REFERENCES users(id) ON DELETE CASCADE, expires_at TIMESTAMPTZ NOT NULL);
    CREATE TABLE IF NOT EXISTS oauth_states (state TEXT PRIMARY KEY, verifier TEXT NOT NULL, return_to TEXT NOT NULL, created_at TIMESTAMPTZ DEFAULT now());
    CREATE TABLE IF NOT EXISTS projects (
      id UUID PRIMARY KEY DEFAULT gen_random_uuid(), user_id BIGINT NOT NULL REFERENCES users(id) ON DELETE CASCADE,
      name TEXT NOT NULL, tree JSONB NOT NULL, created_at TIMESTAMPTZ DEFAULT now(), updated_at TIMESTAMPTZ DEFAULT now(),
      UNIQUE (user_id, name));
    CREATE TABLE IF NOT EXISTS inventory (
      user_id BIGINT NOT NULL REFERENCES users(id) ON DELETE CASCADE, asset_id BIGINT NOT NULL,
      name TEXT, creator TEXT, thumbnail TEXT, added_at TIMESTAMPTZ DEFAULT now(), PRIMARY KEY (user_id, asset_id));
  `);
  const q = (sql, params) => pool.query(sql, params).then((r) => r.rows);
  return {
    kind: "postgres",
    async cleanup() {
      await q("DELETE FROM sessions WHERE expires_at < now()");
      await q("DELETE FROM oauth_states WHERE created_at < now() - interval '15 minutes'");
    },
    async upsertUser(u) {
      await q(`INSERT INTO users (id,name,display_name,picture) VALUES ($1,$2,$3,$4)
               ON CONFLICT (id) DO UPDATE SET name=$2, display_name=$3, picture=$4`, [u.id, u.name, u.displayName, u.picture]);
    },
    async createSession(userId, ttlMs) {
      const token = newToken();
      await q("INSERT INTO sessions (token_hash,user_id,expires_at) VALUES ($1,$2,$3)", [sha(token), userId, new Date(Date.now() + ttlMs)]);
      return token;
    },
    async userBySession(token) {
      const r = await q(`SELECT u.* FROM sessions s JOIN users u ON u.id=s.user_id WHERE s.token_hash=$1 AND s.expires_at>now()`, [sha(token)]);
      return userOut(r[0]);
    },
    async deleteSession(token) { await q("DELETE FROM sessions WHERE token_hash=$1", [sha(token)]); },
    async putState(state, verifier, returnTo) { await q("INSERT INTO oauth_states (state,verifier,return_to) VALUES ($1,$2,$3)", [state, verifier, returnTo]); },
    async takeState(state) {
      const r = await q("DELETE FROM oauth_states WHERE state=$1 AND created_at > now() - interval '10 minutes' RETURNING verifier, return_to", [state]);
      return r[0] ? { verifier: r[0].verifier, returnTo: r[0].return_to } : null;
    },
    async listProjects(uid) { return (await q("SELECT id,name,created_at,updated_at FROM projects WHERE user_id=$1 ORDER BY updated_at DESC", [uid])).map((r) => projOut(r)); },
    async getProject(uid, id) { const r = await q("SELECT * FROM projects WHERE id=$1 AND user_id=$2", [id, uid]); return r[0] ? projOut(r[0], true) : null; },
    async upsertProject(uid, name, tree) {
      const r = await q(`INSERT INTO projects (user_id,name,tree) VALUES ($1,$2,$3::jsonb)
        ON CONFLICT (user_id,name) DO UPDATE SET tree=EXCLUDED.tree, updated_at=now() RETURNING *, (xmax = 0) AS inserted`, [uid, name, JSON.stringify(tree)]);
      return { project: projOut(r[0], true), created: r[0].inserted };
    },
    async updateProject(uid, id, { name, tree }) {
      try {
        const r = await q(`UPDATE projects SET name=COALESCE($3,name), tree=COALESCE($4::jsonb,tree), updated_at=now()
          WHERE id=$1 AND user_id=$2 RETURNING *`, [id, uid, name ?? null, tree ? JSON.stringify(tree) : null]);
        return r[0] ? projOut(r[0], true) : null;
      } catch (e) { if (e.code === "23505") throw new ConflictError("Đã có project khác trùng tên"); throw e; }
    },
    async deleteProject(uid, id) { return (await q("DELETE FROM projects WHERE id=$1 AND user_id=$2 RETURNING id", [id, uid])).length > 0; },
    async listInventory(uid) { return (await q("SELECT * FROM inventory WHERE user_id=$1 ORDER BY added_at DESC LIMIT 500", [uid])).map(invOut); },
    async addInventory(uid, it) {
      const r = await q(`INSERT INTO inventory (user_id,asset_id,name,creator,thumbnail) VALUES ($1,$2,$3,$4,$5)
        ON CONFLICT (user_id,asset_id) DO UPDATE SET name=COALESCE(EXCLUDED.name,inventory.name), creator=COALESCE(EXCLUDED.creator,inventory.creator),
        thumbnail=COALESCE(EXCLUDED.thumbnail,inventory.thumbnail) RETURNING *`, [uid, it.assetId, it.name, it.creator, it.thumbnail]);
      return invOut(r[0]);
    },
    async removeInventory(uid, assetId) { return (await q("DELETE FROM inventory WHERE user_id=$1 AND asset_id=$2 RETURNING asset_id", [uid, assetId])).length > 0; }
  };
}

/* ------------------- File JSON (chỉ để chạy thử trên máy) ------------------- */
function fileDb() {
  const file = process.env.DATA_FILE || path.join(process.cwd(), "data", "db.json");
  let d = { users: {}, sessions: {}, states: {}, projects: [], inventory: [] };
  try { d = { ...d, ...JSON.parse(fs.readFileSync(file, "utf8")) }; } catch {}
  let timer = null;
  const save = () => { clearTimeout(timer); timer = setTimeout(() => { fs.mkdirSync(path.dirname(file), { recursive: true }); fs.writeFileSync(file, JSON.stringify(d)); }, 200); };
  const now = () => new Date().toISOString();
  return {
    kind: "file",
    async cleanup() {
      for (const [k, v] of Object.entries(d.sessions)) if (v.expires < Date.now()) delete d.sessions[k];
      for (const [k, v] of Object.entries(d.states)) if (v.t < Date.now() - 900000) delete d.states[k];
      save();
    },
    async upsertUser(u) { d.users[u.id] = { id: u.id, name: u.name, display_name: u.displayName, picture: u.picture }; save(); },
    async createSession(userId, ttlMs) { const t = newToken(); d.sessions[sha(t)] = { userId: String(userId), expires: Date.now() + ttlMs }; save(); return t; },
    async userBySession(token) { const s = d.sessions[sha(token)]; return s && s.expires > Date.now() ? userOut(d.users[s.userId]) : null; },
    async deleteSession(token) { delete d.sessions[sha(token)]; save(); },
    async putState(state, verifier, returnTo) { d.states[state] = { verifier, returnTo, t: Date.now() }; save(); },
    async takeState(state) { const s = d.states[state]; delete d.states[state]; save(); return s && s.t > Date.now() - 600000 ? { verifier: s.verifier, returnTo: s.returnTo } : null; },
    async listProjects(uid) { return d.projects.filter((p) => p.user_id === String(uid)).sort((a, b) => b.updated_at.localeCompare(a.updated_at)).map((r) => projOut(r)); },
    async getProject(uid, id) { const r = d.projects.find((p) => p.id === id && p.user_id === String(uid)); return r ? projOut(r, true) : null; },
    async upsertProject(uid, name, tree) {
      let r = d.projects.find((p) => p.user_id === String(uid) && p.name === name), created = false;
      if (r) { r.tree = tree; r.updated_at = now(); }
      else { r = { id: crypto.randomUUID(), user_id: String(uid), name, tree, created_at: now(), updated_at: now() }; d.projects.push(r); created = true; }
      save(); return { project: projOut(r, true), created };
    },
    async updateProject(uid, id, { name, tree }) {
      const r = d.projects.find((p) => p.id === id && p.user_id === String(uid)); if (!r) return null;
      if (name && name !== r.name && d.projects.some((p) => p.user_id === r.user_id && p.name === name)) throw new ConflictError("Đã có project khác trùng tên");
      if (name) r.name = name; if (tree) r.tree = tree; r.updated_at = now(); save(); return projOut(r, true);
    },
    async deleteProject(uid, id) { const n = d.projects.length; d.projects = d.projects.filter((p) => !(p.id === id && p.user_id === String(uid))); save(); return d.projects.length < n; },
    async listInventory(uid) { return d.inventory.filter((x) => x.user_id === String(uid)).sort((a, b) => b.added_at.localeCompare(a.added_at)).map(invOut); },
    async addInventory(uid, it) {
      let r = d.inventory.find((x) => x.user_id === String(uid) && x.asset_id === String(it.assetId));
      if (!r) { r = { user_id: String(uid), asset_id: String(it.assetId), added_at: now() }; d.inventory.push(r); }
      r.name = it.name ?? r.name; r.creator = it.creator ?? r.creator; r.thumbnail = it.thumbnail ?? r.thumbnail; save(); return invOut(r);
    },
    async removeInventory(uid, assetId) { const n = d.inventory.length; d.inventory = d.inventory.filter((x) => !(x.user_id === String(uid) && x.asset_id === String(assetId))); save(); return d.inventory.length < n; }
  };
}

export async function createDb() {
  const url = process.env.DATABASE_URL;
  const db = url ? await pgDb(url) : fileDb();
  await db.cleanup();
  setInterval(() => db.cleanup().catch(() => {}), 3600_000).unref();
  return db;
}
