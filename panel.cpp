// Railway mini cho Termux: up file -> build/chạy -> xem địa chỉ và log
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cctype>
#include <string>

static const int PANEL = 8080, GAME = 3000;
static pid_t app = -1;

static std::string ip() {
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    sockaddr_in a{};
    a.sin_family = AF_INET; a.sin_port = htons(53);
    inet_pton(AF_INET, "8.8.8.8", &a.sin_addr);
    std::string r = "127.0.0.1";
    socklen_t n = sizeof a;
    if (connect(s, (sockaddr*)&a, n) == 0 && getsockname(s, (sockaddr*)&a, &n) == 0) r = inet_ntoa(a.sin_addr);
    close(s);
    return r;
}
static void stop() {
    if (app > 0) { kill(-app, SIGKILL); waitpid(app, nullptr, 0); app = -1; }
}
static std::string start(const std::string& f) {
    auto end = [&](const std::string& e) { return f.size() > e.size() && f.compare(f.size() - e.size(), e.size(), e) == 0; };
    std::string cmd;
    if (end(".js")) cmd = "{ [ ! -f package.json ] || [ -d node_modules ] || npm install; } && node " + f;
    else if (end(".py")) cmd = "python -u " + f;
    else if (end(".cpp")) cmd = "clang++ -std=c++17 -O2 -pthread *.cpp -o app.bin && ./app.bin";
    else return "File chạy phải là .js .py .cpp";
    if (access(("project/" + f).c_str(), F_OK) != 0) return "Chưa up file " + f;
    stop();
    app = fork();
    if (app == 0) {
        setpgid(0, 0);
        if (chdir("project") != 0) _exit(1);
        int log = open("log.txt", O_WRONLY | O_CREAT | O_TRUNC, 0600);
        dup2(log, 1); dup2(log, 2);
        setenv("PORT", std::to_string(GAME).c_str(), 1);
        execlp("sh", "sh", "-c", cmd.c_str(), (char*)nullptr);
        _exit(127);
    }
    setpgid(app, app);
    return "Đã chạy " + f + " — địa chỉ game: " + ip() + ":" + std::to_string(GAME);
}
static std::string readLog() {
    std::string s;
    if (FILE* f = fopen("project/log.txt", "rb")) {
        if (fseek(f, -4000, SEEK_END) != 0) rewind(f);
        char b[4000];
        s.assign(b, fread(b, 1, sizeof b, f));
        fclose(f);
    }
    return s;
}
static const char* PAGE = R"H(<!doctype html><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<style>body{margin:0;padding:16px;background:#101218;color:#e6e8ee;font-family:sans-serif}
button,label,select{display:block;box-sizing:border-box;width:100%;min-height:48px;margin:8px 0;border:0;border-radius:10px;background:#232733;color:#e6e8ee;font-size:16px;text-align:center;padding:12px}
.card{background:#171a22;border-radius:12px;padding:8px 12px;margin:8px 0}pre{white-space:pre-wrap;background:#07080b;border-radius:12px;padding:12px;min-height:200px}</style>
<h2>Server của tui</h2><label>＋ Chọn nhiều file<input type="file" id="f" multiple hidden></label>
<div class="card" id="list">Chưa chọn file nào</div>File chạy chính<select id="main"></select>
<button id="up" style="background:#3ecf8e;color:#06210f">▶ Up và chạy</button><button id="st">■ Dừng</button><p id="m"></p>Log<pre id="log"></pre>
<script>
const k = location.search, post = (u, body) => fetch(u, {method:"POST", body}).then(r => r.text());
f.onchange = () => { const a = [...f.files]; list.textContent = ""; main.textContent = "";
  for (const x of a) { const d = document.createElement("div"); d.textContent = x.name; list.append(d);
    if (/\.(js|py|cpp)$/.test(x.name)) main.add(new Option(x.name)); }
  const s = a.find(x => /^(server|main)\./.test(x.name)); if (s) main.value = s.name; };
up.onclick = async () => { if (!main.value) return m.textContent = "Chọn file trước";
  for (const x of f.files) { const r = await post("/up" + k + "&n=" + encodeURIComponent(x.name), x);
    if (r !== "ok") return m.textContent = x.name + ": " + r; }
  m.textContent = await post("/run" + k + "&n=" + encodeURIComponent(main.value)); };
st.onclick = async () => m.textContent = await post("/stop" + k);
setInterval(async () => log.textContent = await (await fetch("/log" + k)).text(), 1500);
</script>)H";

int main() {
    signal(SIGPIPE, SIG_IGN);
    unsigned char rnd[6];
    FILE* u = fopen("/dev/urandom", "rb");
    if (!u || fread(rnd, 1, 6, u) != 6) return 1;
    fclose(u);
    std::string key;
    for (unsigned char c : rnd) { char h[3]; snprintf(h, 3, "%02x", c); key += h; }

    int sv = socket(AF_INET, SOCK_STREAM, 0), yes = 1;
    fcntl(sv, F_SETFD, FD_CLOEXEC);
    setsockopt(sv, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
    sockaddr_in a{};
    a.sin_family = AF_INET; a.sin_port = htons(PANEL); a.sin_addr.s_addr = INADDR_ANY;
    if (bind(sv, (sockaddr*)&a, sizeof a) != 0 || listen(sv, 16) != 0) { perror("bind"); return 1; }
    printf("Mo trang nay (giu kin link):\n  http://127.0.0.1:%d/?k=%s\n  http://%s:%d/?k=%s\n",
           PANEL, key.c_str(), ip().c_str(), PANEL, key.c_str());
    fflush(stdout);

    while (true) {
        int c = accept(sv, nullptr, nullptr);
        if (c < 0) continue;
        fcntl(c, F_SETFD, FD_CLOEXEC);
        timeval tv{5, 0};
        setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
        std::string req;
        char buf[8192];
        size_t head = std::string::npos, len = 0;
        while (req.size() < 8 * 1024 * 1024) {
            ssize_t n = recv(c, buf, sizeof buf, 0);
            if (n <= 0) break;
            req.append(buf, n);
            if (head == std::string::npos && (head = req.find("\r\n\r\n")) != std::string::npos) {
                std::string h = req.substr(0, head);
                for (char& ch : h) ch = tolower((unsigned char)ch);
                size_t p = h.find("content-length:");
                if (p != std::string::npos) len = strtoul(h.c_str() + p + 15, nullptr, 10);
            }
            if (head != std::string::npos && req.size() >= head + 4 + len) break;
        }
        std::string line = req.substr(0, req.find("\r\n")), out = "Sai link", code = "403 Forbidden";
        if (head != std::string::npos && line.find("?k=" + key) != std::string::npos) {
            code = "200 OK";
            if (line.rfind("GET /log", 0) == 0) out = readLog();
            else if (line.rfind("POST /stop", 0) == 0) { stop(); out = "Đã dừng"; }
            else if (line.rfind("POST /up", 0) == 0 || line.rfind("POST /run", 0) == 0) {
                std::string name;
                size_t p = line.find("&n=");
                for (p = p == std::string::npos ? line.size() : p + 3; p < line.size() && line[p] != ' '; ++p)
                    if (isalnum((unsigned char)line[p]) || line[p] == '.' || line[p] == '_' || line[p] == '-') name += line[p];
                if (line.rfind("POST /run", 0) == 0) out = name.empty() || name[0] == '.' || name[0] == '-' ? "Tên file lỗi" : start(name);
                else {
                mkdir("project", 0700);
                FILE* f = name.empty() || name[0] == '.' || name[0] == '-' || req.size() < head + 4 + len ? nullptr : fopen(("project/" + name).c_str(), "wb");
                if (!f) out = "Up lỗi (tên file chỉ dùng chữ không dấu, số, . _ -)";
                else {
                    fwrite(req.data() + head + 4, 1, len, f);
                    fclose(f);
                    out = "ok";
                }
                }
            } else out = PAGE;
        }
        std::string res = "HTTP/1.1 " + code + "\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: " +
                          std::to_string(out.size()) + "\r\nConnection: close\r\n\r\n" + out;
        send(c, res.data(), res.size(), 0);
        close(c);
    }
}
