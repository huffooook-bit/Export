// Server gọi thẳng API của Roblox (toolbox-service, thumbnails, assetdelivery) rồi trả JSON gọn cho client.
const CATEGORIES = { models: 10, decals: 13, audio: 3 };
const TB = "https://apis.roblox.com/toolbox-service/v1";
const UA = { "User-Agent": "MiniStudio-Server/1.0", Accept: "application/json" };

const cache = new Map();
async function cached(key, ttlMs, fn) {
  const hit = cache.get(key);
  if (hit && hit.exp > Date.now()) return hit.val;
  const val = await fn();
  cache.set(key, { val, exp: Date.now() + ttlMs });
  if (cache.size > 500) for (const [k, v] of cache) if (v.exp < Date.now()) cache.delete(k);
  return val;
}
class UpstreamError extends Error { constructor(msg, status = 502) { super(msg); this.status = status; } }

async function rjson(url) {
  let r;
  try { r = await fetch(url, { headers: UA, signal: AbortSignal.timeout(12000) }); }
  catch { throw new UpstreamError("Không kết nối được Roblox"); }
  if (r.status === 429) throw new UpstreamError("Roblox đang giới hạn tốc độ, thử lại sau ít giây", 429);
  if (!r.ok) throw new UpstreamError("Roblox trả lỗi HTTP " + r.status);
  return r.json();
}

async function details(ids) {
  if (!ids.length) return new Map();
  const j = await cached("d:" + ids.join(","), 300_000, () => rjson(`${TB}/items/details?assetIds=${ids.join(",")}`));
  const m = new Map();
  for (const x of j.data || []) m.set(String(x.asset?.id), { id: String(x.asset?.id), name: x.asset?.name || "", description: x.asset?.description || "", creator: x.creator?.name || "Roblox", creatorId: x.creator?.id ?? null });
  return m;
}
async function thumbs(ids) {
  if (!ids.length) return new Map();
  const j = await cached("t:" + ids.join(","), 600_000, () => rjson(`https://thumbnails.roblox.com/v1/assets?assetIds=${ids.join(",")}&returnPolicy=PlaceHolder&size=150x150&format=Png`));
  const m = new Map();
  for (const x of j.data || []) if (x.targetId && x.imageUrl) m.set(String(x.targetId), x.imageUrl);
  return m;
}

export function registerToolbox(app, { db, requireAuth, ah, rateLimit }) {
  const limit = rateLimit(120, 60_000);

  app.get("/api/toolbox/search", limit, ah(async (req, res) => {
    const keyword = String(req.query.keyword || "").trim().slice(0, 100);
    const type = CATEGORIES[String(req.query.category || "models")];
    if (!type) return res.status(400).json({ error: "category phải là: " + Object.keys(CATEGORIES).join(", ") });
    const lim = Math.min(30, Math.max(1, parseInt(req.query.limit) || 20));
    const cursor = String(req.query.cursor || "");
    const url = `${TB}/marketplace/${type}?limit=${lim}&keyword=${encodeURIComponent(keyword)}` + (cursor ? `&pageCursor=${encodeURIComponent(cursor)}` : "");
    const j = await cached("s:" + url, 120_000, () => rjson(url));
    const ids = (j.data || []).map((x) => String(x.id)).filter((x) => /^\d+$/.test(x));
    const [d, t] = await Promise.all([details(ids), thumbs(ids).catch(() => new Map())]);
    const items = ids.map((id) => ({ id, name: d.get(id)?.name || "Asset " + id, creator: d.get(id)?.creator || "Roblox", thumbnail: t.get(id) || "" }));
    res.json({ items, nextCursor: j.nextPageCursor || null });
  }));

  app.get("/api/toolbox/assets/:assetId", limit, ah(async (req, res) => {
    const id = req.params.assetId;
    if (!/^\d{1,19}$/.test(id)) return res.status(400).json({ error: "assetId không hợp lệ" });
    const [d, t] = await Promise.all([details([id]), thumbs([id]).catch(() => new Map())]);
    const info = d.get(id);
    if (!info) return res.status(404).json({ error: "Không tìm thấy asset" });
    const out = { ...info, thumbnail: t.get(id) || "" };
    if (String(req.query.include || "").split(",").includes("xml")) {
      try {
        const r = await fetch(`https://assetdelivery.roblox.com/v1/asset/?id=${id}`, { headers: { "User-Agent": UA["User-Agent"] }, redirect: "follow", signal: AbortSignal.timeout(20000) });
        if (!r.ok) out.xmlError = "assetdelivery HTTP " + r.status;
        else {
          const buf = Buffer.from(await r.arrayBuffer());
          if (buf.length > 12 * 1024 * 1024) out.xmlError = "Asset quá lớn (>12MB)";
          else {
            const head = buf.subarray(0, 16).toString("latin1");
            if (head.startsWith("<roblox!")) out.xmlError = "Asset ở dạng nhị phân (.rbxm), chưa chuyển sang XML được";
            else if (head.includes("<roblox")) out.xml = buf.toString("utf8");
            else out.xmlError = "Nội dung không phải model Roblox";
          }
        }
      } catch { out.xmlError = "Không tải được nội dung asset từ Roblox"; }
    }
    res.json(out);
  }));

  // Inventory riêng của từng tài khoản (lưu ở DB của server)
  app.get("/api/toolbox/inventory", requireAuth, ah(async (req, res) => {
    res.json({ items: (await db.listInventory(req.user.id)).map((x) => ({ id: x.assetId, name: x.name || "Asset " + x.assetId, creator: x.creator || "Roblox", thumbnail: x.thumbnail || "" })) });
  }));
  app.post("/api/toolbox/inventory", requireAuth, ah(async (req, res) => {
    const b = req.body || {}, assetId = String(b.assetId ?? "");
    if (!/^\d{1,19}$/.test(assetId)) return res.status(400).json({ error: "assetId không hợp lệ" });
    const s = (v) => (v == null ? null : String(v).slice(0, 300));
    res.status(201).json({ item: await db.addInventory(req.user.id, { assetId, name: s(b.name), creator: s(b.creator), thumbnail: s(b.thumbnail ?? b.thumb) }) });
  }));
  app.delete("/api/toolbox/inventory/:assetId", requireAuth, ah(async (req, res) => {
    if (!/^\d{1,19}$/.test(req.params.assetId)) return res.status(400).json({ error: "assetId không hợp lệ" });
    if (!(await db.removeInventory(req.user.id, req.params.assetId))) return res.status(404).json({ error: "Không có trong inventory" });
    res.json({ ok: true });
  }));
}
export { UpstreamError };
