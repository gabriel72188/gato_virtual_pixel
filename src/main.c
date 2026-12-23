/*
 * Gatito Gris - Ultra-lightweight Win32 Desktop Pet
 * Pure C + Win32 API (no frameworks, no GDI+, zero heap allocations in main loop).
 * Supports base actions, Type 1 (one-shot) & Type 2 (looping) subactions,
 * intro/outro transitions, and 3 mobility modes (wings, scooter, unicorn).
 */

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>

#include "sprites.h"

/* Resource & Window Constants */
#define IDI_APPICON        101
#define WM_TRAYICON        (WM_APP + 1)
#define TIMER_ID_MAIN      1

/* Tray / Context Menu Command IDs */
#define IDM_SCALE_2X       2002
#define IDM_SCALE_3X       2003
#define IDM_SCALE_4X       2004
#define IDM_SCALE_5X       2005
#define IDM_TOGGLE_SLEEP   2010
#define IDM_CENTER_CAT     2011
#define IDM_AUTOSTART      2012
#define IDM_TEST_FLY       2020
#define IDM_TEST_MOTO      2021
#define IDM_TEST_UNICORN   2022
#define IDM_TEST_GAFAS     2023
#define IDM_TEST_LICK      2024
#define IDM_TEST_LOAF      2025
#define IDM_TEST_BELLY     2026
#define IDM_SETTINGS       2030
#define IDM_EXIT           2099

/* Settings Window Control IDs */
#define IDC_CFG_MOVE_PROB  3001
#define IDC_CFG_SPEED_PCT  3002
#define IDC_CFG_SIT_MIN    3003
#define IDC_CFG_SIT_MAX    3004
#define IDC_CFG_STAND_MIN  3005
#define IDC_CFG_STAND_MAX  3006
#define IDC_CFG_LOAF_MIN   3007
#define IDC_CFG_LOAF_MAX   3008
#define IDC_CFG_SLEEP_MIN  3009
#define IDC_CFG_SLEEP_MAX  3010
#define IDC_CFG_UNI_MIN    3011
#define IDC_CFG_UNI_MAX    3012
#define IDC_CFG_GAFAS_MIN  3013
#define IDC_CFG_GAFAS_MAX  3014
#define IDC_CFG_W_FLY      3015
#define IDC_CFG_W_MOTO     3016
#define IDC_CFG_W_UNI      3017
#define IDC_CFG_APPLY      3050
#define IDC_CFG_RESET      3051
#define IDC_CFG_CLOSE      3052

/* Virtual pixel canvas dimensions (in 1x pixel-art units) */
#define CANVAS_W           45
#define CANVAS_H           48
#define CAT_BASE_X         ((CANVAS_W - SPRITE_W) / 2)
#define CAT_BASE_Y         (CANVAS_H - SPRITE_H)

/* Registry keys for autostart & settings */
#define REG_RUN_KEY        L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"
#define REG_RUN_VALUE      L"GatoGrisDesktopPet"
#define REG_SETTINGS_KEY   L"Software\\GatoGrisDesktopPet"
#define REG_SCALE_VALUE    L"Scale"

/* Particle pool (fixed static size, zero malloc) */
#define MAX_PARTICLES      12

typedef enum {
    STATE_SIT = 0,
    STATE_STAND,
    STATE_LOAF,
    STATE_SLEEP_BELLY,
    STATE_FLY,
    STATE_MOTO,
    STATE_UNICORN_IN,
    STATE_UNICORN_READY,
    STATE_UNICORN_FLY,
    STATE_UNICORN_STAY,
    STATE_UNICORN_OUT,
    STATE_DRAG,
    STATE_PAUSED_SLEEP
} PetState;

/* Subactions inside STATE_SIT */
typedef enum {
    SIT_SUB_NONE = 0,
    SIT_SUB_LICK_IN,
    SIT_SUB_LICK_LOOP,
    SIT_SUB_LICK_OUT,
    SIT_SUB_GAFAS_IN,
    SIT_SUB_GAFAS_HOLD,
    SIT_SUB_GAFAS_BRILLO,
    SIT_SUB_GAFAS_OUT
} SitSub;

/* Micro-actions inside STATE_LOAF */
typedef enum {
    LOAF_SUB_NONE = 0,
    LOAF_SUB_BLINK,
    LOAF_SUB_FACE,
    LOAF_SUB_SQUISH,
    LOAF_SUB_SLEEP
} LoafSub;

/* Micro-actions inside STATE_SLEEP_BELLY & STATE_PAUSED_SLEEP */
typedef enum {
    BELLY_SUB_NONE = 0,
    BELLY_SUB_FACE_DOWN,
    BELLY_SUB_FACE_UP,
    BELLY_SUB_FRONT_PAWS,
    BELLY_SUB_BACK_PAW
} BellySub;

typedef enum {
    PARTICLE_NONE = 0,
    PARTICLE_HEART,
    PARTICLE_Z_SMALL,
    PARTICLE_Z_BIG
} ParticleKind;

typedef struct {
    ParticleKind kind;
    float x;
    float y;
    float vx;
    float vy;
    uint32_t age_ms;
    uint32_t life_ms;
} Particle;

/* Pixel-art Heart (7x6): 0=empty, 1=dark outline, 2=pink/red fill, 3=highlight */
static const uint8_t HEART_GLYPH[6][7] = {
    {0,1,1,0,1,1,0},
    {1,2,3,1,2,2,1},
    {1,2,2,2,2,2,1},
    {0,1,2,2,2,1,0},
    {0,0,1,2,1,0,0},
    {0,0,0,1,0,0,0},
};

/* Pixel-art small 'z' (5x5): 0=empty, 1=dark outline, 2=soft blue/white fill */
static const uint8_t Z_SMALL_GLYPH[5][5] = {
    {1,1,1,1,1},
    {0,0,1,2,1},
    {0,1,2,1,0},
    {1,2,1,0,0},
    {1,1,1,1,1},
};

/* Pixel-art big 'Z' (6x7): 0=empty, 1=dark outline, 2=soft blue/white fill */
static const uint8_t Z_BIG_GLYPH[7][6] = {
    {1,1,1,1,1,1},
    {1,2,2,2,2,1},
    {0,0,0,2,1,0},
    {0,0,2,1,0,0},
    {0,2,1,0,0,0},
    {1,2,2,2,2,1},
    {1,1,1,1,1,1},
};

typedef struct {
    int moveProbPct;     /* 0..100 */
    int speedPct;        /* 50..200 */
    int sitMinSec;
    int sitMaxSec;
    int standMinSec;
    int standMaxSec;
    int loafMinSec;
    int loafMaxSec;
    int sleepMinSec;
    int sleepMaxSec;
    int unicornMinSec;
    int unicornMaxSec;
    int gafasMinShines;
    int gafasMaxShines;
    int weightFly;
    int weightMoto;
    int weightUnicorn;
} PetConfig;

/* Global Application State (all static, zero dynamic allocations) */
static struct {
    HINSTANCE hInstance;
    HWND hwnd;
    HWND settingsHwnd;
    HFONT uiFont;
    HICON hIcon;
    UINT msgTaskbarCreated;
    NOTIFYICONDATAW nid;
    bool trayAdded;

    PetConfig cfg;

    /* Reusable GDI surface (allocated once per scale change) */
    HDC memDC;
    HBITMAP hBmp;
    HBITMAP hOldBmp;
    uint32_t *pixels;
    int scale;
    int winW;
    int winH;

    /* Pet physics & state */
    PetState state;
    bool paused;
    bool facingRight;
    bool grounded;
    float posX;
    float posY;
    float targetX;
    float targetY;
    bool targetGrounded;
    uint32_t hoverRemainMs;
    float flyBobPhase;

    /* Animation & subaction timers */
    uint32_t lastTick;
    uint32_t stateElapsedMs;
    uint32_t stateDurationMs;
    uint32_t animElapsedMs;
    int animFrame;
    int animLoopsDone;
    int animLoopsTarget;

    /* Active subaction / micro-action within current base state */
    int subAction;
    uint32_t subElapsedMs;
    uint32_t subDurationMs;
    uint32_t subCooldownMs;

    uint32_t zzzSpawnMs;
    bool zzzToggleBig;

    /* Petting hop effect */
    uint32_t hopMs;
    uint32_t hopDurationMs;

    /* Mouse drag tracking */
    bool mouseDown;
    bool dragging;
    POINT dragStartCursor;
    int dragGrabOffsetX;
    int dragGrabOffsetY;
    int lastDragCursorX;

    /* Timer interval management */
    UINT currentTimerMs;

    /* Dirty tracking to skip redundant redraws */
    const uint8_t *lastRenderedPtr;
    bool lastRenderedFacing;
    int lastRenderedOffsetY;
    bool lastHadParticles;
    int lastWinX;
    int lastWinY;

    /* PRNG state (xorshift32) */
    uint32_t rng;

    /* Particle pool */
    Particle particles[MAX_PARTICLES];
} g_app;

/* ---------------- Utility: PRNG & Math ---------------- */

static uint32_t rng_next(void) {
    uint32_t x = g_app.rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    g_app.rng = x;
    return x;
}

static int rng_range(int minVal, int maxVal) {
    if (maxVal <= minVal) return minVal;
    return minVal + (int)(rng_next() % (uint32_t)(maxVal - minVal + 1));
}

static uint32_t make_premul_bgra(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    if (a == 0) return 0u;
    uint32_t pr = ((uint32_t)r * a + 127u) / 255u;
    uint32_t pg = ((uint32_t)g * a + 127u) / 255u;
    uint32_t pb = ((uint32_t)b * a + 127u) / 255u;
    return ((uint32_t)a << 24) | (pr << 16) | (pg << 8) | pb;
}

/* ---------------- Registry: Settings & Autostart ---------------- */

static int load_saved_scale(void) {
    HKEY hKey = NULL;
    DWORD val = 3;
    DWORD size = sizeof(val);
    if (RegOpenKeyExW(HKEY_CURRENT_USER, REG_SETTINGS_KEY, 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        DWORD type = 0;
        if (RegQueryValueExW(hKey, REG_SCALE_VALUE, NULL, &type, (LPBYTE)&val, &size) != ERROR_SUCCESS || type != REG_DWORD) {
            val = 3;
        }
        RegCloseKey(hKey);
    }
    if (val < 2 || val > 5) val = 3;
    return (int)val;
}

static void save_scale(int scale) {
    HKEY hKey = NULL;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, REG_SETTINGS_KEY, 0, NULL, 0, KEY_WRITE, NULL, &hKey, NULL) == ERROR_SUCCESS) {
        DWORD val = (DWORD)scale;
        RegSetValueExW(hKey, REG_SCALE_VALUE, 0, REG_DWORD, (const BYTE *)&val, sizeof(val));
        RegCloseKey(hKey);
    }
}

static bool is_autostart_enabled(void) {
    HKEY hKey = NULL;
    bool enabled = false;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, REG_RUN_KEY, 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        DWORD type = 0;
        DWORD size = 0;
        if (RegQueryValueExW(hKey, REG_RUN_VALUE, NULL, &type, NULL, &size) == ERROR_SUCCESS &&
            (type == REG_SZ || type == REG_EXPAND_SZ) && size > 0) {
            enabled = true;
        }
        RegCloseKey(hKey);
    }
    return enabled;
}

