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
static void runLua(const std::string& code) {
    lua_State* L = luaL_newstate();
    luaL_openlibs(L);
    lua_register(L, "print", luaPrint);
    lua_sethook(L, luaHook, LUA_MASKCOUNT, 10000);
    if (luaL_dostring(L, code.c_str()) != LUA_OK) add(std::string("Lỗi: ") + lua_tostring(L, -1));
    lua_close(L);
}
#else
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
static void area(const std::string& s, SDL_Rect r, bool tail) {
    box(r, 30, 30, 34);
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
    const int first = tail ? SDL_max(0, (int)lines.size() - rows) : 0;
    for (int i = first; i < (int)lines.size() && i - first < rows; ++i) text(lines[i], r.x + 10, r.y + 8 + (i - first) * ch);
}

int main(int, char**) {
    SDL_Init(SDL_INIT_VIDEO);
    TTF_Init();
    SDL_Window* win = SDL_CreateWindow("CodeRun", 0, 0, 720, 1280, SDL_WINDOW_FULLSCREEN_DESKTOP);
    ren = SDL_CreateRenderer(win, -1, 0);
    int W, H;
    SDL_GetRendererOutputSize(ren, &W, &H);
    const int size = SDL_min(W, H) / 26;
    font = TTF_OpenFont("/system/fonts/DroidSansMono.ttf", size);
    if (!font) font = TTF_OpenFont("/system/fonts/Roboto-Regular.ttf", size);
    if (!font) return 1;
    std::string code[2] = {"print(\"Xin chao\")", "console.log(\"Xin chao\")"};
    int lang = 0;
    const int bh = size * 3, top = size * 2;
    SDL_StartTextInput();
    bool run = true;
    SDL_Event e;
    while (run && SDL_WaitEvent(&e)) {
        if (e.type == SDL_QUIT) run = false;
        else if (e.type == SDL_TEXTINPUT) code[lang] += e.text.text;
        else if (e.type == SDL_KEYDOWN) {
            std::string& s = code[lang];
            if (e.key.keysym.sym == SDLK_RETURN) s += '\n';
            if (e.key.keysym.sym == SDLK_BACKSPACE) {
                while (!s.empty() && (s.back() & 0xC0) == 0x80) s.pop_back();
                if (!s.empty()) s.pop_back();
            }
        } else if (e.type == SDL_MOUSEBUTTONDOWN) {
            if (e.button.y >= top && e.button.y < top + bh) {
                const int b = e.button.x * 4 / W;
                if (b == 0) lang = 1 - lang;
                if (b == 1) {
                    gOut.clear(); gStart = SDL_GetTicks();
                    lang == 0 ? runLua(code[0]) : runJs(code[1]);
                    if (gOut.empty()) gOut = "(không in gì)";
                    SDL_StopTextInput();                 // ẩn bàn phím để xem kết quả
                }
                if (b == 2) {
                    char* c = SDL_GetClipboardText();
                    if (c) { code[lang] += c; SDL_free(c); }
                }
                if (b == 3) code[lang].clear();
            } else SDL_StartTextInput();
        }
        SDL_SetRenderDrawColor(ren, 16, 16, 18, 255);
        SDL_RenderClear(ren);
        const char* name[4] = {lang == 0 ? "Lua" : "JS", "Chạy", "Dán", "Xóa"};
        for (int i = 0; i < 4; ++i) {
            box({i * W / 4 + 4, top, W / 4 - 8, bh}, 50, 80, 140);
            text(name[i], i * W / 4 + size, top + size);
        }
        const int y = top + bh + 10, h = (H - y) / 2;
        area(code[lang] + "_", {0, y, W, h - 10}, true);
        area(gOut, {0, y + h, W, h}, false);
        SDL_RenderPresent(ren);
    }
    TTF_CloseFont(font);
    TTF_Quit();
    SDL_Quit();
    return 0;
}
