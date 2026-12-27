// Bộ giải mã JPEG baseline 4:2:0 tối giản, ra thẳng 3 mặt phẳng Y/U/V
#pragma once
#include <cmath>
#include <vector>
#include <cstdint>
#include <cstring>
#include <algorithm>
struct LbJpeg {
    int w = 0, h = 0, yw = 0;                  // yw: bề rộng mặt phẳng Y (bội số 16)
    std::vector<uint8_t> pl[3];
    struct Huff { int mn[17], mx[17], off[17]; uint8_t val[256]; };
    Huff huff[2][4]; int q[4][64];
    const uint8_t *p, *end; uint32_t acc; int cnt;
    int bit() {
        if (!cnt) {
            acc = 0;
            if (p < end) { acc = *p++; if (acc == 0xFF && p < end) { if (*p == 0) ++p; else { acc = 0; --p; } } }
            cnt = 8;
        }
        return (acc >> --cnt) & 1;
    }
    int sym(const Huff& t) {
        int c = 0;
        for (int l = 1; l <= 16; ++l) { c = c * 2 + bit(); if (t.mx[l] >= 0 && c <= t.mx[l]) return t.val[t.off[l] + c - t.mn[l]]; }
        return 0;
    }
    int ext(int n) { int v = 0; for (int i = 0; i < n; ++i) v = v * 2 + bit(); return n && v < (1 << (n - 1)) ? v - (1 << n) + 1 : v; }
    void block(const Huff& dc, const Huff& ac, const int* qt, int& pred, uint8_t* out, int pitch) {
        static const uint8_t zz[64] = {0,1,8,16,9,2,3,10,17,24,32,25,18,11,4,5,12,19,26,33,40,48,41,34,27,20,13,6,7,14,21,28,
            35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63};
        static float C[8][8]; static bool ready = false;
        if (!ready) { for (int x = 0; x < 8; ++x) for (int u = 0; u < 8; ++u) C[x][u] = (u ? .5f : .353553f) * std::cos((2 * x + 1) * u * 3.14159265f / 16); ready = true; }
        float f[64] = {0}, tmp[64];
        pred += ext(sym(dc)); f[0] = (float)(pred * qt[0]);
        bool flat = true;
        for (int k = 1; k < 64; ++k) {
            int rs = sym(ac), r = rs >> 4, s = rs & 15;
            if (!s) { if (r != 15) break; k += 15; continue; }
            k += r; int v = ext(s);
            if (k < 64) { f[zz[k]] = (float)(v * qt[k]); flat = false; }
        }
        if (flat) {
            int v = std::clamp((int)std::lround(f[0] / 8 + 128), 0, 255);
            for (int y = 0; y < 8; ++y) std::memset(out + y * pitch, v, 8);
            return;
        }
        for (int v = 0; v < 8; ++v) for (int x = 0; x < 8; ++x) {
            float s = 0; for (int u = 0; u < 8; ++u) s += C[x][u] * f[v * 8 + u];
            tmp[v * 8 + x] = s;
        }
        for (int y = 0; y < 8; ++y) for (int x = 0; x < 8; ++x) {
            float s = 128.5f; for (int v = 0; v < 8; ++v) s += C[y][v] * tmp[v * 8 + x];
            out[y * pitch + x] = (uint8_t)std::clamp((int)s, 0, 255);
        }
    }
    bool decode(const uint8_t* d, size_t n) {
        end = d + n; p = d + 2;
        while (p + 4 <= end) {
            if (*p++ != 0xFF) return false;
            int m = *p++, len = p[0] * 256 + p[1];
            const uint8_t *s = p + 2, *e = p + len;
            if (e > end) return false;
            if (m == 0xDB) while (s < e) { int id = *s++ & 3; for (int i = 0; i < 64; ++i) q[id][i] = *s++; }
            if (m == 0xC4) while (s < e) {
                int tc = *s >> 4, id = *s++ & 3; Huff& t = huff[tc & 1][id];
                const uint8_t* num = s; s += 16; int code = 0, k = 0;
                for (int l = 1; l <= 16; ++l) {
                    int c = num[l - 1]; t.off[l] = k; t.mn[l] = code; t.mx[l] = c ? code + c - 1 : -1;
                    for (int i = 0; i < c && k < 256; ++i) t.val[k++] = *s++;
                    code = (code + c) * 2;
                }
            }
            if (m == 0xC0) { h = s[1] * 256 + s[2]; w = s[3] * 256 + s[4]; }
            if (m == 0xDA) {
                p = e; acc = 0; cnt = 0;
                yw = (w + 15) / 16 * 16; int yh = (h + 15) / 16 * 16, pred[3] = {0, 0, 0};
                pl[0].resize(yw * yh); pl[1].resize(yw * yh / 4); pl[2].resize(yw * yh / 4);
                for (int my = 0; my < yh / 16; ++my) for (int mx = 0; mx < yw / 16; ++mx) {
                    for (int i = 0; i < 4; ++i)
                        block(huff[0][0], huff[1][0], q[0], pred[0], &pl[0][(my * 16 + i / 2 * 8) * yw + mx * 16 + i % 2 * 8], yw);
                    for (int c = 1; c < 3; ++c)
                        block(huff[0][1], huff[1][1], q[1], pred[c], &pl[c][my * 8 * (yw / 2) + mx * 8], yw / 2);
                }
                return true;
            }
            p = e;
        }
        return false;
    }
};