static void set_autostart(bool enable) {
    HKEY hKey = NULL;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, REG_RUN_KEY, 0, KEY_WRITE, &hKey) == ERROR_SUCCESS) {
        if (enable) {
            wchar_t exePath[MAX_PATH];
            wchar_t cmdLine[MAX_PATH + 4];
            DWORD len = GetModuleFileNameW(NULL, exePath, MAX_PATH);
            if (len > 0 && len < MAX_PATH) {
                cmdLine[0] = L'"';
                for (DWORD i = 0; i < len; ++i) cmdLine[1 + i] = exePath[i];
                cmdLine[1 + len] = L'"';
                cmdLine[2 + len] = L'\0';
                RegSetValueExW(hKey, REG_RUN_VALUE, 0, REG_SZ,
                               (const BYTE *)cmdLine, (DWORD)((len + 3) * sizeof(wchar_t)));
            }
        } else {
            RegDeleteValueW(hKey, REG_RUN_VALUE);
        }
        RegCloseKey(hKey);
    }
}

/* ---------------- Behavior Config & INI Persistence ---------------- */

static int clamp_int(int v, int lo, int hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static void set_default_config(PetConfig *c) {
    c->moveProbPct    = 65;
    c->speedPct       = 100;
    c->sitMinSec      = 11;
    c->sitMaxSec      = 20;
    c->standMinSec    = 5;
    c->standMaxSec    = 10;
    c->loafMinSec     = 14;
    c->loafMaxSec     = 26;
    c->sleepMinSec    = 26;
    c->sleepMaxSec    = 52;
    c->unicornMinSec  = 9;
    c->unicornMaxSec  = 16;
    c->gafasMinShines = 2;
    c->gafasMaxShines = 3;
    c->weightFly      = 33;
    c->weightMoto     = 34;
    c->weightUnicorn  = 33;
}

static void clamp_config(PetConfig *c) {
    c->moveProbPct    = clamp_int(c->moveProbPct, 0, 100);
    c->speedPct       = clamp_int(c->speedPct, 40, 250);
    c->sitMinSec      = clamp_int(c->sitMinSec, 2, 180);
    c->sitMaxSec      = clamp_int(c->sitMaxSec, c->sitMinSec, 240);
    c->standMinSec    = clamp_int(c->standMinSec, 2, 180);
    c->standMaxSec    = clamp_int(c->standMaxSec, c->standMinSec, 240);
    c->loafMinSec     = clamp_int(c->loafMinSec, 2, 180);
    c->loafMaxSec     = clamp_int(c->loafMaxSec, c->loafMinSec, 240);
    c->sleepMinSec    = clamp_int(c->sleepMinSec, 3, 300);
    c->sleepMaxSec    = clamp_int(c->sleepMaxSec, c->sleepMinSec, 360);
    c->unicornMinSec  = clamp_int(c->unicornMinSec, 2, 120);
    c->unicornMaxSec  = clamp_int(c->unicornMaxSec, c->unicornMinSec, 180);
    c->gafasMinShines = clamp_int(c->gafasMinShines, 1, 10);
    c->gafasMaxShines = clamp_int(c->gafasMaxShines, c->gafasMinShines, 12);
    c->weightFly      = clamp_int(c->weightFly, 0, 100);
    c->weightMoto     = clamp_int(c->weightMoto, 0, 100);
    c->weightUnicorn  = clamp_int(c->weightUnicorn, 0, 100);
    if (c->weightFly + c->weightMoto + c->weightUnicorn <= 0) {
        c->weightFly = 33;
        c->weightMoto = 34;
        c->weightUnicorn = 33;
    }
}

static bool get_ini_path(wchar_t *outBuf, DWORD cap) {
    DWORD len = GetModuleFileNameW(NULL, outBuf, cap);
    if (len == 0 || len >= cap) return false;
    while (len > 0 && outBuf[len - 1] != L'\\' && outBuf[len - 1] != L'/') {
        len--;
    }
    const wchar_t *fname = L"gatito_ajustes.ini";
    DWORD flen = (DWORD)lstrlenW(fname);
    if (len + flen + 1 >= cap) return false;
    for (DWORD i = 0; i <= flen; ++i) {
        outBuf[len + i] = fname[i];
    }
    return true;
}

static void write_ini_int(const wchar_t *path, const wchar_t *key, int val) {
    wchar_t buf[32];
    wsprintfW(buf, L"%d", val);
    WritePrivateProfileStringW(L"Comportamiento", key, buf, path);
}

static void load_config_ini(void) {
    set_default_config(&g_app.cfg);
    wchar_t path[MAX_PATH];
    if (!get_ini_path(path, MAX_PATH)) return;
    if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES) return;

    const wchar_t *sec = L"Comportamiento";
    PetConfig *c = &g_app.cfg;
    c->moveProbPct    = (int)GetPrivateProfileIntW(sec, L"ProbabilidadMoverPct", c->moveProbPct, path);
    c->speedPct       = (int)GetPrivateProfileIntW(sec, L"VelocidadPct",         c->speedPct, path);
    c->sitMinSec      = (int)GetPrivateProfileIntW(sec, L"SentadoMinSeg",        c->sitMinSec, path);
    c->sitMaxSec      = (int)GetPrivateProfileIntW(sec, L"SentadoMaxSeg",        c->sitMaxSec, path);
    c->standMinSec    = (int)GetPrivateProfileIntW(sec, L"ParadoMinSeg",         c->standMinSec, path);
    c->standMaxSec    = (int)GetPrivateProfileIntW(sec, L"ParadoMaxSeg",         c->standMaxSec, path);
    c->loafMinSec     = (int)GetPrivateProfileIntW(sec, L"TumbadoMinSeg",        c->loafMinSec, path);
    c->loafMaxSec     = (int)GetPrivateProfileIntW(sec, L"TumbadoMaxSeg",        c->loafMaxSec, path);
    c->sleepMinSec    = (int)GetPrivateProfileIntW(sec, L"DormidoMinSeg",        c->sleepMinSec, path);
    c->sleepMaxSec    = (int)GetPrivateProfileIntW(sec, L"DormidoMaxSeg",        c->sleepMaxSec, path);
    c->unicornMinSec  = (int)GetPrivateProfileIntW(sec, L"UnicornioMinSeg",      c->unicornMinSec, path);
    c->unicornMaxSec  = (int)GetPrivateProfileIntW(sec, L"UnicornioMaxSeg",      c->unicornMaxSec, path);
    c->gafasMinShines = (int)GetPrivateProfileIntW(sec, L"GafasBrillosMin",      c->gafasMinShines, path);
    c->gafasMaxShines = (int)GetPrivateProfileIntW(sec, L"GafasBrillosMax",      c->gafasMaxShines, path);
    c->weightFly      = (int)GetPrivateProfileIntW(sec, L"PesoAlitas",           c->weightFly, path);
    c->weightMoto     = (int)GetPrivateProfileIntW(sec, L"PesoMoto",             c->weightMoto, path);
    c->weightUnicorn  = (int)GetPrivateProfileIntW(sec, L"PesoUnicornio",        c->weightUnicorn, path);
    clamp_config(c);
}

static void save_config_ini(void) {
    wchar_t path[MAX_PATH];
    if (!get_ini_path(path, MAX_PATH)) return;
    const PetConfig *c = &g_app.cfg;
    write_ini_int(path, L"ProbabilidadMoverPct", c->moveProbPct);
    write_ini_int(path, L"VelocidadPct",         c->speedPct);
    write_ini_int(path, L"SentadoMinSeg",        c->sitMinSec);
    write_ini_int(path, L"SentadoMaxSeg",        c->sitMaxSec);
    write_ini_int(path, L"ParadoMinSeg",         c->standMinSec);
    write_ini_int(path, L"ParadoMaxSeg",         c->standMaxSec);
    write_ini_int(path, L"TumbadoMinSeg",        c->loafMinSec);
    write_ini_int(path, L"TumbadoMaxSeg",        c->loafMaxSec);
    write_ini_int(path, L"DormidoMinSeg",        c->sleepMinSec);
    write_ini_int(path, L"DormidoMaxSeg",        c->sleepMaxSec);
    write_ini_int(path, L"UnicornioMinSeg",      c->unicornMinSec);
    write_ini_int(path, L"UnicornioMaxSeg",      c->unicornMaxSec);
    write_ini_int(path, L"GafasBrillosMin",      c->gafasMinShines);
    write_ini_int(path, L"GafasBrillosMax",      c->gafasMaxShines);
    write_ini_int(path, L"PesoAlitas",           c->weightFly);
    write_ini_int(path, L"PesoMoto",             c->weightMoto);
    write_ini_int(path, L"PesoUnicornio",        c->weightUnicorn);
}

/* ---------------- Screen / Work Area Helpers ---------------- */

static void get_work_area(RECT *rc) {
    if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, rc, 0)) {
        rc->left = 0;
        rc->top = 0;
        rc->right = GetSystemMetrics(SM_CXSCREEN);
        rc->bottom = GetSystemMetrics(SM_CYSCREEN);
    }
}

static int get_bottom_pad_for_state(PetState st) {
    switch (st) {
        case STATE_SIT:          return BOTTOM_PAD_SIT;
        case STATE_STAND:        return BOTTOM_PAD_STAND;
        case STATE_LOAF:         return BOTTOM_PAD_LOAF;
        case STATE_SLEEP_BELLY:  return BOTTOM_PAD_SLEEP_BELLY;
        case STATE_PAUSED_SLEEP: return BOTTOM_PAD_SLEEP_BELLY;
        case STATE_FLY:          return BOTTOM_PAD_FLY;
        case STATE_MOTO:         return BOTTOM_PAD_MOTO;
        case STATE_UNICORN_IN:   return BOTTOM_PAD_UNICORN_IN;
        case STATE_UNICORN_READY:return BOTTOM_PAD_UNICORN_IDLE;
        case STATE_UNICORN_FLY:  return BOTTOM_PAD_UNICORN_FLY;
        case STATE_UNICORN_STAY: return BOTTOM_PAD_UNICORN_IDLE;
        case STATE_UNICORN_OUT:  return BOTTOM_PAD_UNICORN_OUT;
        case STATE_DRAG:         return BOTTOM_PAD_FLY;
    }
    return BOTTOM_PAD_SIT;
}

static float get_taskbar_rest_y(const RECT *wa) {
    return (float)(wa->bottom - g_app.winH);
}

static void clamp_position_to_screen(void) {
    RECT wa;
    get_work_area(&wa);
    float minX = (float)(wa.left - CAT_BASE_X * g_app.scale);
    float maxX = (float)(wa.right - g_app.winW + CAT_BASE_X * g_app.scale);
    float minY = (float)(wa.top - CAT_BASE_Y * g_app.scale);
    float maxY = (float)(wa.bottom - g_app.winH);
    if (g_app.posX < minX) g_app.posX = minX;
    if (g_app.posX > maxX) g_app.posX = maxX;
    if (g_app.posY < minY) g_app.posY = minY;
    if (g_app.posY > maxY) g_app.posY = maxY;
}

/* ---------------- Reusable GDI Surface ---------------- */

static void free_surface(void) {
    if (g_app.memDC) {
        if (g_app.hOldBmp) {
            SelectObject(g_app.memDC, g_app.hOldBmp);
            g_app.hOldBmp = NULL;
        }
        if (g_app.hBmp) {
            DeleteObject(g_app.hBmp);
            g_app.hBmp = NULL;
        }
        DeleteDC(g_app.memDC);
        g_app.memDC = NULL;
    }
    g_app.pixels = NULL;
}

