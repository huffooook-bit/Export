#ifdef __has_include
#if __has_include(<SDL2/SDL.h>)
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#else
#include <SDL.h>
#include <SDL_ttf.h>
#endif
#endif
#include <string>
#include <vector>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <dirent.h>
#include <sys/stat.h>
#ifdef __ANDROID__
#include <jni.h>
#endif
#if __has_include("lua.hpp")
#include "lua.hpp"
#define HAS_LUA 1
#endif
#if __has_include("quickjs.h")
extern "C" {
#include "quickjs.h"
}
#define HAS_JS 1
#endif

static std::string gOut;
static Uint32 gStart = 0;
static bool tooLong() { return SDL_GetTicks() - gStart > 5000; }   // chặn lặp vô hạn
static void add(const std::string& s) { if (gOut.size() < 20000) gOut += s; }

#ifdef HAS_LUA
static int luaPrint(lua_State* L) {
    for (int i = 1, n = lua_gettop(L); i <= n; ++i) {
        add(luaL_tolstring(L, i, nullptr)); add(i < n ? " " : "");
        lua_pop(L, 1);
    }
    add("\n");
    return 0;
}
static void luaHook(lua_State* L, lua_Debug*) { if (tooLong()) luaL_error(L, "Chay qua 5 giay"); }
static std::string gDir;
static void runLua(const std::string& code) {
    lua_State* L = luaL_newstate();
    luaL_openlibs(L);
    lua_getglobal(L, "package");                      // require() file cùng thư mục
    lua_pushstring(L, (gDir + "?.lua").c_str());
    lua_setfield(L, -2, "path");
    lua_pop(L, 1);
    lua_register(L, "print", luaPrint);
    lua_sethook(L, luaHook, LUA_MASKCOUNT, 10000);
    if (luaL_dostring(L, code.c_str()) != LUA_OK) add(std::string("Lỗi: ") + lua_tostring(L, -1));
    lua_close(L);
}
#else
static std::string gDir;
static void runLua(const std::string&) { add("Bản này chưa có Lua (build bằng GitHub Actions)."); }
#endif

#ifdef HAS_JS
static JSValue jsPrint(JSContext* c, JSValueConst, int argc, JSValueConst* argv) {
    for (int i = 0; i < argc; ++i) {
        const char* s = JS_ToCString(c, argv[i]);
        if (s) { add(s); add(" "); JS_FreeCString(c, s); }
    }
    add("\n");
    return JS_UNDEFINED;
}
static std::string readFile(const std::string& name);
static JSValue jsLoad(JSContext* c, JSValueConst, int argc, JSValueConst* argv) {   // load("file.js")
    const char* n = argc ? JS_ToCString(c, argv[0]) : nullptr;
    if (!n) return JS_UNDEFINED;
    const std::string src = readFile(n);
    JSValue r = JS_Eval(c, src.c_str(), src.size(), n, JS_EVAL_TYPE_GLOBAL);
    JS_FreeCString(c, n);
    return r;
}
static int jsStop(JSRuntime*, void*) { return tooLong(); }
static void runJs(const std::string& code) {
    JSRuntime* rt = JS_NewRuntime();
    JS_SetMemoryLimit(rt, 128 * 1024 * 1024);
    JS_SetInterruptHandler(rt, jsStop, nullptr);
    JSContext* c = JS_NewContext(rt);
    JSValue g = JS_GetGlobalObject(c), con = JS_NewObject(c);
    JS_SetPropertyStr(c, con, "log", JS_NewCFunction(c, jsPrint, "log", 1));
    JS_SetPropertyStr(c, g, "console", con);
    JS_SetPropertyStr(c, g, "print", JS_NewCFunction(c, jsPrint, "print", 1));
    JS_SetPropertyStr(c, g, "load", JS_NewCFunction(c, jsLoad, "load", 1));
    JS_FreeValue(c, g);
    JSValue r = JS_Eval(c, code.c_str(), code.size(), "code.js", JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(r)) {
        JSValue e = JS_GetException(c);
        const char* s = JS_ToCString(c, e);
        add(std::string("Lỗi: ") + (s ? s : "?"));
        if (s) JS_FreeCString(c, s);
        JS_FreeValue(c, e);
    }
    JS_FreeValue(c, r);
    JS_FreeContext(c);
    JS_FreeRuntime(rt);
}
#else
static void runJs(const std::string&) { add("Bản này chưa có JavaScript (build bằng GitHub Actions)."); }
#endif

