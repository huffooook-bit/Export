import { buildRbxmx } from "./rbxmx.js";

const treeOf = (b) => b?.tree ?? b?.nodes;
const safeFile = (s) => String(s || "model").replace(/[^\w\-. ]+/g, "_").slice(0, 60) || "model";
const OC = "https://apis.roblox.com/assets/v1";

export function registerExport(app, { ah, rateLimit }) {
  const limit = rateLimit(30, 60_000);

  app.post("/api/export/rbxmx", limit, ah(async (req, res) => {
    const tree = treeOf(req.body), name = String(req.body?.name || req.body?.displayName || "Model").slice(0, 100);
    if (!Array.isArray(tree) || !tree.length) return res.status(400).json({ error: "Thiếu tree (mảng node)" });
    let xml;
    try { xml = buildRbxmx(tree, { name }); } catch (e) { return res.status(400).json({ error: e.message }); }
    res.set({ "Content-Type": "application/xml; charset=utf-8", "Content-Disposition": `attachment; filename="${safeFile(name)}.rbxmx"`, "Access-Control-Expose-Headers": "Content-Disposition" });
    res.send(xml);
  }));

  // Đưa model lên Roblox bằng Open Cloud. apiKey chỉ dùng trong request này, không lưu, không ghi log.
  app.post("/api/export/roblox", limit, ah(async (req, res) => {
    const b = req.body || {}, apiKey = String(b.apiKey || "").trim(), creatorId = String(b.creatorId || "").trim();
    const creatorType = /^g/i.test(String(b.creatorType || "")) ? "Group" : "User";
    const displayName = String(b.displayName || "").trim().slice(0, 50), description = String(b.description || "").slice(0, 1000);
    const tree = treeOf(b);
    if (!apiKey) return res.status(400).json({ error: "Thiếu apiKey" });
    if (!/^\d{1,19}$/.test(creatorId)) return res.status(400).json({ error: "creatorId phải là số" });
    if (!displayName) return res.status(400).json({ error: "Thiếu displayName" });
    if (!Array.isArray(tree) || !tree.length) return res.status(400).json({ error: "Thiếu tree (mảng node)" });
    let xml;
    try { xml = buildRbxmx(tree, { name: displayName }); } catch (e) { return res.status(400).json({ error: e.message }); }

    const form = new FormData();
    form.append("request", JSON.stringify({ assetType: "Model", displayName, description, creationContext: { creator: creatorType === "Group" ? { groupId: creatorId } : { userId: creatorId } } }));
    form.append("fileContent", new Blob([xml], { type: "model/x-rbxm" }), safeFile(displayName) + ".rbxmx");

    const call = async (url, opts) => {
      let r;
      try { r = await fetch(url, { ...opts, headers: { "x-api-key": apiKey }, signal: AbortSignal.timeout(30000) }); }
      catch { const e = new Error("Không kết nối được Roblox Open Cloud"); e.status = 502; throw e; }
      const j = await r.json().catch(() => ({}));
      if (!r.ok) {
        const e = new Error(`Roblox từ chối (HTTP ${r.status}): ${j.message || j.error || j.code || "lỗi không rõ"}`);
        e.status = r.status === 401 || r.status === 403 ? 400 : 502; throw e;
      }
      return j;
    };

    let op = await call(`${OC}/assets`, { method: "POST", body: form });
    const opId = String(op.path || "").replace(/^operations\//, "");
    for (let i = 0; i < 12 && !op.done && opId; i++) {
      await new Promise((r) => setTimeout(r, 1500));
      op = await call(`${OC}/operations/${encodeURIComponent(opId)}`, { method: "GET" });
    }
    if (op.done && op.error) return res.status(422).json({ error: "Upload thất bại: " + (op.error.message || JSON.stringify(op.error)), operationId: opId });
    const assetId = op.response?.assetId ?? String(op.response?.path || "").replace(/^assets\//, "") ?? null;
    if (op.done && assetId) return res.json({ done: true, assetId: String(assetId), operationId: opId, message: `Đã đưa lên Roblox. Asset ID: ${assetId}` });
    res.status(202).json({ done: false, operationId: opId, message: "Roblox đang xử lý, kiểm tra lại trong Creator Dashboard sau ít phút." });
  }));
}