static bool init_surface(int scale) {
    free_surface();
    g_app.scale = scale;
    g_app.winW = CANVAS_W * scale;
    g_app.winH = CANVAS_H * scale;

    HDC screenDC = GetDC(NULL);
    g_app.memDC = CreateCompatibleDC(screenDC);
    ReleaseDC(NULL, screenDC);
    if (!g_app.memDC) return false;

    BITMAPINFO bmi;
    ZeroMemory(&bmi, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = g_app.winW;
    bmi.bmiHeader.biHeight = -g_app.winH; /* top-down DIB */
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void *bits = NULL;
    g_app.hBmp = CreateDIBSection(g_app.memDC, &bmi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!g_app.hBmp || !bits) {
        free_surface();
        return false;
    }
    g_app.pixels = (uint32_t *)bits;
    g_app.hOldBmp = (HBITMAP)SelectObject(g_app.memDC, g_app.hBmp);

    g_app.lastRenderedPtr = NULL;
    return true;
}

/* ---------------- Particles ---------------- */

static void spawn_particle(ParticleKind kind, float x, float y, float vx, float vy, uint32_t life_ms) {
    int slot = -1;
    uint32_t oldest = 0;
    for (int i = 0; i < MAX_PARTICLES; ++i) {
        if (g_app.particles[i].kind == PARTICLE_NONE) {
            slot = i;
            break;
        }
        if (g_app.particles[i].age_ms >= oldest) {
            oldest = g_app.particles[i].age_ms;
            slot = i;
        }
    }
    if (slot >= 0) {
        g_app.particles[slot].kind = kind;
        g_app.particles[slot].x = x;
        g_app.particles[slot].y = y;
        g_app.particles[slot].vx = vx;
        g_app.particles[slot].vy = vy;
        g_app.particles[slot].age_ms = 0;
        g_app.particles[slot].life_ms = life_ms;
    }
}

static void spawn_pet_hearts(void) {
    int count = rng_range(3, 4);
    for (int i = 0; i < count; ++i) {
        float px = (float)CAT_BASE_X + 7.0f + (float)rng_range(0, 14);
        float py = (float)CAT_BASE_Y + 3.0f + (float)rng_range(-2, 3);
        float vx = (float)rng_range(-40, 40) / 10.0f;
        float vy = -11.0f - (float)rng_range(0, 50) / 10.0f;
        uint32_t life = (uint32_t)rng_range(850, 1250);
        spawn_particle(PARTICLE_HEART, px, py, vx, vy, life);
    }
}

static void spawn_sleep_zzz(void) {
    float headX = g_app.facingRight ? ((float)CAT_BASE_X + 20.0f) : ((float)CAT_BASE_X + 6.0f);
    float headY = (float)CAT_BASE_Y + 9.0f;
    float vx = g_app.facingRight ? 3.5f : -3.5f;
    float vy = -7.5f;
    ParticleKind kind = g_app.zzzToggleBig ? PARTICLE_Z_BIG : PARTICLE_Z_SMALL;
    g_app.zzzToggleBig = !g_app.zzzToggleBig;
    spawn_particle(kind, headX, headY, vx, vy, 1700);
}

static bool has_active_particles(void) {
    for (int i = 0; i < MAX_PARTICLES; ++i) {
        if (g_app.particles[i].kind != PARTICLE_NONE) return true;
    }
    return false;
}

static void update_particles(uint32_t dt_ms) {
    float dt = (float)dt_ms / 1000.0f;
    for (int i = 0; i < MAX_PARTICLES; ++i) {
        Particle *p = &g_app.particles[i];
        if (p->kind == PARTICLE_NONE) continue;
        p->age_ms += dt_ms;
        if (p->age_ms >= p->life_ms) {
            p->kind = PARTICLE_NONE;
            continue;
        }
        p->x += p->vx * dt;
        p->y += p->vy * dt;
    }
}

/* ---------------- Pixel Drawing (Nearest-Neighbor, Bounds-Checked) ---------------- */

static void draw_virtual_pixel(int vx, int vy, uint32_t premulColor) {
    if (premulColor == 0u) return;
    if (vx < 0 || vx >= CANVAS_W || vy < 0 || vy >= CANVAS_H) return;
    int s = g_app.scale;
    int px0 = vx * s;
    int py0 = vy * s;
    for (int dy = 0; dy < s; ++dy) {
        uint32_t *row = g_app.pixels + (py0 + dy) * g_app.winW + px0;
        for (int dx = 0; dx < s; ++dx) {
            row[dx] = premulColor;
        }
    }
}

static void draw_cat_sprite(const uint8_t *frameData, int offsetX, int offsetY, bool flipX) {
    for (int y = 0; y < SPRITE_H; ++y) {
        int vy = offsetY + y;
        if (vy < 0 || vy >= CANVAS_H) continue;
        const uint8_t *srcRow = frameData + y * SPRITE_W;
        for (int x = 0; x < SPRITE_W; ++x) {
            int sx = flipX ? (SPRITE_W - 1 - x) : x;
            uint8_t idx = srcRow[sx];
            if (idx == 0) continue;
            draw_virtual_pixel(offsetX + x, vy, SPRITE_PALETTE[idx]);
        }
    }
}

static void draw_particles(void) {
    for (int i = 0; i < MAX_PARTICLES; ++i) {
        const Particle *p = &g_app.particles[i];
        if (p->kind == PARTICLE_NONE) continue;

        float t = (float)p->age_ms / (float)p->life_ms;
        float alphaF = (t < 0.65f) ? 1.0f : (1.0f - (t - 0.65f) / 0.35f);
        if (alphaF < 0.0f) alphaF = 0.0f;
        uint8_t a = (uint8_t)(alphaF * 255.0f);
        if (a < 8) continue;

        int bx = (int)floorf(p->x + 0.5f);
        int by = (int)floorf(p->y + 0.5f);

        if (p->kind == PARTICLE_HEART) {
            uint32_t cOutline = make_premul_bgra(120, 28, 52, a);
            uint32_t cFill    = make_premul_bgra(255, 92, 138, a);
            uint32_t cHi      = make_premul_bgra(255, 220, 232, a);
            for (int y = 0; y < 6; ++y) {
                for (int x = 0; x < 7; ++x) {
                    uint8_t v = HEART_GLYPH[y][x];
                    if (v == 1) draw_virtual_pixel(bx + x, by + y, cOutline);
                    else if (v == 2) draw_virtual_pixel(bx + x, by + y, cFill);
                    else if (v == 3) draw_virtual_pixel(bx + x, by + y, cHi);
                }
            }
        } else if (p->kind == PARTICLE_Z_SMALL) {
            uint32_t cOutline = make_premul_bgra(58, 72, 110, a);
            uint32_t cFill    = make_premul_bgra(220, 236, 255, a);
            for (int y = 0; y < 5; ++y) {
                for (int x = 0; x < 5; ++x) {
                    uint8_t v = Z_SMALL_GLYPH[y][x];
                    if (v == 1) draw_virtual_pixel(bx + x, by + y, cOutline);
                    else if (v == 2) draw_virtual_pixel(bx + x, by + y, cFill);
                }
            }
        } else if (p->kind == PARTICLE_Z_BIG) {
            uint32_t cOutline = make_premul_bgra(58, 72, 110, a);
            uint32_t cFill    = make_premul_bgra(235, 244, 255, a);
            for (int y = 0; y < 7; ++y) {
                for (int x = 0; x < 6; ++x) {
                    uint8_t v = Z_BIG_GLYPH[y][x];
                    if (v == 1) draw_virtual_pixel(bx + x, by + y, cOutline);
                    else if (v == 2) draw_virtual_pixel(bx + x, by + y, cFill);
                }
            }
        }
    }
}

/* ---------------- Timer Rate Control ---------------- */

static void update_timer_rate(void) {
    bool needsFast = (g_app.state == STATE_FLY) ||
                     (g_app.state == STATE_MOTO) ||
                     (g_app.state == STATE_UNICORN_IN) ||
                     (g_app.state == STATE_UNICORN_FLY) ||
                     (g_app.state == STATE_UNICORN_STAY && g_app.subAction == 1) ||
                     (g_app.state == STATE_UNICORN_OUT) ||
                     (g_app.state == STATE_DRAG) ||
                     (g_app.state == STATE_SIT && g_app.subAction != SIT_SUB_NONE && g_app.subAction != SIT_SUB_GAFAS_HOLD) ||
                     (g_app.hopMs > 0) ||
                     has_active_particles();
    UINT desired = needsFast ? 33u : 80u; /* 30 FPS when active, ~12 FPS when calm */
    if (desired != g_app.currentTimerMs) {
        g_app.currentTimerMs = desired;
        SetTimer(g_app.hwnd, TIMER_ID_MAIN, desired, NULL);
    }
}

/* ---------------- Autonomous State Machine ---------------- */

static void enter_state(PetState newState) {
    g_app.state = newState;
    g_app.stateElapsedMs = 0;
    g_app.animElapsedMs = 0;
    g_app.animFrame = 0;
    g_app.animLoopsDone = 0;
    g_app.animLoopsTarget = 0;
    g_app.subAction = 0;
    g_app.subElapsedMs = 0;
    g_app.subDurationMs = 0;
    g_app.zzzSpawnMs = 0;

    switch (newState) {
        case STATE_SIT:
            g_app.stateDurationMs = (uint32_t)rng_range(g_app.cfg.sitMinSec * 1000, g_app.cfg.sitMaxSec * 1000);
            g_app.subCooldownMs = (uint32_t)rng_range(2800, 6000);
            break;
        case STATE_STAND:
            g_app.stateDurationMs = (uint32_t)rng_range(g_app.cfg.standMinSec * 1000, g_app.cfg.standMaxSec * 1000);
            break;
        case STATE_LOAF:
            g_app.stateDurationMs = (uint32_t)rng_range(g_app.cfg.loafMinSec * 1000, g_app.cfg.loafMaxSec * 1000);
            g_app.subCooldownMs = (uint32_t)rng_range(2200, 4800);
            break;
        case STATE_SLEEP_BELLY:
            g_app.stateDurationMs = (uint32_t)rng_range(g_app.cfg.sleepMinSec * 1000, g_app.cfg.sleepMaxSec * 1000);
            g_app.subCooldownMs = (uint32_t)rng_range(2400, 5200);
            g_app.zzzSpawnMs = 700;
            break;
        case STATE_PAUSED_SLEEP:
            g_app.stateDurationMs = 0xFFFFFFFFu;
            g_app.subCooldownMs = (uint32_t)rng_range(2600, 5800);
            g_app.zzzSpawnMs = 700;
            break;
        case STATE_FLY:
        case STATE_MOTO:
        case STATE_UNICORN_FLY:
            g_app.stateDurationMs = (uint32_t)rng_range(4000, 12000);
            break;
        case STATE_UNICORN_READY:
            g_app.stateDurationMs = 950; /* proud pause after transforming before takeoff */
            break;
        case STATE_UNICORN_STAY:
            g_app.stateDurationMs = (uint32_t)rng_range(g_app.cfg.unicornMinSec * 1000, g_app.cfg.unicornMaxSec * 1000);
            g_app.subAction = 1; /* start with a majestic mane wave upon landing */
            g_app.subCooldownMs = (uint32_t)rng_range(1800, 3200);
            break;
        case STATE_UNICORN_IN:
        case STATE_UNICORN_OUT:
        case STATE_DRAG:
            g_app.stateDurationMs = 0xFFFFFFFFu;
            break;
    }
    update_timer_rate();
}

static void trigger_sit_lick(void) {
    g_app.subAction = SIT_SUB_LICK_IN;
    g_app.animFrame = 0;
    g_app.animElapsedMs = 0;
    g_app.animLoopsDone = 0;
    g_app.animLoopsTarget = rng_range(3, 6);
    update_timer_rate();
}

static void trigger_sit_gafas(void) {
    g_app.subAction = SIT_SUB_GAFAS_IN;
    g_app.animFrame = 0;
    g_app.animElapsedMs = 0;
    g_app.animLoopsDone = 0;
    g_app.animLoopsTarget = rng_range(g_app.cfg.gafasMinShines, g_app.cfg.gafasMaxShines);
    update_timer_rate();
}

static void pick_flight_destination(void) {
    RECT wa;
    get_work_area(&wa);

    int marginX = g_app.winW / 2;
    int minX = wa.left + 8;
    int maxX = wa.right - g_app.winW - 8;
    if (maxX < minX) maxX = minX;

    int minY = wa.top + 10;
    int restY = (int)get_taskbar_rest_y(&wa);
    if (restY < minY) restY = minY;

    int roll = rng_range(0, 99);
    if (!g_app.grounded || roll < 60) {
        int tx = rng_range(minX, maxX);
        if (abs(tx - (int)g_app.posX) < marginX && (maxX - minX) > marginX * 2) {
            tx = (g_app.posX < (float)((minX + maxX) / 2)) ? rng_range((minX + maxX) / 2, maxX)
                                                           : rng_range(minX, (minX + maxX) / 2);
        }
        g_app.targetX = (float)tx;
        g_app.targetY = (float)restY;
        g_app.targetGrounded = true;
    } else if (roll < 82) {
        int edge = rng_range(0, 2);
        if (edge == 0) {
            g_app.targetX = (float)minX;
            g_app.targetY = (float)rng_range(minY, restY);
        } else if (edge == 1) {
            g_app.targetX = (float)maxX;
            g_app.targetY = (float)rng_range(minY, restY);
        } else {
            g_app.targetX = (float)rng_range(minX, maxX);
            g_app.targetY = (float)(minY + rng_range(0, 40));
        }
        g_app.targetGrounded = false;
    } else {
        g_app.targetX = (float)rng_range(minX, maxX);
        g_app.targetY = (float)rng_range(minY, restY);
        g_app.targetGrounded = false;
    }

    if (g_app.targetX > g_app.posX + 4.0f) g_app.facingRight = true;
    else if (g_app.targetX < g_app.posX - 4.0f) g_app.facingRight = false;
}

static void start_fly_to_random_destination(void) {
    pick_flight_destination();
    g_app.grounded = false;
    g_app.hoverRemainMs = 0;
    enter_state(STATE_FLY);
}

static void start_moto_ride(void) {
    RECT wa;
    get_work_area(&wa);

    int minX = wa.left + 8;
    int maxX = wa.right - g_app.winW - 8;
    if (maxX < minX) maxX = minX;

    int tx = rng_range(minX, maxX);
    int minDist = (maxX - minX) / 3;
    if (abs(tx - (int)g_app.posX) < minDist && (maxX - minX) > g_app.winW) {
        tx = (g_app.posX < (float)((minX + maxX) / 2)) ? rng_range((minX + maxX) / 2, maxX)
                                                       : rng_range(minX, (minX + maxX) / 2);
    }

    g_app.posY = get_taskbar_rest_y(&wa);
    g_app.targetX = (float)tx;
    g_app.targetY = g_app.posY;
    g_app.grounded = true;
    g_app.targetGrounded = true;
    if (g_app.targetX > g_app.posX + 2.0f) g_app.facingRight = true;
    else if (g_app.targetX < g_app.posX - 2.0f) g_app.facingRight = false;
    enter_state(STATE_MOTO);
}

static void start_unicorn_flight(void) {
    pick_flight_destination();
    RECT wa;
    get_work_area(&wa);
    g_app.targetY = get_taskbar_rest_y(&wa);
    g_app.targetGrounded = true;
    g_app.hoverRemainMs = 0;
    enter_state(STATE_UNICORN_IN);
}

static void start_random_mobility(void) {
    RECT wa;
    get_work_area(&wa);
    bool onTaskbar = fabsf(g_app.posY - get_taskbar_rest_y(&wa)) <= (float)(12 * g_app.scale);

    int wFly  = g_app.cfg.weightFly;
    int wMoto = onTaskbar ? g_app.cfg.weightMoto : 0;
    int wUni  = g_app.cfg.weightUnicorn;
    int total = wFly + wMoto + wUni;
    if (total <= 0) {
        start_fly_to_random_destination();
        return;
    }

    int roll = rng_range(0, total - 1);
    if (roll < wMoto) {
        start_moto_ride();
    } else if (roll < wMoto + wUni) {
        start_unicorn_flight();
    } else {
        start_fly_to_random_destination();
    }
}

static void enter_random_resting_state(void) {
    int r = rng_range(0, 99);
    if (r < 34) {
        enter_state(STATE_SIT);
    } else if (r < 54) {
        g_app.facingRight = (rng_range(0, 1) == 1);
        enter_state(STATE_STAND);
    } else if (r < 78) {
        enter_state(STATE_LOAF);
    } else {
        enter_state(STATE_SLEEP_BELLY);
    }
}

static void pick_next_autonomous_state(void) {
    if (!g_app.grounded) {
        start_fly_to_random_destination();
        return;
    }

    int roll = rng_range(0, 99);
    if (roll < g_app.cfg.moveProbPct) {
        start_random_mobility();
    } else {
        enter_random_resting_state();
    }
}

static void update_sit_state(uint32_t dt_ms) {
    switch ((SitSub)g_app.subAction) {
        case SIT_SUB_NONE:
            if (g_app.animElapsedMs >= 300) {
                g_app.animElapsedMs %= 300;
                g_app.animFrame = (g_app.animFrame + 1) % FRAMES_SIT;
            }
            if (g_app.stateElapsedMs >= g_app.stateDurationMs) {
                pick_next_autonomous_state();
                return;
            }
            if (dt_ms >= g_app.subCooldownMs) {
                /* Trigger a fun sit subaction (paw lick or cool sunglasses!) */
                if (rng_range(0, 99) < 55) trigger_sit_lick();
                else trigger_sit_gafas();
            } else {
                g_app.subCooldownMs -= dt_ms;
            }
            break;

        case SIT_SUB_LICK_IN:
            if (g_app.animElapsedMs >= 180) {
                g_app.animElapsedMs = 0;
                g_app.animFrame++;
                if (g_app.animFrame >= FRAMES_SIT_LICK_IN) {
                    g_app.subAction = SIT_SUB_LICK_LOOP;
                    g_app.animFrame = 0;
                }
            }
            break;

        case SIT_SUB_LICK_LOOP:
            if (g_app.animElapsedMs >= 230) {
                g_app.animElapsedMs %= 230;
                g_app.animFrame++;
                if (g_app.animFrame >= FRAMES_SIT_LICK) {
                    g_app.animFrame = 0;
                    g_app.animLoopsDone++;
                    if (g_app.animLoopsDone >= g_app.animLoopsTarget) {
                        g_app.subAction = SIT_SUB_LICK_OUT;
                        g_app.animElapsedMs = 0;
                    }
                }
            }
            break;

        case SIT_SUB_LICK_OUT:
            if (g_app.animElapsedMs >= 200) {
                g_app.animElapsedMs = 0;
                g_app.animFrame++;
                if (g_app.animFrame >= FRAMES_SIT_LICK_OUT) {
                    g_app.subAction = SIT_SUB_NONE;
                    g_app.animFrame = 0;
                    g_app.subCooldownMs = (uint32_t)rng_range(4500, 9000);
                }
            }
            break;

        case SIT_SUB_GAFAS_IN:
            if (g_app.animElapsedMs >= 140) {
                g_app.animElapsedMs %= 140;
                g_app.animFrame++;
                if (g_app.animFrame >= FRAMES_SIT_GAFAS_IN) {
                    g_app.subAction = SIT_SUB_GAFAS_HOLD;
                    g_app.animFrame = 0;
                    g_app.subElapsedMs = 0;
                    g_app.subDurationMs = (uint32_t)rng_range(1800, 3000);
                }
            }
            break;

        case SIT_SUB_GAFAS_HOLD:
            g_app.subElapsedMs += dt_ms;
            if (g_app.subElapsedMs >= g_app.subDurationMs) {
                g_app.subElapsedMs = 0;
                if (g_app.animLoopsDone < g_app.animLoopsTarget) {
                    g_app.subAction = SIT_SUB_GAFAS_BRILLO;
                    g_app.animFrame = 0;
                    g_app.animElapsedMs = 0;
                } else {
                    g_app.subAction = SIT_SUB_GAFAS_OUT;
                    g_app.animFrame = 0;
                    g_app.animElapsedMs = 0;
                }
            }
            break;

        case SIT_SUB_GAFAS_BRILLO:
            if (g_app.animElapsedMs >= 85) {
                g_app.animElapsedMs %= 85;
                g_app.animFrame++;
                if (g_app.animFrame >= FRAMES_SIT_GAFAS_BRILLO) {
                    g_app.animLoopsDone++;
                    g_app.subAction = SIT_SUB_GAFAS_HOLD;
                    g_app.animFrame = 0;
                    g_app.subElapsedMs = 0;
                    g_app.subDurationMs = (uint32_t)rng_range(2600, 4600);
                }
            }
            break;

        case SIT_SUB_GAFAS_OUT:
            if (g_app.animElapsedMs >= 140) {
                g_app.animElapsedMs %= 140;
                g_app.animFrame++;
                if (g_app.animFrame >= FRAMES_SIT_GAFAS_OUT) {
                    g_app.subAction = SIT_SUB_NONE;
                    g_app.animFrame = 0;
                    g_app.subCooldownMs = (uint32_t)rng_range(5500, 11000);
                }
            }
            break;
    }
}

static void update_loaf_state(uint32_t dt_ms) {
    if (g_app.subAction == LOAF_SUB_NONE) {
        if (g_app.stateElapsedMs >= g_app.stateDurationMs) {
            pick_next_autonomous_state();
            return;
        }
        if (dt_ms >= g_app.subCooldownMs) {
            int r = rng_range(0, 99);
            g_app.subElapsedMs = 0;
            if (r < 35) {
                g_app.subAction = LOAF_SUB_BLINK;
                g_app.subDurationMs = 190;
            } else if (r < 58) {
                g_app.subAction = LOAF_SUB_FACE;
                g_app.subDurationMs = 420;
            } else if (r < 78) {
                g_app.subAction = LOAF_SUB_SQUISH;
                g_app.subDurationMs = 480;
            } else {
                g_app.subAction = LOAF_SUB_SLEEP;
                g_app.subDurationMs = (uint32_t)rng_range(4500, 9500);
                g_app.zzzSpawnMs = 700;
            }
        } else {
            g_app.subCooldownMs -= dt_ms;
        }
    } else {
        g_app.subElapsedMs += dt_ms;
        if (g_app.subAction == LOAF_SUB_SLEEP) {
            g_app.zzzSpawnMs += dt_ms;
            if (g_app.zzzSpawnMs >= 1250) {
                g_app.zzzSpawnMs = 0;
                spawn_sleep_zzz();
            }
        }
        if (g_app.subElapsedMs >= g_app.subDurationMs) {
            g_app.subAction = LOAF_SUB_NONE;
            g_app.subCooldownMs = (uint32_t)rng_range(2400, 5400);
        }
    }
}

static void update_belly_sleep_state(uint32_t dt_ms, bool allowExit) {
    g_app.zzzSpawnMs += dt_ms;
    if (g_app.zzzSpawnMs >= 1250) {
        g_app.zzzSpawnMs = 0;
        spawn_sleep_zzz();
    }

    if (g_app.subAction == BELLY_SUB_NONE) {
        if (allowExit && g_app.stateElapsedMs >= g_app.stateDurationMs) {
            pick_next_autonomous_state();
            return;
        }
        if (dt_ms >= g_app.subCooldownMs) {
            int r = rng_range(0, 3);
            g_app.subElapsedMs = 0;
            if (r == 0) {
                g_app.subAction = BELLY_SUB_FACE_DOWN;
                g_app.subDurationMs = 440;
            } else if (r == 1) {
                g_app.subAction = BELLY_SUB_FACE_UP;
                g_app.subDurationMs = 440;
            } else if (r == 2) {
                g_app.subAction = BELLY_SUB_FRONT_PAWS;
                g_app.subDurationMs = 340;
            } else {
                g_app.subAction = BELLY_SUB_BACK_PAW;
                g_app.subDurationMs = 340;
            }
        } else {
            g_app.subCooldownMs -= dt_ms;
        }
    } else {
        g_app.subElapsedMs += dt_ms;
        if (g_app.subElapsedMs >= g_app.subDurationMs) {
            g_app.subAction = BELLY_SUB_NONE;
            g_app.subCooldownMs = (uint32_t)rng_range(2800, 6200);
        }
    }
}

static void update_simulation(uint32_t dt_ms) {
    if (dt_ms > 150) dt_ms = 150;

    update_particles(dt_ms);

    if (g_app.hopMs > 0) {
        if (dt_ms >= g_app.hopMs) g_app.hopMs = 0;
        else g_app.hopMs -= dt_ms;
    }

    g_app.stateElapsedMs += dt_ms;
    g_app.animElapsedMs += dt_ms;

    switch (g_app.state) {
        case STATE_SIT:
            update_sit_state(dt_ms);
            break;

        case STATE_STAND:
            if (g_app.animElapsedMs >= 450) {
                g_app.animElapsedMs %= 450;
                g_app.animFrame = (g_app.animFrame + 1) % FRAMES_STAND;
            }
            if (g_app.stateElapsedMs >= g_app.stateDurationMs) {
                pick_next_autonomous_state();
            }
            break;

        case STATE_LOAF:
            update_loaf_state(dt_ms);
            break;

        case STATE_SLEEP_BELLY:
            update_belly_sleep_state(dt_ms, true);
            break;

        case STATE_PAUSED_SLEEP:
            update_belly_sleep_state(dt_ms, false);
            break;

        case STATE_FLY: {
            if (g_app.animElapsedMs >= 95) {
                g_app.animElapsedMs %= 95;
                g_app.animFrame = (g_app.animFrame + 1) % FRAMES_FLY;
            }
            g_app.flyBobPhase += (float)dt_ms * 0.0075f;
            if (g_app.flyBobPhase > 6.2831853f) g_app.flyBobPhase -= 6.2831853f;

            if (g_app.hoverRemainMs > 0) {
                if (dt_ms >= g_app.hoverRemainMs) {
                    g_app.hoverRemainMs = 0;
                    start_fly_to_random_destination();
                } else {
                    g_app.hoverRemainMs -= dt_ms;
                }
                break;
            }

            float dx = g_app.targetX - g_app.posX;
            float dy = g_app.targetY - g_app.posY;
            float dist = sqrtf(dx * dx + dy * dy);
            float speed = (float)(65 + g_app.scale * 16) * ((float)g_app.cfg.speedPct / 100.0f);
            float step = speed * ((float)dt_ms / 1000.0f);

            if (dist <= step + 1.5f) {
                g_app.posX = g_app.targetX;
                g_app.posY = g_app.targetY;
                g_app.grounded = g_app.targetGrounded;
                if (g_app.grounded) {
                    enter_random_resting_state();
                } else {
                    g_app.hoverRemainMs = (uint32_t)rng_range(1000, 2500);
                }
            } else {
                g_app.posX += (dx / dist) * step;
                g_app.posY += (dy / dist) * step;
                if (dx > 2.0f) g_app.facingRight = true;
                else if (dx < -2.0f) g_app.facingRight = false;
            }
            break;
        }

        case STATE_MOTO: {
            if (g_app.animElapsedMs >= 105) {
                g_app.animElapsedMs %= 105;
                g_app.animFrame = (g_app.animFrame + 1) % FRAMES_MOTO;
            }
            float dx = g_app.targetX - g_app.posX;
            float speed = (float)(115 + g_app.scale * 24) * ((float)g_app.cfg.speedPct / 100.0f);
            float step = speed * ((float)dt_ms / 1000.0f);

            if (fabsf(dx) <= step + 1.5f) {
                g_app.posX = g_app.targetX;
                g_app.grounded = true;
                enter_random_resting_state();
            } else {
                g_app.posX += (dx > 0.0f ? step : -step);
                g_app.facingRight = (dx > 0.0f);
            }
            break;
        }

        case STATE_UNICORN_IN: {
            if (g_app.animElapsedMs >= 135) {
                g_app.animElapsedMs %= 135;
                g_app.animFrame++;
                if (g_app.animFrame >= FRAMES_UNICORN_IN) {
                    enter_state(STATE_UNICORN_READY);
                }
            }
            break;
        }

        case STATE_UNICORN_READY: {
            if (g_app.stateElapsedMs >= g_app.stateDurationMs) {
                g_app.grounded = false;
                g_app.flyBobPhase = 0.0f;
                enter_state(STATE_UNICORN_FLY);
            }
            break;
        }

        case STATE_UNICORN_FLY: {
            g_app.animFrame = 0;
            g_app.flyBobPhase += (float)dt_ms * 0.008f;
            if (g_app.flyBobPhase > 6.2831853f) g_app.flyBobPhase -= 6.2831853f;

            float dx = g_app.targetX - g_app.posX;
            float dy = g_app.targetY - g_app.posY;
            float dist = sqrtf(dx * dx + dy * dy);
            float speed = (float)(100 + g_app.scale * 22) * ((float)g_app.cfg.speedPct / 100.0f);
            float step = speed * ((float)dt_ms / 1000.0f);

            if (dist <= step + 2.0f) {
                g_app.posX = g_app.targetX;
                g_app.posY = g_app.targetY;
                g_app.grounded = true;
                enter_state(STATE_UNICORN_STAY);
            } else {
                float liftY = (dist > (float)(g_app.winW * 2)) ? -0.35f : 0.0f;
                g_app.posX += (dx / dist) * step;
                g_app.posY += (dy / dist + liftY) * step;
                RECT wa;
                get_work_area(&wa);
                if (g_app.posY < (float)(wa.top + 12)) g_app.posY = (float)(wa.top + 12);
                if (dx > 2.0f) g_app.facingRight = true;
                else if (dx < -2.0f) g_app.facingRight = false;
            }
            break;
        }

        case STATE_UNICORN_STAY: {
            if (g_app.subAction == 1) {
                /* Playing majestic rainbow mane wave */
                if (g_app.animElapsedMs >= 135) {
                    g_app.animElapsedMs %= 135;
                    g_app.animFrame++;
                    if (g_app.animFrame >= FRAMES_UNICORN_MANE) {
                        g_app.animFrame = 0;
                        g_app.subAction = 0;
                        g_app.subCooldownMs = (uint32_t)rng_range(1800, 3400);
                    }
                }
            } else {
                /* Standing proudly as unicorn between mane waves */
                if (g_app.stateElapsedMs >= g_app.stateDurationMs) {
                    enter_state(STATE_UNICORN_OUT);
                    break;
                }
                if (dt_ms >= g_app.subCooldownMs) {
                    g_app.subAction = 1;
                    g_app.animFrame = 0;
                    g_app.animElapsedMs = 0;
                } else {
                    g_app.subCooldownMs -= dt_ms;
                }
            }
            break;
        }

        case STATE_UNICORN_OUT: {
            if (g_app.animElapsedMs >= 130) {
                g_app.animElapsedMs %= 130;
                g_app.animFrame++;
                if (g_app.animFrame >= FRAMES_UNICORN_OUT) {
                    enter_random_resting_state();
                }
            }
            break;
        }

        case STATE_DRAG: {
            if (g_app.animElapsedMs >= 70) {
                g_app.animElapsedMs %= 70;
                g_app.animFrame = (g_app.animFrame + 1) % FRAMES_FLY;
            }
            g_app.flyBobPhase += (float)dt_ms * 0.01f;
            if (g_app.flyBobPhase > 6.2831853f) g_app.flyBobPhase -= 6.2831853f;
            break;
        }
    }

    update_timer_rate();
}

/* ---------------- Rendering to Layered Window ---------------- */

static const uint8_t *get_current_frame_ptr(bool *outFlipX) {
    *outFlipX = g_app.facingRight;

    switch (g_app.state) {
        case STATE_SIT:
            *outFlipX = false; /* sit and its subactions face forward */
            switch ((SitSub)g_app.subAction) {
                case SIT_SUB_NONE:         return SPRITE_SIT[g_app.animFrame % FRAMES_SIT];
                case SIT_SUB_LICK_IN:      return SPRITE_SIT_LICK_IN[g_app.animFrame % FRAMES_SIT_LICK_IN];
                case SIT_SUB_LICK_LOOP:    return SPRITE_SIT_LICK[g_app.animFrame % FRAMES_SIT_LICK];
                case SIT_SUB_LICK_OUT:     return SPRITE_SIT_LICK_OUT[g_app.animFrame % FRAMES_SIT_LICK_OUT];
                case SIT_SUB_GAFAS_IN:     return SPRITE_SIT_GAFAS_IN[g_app.animFrame % FRAMES_SIT_GAFAS_IN];
                case SIT_SUB_GAFAS_HOLD:   return SPRITE_SIT_GAFAS[0];
                case SIT_SUB_GAFAS_BRILLO: return SPRITE_SIT_GAFAS_BRILLO[g_app.animFrame % FRAMES_SIT_GAFAS_BRILLO];
                case SIT_SUB_GAFAS_OUT:    return SPRITE_SIT_GAFAS_OUT[g_app.animFrame % FRAMES_SIT_GAFAS_OUT];
            }
            return SPRITE_SIT[0];

        case STATE_STAND:
            return SPRITE_STAND[g_app.animFrame % FRAMES_STAND];

        case STATE_LOAF:
            switch ((LoafSub)g_app.subAction) {
                case LOAF_SUB_NONE:   return SPRITE_LOAF[0];
                case LOAF_SUB_BLINK:  return SPRITE_LOAF_BLINK[0];
                case LOAF_SUB_FACE:   return SPRITE_LOAF_FACE[0];
                case LOAF_SUB_SQUISH: return SPRITE_LOAF_SQUISH[0];
                case LOAF_SUB_SLEEP:  return SPRITE_LOAF_SLEEP[0];
            }
            return SPRITE_LOAF[0];

        case STATE_SLEEP_BELLY:
        case STATE_PAUSED_SLEEP:
            switch ((BellySub)g_app.subAction) {
                case BELLY_SUB_NONE:       return SPRITE_SLEEP_BELLY[0];
                case BELLY_SUB_FACE_DOWN:  return SPRITE_SLEEP_BELLY_FACE_DOWN[0];
                case BELLY_SUB_FACE_UP:    return SPRITE_SLEEP_BELLY_FACE_UP[0];
                case BELLY_SUB_FRONT_PAWS: return SPRITE_SLEEP_BELLY_FRONT_PAWS[0];
                case BELLY_SUB_BACK_PAW:   return SPRITE_SLEEP_BELLY_BACK_PAW[0];
            }
            return SPRITE_SLEEP_BELLY[0];

        case STATE_FLY:
        case STATE_DRAG:
            return SPRITE_FLY[g_app.animFrame % FRAMES_FLY];

        case STATE_MOTO:
            return SPRITE_MOTO[g_app.animFrame % FRAMES_MOTO];

        case STATE_UNICORN_IN:
            return SPRITE_UNICORN_IN[g_app.animFrame % FRAMES_UNICORN_IN];

        case STATE_UNICORN_READY:
            return SPRITE_UNICORN_IDLE[0];

        case STATE_UNICORN_FLY:
            return SPRITE_UNICORN_FLY[0];

        case STATE_UNICORN_STAY:
            if (g_app.subAction == 1) {
                return SPRITE_UNICORN_MANE[g_app.animFrame % FRAMES_UNICORN_MANE];
            }
            return SPRITE_UNICORN_IDLE[0];

        case STATE_UNICORN_OUT:
            return SPRITE_UNICORN_OUT[g_app.animFrame % FRAMES_UNICORN_OUT];
    }

    return SPRITE_SIT[0];
}

static void render_and_present(bool forceRedraw) {
    if (!g_app.pixels || !g_app.memDC) return;

    bool flipX = false;
    const uint8_t *framePtr = get_current_frame_ptr(&flipX);

    int offsetY = CAT_BASE_Y + get_bottom_pad_for_state(g_app.state);

    if (g_app.state == STATE_FLY || g_app.state == STATE_UNICORN_FLY) {
        int bob = (int)floorf(sinf(g_app.flyBobPhase) * 2.5f + 0.5f);
        offsetY += bob - 2;
    } else if (g_app.state == STATE_DRAG) {
        int bob = (int)floorf(sinf(g_app.flyBobPhase) * 1.5f + 0.5f);
        offsetY += bob - 2;
    }

    if (g_app.hopMs > 0 && g_app.hopDurationMs > 0) {
        float progress = 1.0f - ((float)g_app.hopMs / (float)g_app.hopDurationMs);
        float arc = 4.0f * progress * (1.0f - progress);
        int hopPx = (int)floorf(arc * 7.0f + 0.5f);
        offsetY -= hopPx;
    }

    bool particlesNow = has_active_particles();
    int winX = (int)floorf(g_app.posX + 0.5f);
    int winY = (int)floorf(g_app.posY + 0.5f);

    bool visualChanged = forceRedraw ||
                         particlesNow ||
                         g_app.lastHadParticles ||
                         (framePtr != g_app.lastRenderedPtr) ||
                         (flipX != g_app.lastRenderedFacing) ||
                         (offsetY != g_app.lastRenderedOffsetY);

    bool posChanged = forceRedraw || (winX != g_app.lastWinX) || (winY != g_app.lastWinY);

    if (!visualChanged && !posChanged) {
        return;
    }

    if (visualChanged) {
        ZeroMemory(g_app.pixels, (size_t)g_app.winW * (size_t)g_app.winH * sizeof(uint32_t));
        draw_cat_sprite(framePtr, CAT_BASE_X, offsetY, flipX);
        draw_particles();

        g_app.lastRenderedPtr = framePtr;
        g_app.lastRenderedFacing = flipX;
        g_app.lastRenderedOffsetY = offsetY;
        g_app.lastHadParticles = particlesNow;
    }

    POINT ptDst = { winX, winY };
    SIZE szWnd  = { g_app.winW, g_app.winH };
    POINT ptSrc = { 0, 0 };
    BLENDFUNCTION bf;
    bf.BlendOp = AC_SRC_OVER;
    bf.BlendFlags = 0;
    bf.SourceConstantAlpha = 255;
    bf.AlphaFormat = AC_SRC_ALPHA;

    if (visualChanged) {
        UpdateLayeredWindow(g_app.hwnd, NULL, &ptDst, &szWnd, g_app.memDC, &ptSrc, 0, &bf, ULW_ALPHA);
    } else {
        UpdateLayeredWindow(g_app.hwnd, NULL, &ptDst, NULL, NULL, NULL, 0, NULL, 0);
    }

    g_app.lastWinX = winX;
    g_app.lastWinY = winY;
}

/* ---------------- Native Win32 Settings Window ---------------- */

static void set_ctrl_int(HWND parent, int ctrlId, int val) {
    wchar_t buf[32];
    wsprintfW(buf, L"%d", val);
    SetDlgItemTextW(parent, ctrlId, buf);
}

static int get_ctrl_int(HWND parent, int ctrlId, int fallback) {
    BOOL ok = FALSE;
    UINT v = GetDlgItemInt(parent, ctrlId, &ok, FALSE);
    return ok ? (int)v : fallback;
}

static void populate_settings_controls(HWND hwnd) {
    const PetConfig *c = &g_app.cfg;
    set_ctrl_int(hwnd, IDC_CFG_MOVE_PROB, c->moveProbPct);
    set_ctrl_int(hwnd, IDC_CFG_SPEED_PCT, c->speedPct);
    set_ctrl_int(hwnd, IDC_CFG_SIT_MIN,   c->sitMinSec);
    set_ctrl_int(hwnd, IDC_CFG_SIT_MAX,   c->sitMaxSec);
    set_ctrl_int(hwnd, IDC_CFG_STAND_MIN, c->standMinSec);
    set_ctrl_int(hwnd, IDC_CFG_STAND_MAX, c->standMaxSec);
    set_ctrl_int(hwnd, IDC_CFG_LOAF_MIN,  c->loafMinSec);
    set_ctrl_int(hwnd, IDC_CFG_LOAF_MAX,  c->loafMaxSec);
    set_ctrl_int(hwnd, IDC_CFG_SLEEP_MIN, c->sleepMinSec);
    set_ctrl_int(hwnd, IDC_CFG_SLEEP_MAX, c->sleepMaxSec);
    set_ctrl_int(hwnd, IDC_CFG_UNI_MIN,   c->unicornMinSec);
    set_ctrl_int(hwnd, IDC_CFG_UNI_MAX,   c->unicornMaxSec);
    set_ctrl_int(hwnd, IDC_CFG_GAFAS_MIN, c->gafasMinShines);
    set_ctrl_int(hwnd, IDC_CFG_GAFAS_MAX, c->gafasMaxShines);
    set_ctrl_int(hwnd, IDC_CFG_W_FLY,     c->weightFly);
    set_ctrl_int(hwnd, IDC_CFG_W_MOTO,    c->weightMoto);
    set_ctrl_int(hwnd, IDC_CFG_W_UNI,     c->weightUnicorn);
}

static void read_settings_controls(HWND hwnd) {
    PetConfig *c = &g_app.cfg;
    c->moveProbPct    = get_ctrl_int(hwnd, IDC_CFG_MOVE_PROB, c->moveProbPct);
    c->speedPct       = get_ctrl_int(hwnd, IDC_CFG_SPEED_PCT, c->speedPct);
    c->sitMinSec      = get_ctrl_int(hwnd, IDC_CFG_SIT_MIN,   c->sitMinSec);
    c->sitMaxSec      = get_ctrl_int(hwnd, IDC_CFG_SIT_MAX,   c->sitMaxSec);
    c->standMinSec    = get_ctrl_int(hwnd, IDC_CFG_STAND_MIN, c->standMinSec);
    c->standMaxSec    = get_ctrl_int(hwnd, IDC_CFG_STAND_MAX, c->standMaxSec);
    c->loafMinSec     = get_ctrl_int(hwnd, IDC_CFG_LOAF_MIN,  c->loafMinSec);
    c->loafMaxSec     = get_ctrl_int(hwnd, IDC_CFG_LOAF_MAX,  c->loafMaxSec);
    c->sleepMinSec    = get_ctrl_int(hwnd, IDC_CFG_SLEEP_MIN, c->sleepMinSec);
    c->sleepMaxSec    = get_ctrl_int(hwnd, IDC_CFG_SLEEP_MAX, c->sleepMaxSec);
    c->unicornMinSec  = get_ctrl_int(hwnd, IDC_CFG_UNI_MIN,   c->unicornMinSec);
    c->unicornMaxSec  = get_ctrl_int(hwnd, IDC_CFG_UNI_MAX,   c->unicornMaxSec);
    c->gafasMinShines = get_ctrl_int(hwnd, IDC_CFG_GAFAS_MIN, c->gafasMinShines);
    c->gafasMaxShines = get_ctrl_int(hwnd, IDC_CFG_GAFAS_MAX, c->gafasMaxShines);
    c->weightFly      = get_ctrl_int(hwnd, IDC_CFG_W_FLY,     c->weightFly);
    c->weightMoto     = get_ctrl_int(hwnd, IDC_CFG_W_MOTO,    c->weightMoto);
    c->weightUnicorn  = get_ctrl_int(hwnd, IDC_CFG_W_UNI,     c->weightUnicorn);
    clamp_config(c);
}

static HWND add_ctrl(HWND parent, const wchar_t *cls, const wchar_t *text, DWORD style,
                     int x, int y, int w, int h, int id) {
    HWND ctrl = CreateWindowExW(
        0, cls, text, WS_CHILD | WS_VISIBLE | style,
        x, y, w, h, parent, (HMENU)(INT_PTR)id, g_app.hInstance, NULL
    );
    if (ctrl && g_app.uiFont) {
        SendMessageW(ctrl, WM_SETFONT, (WPARAM)g_app.uiFont, TRUE);
    }
    return ctrl;
}

static void add_range_row(HWND parent, const wchar_t *label, int y, int idMin, int idMax) {
    add_ctrl(parent, L"STATIC", label, SS_LEFT, 16, y + 3, 195, 20, 0);
    add_ctrl(parent, L"EDIT", L"", WS_BORDER | WS_TABSTOP | ES_NUMBER | ES_CENTER, 218, y, 48, 22, idMin);
    add_ctrl(parent, L"STATIC", L"a", SS_CENTER, 270, y + 3, 14, 20, 0);
    add_ctrl(parent, L"EDIT", L"", WS_BORDER | WS_TABSTOP | ES_NUMBER | ES_CENTER, 288, y, 48, 22, idMax);
}

static LRESULT CALLBACK SettingsWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE: {
            int y = 14;
            add_ctrl(hwnd, L"STATIC", L"Probabilidad de moverse (0-100%):", SS_LEFT, 16, y + 3, 210, 20, 0);
            add_ctrl(hwnd, L"EDIT", L"", WS_BORDER | WS_TABSTOP | ES_NUMBER | ES_CENTER, 232, y, 56, 22, IDC_CFG_MOVE_PROB);
            y += 28;

            add_ctrl(hwnd, L"STATIC", L"Velocidad desplazamiento (40-250%):", SS_LEFT, 16, y + 3, 210, 20, 0);
            add_ctrl(hwnd, L"EDIT", L"", WS_BORDER | WS_TABSTOP | ES_NUMBER | ES_CENTER, 232, y, 56, 22, IDC_CFG_SPEED_PCT);
            y += 34;

            add_range_row(hwnd, L"Sentado (seg):",              y, IDC_CFG_SIT_MIN,   IDC_CFG_SIT_MAX);   y += 28;
            add_range_row(hwnd, L"Parado en 4 patas (seg):",    y, IDC_CFG_STAND_MIN, IDC_CFG_STAND_MAX); y += 28;
            add_range_row(hwnd, L"Tumbado descansando (seg):",  y, IDC_CFG_LOAF_MIN,  IDC_CFG_LOAF_MAX);  y += 28;
            add_range_row(hwnd, L"Dormido patas arriba (seg):", y, IDC_CFG_SLEEP_MIN, IDC_CFG_SLEEP_MAX); y += 28;
            add_range_row(hwnd, L"Unicornio al aterrizar (seg):", y, IDC_CFG_UNI_MIN, IDC_CFG_UNI_MAX);   y += 28;
            add_range_row(hwnd, L"Brillos con gafas (veces):",  y, IDC_CFG_GAFAS_MIN, IDC_CFG_GAFAS_MAX); y += 34;

            add_ctrl(hwnd, L"STATIC", L"Pesos movilidad (Alitas / Moto / Unicornio):", SS_LEFT, 16, y, 320, 18, 0);
            y += 22;
            add_ctrl(hwnd, L"STATIC", L"Alitas:", SS_LEFT, 16, y + 3, 44, 20, 0);
            add_ctrl(hwnd, L"EDIT", L"", WS_BORDER | WS_TABSTOP | ES_NUMBER | ES_CENTER, 60, y, 42, 22, IDC_CFG_W_FLY);
            add_ctrl(hwnd, L"STATIC", L"Moto:", SS_LEFT, 114, y + 3, 38, 20, 0);
            add_ctrl(hwnd, L"EDIT", L"", WS_BORDER | WS_TABSTOP | ES_NUMBER | ES_CENTER, 154, y, 42, 22, IDC_CFG_W_MOTO);
            add_ctrl(hwnd, L"STATIC", L"Unicornio:", SS_LEFT, 208, y + 3, 62, 20, 0);
            add_ctrl(hwnd, L"EDIT", L"", WS_BORDER | WS_TABSTOP | ES_NUMBER | ES_CENTER, 272, y, 42, 22, IDC_CFG_W_UNI);
            y += 38;

            add_ctrl(hwnd, L"BUTTON", L"Aplicar y guardar", BS_DEFPUSHBUTTON | WS_TABSTOP, 16, y, 130, 28, IDC_CFG_APPLY);
            add_ctrl(hwnd, L"BUTTON", L"Restaurar", BS_PUSHBUTTON | WS_TABSTOP, 156, y, 88, 28, IDC_CFG_RESET);
            add_ctrl(hwnd, L"BUTTON", L"Cerrar", BS_PUSHBUTTON | WS_TABSTOP, 254, y, 82, 28, IDC_CFG_CLOSE);

            populate_settings_controls(hwnd);
            return 0;
        }

        case WM_COMMAND: {
            switch (LOWORD(wParam)) {
                case IDC_CFG_APPLY:
                    read_settings_controls(hwnd);
                    populate_settings_controls(hwnd); /* reflect clamped values */
                    save_config_ini();
                    /* Also refresh current resting state duration so changes feel immediate */
                    if (g_app.state == STATE_SIT || g_app.state == STATE_STAND ||
                        g_app.state == STATE_LOAF || g_app.state == STATE_SLEEP_BELLY) {
                        enter_state(g_app.state);
                    }
                    break;

                case IDC_CFG_RESET:
                    set_default_config(&g_app.cfg);
                    populate_settings_controls(hwnd);
                    save_config_ini();
                    break;

                case IDC_CFG_CLOSE:
                    DestroyWindow(hwnd);
                    break;
            }
            return 0;
        }

        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;

        case WM_DESTROY:
            g_app.settingsHwnd = NULL;
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static void open_settings_window(void) {
    if (g_app.settingsHwnd && IsWindow(g_app.settingsHwnd)) {
        SetForegroundWindow(g_app.settingsHwnd);
        return;
    }

    static bool regDone = false;
    if (!regDone) {
        WNDCLASSEXW sc;
        ZeroMemory(&sc, sizeof(sc));
        sc.cbSize = sizeof(sc);
        sc.lpfnWndProc = SettingsWndProc;
        sc.hInstance = g_app.hInstance;
        sc.hIcon = g_app.hIcon;
        sc.hIconSm = g_app.hIcon;
        sc.hCursor = LoadCursorW(NULL, IDC_ARROW);
        sc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        sc.lpszClassName = L"GatoGrisSettingsClass";
        if (RegisterClassExW(&sc)) regDone = true;
    }

    if (!g_app.uiFont) {
        NONCLIENTMETRICSW ncm;
        ZeroMemory(&ncm, sizeof(ncm));
        ncm.cbSize = sizeof(ncm);
        if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0)) {
            g_app.uiFont = CreateFontIndirectW(&ncm.lfMessageFont);
        }
        if (!g_app.uiFont) {
            g_app.uiFont = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
        }
    }

    RECT wa;
    get_work_area(&wa);
    int w = 368;
    int h = 398;
    int x = (wa.left + wa.right - w) / 2;
    int y = (wa.top + wa.bottom - h) / 2;

    g_app.settingsHwnd = CreateWindowExW(
        WS_EX_TOPMOST,
        L"GatoGrisSettingsClass",
        L"Ajustes de comportamiento - Gatito Gris",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
        x, y, w, h,
        NULL, NULL, g_app.hInstance, NULL
    );

    if (g_app.settingsHwnd) {
        ShowWindow(g_app.settingsHwnd, SW_SHOW);
        SetForegroundWindow(g_app.settingsHwnd);
    }
}