static SDL_Renderer* ren;
static TTF_Font* font;
static void box(SDL_Rect r, int R, int G, int B) { SDL_SetRenderDrawColor(ren, R, G, B, 255); SDL_RenderFillRect(ren, &r); }
static void round_(SDL_Rect r, int rad, int R, int G, int B) {          // ô bo góc
    SDL_SetRenderDrawColor(ren, R, G, B, 255);
    rad = SDL_max(0, SDL_min(rad, SDL_min(r.w, r.h) / 2));
    for (int i = 0; i < rad; ++i) {
        const int d = rad - i, in = rad - (int)std::sqrt((double)(rad * rad - d * d));
        SDL_Rect a{r.x + in, r.y + i, r.w - 2 * in, 1}, b{r.x + in, r.y + r.h - 1 - i, r.w - 2 * in, 1};
        SDL_RenderFillRect(ren, &a);
        SDL_RenderFillRect(ren, &b);
    }
    SDL_Rect m{r.x, r.y + rad, r.w, r.h - 2 * rad};
    SDL_RenderFillRect(ren, &m);
}
// biểu tượng: 0 menu, 1 thêm, 2 build, 3 dừng, 4 dán, 5 xóa
static void icon(int k, int cx, int cy, int u) {
    auto f = [&](int x, int y, int w, int h) { box({cx + x * u / 10, cy + y * u / 10, SDL_max(2, w * u / 10), SDL_max(2, h * u / 10)}, 235, 238, 245); };
    if (k == 0) for (int i = -1; i <= 1; ++i) f(-8, i * 6 - 1, 16, 3);
    if (k == 1) { f(-8, -2, 16, 4); f(-2, -8, 4, 16); }
    if (k == 2) for (int i = -8; i < 8; ++i) f(-5, i, 14 - 14 * (i < 0 ? -i : i) / 8, 1);
    if (k == 3) f(-6, -6, 12, 12);
    if (k == 4) { f(-7, -7, 3, 16); f(4, -7, 3, 16); f(-7, 6, 14, 3); f(-4, -9, 8, 4); }
    if (k == 5) { f(-8, -6, 16, 3); f(-3, -9, 6, 3); f(-6, -2, 3, 11); f(3, -2, 3, 11); f(-6, 7, 12, 3); }
}
static void text(const std::string& s, int x, int y) {
    if (s.empty()) return;
    SDL_Surface* f = TTF_RenderUTF8_Blended(font, s.c_str(), {230, 230, 230, 255});
    if (!f) return;
    SDL_Texture* t = SDL_CreateTextureFromSurface(ren, f);
    SDL_Rect d{x, y, f->w, f->h};
    SDL_RenderCopy(ren, t, nullptr, &d);
    SDL_DestroyTexture(t);
    SDL_FreeSurface(f);
}
// vẽ nhiều dòng, tự xuống dòng; tail = luôn thấy đoạn cuối
static void area(const std::string& s, SDL_Rect r, int& scroll) {      // scroll: kéo lên xem đoạn trước
    round_(r, 18, 30, 32, 40);
    int cw = 10, ch = TTF_FontLineSkip(font);
    TTF_SizeText(font, "M", &cw, nullptr);
    const int cols = SDL_max(1, (r.w - 20) / SDL_max(1, cw)), rows = SDL_max(1, (r.h - 16) / ch);
    std::vector<std::string> lines(1);
    int n = 0;
    for (unsigned char c : s) {
        if (c == '\n') { lines.push_back(""); n = 0; continue; }
        if ((c & 0xC0) != 0x80 && n++ >= cols) { lines.push_back(""); n = 1; }
        lines.back() += (char)c;
    }
    const int extra = SDL_max(0, (int)lines.size() - rows);
    scroll = SDL_max(0, SDL_min(scroll, extra * ch));
    const int first = extra - scroll / ch;
    for (int i = first; i < (int)lines.size() && i - first < rows; ++i) text(lines[i], r.x + 10, r.y + 8 + (i - first) * ch);
}

