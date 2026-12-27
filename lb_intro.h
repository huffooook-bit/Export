// Phát intro.lbv (chuỗi ảnh JPEG) chỉ bằng SDL2 + lb_jpeg.h.
// Định dạng: u32 fps, u32 số khung, rồi mỗi khung: u32 kích thước + dữ liệu JPEG.
#pragma once
#include <SDL2/SDL.h>
#include "lb_jpeg.h"
#include <string>
#include <vector>

static SDL_RWops* gLbFile = nullptr;
static SDL_Texture* lbTex = nullptr;
static Uint32 gLbFps = 0, gLbCount = 0, gLbNext = 0, gLbStart = 0;
static bool gLbFailed = false;
static LbJpeg gLbJpeg;
static float* gLbPcm = nullptr;                   // tiếng intro.wav: float mono 44100 Hz
static int gLbLen = 0, gLbPos = 0;

// Gọi từ audioCallback. true = đang phát trailer, đã ghi đủ out.
static bool lbAudio(float* out, int frames) {
    if (!gLbPcm) return false;
    for (int i = 0; i < frames; ++i)
        out[i] = gLbPos < gLbLen ? gLbPcm[gLbPos++] : 0.0f;
    return true;
}

static void lbLoadSound(SDL_AudioDeviceID audio) {
    SDL_RWops* f = SDL_RWFromFile("intro.wav", "rb");
    if (!f) f = SDL_RWFromFile("/storage/emulated/0/Download/aihoi/intro.wav", "rb");
    SDL_AudioSpec spec;
    Uint8* wav = nullptr;
    Uint32 bytes = 0;
    if (!f || !SDL_LoadWAV_RW(f, 1, &spec, &wav, &bytes)) {
        SDL_Log("Khong mo duoc intro.wav");
        return;
    }
    SDL_AudioCVT cvt;
    if (SDL_BuildAudioCVT(&cvt, spec.format, spec.channels, spec.freq,
                          AUDIO_F32SYS, 1, 44100) >= 0) {
        cvt.len = (int)bytes;
        cvt.buf = (Uint8*)SDL_malloc((size_t)bytes * cvt.len_mult);
        if (cvt.buf) {
            SDL_memcpy(cvt.buf, wav, bytes);
            if (cvt.needed) SDL_ConvertAudio(&cvt);
            SDL_LockAudioDevice(audio);
            gLbPcm = (float*)cvt.buf;
            gLbLen = (cvt.needed ? cvt.len_cvt : cvt.len) / (int)sizeof(float);
            gLbPos = 0;
            SDL_UnlockAudioDevice(audio);
        }
    }
    SDL_FreeWAV(wav);
}

static bool lbOpen() {
    gLbFile = SDL_RWFromFile("intro.lbv", "rb");
    if (!gLbFile) {
        if (char* base = SDL_GetBasePath()) {
            gLbFile = SDL_RWFromFile((std::string(base) + "intro.lbv").c_str(), "rb");
            SDL_free(base);
        }
    }
    if (!gLbFile)   // thư mục dự án trên điện thoại
        gLbFile = SDL_RWFromFile("/storage/emulated/0/Download/aihoi/intro.lbv", "rb");
    if (!gLbFile) return false;
    gLbFps = SDL_ReadLE32(gLbFile);
    gLbCount = SDL_ReadLE32(gLbFile);
    gLbNext = 0;
    gLbStart = SDL_GetTicks();
    return gLbFps > 0 && gLbCount > 0;
}

static SDL_Texture* lbFrame(SDL_Renderer* r, SDL_AudioDeviceID audio) {
    if (gLbFailed) return nullptr;
    if (!gLbFile) {
        if (!lbOpen()) {
            SDL_Log("Khong mo duoc intro.lbv");
            gLbFailed = true;
            return nullptr;
        }
        if (audio) lbLoadSound(audio);
        gLbStart = SDL_GetTicks();                // hình và tiếng cùng bắt đầu
    }
    Uint32 want = (Uint32)((Uint64)(SDL_GetTicks() - gLbStart) * gLbFps / 1000);
    if (want >= gLbCount) {                       // hết phim: phát lại
        SDL_RWseek(gLbFile, 8, RW_SEEK_SET);
        gLbNext = 0;
        gLbStart = SDL_GetTicks();
        want = 0;
        SDL_LockAudioDevice(audio);
        gLbPos = 0;
        SDL_UnlockAudioDevice(audio);
    }
    if (want < gLbNext) return lbTex;            // chưa tới khung mới

    while (gLbNext < want) {                      // máy chậm thì bỏ bớt khung
        const Uint32 skip = SDL_ReadLE32(gLbFile);
        SDL_RWseek(gLbFile, skip, RW_SEEK_CUR);
        ++gLbNext;
    }
    const Uint32 size = SDL_ReadLE32(gLbFile);
    ++gLbNext;
    if (size == 0 || size > 8u * 1024 * 1024) return lbTex;
    std::vector<Uint8> data(size);
    if (SDL_RWread(gLbFile, data.data(), 1, size) != size) return lbTex;
    if (!gLbJpeg.decode(data.data(), size)) return lbTex;
    if (!lbTex) {                                 // lần đầu, hoặc vừa bị clearCache() xoá
        SDL_SetYUVConversionMode(SDL_YUV_CONVERSION_JPEG);
        lbTex = SDL_CreateTexture(r, SDL_PIXELFORMAT_IYUV,
            SDL_TEXTUREACCESS_STREAMING, gLbJpeg.w, gLbJpeg.h);
        if (!lbTex) return nullptr;
    }
    SDL_UpdateYUVTexture(lbTex, nullptr,
        gLbJpeg.pl[0].data(), gLbJpeg.yw,
        gLbJpeg.pl[1].data(), gLbJpeg.yw / 2,
        gLbJpeg.pl[2].data(), gLbJpeg.yw / 2);
    return lbTex;
}

static void lbStop(SDL_AudioDeviceID audio) {
    if (gLbPcm) {
        SDL_LockAudioDevice(audio);
        SDL_free(gLbPcm);
        gLbPcm = nullptr;
        gLbLen = gLbPos = 0;
        SDL_UnlockAudioDevice(audio);
    }
    if (lbTex) SDL_DestroyTexture(lbTex);
    if (gLbFile) SDL_RWclose(gLbFile);
    lbTex = nullptr;
    gLbFile = nullptr;
    gLbFailed = false;
}