/* ---------------- System Tray & Context Menu ---------------- */

static void add_tray_icon(void) {
    ZeroMemory(&g_app.nid, sizeof(g_app.nid));
    g_app.nid.cbSize = sizeof(NOTIFYICONDATAW);
    g_app.nid.hWnd = g_app.hwnd;
    g_app.nid.uID = 1;
    g_app.nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_app.nid.uCallbackMessage = WM_TRAYICON;
    g_app.nid.hIcon = g_app.hIcon;
    lstrcpynW(g_app.nid.szTip, L"Gatito Gris", ARRAYSIZE(g_app.nid.szTip));
    g_app.trayAdded = (Shell_NotifyIconW(NIM_ADD, &g_app.nid) != FALSE);
}

static void remove_tray_icon(void) {
    if (g_app.trayAdded) {
        Shell_NotifyIconW(NIM_DELETE, &g_app.nid);
        g_app.trayAdded = false;
    }
}

static void show_context_menu(HWND hwnd) {
    HMENU hMenu = CreatePopupMenu();
    HMENU hSizeMenu = CreatePopupMenu();
    HMENU hTestMenu = CreatePopupMenu();
    if (!hMenu || !hSizeMenu || !hTestMenu) {
        if (hTestMenu) DestroyMenu(hTestMenu);
        if (hSizeMenu) DestroyMenu(hSizeMenu);
        if (hMenu) DestroyMenu(hMenu);
        return;
    }

    AppendMenuW(hSizeMenu, MF_STRING | (g_app.scale == 2 ? MF_CHECKED : 0), IDM_SCALE_2X, L"Peque\u00F1o (2x)");
    AppendMenuW(hSizeMenu, MF_STRING | (g_app.scale == 3 ? MF_CHECKED : 0), IDM_SCALE_3X, L"Normal (3x)");
    AppendMenuW(hSizeMenu, MF_STRING | (g_app.scale == 4 ? MF_CHECKED : 0), IDM_SCALE_4X, L"Grande (4x)");
    AppendMenuW(hSizeMenu, MF_STRING | (g_app.scale == 5 ? MF_CHECKED : 0), IDM_SCALE_5X, L"Muy grande (5x)");

    AppendMenuW(hTestMenu, MF_STRING, IDM_TEST_FLY,     L"Volar con alitas");
    AppendMenuW(hTestMenu, MF_STRING, IDM_TEST_MOTO,    L"Pasear en moto");
    AppendMenuW(hTestMenu, MF_STRING, IDM_TEST_UNICORN, L"Volar en unicornio");
    AppendMenuW(hTestMenu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(hTestMenu, MF_STRING, IDM_TEST_GAFAS,   L"Sentado: ponerse gafas");
    AppendMenuW(hTestMenu, MF_STRING, IDM_TEST_LICK,    L"Sentado: lamer pata");
    AppendMenuW(hTestMenu, MF_STRING, IDM_TEST_LOAF,    L"Tumbado (descansar)");
    AppendMenuW(hTestMenu, MF_STRING, IDM_TEST_BELLY,   L"Dormir patas arriba");

    AppendMenuW(hMenu, MF_POPUP, (UINT_PTR)hSizeMenu, L"Tama\u00F1o del gatito");
    AppendMenuW(hMenu, MF_POPUP, (UINT_PTR)hTestMenu, L"Probar acci\u00F3n");
    AppendMenuW(hMenu, MF_STRING, IDM_SETTINGS, L"Ajustes de comportamiento...");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);

    bool isPaused = (g_app.state == STATE_PAUSED_SLEEP);
    AppendMenuW(hMenu, MF_STRING | (isPaused ? MF_CHECKED : 0), IDM_TOGGLE_SLEEP, L"Pausar / Dormir");
    AppendMenuW(hMenu, MF_STRING, IDM_CENTER_CAT, L"Traer al centro");
    AppendMenuW(hMenu, MF_STRING | (is_autostart_enabled() ? MF_CHECKED : 0), IDM_AUTOSTART, L"Iniciar con Windows");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(hMenu, MF_STRING, IDM_EXIT, L"Salir");

    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd);
    TrackPopupMenu(hMenu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN | TPM_LEFTALIGN, pt.x, pt.y, 0, hwnd, NULL);
    PostMessageW(hwnd, WM_NULL, 0, 0);

    DestroyMenu(hMenu);
}