static std::string readFile(const std::string& name) {
    std::string s;
    if (FILE* f = fopen((gDir + name).c_str(), "rb")) {
        char b[4096];
        size_t n;
        while ((n = fread(b, 1, sizeof b, f)) > 0) s.append(b, n);
        fclose(f);
    }
    return s;
}
static void writeFile(const std::string& name, const std::string& s) {
    const std::string tmp = gDir + ".tmp";
    if (FILE* f = fopen(tmp.c_str(), "wb")) {
        const bool ok = fwrite(s.data(), 1, s.size(), f) == s.size();
        if (fclose(f) == 0 && ok) rename(tmp.c_str(), (gDir + name).c_str());
    }
}
static std::vector<std::string> listFiles() {
    std::vector<std::string> v;
    if (DIR* d = opendir(gDir.c_str())) {
        while (dirent* e = readdir(d))
            if (e->d_name[0] != '.' && std::string(e->d_name) != "__pycache__") v.push_back(e->d_name);
        closedir(d);
    }
    std::sort(v.begin(), v.end());
    return v;
}
static std::string ext(const std::string& n) {
    const size_t p = n.rfind('.');
    return p == std::string::npos ? "" : n.substr(p);
}

// ===== Python (Chaquopy, gọi qua lớp Java PyRun) =====
#ifdef __ANDROID__
static jclass pyClass(JNIEnv* env) {
    static jclass cls = nullptr;
    if (!cls) {
        jobject act = (jobject)SDL_AndroidGetActivity();
        jmethodID getCl = env->GetMethodID(env->GetObjectClass(act), "getClassLoader", "()Ljava/lang/ClassLoader;");
        jobject cl = env->CallObjectMethod(act, getCl);
        jmethodID load = env->GetMethodID(env->GetObjectClass(cl), "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;");
        jstring name = env->NewStringUTF("org.libsdl.app.PyRun");
        cls = (jclass)env->NewGlobalRef(env->CallObjectMethod(cl, load, name));
        env->DeleteLocalRef(name);
        env->DeleteLocalRef(cl);
        env->DeleteLocalRef(act);
    }
    return cls;
}
static std::string py(const char* fn, const std::string& a = "", const std::string& b = "") {
    JNIEnv* env = (JNIEnv*)SDL_AndroidGetJNIEnv();
    env->PushLocalFrame(16);
    jclass c = pyClass(env);
    jmethodID m = env->GetStaticMethodID(c, "call", "(Ljava/lang/String;[B[B)[B");
    auto bytes = [&](const std::string& s) {
        jbyteArray r = env->NewByteArray((jsize)s.size());
        env->SetByteArrayRegion(r, 0, (jsize)s.size(), (const jbyte*)s.data());
        return r;
    };
    jbyteArray res = (jbyteArray)env->CallStaticObjectMethod(c, m, env->NewStringUTF(fn), bytes(a), bytes(b));
    std::string out;
    if (env->ExceptionCheck()) { env->ExceptionDescribe(); env->ExceptionClear(); out = "Lỗi Python"; }
    else if (res) {
        out.resize(env->GetArrayLength(res));
        if (!out.empty()) env->GetByteArrayRegion(res, 0, (jsize)out.size(), (jbyte*)&out[0]);
    }
    env->PopLocalFrame(nullptr);
    return out;
}
#else
static std::string py(const char* fn, const std::string& = "", const std::string& = "") {
    return std::string(fn) == "start" ? "Python chỉ chạy trong APK build bằng Actions.\n" : "";
}
#endif

