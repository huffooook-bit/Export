import { isUuid, ConflictError } from "./db.js";

const cleanName = (n) => String(n ?? "").trim().slice(0, 100);
const validTree = (t) => Array.isArray(t) && t.length > 0 && t.length <= 50;

export function registerProjects(app, { db, requireAuth, ah }) {
  app.get("/api/projects", requireAuth, ah(async (req, res) => {
    res.json({ projects: await db.listProjects(req.user.id) });
  }));

  // Tạo mới; nếu đã có project cùng tên thì ghi đè (client dùng tên làm khóa khi lưu lại)
  app.post("/api/projects", requireAuth, ah(async (req, res) => {
    const name = cleanName(req.body?.name), tree = req.body?.tree;
    if (!name) return res.status(400).json({ error: "Thiếu name" });
    if (!validTree(tree)) return res.status(400).json({ error: "tree phải là mảng node (cây phân cấp) không rỗng" });
    const { project, created } = await db.upsertProject(req.user.id, name, tree);
    res.status(created ? 201 : 200).json({ project });
  }));

  const withId = (fn) => ah(async (req, res) => {
    if (!isUuid(req.params.id)) return res.status(404).json({ error: "Không tìm thấy project" });
    await fn(req, res);
  });

  app.get("/api/projects/:id", requireAuth, withId(async (req, res) => {
    const p = await db.getProject(req.user.id, req.params.id);
    if (!p) return res.status(404).json({ error: "Không tìm thấy project" });
    res.json({ project: p });
  }));

  app.put("/api/projects/:id", requireAuth, withId(async (req, res) => {
    const name = req.body?.name === undefined ? undefined : cleanName(req.body.name), tree = req.body?.tree;
    if (name === "") return res.status(400).json({ error: "name không được rỗng" });
    if (tree !== undefined && !validTree(tree)) return res.status(400).json({ error: "tree phải là mảng node không rỗng" });
    if (name === undefined && tree === undefined) return res.status(400).json({ error: "Không có gì để cập nhật" });
    try {
      const p = await db.updateProject(req.user.id, req.params.id, { name, tree });
      if (!p) return res.status(404).json({ error: "Không tìm thấy project" });
      res.json({ project: p });
    } catch (e) { if (e instanceof ConflictError) return res.status(409).json({ error: e.message }); throw e; }
  }));

  app.delete("/api/projects/:id", requireAuth, withId(async (req, res) => {
    if (!(await db.deleteProject(req.user.id, req.params.id))) return res.status(404).json({ error: "Không tìm thấy project" });
    res.json({ ok: true });
  }));
}