static void change_scale(int newScale) {
    if (newScale < 2 || newScale > 5 || newScale == g_app.scale) return;

    float bottomCenterX = g_app.posX + (float)g_app.winW * 0.5f;
    float bottomY = g_app.posY + (float)g_app.winH;

    if (!init_surface(newScale)) return;
    save_scale(newScale);

    g_app.posX = bottomCenterX - (float)g_app.winW * 0.5f;
    g_app.posY = bottomY - (float)g_app.winH;
    clamp_position_to_screen();
    render_and_present(true);
}

/* ---------------- Window Procedure ---------------- */

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == g_app.msgTaskbarCreated && g_app.msgTaskbarCreated != 0) {
        add_tray_icon();
        return 0;
    }

    switch (msg) {
        case WM_NCHITTEST: {
            POINT pt = { (int)(short)LOWORD(lParam), (int)(short)HIWORD(lParam) };
            ScreenToClient(hwnd, &pt);
            int catTopPx = CAT_BASE_Y * g_app.scale;
            if (pt.y < catTopPx) {
                return HTTRANSPARENT;
            }
            return HTCLIENT;
        }

        case WM_SETCURSOR: {
            if (LOWORD(lParam) == HTCLIENT) {
                SetCursor(LoadCursorW(NULL, g_app.dragging ? IDC_SIZEALL : IDC_HAND));
                return TRUE;
            }
            break;
        }

        case WM_LBUTTONDOWN: {
            g_app.mouseDown = true;
            g_app.dragging = false;
            GetCursorPos(&g_app.dragStartCursor);
            g_app.lastDragCursorX = g_app.dragStartCursor.x;
            g_app.dragGrabOffsetX = g_app.dragStartCursor.x - (int)floorf(g_app.posX + 0.5f);
            g_app.dragGrabOffsetY = g_app.dragStartCursor.y - (int)floorf(g_app.posY + 0.5f);
            SetCapture(hwnd);
            return 0;
        }

        case WM_MOUSEMOVE: {
            if (g_app.mouseDown) {
                POINT cur;
                GetCursorPos(&cur);
                if (!g_app.dragging) {
                    int dx = cur.x - g_app.dragStartCursor.x;
                    int dy = cur.y - g_app.dragStartCursor.y;
                    if (dx * dx + dy * dy >= 25) {
                        g_app.dragging = true;
                        g_app.grounded = false;
                        enter_state(STATE_DRAG);
                    }
                }
                if (g_app.dragging) {
                    int moveDx = cur.x - g_app.lastDragCursorX;
                    if (moveDx > 1) g_app.facingRight = true;
                    else if (moveDx < -1) g_app.facingRight = false;
                    g_app.lastDragCursorX = cur.x;

                    g_app.posX = (float)(cur.x - g_app.dragGrabOffsetX);
                    g_app.posY = (float)(cur.y - g_app.dragGrabOffsetY);
                    render_and_present(false);
                }
            }
            return 0;
        }

        case WM_LBUTTONUP: {
            if (g_app.mouseDown) {
                bool wasDragging = g_app.dragging;
                g_app.mouseDown = false;
                g_app.dragging = false;
                ReleaseCapture();

                if (!wasDragging) {
                    g_app.hopDurationMs = 360;
                    g_app.hopMs = 360;
                    spawn_pet_hearts();
                    if (g_app.state == STATE_SLEEP_BELLY) {
                        enter_state(STATE_SIT);
                    } else if (g_app.state == STATE_LOAF && g_app.subAction == LOAF_SUB_SLEEP) {
                        g_app.subAction = LOAF_SUB_NONE;
                        g_app.subCooldownMs = 2400;
                    }
                    update_timer_rate();
                    render_and_present(true);
                } else {
                    clamp_position_to_screen();
                    RECT wa;
                    get_work_area(&wa);
                    float restY = get_taskbar_rest_y(&wa);
                    if (fabsf(g_app.posY - restY) <= (float)(16 * g_app.scale)) {
                        g_app.posY = restY;
                    }
                    g_app.grounded = true;
                    enter_state(g_app.paused ? STATE_PAUSED_SLEEP : STATE_SIT);
                    render_and_present(true);
                }
            }
            return 0;
        }

        case WM_CAPTURECHANGED: {
            if (g_app.mouseDown) {
                g_app.mouseDown = false;
                if (g_app.dragging) {
                    g_app.dragging = false;
                    clamp_position_to_screen();
                    g_app.grounded = true;
                    enter_state(g_app.paused ? STATE_PAUSED_SLEEP : STATE_SIT);
                    render_and_present(true);
                }
            }
            return 0;
        }

        case WM_RBUTTONUP: {
            show_context_menu(hwnd);
            return 0;
        }

        case WM_TRAYICON: {
            if (lParam == WM_RBUTTONUP || lParam == WM_CONTEXTMENU) {
                show_context_menu(hwnd);
            } else if (lParam == WM_LBUTTONDBLCLK) {
                RECT wa;
                get_work_area(&wa);
                g_app.posX = (float)((wa.left + wa.right - g_app.winW) / 2);
                g_app.posY = get_taskbar_rest_y(&wa);
                g_app.grounded = true;
                g_app.hopDurationMs = 360;
                g_app.hopMs = 360;
                spawn_pet_hearts();
                enter_state(g_app.paused ? STATE_PAUSED_SLEEP : STATE_SIT);
                render_and_present(true);
            }
            return 0;
        }

        case WM_COMMAND: {
            switch (LOWORD(wParam)) {
                case IDM_SCALE_2X: change_scale(2); break;
                case IDM_SCALE_3X: change_scale(3); break;
                case IDM_SCALE_4X: change_scale(4); break;
                case IDM_SCALE_5X: change_scale(5); break;

                case IDM_TOGGLE_SLEEP:
                    g_app.paused = !g_app.paused;
                    enter_state(g_app.paused ? STATE_PAUSED_SLEEP : STATE_SIT);
                    render_and_present(true);
                    break;

                case IDM_CENTER_CAT: {
                    RECT wa;
                    get_work_area(&wa);
                    g_app.posX = (float)((wa.left + wa.right - g_app.winW) / 2);
                    g_app.posY = get_taskbar_rest_y(&wa);
                    g_app.grounded = true;
                    g_app.hopDurationMs = 360;
                    g_app.hopMs = 360;
                    spawn_pet_hearts();
                    enter_state(g_app.paused ? STATE_PAUSED_SLEEP : STATE_SIT);
                    render_and_present(true);
                    break;
                }

                case IDM_AUTOSTART:
                    set_autostart(!is_autostart_enabled());
                    break;

                case IDM_TEST_FLY:
                    g_app.paused = false;
                    start_fly_to_random_destination();
                    render_and_present(true);
                    break;

                case IDM_TEST_MOTO:
                    g_app.paused = false;
                    start_moto_ride();
                    render_and_present(true);
                    break;

                case IDM_TEST_UNICORN:
                    g_app.paused = false;
                    start_unicorn_flight();
                    render_and_present(true);
                    break;

                case IDM_TEST_GAFAS:
                    g_app.paused = false;
                    g_app.grounded = true;
                    enter_state(STATE_SIT);
                    trigger_sit_gafas();
                    render_and_present(true);
                    break;

                case IDM_TEST_LICK:
                    g_app.paused = false;
                    g_app.grounded = true;
                    enter_state(STATE_SIT);
                    trigger_sit_lick();
                    render_and_present(true);
                    break;

                case IDM_TEST_LOAF:
                    g_app.paused = false;
                    g_app.grounded = true;
                    enter_state(STATE_LOAF);
                    render_and_present(true);
                    break;

                case IDM_TEST_BELLY:
                    g_app.paused = false;
                    g_app.grounded = true;
                    enter_state(STATE_SLEEP_BELLY);
                    render_and_present(true);
                    break;

                case IDM_SETTINGS:
                    open_settings_window();
                    break;

                case IDM_EXIT:
                    DestroyWindow(hwnd);
                    break;
            }
            return 0;
        }

        case WM_TIMER: {
            if (wParam == TIMER_ID_MAIN) {
                uint32_t now = GetTickCount();
                uint32_t dt = now - g_app.lastTick;
                g_app.lastTick = now;
                update_simulation(dt);
                render_and_present(false);
            }
            return 0;
        }

        case WM_DISPLAYCHANGE: {
            clamp_position_to_screen();
            render_and_present(true);
            return 0;
        }

        case WM_DESTROY: {
            KillTimer(hwnd, TIMER_ID_MAIN);
            if (g_app.settingsHwnd && IsWindow(g_app.settingsHwnd)) {
                DestroyWindow(g_app.settingsHwnd);
            }
            if (g_app.uiFont && g_app.uiFont != (HFONT)GetStockObject(DEFAULT_GUI_FONT)) {
                DeleteObject(g_app.uiFont);
                g_app.uiFont = NULL;
            }
            remove_tray_icon();
            free_surface();
            PostQuitMessage(0);
            return 0;
        }
    }

    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