int main(int, char**) {
    SDL_Init(SDL_INIT_VIDEO);
    TTF_Init();
    SDL_Window* win = SDL_CreateWindow("CodeRun", 0, 0, 720, 1280, SDL_WINDOW_FULLSCREEN_DESKTOP);
    ren = SDL_CreateRenderer(win, -1, 0);
    int W, H;
    SDL_GetRendererOutputSize(ren, &W, &H);
    const int size = SDL_min(W, H) / 28;
    font = TTF_OpenFont("/system/fonts/DroidSansMono.ttf", size);
    if (!font) font = TTF_OpenFont("/system/fonts/Roboto-Regular.ttf", size);
    if (!font) return 1;
#ifdef __ANDROID__
    gDir = std::string(SDL_AndroidGetInternalStoragePath()) + "/";
#else
    char* p = SDL_GetPrefPath("tui", "coderun");
    gDir = p ? p : "";
    SDL_free(p);
#endif
    gDir += "code/";
    mkdir(gDir.c_str(), 0700);
    if (listFiles().empty()) {
        writeFile("main.py", "from data import tra_loi\n\nprint(\"Chao! Go 'thoat' de nghi.\")\nwhile True:\n    hoi = input(\"Ban: \").lower()\n    if hoi == \"thoat\":\n        break\n    print(\"Bot:\", next((v for k, v in tra_loi.items() if k in hoi), \"Chua hieu.\"))\n");
        writeFile("data.py", "tra_loi = {\"chao\": \"Chao ban!\", \"ten\": \"Minh la Bot.\"}\n");
        writeFile("main.lua", "print(\"Xin chao\")\n");
        writeFile("main.js", "console.log(\"Xin chao\")\n");
    }
    std::vector<std::string> files = listFiles(), tabs{"main.py"};
    std::string cur = "main.py", code = readFile(cur), typed;
    // mở lại đúng file và tab lần trước
    {
        const std::string ses = readFile(".session");
        std::vector<std::string> keep;
        for (size_t a = 0, b; (b = ses.find('\n', a)) != std::string::npos; a = b + 1) {
            const std::string n = ses.substr(a, b - a);
            if (std::find(files.begin(), files.end(), n) != files.end()) keep.push_back(n);
        }
        if (!keep.empty()) {                          // dòng đầu = file đang mở
            cur = keep[0];
            tabs.assign(keep.begin() + (keep.size() > 1 ? 1 : 0), keep.end());
        } else if (!files.empty() && std::find(files.begin(), files.end(), cur) == files.end()) {
            cur = files[0];
            tabs = {cur};
        }
        code = readFile(cur);
    }
    std::string savedName = cur, savedCode = code, savedSes;
    bool tree = false, naming = false, running = false, run = true;
    bool ask = false, browse = false, serving = false;
    std::string addr, bdir = "/storage/emulated/0/";
    std::vector<std::pair<bool, std::string>> ents;          // (là thư mục, tên)
    int listScroll = 0, codeScroll = 0, outScroll = 0, px = 0, py0 = 0, lastY = 0;
    bool drag = false, confirm = false;
    const int bh = size * 7 / 2, top = size * 2, tabY = top + bh + 6, bodyY = tabY + bh + 6;
    auto open = [&](const std::string& n) {
        if (!cur.empty()) writeFile(cur, code);
        cur = n;
        code = readFile(n);
        if (std::find(tabs.begin(), tabs.end(), n) == tabs.end()) tabs.push_back(n);
        if (tabs.size() > 3) tabs.erase(tabs.begin());
        tree = false;
    };
    auto scan = [&]() {
        ents.clear();
        listScroll = 0;
        if (DIR* d = opendir(bdir.c_str())) {
            while (dirent* x = readdir(d)) {
                if (x->d_name[0] == '.') continue;
                struct stat st {};
                if (stat((bdir + x->d_name).c_str(), &st) == 0) ents.push_back({S_ISDIR(st.st_mode), x->d_name});
            }
            closedir(d);
        }
        std::sort(ents.begin(), ents.end(), [](const auto& a, const auto& b) { return a.first != b.first ? a.first : a.second < b.second; });
    };
    auto importFile = [&](const std::string& n) {
        FILE* f = fopen((bdir + n).c_str(), "rb");
        if (!f) { gOut = "Không đọc được " + n; return; }
        std::string data;
        char b[4096];
        size_t k;
        while ((k = fread(b, 1, sizeof b, f)) > 0 && data.size() <= 2000000) data.append(b, k);
        fclose(f);
        if (data.size() > 2000000) { gOut = "File lớn quá 2 MB"; return; }
        if (n == cur) code = data;
        writeFile(n, data);
        files = listFiles();
        gOut = "Đã thêm " + n;
    };
    SDL_StartTextInput();
    SDL_Event e;
    while (run) {
        const bool got = SDL_WaitEventTimeout(&e, 100) == 1;
        if (running) {
            add(py("poll"));
            if (py("running") != "1") { add(py("poll")); add("\n[Xong]"); running = false; }
            if (gOut.size() > 12000) gOut.erase(0, gOut.size() - 8000);
        }
        if (ask && py("hasPerm") == "1") { ask = false; browse = true; scan(); }
        const int listY = top + bh + 10;
        const int outY = bodyY + (H - bodyY) / 2;
        std::string& target = (naming || running) ? typed : code;
        if (!got) {}
        else if (e.type == SDL_QUIT) run = false;
        else if (e.type == SDL_APP_WILLENTERBACKGROUND) writeFile(cur, code);
        else if (e.type == SDL_TEXTINPUT) { if (!cur.empty() || naming || running) target += e.text.text; codeScroll = outScroll = 0; }
        else if (e.type == SDL_MOUSEBUTTONDOWN) { px = e.button.x; py0 = lastY = e.button.y; drag = false; }
        else if (e.type == SDL_MOUSEMOTION && e.motion.state) {
            const int y = e.motion.y, dy = y - lastY;
            if (!drag && std::abs(y - py0) > size / 2) drag = true;
            if (drag) {
                if (browse || (tree && px < W * 7 / 10)) listScroll -= dy;
                else if (py0 >= outY) outScroll += dy;
                else if (py0 >= bodyY) codeScroll += dy;
                lastY = y;
            }
        }
        else if (e.type == SDL_KEYDOWN) {
            if (e.key.keysym.sym == SDLK_RETURN) {
                if (naming) {
                    bool ok = !typed.empty() && typed[0] != '.' && typed.find('/') == std::string::npos;
                    if (ok) {
                        if (std::find(files.begin(), files.end(), typed) == files.end()) writeFile(typed, "");
                        files = listFiles();
                        open(typed);
                    }
                    naming = false;
                    typed.clear();
                } else if (running) { add(typed + "\n"); py("send", typed); typed.clear(); }
                else target += '\n';
            }
            if (e.key.keysym.sym == SDLK_BACKSPACE) {
                while (!target.empty() && (target.back() & 0xC0) == 0x80) target.pop_back();
                if (!target.empty()) target.pop_back();
            }
        } else if (e.type == SDL_MOUSEBUTTONUP && !drag) {
            const int x = e.button.x, y = e.button.y;
            if (ask) {
                if (y >= H / 2 && y < H / 2 + bh) {
                    if (x < W / 2) py("askPerm");
                    else ask = false;
                }
            } else if (confirm) {
                if (y >= H / 2 && y < H / 2 + bh) {
                    if (x < W / 2 && !cur.empty()) {
                        remove((gDir + cur).c_str());
                        tabs.erase(std::remove(tabs.begin(), tabs.end(), cur), tabs.end());
                        files = listFiles();
                        cur.clear();
                        code.clear();
                        if (!files.empty()) open(files[0]);
                    }
                    confirm = false;
                }
            } else if (browse) {
                if (y >= top && y < top + bh) {
                    if (x < W / 2) browse = false;
                    else if (bdir != "/storage/emulated/0/") { bdir.erase(bdir.rfind('/', bdir.size() - 2) + 1); scan(); }
                } else if (y >= listY) {
                    const int i = (y - listY + listScroll) / bh;
                    if (i < (int)ents.size()) {
                        if (ents[i].first) { bdir += ents[i].second + "/"; scan(); }
                        else { importFile(ents[i].second); browse = false; }
                    }
                }
            } else if (y >= top && y < top + bh) {
                const int b = x * 5 / W;
                if (b == 0) { tree = !tree; listScroll = 0; if (tree) SDL_StopTextInput(); }
                if (b == 1) {                                   // thêm file từ máy
                    tree = false;
                    naming = false;
                    SDL_StopTextInput();
                    if (py("hasPerm") == "1") { browse = true; scan(); }
                    else ask = true;
                }
                if (b == 2 && (running || serving)) {
                    py("stop");
                    py("unserve");
                    serving = false;
                    gOut += "\n[Đã tắt server]";
                } else if (b == 2 && !cur.empty()) {          // BUILD
                    writeFile(cur, code);
                    gOut.clear();
                    typed.clear();
                    gStart = SDL_GetTicks();
                    addr = py("serve", gDir);
                    serving = addr.rfind("http", 0) == 0;
                    if (!serving) add(addr + "\n");
                    if (ext(cur) == ".py") { add(py("start", gDir, cur)); running = serving; if (running) SDL_StartTextInput(); }
                    else {
                        if (ext(cur) == ".lua") runLua(code);
                        else if (ext(cur) == ".js") runJs(code);
                        SDL_StopTextInput();
                    }
                }
                if (b == 3 && !cur.empty()) {
                    char* c = SDL_GetClipboardText();
                    if (c) { code += c; SDL_free(c); }
                }
                if (b == 4 && !cur.empty() && !running) { confirm = true; SDL_StopTextInput(); }
            } else if (tree && x < W * 7 / 10 && y >= tabY) {
                const int i = (y - tabY + listScroll) / bh - 1;            // dòng đầu là nút thêm file
                if (i < 0) {                                   // tạo file mới
                    tree = false;
                    naming = true;
                    typed.clear();
                    SDL_StartTextInput();
                } else if (i >= 0 && i < (int)files.size() && !running) open(files[i]);
            } else if (y >= tabY && y < tabY + bh && !tabs.empty()) {
                const int i = x * 3 / W;
                if (i < (int)tabs.size() && !running) open(tabs[i]);
            } else { tree = false; SDL_StartTextInput(); }
        }
        // tự lưu mỗi khi có thay đổi
        if (!cur.empty() && (cur != savedName || code != savedCode)) {
            writeFile(cur, code);
            savedName = cur;
            savedCode = code;
        }
        std::string ses = cur + "\n";
        for (const auto& t : tabs) ses += t + "\n";
        if (ses != savedSes) { writeFile(".session", ses); savedSes = ses; }
        SDL_SetRenderDrawColor(ren, 16, 16, 18, 255);
        SDL_RenderClear(ren);
        const bool stop = running || serving;
        const char* name[5] = {"File", "Thêm", stop ? "Dừng" : "Build", "Dán", "Xóa"};
        const int gap = size / 3, rad = size * 2 / 3;
        for (int i = 0; i < 5; ++i) {
            SDL_Rect r{i * W / 5 + gap, top, W / 5 - 2 * gap, bh};
            if (i == 2) round_(r, rad, stop ? 205 : 30, stop ? 70 : 160, stop ? 70 : 100);
            else if (i == 4) round_(r, rad, 90, 44, 52);
            else round_(r, rad, 46, 52, 70);
            icon(i == 2 ? (stop ? 3 : 2) : i == 3 ? 4 : i == 4 ? 5 : i, r.x + r.w / 2, r.y + bh * 2 / 7, size * 3 / 4);
            int tw = 0;
            TTF_SizeUTF8(font, name[i], &tw, nullptr);
            text(name[i], r.x + (r.w - tw) / 2, r.y + bh - size * 3 / 2);
        }
        for (int i = 0; i < (int)tabs.size(); ++i) {
            const bool on = tabs[i] == cur;
            round_({i * W / 3 + 4, tabY, W / 3 - 8, bh * 4 / 5}, rad / 2, on ? 62 : 30, on ? 72 : 32, on ? 104 : 40);
            text(tabs[i].substr(0, 11), i * W / 3 + 16, tabY + size / 2);
            if (on) box({i * W / 3 + 16, tabY + bh * 4 / 5 - 6, W / 3 - 32, 4}, 90, 160, 255);
        }
        area(naming ? "Tên file mới (vd: bot.py), bấm Enter:\n" + typed + "_" : code + (running ? "" : "_"), {6, bodyY, W - 12, outY - bodyY - 8}, codeScroll);
        area((serving ? "Địa chỉ: " + addr + "\n" : "") + gOut + (running ? typed + "_" : ""), {6, outY, W - 12, H - outY - 6}, outScroll);
        // danh sách cuộn được, dùng chung cho cây file và chọn file
        auto list = [&](int y0, int width, const std::vector<std::string>& rows, int marked) {
            const int extra = SDL_max(0, (int)rows.size() * bh - (H - y0));
            listScroll = SDL_max(0, SDL_min(listScroll, extra));
            SDL_Rect clip{0, y0, width, H - y0};
            SDL_RenderSetClipRect(ren, &clip);
            for (int i = 0; i < (int)rows.size(); ++i) {
                const int y = y0 + i * bh - listScroll;
                if (y + bh < y0 || y > H) continue;
                round_({8, y + 4, width - 16, bh - 8}, rad / 2, i == marked ? 62 : 38, i == marked ? 72 : 42, i == marked ? 104 : 54);
                text(rows[i], 24, y + bh / 2 - size / 2);
            }
            SDL_RenderSetClipRect(ren, nullptr);
        };
        if (tree) {
            box({0, tabY, W * 7 / 10, H - tabY}, 22, 24, 32);
            std::vector<std::string> rows{"+  Tạo file mới"};
            int marked = -1;
            for (const auto& f : files) { if (f == cur) marked = (int)rows.size(); rows.push_back(f); }
            list(tabY, W * 7 / 10, rows, marked);
        }
        if (browse) {
            box({0, 0, W, H}, 18, 20, 28);
            text(bdir.substr(bdir.size() > 30 ? bdir.size() - 30 : 0), 16, size / 2);
            round_({gap, top, W / 2 - 2 * gap, bh}, rad, 90, 44, 52);
            round_({W / 2 + gap, top, W / 2 - 2 * gap, bh}, rad, 46, 52, 70);
            text("Đóng", gap + 24, top + bh / 2 - size / 2);
            text("Lên 1 cấp", W / 2 + gap + 24, top + bh / 2 - size / 2);
            std::vector<std::string> rows;
            for (const auto& it : ents) rows.push_back(it.first ? "> " + it.second + "/" : "  " + it.second);
            list(listY, W, rows, -1);
        }
        if (ask || confirm) {
            round_({W / 20, H / 2 - size * 7, W * 9 / 10, size * 7 + bh + 16}, rad, 44, 49, 66);
            text(ask ? "Cần quyền đọc file" : "Xóa file này?", W / 10, H / 2 - size * 6);
            text(ask ? "để nhập file từ máy." : cur, W / 10, H / 2 - size * 4);
            text(ask ? "Hiện tại: CHƯA có quyền" : "Xóa rồi không lấy lại được.", W / 10, H / 2 - size * 2);
            round_({W / 10, H / 2, W * 2 / 5 - 12, bh}, rad, ask ? 30 : 205, ask ? 160 : 70, ask ? 100 : 70);
            round_({W / 2 + 12, H / 2, W * 2 / 5 - 12, bh}, rad, 70, 76, 96);
            text(ask ? "Cấp quyền" : "Xóa", W / 10 + 24, H / 2 + bh / 2 - size / 2);
            text(ask ? "Để sau" : "Giữ lại", W / 2 + 36, H / 2 + bh / 2 - size / 2);
        }
        SDL_RenderPresent(ren);
    }
    writeFile(cur, code);
    TTF_CloseFont(font);
    TTF_Quit();
    SDL_Quit();
    return 0;
}
