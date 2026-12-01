import express from "express";
import cors from "cors";
import { createDb } from "./db.js";
import { makeAuth, allowedOrigins, publicUrl } from "./auth.js";
import { registerProjects } from "./projects.js";
import { registerToolbox } from "./toolbox.js";
import { registerExport } from "./exporter.js";

const db = await createDb();
const app = express();
app.set("trust proxy", 1);

const origins = allowedOrigins();
app.use(cors({
  origin: origins.length ? origins : true,
  methods: ["GET", "POST", "PUT", "DELETE", "OPTIONS"],
  allowedHeaders: ["Content-Type", "Authorization"], maxAge: 86400
}));
app.use(express.json({ limit: "25mb" }));

const ah = (fn) => (req, res, next) => Promise.resolve(fn(req, res, next)).catch(next);

// Giới hạn tốc độ đơn giản theo IP (trong bộ nhớ)
function rateLimit(max, windowMs) {
  const hits = new Map();
  setInterval(() => { const t = Date.now(); for (const [k, v] of hits) if (v.reset < t) hits.delete(k); }, windowMs).unref();
  return (req, res, next) => {
    const t = Date.now(), h = hits.get(req.ip);
    if (!h || h.reset < t) { hits.set(req.ip, { n: 1, reset: t + windowMs }); return next(); }
    if (++h.n > max) return res.status(429).json({ error: "Gửi quá nhiều yêu cầu, thử lại sau ít giây" });
    next();
  };
}

const auth = makeAuth(db);
const ctx = { db, requireAuth: auth.requireAuth, ah, rateLimit };

app.get(["/", "/api/health"], (req, res) => res.json({ ok: true, service: "ministudio-server", storage: db.kind, loginConfigured: !!(process.env.ROBLOX_CLIENT_ID && process.env.ROBLOX_CLIENT_SECRET) }));
auth.register(app);
registerProjects(app, ctx);
registerToolbox(app, ctx);
registerExport(app, ctx);

app.use("/api", (req, res) => res.status(404).json({ error: "Không có endpoint " + req.method + " " + req.path }));
app.use((err, req, res, next) => {
  if (err.type === "entity.too.large") return res.status(413).json({ error: "Dữ liệu quá lớn (tối đa 25MB)" });
  if (err.type === "entity.parse.failed") return res.status(400).json({ error: "Body không phải JSON hợp lệ" });
  const status = err.status && err.status >= 400 && err.status < 600 ? err.status : 500;
  if (status === 500) console.error(req.method, req.path, err);
  res.status(status).json({ error: status === 500 ? "Lỗi server" : err.message });
});

const port = Number(process.env.PORT) || 3000;
app.listen(port, "0.0.0.0", () => console.log(`Server chạy cổng ${port} | lưu trữ: ${db.kind} | public: ${publicUrl() || "(chưa đặt PUBLIC_URL)"} | origins: ${origins.join(", ") || "(tất cả)"}`));