/* ---------------- DPI Awareness ---------------- */

static void enable_dpi_awareness(void) {
    HMODULE hUser32 = GetModuleHandleW(L"user32.dll");
    if (hUser32) {
        typedef BOOL (WINAPI *PFN_SetProcessDpiAwarenessContext)(HANDLE);
        PFN_SetProcessDpiAwarenessContext fn =
            (PFN_SetProcessDpiAwarenessContext)(void *)GetProcAddress(hUser32, "SetProcessDpiAwarenessContext");
        if (fn && fn((HANDLE)-4 /* DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 */)) {
            return;
        }
    }
    SetProcessDPIAware();
}

/* ---------------- Entry Point ---------------- */

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPWSTR lpCmdLine, int nCmdShow) {
    (void)hPrevInstance;
    (void)lpCmdLine;
    (void)nCmdShow;

    HANDLE hMutex = CreateMutexW(NULL, TRUE, L"Local\\GatoGrisDesktopPet_SingleInstance");
    if (hMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(hMutex);
        return 0;
    }

    enable_dpi_awareness();

    ZeroMemory(&g_app, sizeof(g_app));
    g_app.hInstance = hInstance;
    load_config_ini();
    g_app.rng = GetTickCount() ^ (uint32_t)GetCurrentProcessId() ^ 0xA53C9E17u;
    if (g_app.rng == 0) g_app.rng = 0x12345678u;
    g_app.msgTaskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");

    g_app.hIcon = (HICON)LoadImageW(hInstance, MAKEINTRESOURCEW(IDI_APPICON),
                                    IMAGE_ICON, 0, 0, LR_DEFAULTSIZE | LR_SHARED);
    if (!g_app.hIcon) {
        g_app.hIcon = LoadIconW(NULL, IDI_APPLICATION);
    }

    WNDCLASSEXW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.hIcon = g_app.hIcon;
    wc.hIconSm = g_app.hIcon;
    wc.hCursor = LoadCursorW(NULL, IDC_HAND);
    wc.lpszClassName = L"GatoGrisDesktopPetClass";
    if (!RegisterClassExW(&wc)) {
        if (hMutex) CloseHandle(hMutex);
        return 1;
    }

    int initialScale = load_saved_scale();
    if (!init_surface(initialScale)) {
        if (hMutex) CloseHandle(hMutex);
        return 1;
    }

    RECT wa;
    get_work_area(&wa);
    g_app.posX = (float)(wa.right - g_app.winW - 80);
    g_app.posY = get_taskbar_rest_y(&wa);
    g_app.grounded = true;
    g_app.facingRight = false;

    DWORD exStyle = WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
    g_app.hwnd = CreateWindowExW(
        exStyle,
        wc.lpszClassName,
        L"Gatito Gris",
        WS_POPUP,
        (int)g_app.posX, (int)g_app.posY,
        g_app.winW, g_app.winH,
        NULL, NULL, hInstance, NULL
    );

    if (!g_app.hwnd) {
        free_surface();
        if (hMutex) CloseHandle(hMutex);
        return 1;
    }

    ShowWindow(g_app.hwnd, SW_SHOWNOACTIVATE);
    add_tray_icon();

    g_app.lastTick = GetTickCount();
    g_app.hopDurationMs = 360;
    g_app.hopMs = 360;
    spawn_pet_hearts();
    enter_state(STATE_SIT);
    render_and_present(true);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        if (g_app.settingsHwnd && IsDialogMessageW(g_app.settingsHwnd, &msg)) {
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (hMutex) CloseHandle(hMutex);
    return (int)msg.wParam;
}
