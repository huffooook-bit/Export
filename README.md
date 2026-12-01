# Mini Studio Server

Express + Postgres. Có: đăng nhập Roblox (OAuth 2.0 + PKCE xử lý ở server), lưu/mở map theo tài khoản, Toolbox (server gọi thẳng API Roblox), xuất `.rbxmx` và đưa model lên Roblox bằng Open Cloud.

## Triển khai lên Railway
1. Đẩy thư mục này lên một repo GitHub, rồi Railway → **New Project → Deploy from GitHub repo**.
2. Trong project, **+ New → Database → PostgreSQL**. Vào service của server → **Variables** → thêm `DATABASE_URL` = `${{Postgres.DATABASE_URL}}`.
3. Service server → **Settings → Networking → Generate Domain** để có địa chỉ công khai.
4. Tạo OAuth app: [Creator Dashboard](https://create.roblox.com/dashboard/credentials) → **OAuth 2.0 Apps → Create**.
   - Redirect URL: `https://<domain-railway>/api/auth/roblox/callback` (phải giống 100%)
   - Scopes: `openid`, `profile`
   - Lấy **Client ID** và **Client Secret**.
5. Thêm biến môi trường cho service server:

| Biến | Giá trị |
|---|---|
| `ROBLOX_CLIENT_ID` | Client ID của OAuth app |
| `ROBLOX_CLIENT_SECRET` | Client Secret của OAuth app |
| `PUBLIC_URL` | `https://<domain-railway>` (bỏ trống thì dùng `RAILWAY_PUBLIC_DOMAIN`) |
| `ALLOWED_ORIGINS` | Địa chỉ trang web chứa client, ví dụ `https://tenban.github.io` (nhiều địa chỉ cách nhau dấu phẩy) |

6. Trong file client, sửa `API_BASE` thành `https://<domain-railway>` nếu domain khác.

Kiểm tra: mở `https://<domain-railway>/api/health` → phải thấy `"storage":"postgres"` và `"loginConfigured":true`.

## Chạy thử trên máy
```
npm install
cp .env.example .env   # rồi điền; nạp bằng: node --env-file=.env src/server.js
npm start
```
Không có `DATABASE_URL` thì dữ liệu lưu vào `data/db.json` (chỉ để thử, Railway sẽ mất khi redeploy).

## API
Đăng nhập dùng token phiên dạng chuỗi ngẫu nhiên (không phải JWT), gửi qua header `Authorization: Bearer <token>`.

| Endpoint | Cần đăng nhập | Mô tả |
|---|---|---|
| `GET /api/auth/roblox/login?return_to=<url trang client>` | | Chuyển sang Roblox; xong quay về `return_to#session=<token>` (lỗi: `#auth_error=...`) |
| `GET /api/auth/me`, `POST /api/auth/logout` | ✔ | Thông tin tài khoản / đăng xuất |
| `GET /api/projects` | ✔ | `{ projects:[{id,name,createdAt,updatedAt}] }` |
| `POST /api/projects` `{name,tree}` | ✔ | Tạo mới (201); trùng tên thì ghi đè (200). Trả `{project}` |
| `GET /api/projects/:id` | ✔ | `{ project:{id,name,tree,...} }` |
| `PUT /api/projects/:id` `{name?,tree?}` | ✔ | Cập nhật (409 nếu đổi sang tên đã có) |
| `DELETE /api/projects/:id` | ✔ | Xóa |
| `GET /api/toolbox/search?keyword&category=models&limit&cursor` | | `{ items:[{id,name,creator,thumbnail}], nextCursor }` |
| `GET /api/toolbox/assets/:assetId[?include=xml]` | | Chi tiết + thumbnail; `xml` nếu asset ở dạng XML tải được |
| `GET/POST /api/toolbox/inventory`, `DELETE /api/toolbox/inventory/:assetId` | ✔ | Inventory riêng của tài khoản |
| `POST /api/export/rbxmx` `{name,tree}` | | Trả file `.rbxmx` |
| `POST /api/export/roblox` `{apiKey,creatorId,creatorType,displayName,description,tree}` | | Upload Model qua Open Cloud; `apiKey` không được lưu hay ghi log |

`tree` là mảng node của client: `{cls,name,props,part:{color,size,pos,rot,material,transparency,anchored,canCollide,shape},kids:[...]}`.

## Giới hạn đã biết
- Xuất `.rbxmx`: hỗ trợ Part/Wedge/CornerWedge/Ball/Cylinder, Model, Folder, Script, màu, vật liệu, kích thước, vị trí, xoay. MeshPart (meshId), Sky, Lighting, v.v. chưa được xuất; service (Workspace…) bị bỏ qua và lấy các object bên trong.
- Asset Toolbox dạng nhị phân `.rbxm` chưa chuyển sang XML được nên client dùng cấu trúc dự phòng.
- API key Open Cloud cần quyền `assets` (Read + Write) và IP của Railway không bị giới hạn.
