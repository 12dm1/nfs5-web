// nfs5-web, PUR-W: what the PC wrapper's pursuit sources (cop_ai, pursuit_rules, pursuit_fx, pursuit_radio,
// hot_pursuit_menu; _mod 6b84805) need around them in the browser build.
//
// In the wasm module the guest's memory starts at linear address 0 (runtime/cpu.h g_mem), so the PC code's plain
// pointer reads and writes of game addresses work unchanged. What does not: calling a game function through a
// native function pointer (here GCall / GThis -> runtime/pu_pur.c pur_call, the lifted code on the guest stack),
// hooks (overrides in runtime/pu_pur.c call the H_ functions) and code byte patches (patches/exe_v35.txt or
// instruction hooks). The native test build has a real g_mem base: the pursuit stays off there (pur_enabled).
#pragma once
// the native build links the dx11z renderer, which has its own global Log / ReadIniInt / ReadIniString
#define Log PurLog
#define ReadIniInt PurReadIniInt
#define ReadIniString PurReadIniString
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#define __try if (1)
#define __except(x) else
#define __cdecl
#define __fastcall
#define __thiscall
#define __stdcall
#define _stricmp strcasecmp
#define _strnicmp strncasecmp
#define _TRUNCATE ((size_t)-1)
#define MAX_PATH 260
#define INVALID_FILE_ATTRIBUTES 0xFFFFFFFFu
typedef uint32_t DWORD;
typedef union { struct { uint32_t LowPart; int32_t HighPart; }; long long QuadPart; } LARGE_INTEGER;

extern "C" {
uint32_t gheap_alloc(int kind, uint32_t size, int zero);
uint32_t pur_call(uint32_t fn, uint32_t ecx, const uint32_t *args, int n);
float pur_call_f(uint32_t fn, uint32_t ecx, const uint32_t *args, int n);
uint32_t pur_esp(void);                 // the guest esp at the current override's entry (its return address)
int fileio_resolve_game(const char *win, char *out, size_t outsz);
int pur_key_down(int vk);               // runtime/pu_pur.c: a virtual-key code held now (keyboard state of the page)
}

void Log(const char *fmt, ...);

inline uint32_t PurArg(uint32_t v) { return v; }
inline uint32_t PurArg(int32_t v) { return (uint32_t)v; }
inline uint32_t PurArg(int16_t v) { return (uint32_t)(int32_t)v; }
inline uint32_t PurArg(uint16_t v) { return v; }
inline uint32_t PurArg(int8_t v) { return (uint32_t)(int32_t)v; }
inline uint32_t PurArg(uint8_t v) { return v; }
inline uint32_t PurArg(char v) { return (uint32_t)(int32_t)v; }
inline uint32_t PurArg(bool v) { return v ? 1u : 0u; }
inline uint32_t PurArg(float v) { uint32_t u; memcpy(&u, &v, 4); return u; }
inline uint32_t PurArg(const void *p) { return (uint32_t)(uintptr_t)p; }

// cdecl / stdcall game function: eax
template <class... A> uint32_t GCall(uint32_t fn, A... a) {
    const uint32_t v[sizeof...(A) + 1] = { PurArg(a)..., 0 };
    return pur_call(fn, 0, v, (int)sizeof...(A));
}
// thiscall game function (ecx = self)
template <class... A> uint32_t GThis(uint32_t fn, uint32_t self, A... a) {
    const uint32_t v[sizeof...(A) + 1] = { PurArg(a)..., 0 };
    return pur_call(fn, self, v, (int)sizeof...(A));
}
// a function that returns its result in st(0)
template <class... A> float GCallF(uint32_t fn, A... a) {
    const uint32_t v[sizeof...(A) + 1] = { PurArg(a)..., 0 };
    return pur_call_f(fn, 0, v, (int)sizeof...(A));
}
template <class T> inline uint32_t GAddr(T *p) { return (uint32_t)(uintptr_t)p; }
// the stock body of a function runtime/pu_pur.c overrides (a GCall to it would come back to the override)
extern "C" uint32_t pur_orig(uint32_t fn, uint32_t ecx, const uint32_t *args, int n);
extern "C" float pur_orig_f(uint32_t fn, uint32_t ecx, const uint32_t *args, int n);
template <class... A> uint32_t GOrig(uint32_t fn, A... a) {
    const uint32_t v[sizeof...(A) + 1] = { PurArg(a)..., 0 };
    return pur_orig(fn, 0, v, (int)sizeof...(A));
}
template <class... A> uint32_t GOrigThis(uint32_t fn, uint32_t self, A... a) {
    const uint32_t v[sizeof...(A) + 1] = { PurArg(a)..., 0 };
    return pur_orig(fn, self, v, (int)sizeof...(A));
}
template <class... A> float GOrigF(uint32_t fn, A... a) {
    const uint32_t v[sizeof...(A) + 1] = { PurArg(a)..., 0 };
    return pur_orig_f(fn, 0, v, (int)sizeof...(A));
}

inline DWORD GetFileAttributesA(const char *path) {
    char real[1024];
    return fileio_resolve_game(path, real, sizeof real) ? 0x80u : INVALID_FILE_ATTRIBUTES;
}
inline DWORD GetTickCount() {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (DWORD)((uint64_t)t.tv_sec * 1000u + (uint64_t)t.tv_nsec / 1000000u);
}
inline int QueryPerformanceFrequency(LARGE_INTEGER *f) { f->QuadPart = 1000000000LL; return 1; }
inline int QueryPerformanceCounter(LARGE_INTEGER *v) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    v->QuadPart = (long long)t.tv_sec * 1000000000LL + t.tv_nsec;
    return 1;
}
inline short GetAsyncKeyState(int vk) { return pur_key_down(vk) ? (short)0x8000 : 0; }

#ifndef _WIN32   // mingw (native build) has the secure CRT
template <size_t N> inline int strcpy_s(char (&d)[N], const char *s) { snprintf(d, N, "%s", s); return 0; }
inline int strcpy_s(char *d, size_t n, const char *s) { snprintf(d, n, "%s", s); return 0; }
template <size_t N> inline int strncpy_s(char (&d)[N], const char *s, size_t) { snprintf(d, N, "%s", s); return 0; }
inline int strncpy_s(char *d, size_t n, const char *s, size_t) { snprintf(d, n, "%s", s); return 0; }
template <size_t N> inline int strcat_s(char (&d)[N], const char *s) { strncat(d, s, N - strlen(d) - 1); return 0; }
inline int _snprintf_s(char *d, size_t n, size_t, const char *fmt, ...) {
    va_list ap; va_start(ap, fmt); const int r = vsnprintf(d, n, fmt, ap); va_end(ap);
    return r >= (int)n ? -1 : r;
}
template <size_t N> inline int _snprintf_s(char (&d)[N], size_t, const char *fmt, ...) {
    va_list ap; va_start(ap, fmt); const int r = vsnprintf(d, N, fmt, ap); va_end(ap);
    return r >= (int)N ? -1 : r;
}
template <size_t N> inline int sprintf_s(char (&d)[N], const char *fmt, ...) {
    va_list ap; va_start(ap, fmt); const int r = vsnprintf(d, N, fmt, ap); va_end(ap);
    return r;
}
#define sscanf_s sscanf
#endif

// Data writes only: a code byte patch does nothing in a lifted program (callers must not rely on it)
inline bool WriteBytes(uint32_t at, const void *src, size_t len) {
    memcpy((void *)(uintptr_t)at, src, len);
    return true;
}
inline bool Matches(uint32_t at, const uint8_t *bytes, size_t len) { return memcmp((const void *)(uintptr_t)at, bytes, len) == 0; }

// the other PC modules the pursuit asks
inline bool CameraHooks_Installed() { return true; }
float PurFieldIndex(int racers, char* list, int listLen);   // pur_net_pursuit.cpp: PUR14 strongest racer of the setup blocks
float PurSpFieldIndex(int opponents, char* list, int listLen); // the same from the frontend's car accessors (single player)
bool NetPursuit_Client();            // runtime/ext/pur_net_pursuit.cpp (online hot pursuit)
bool NetPursuit_Active();
void NetPursuit_LeaveRace();
bool NetPursuit_RemoteSiren(int carIdx);
void NetPursuit_SirenCars(bool on);  // HPNET1: the other police players' sirens, around the audio update
inline bool RaceCars8_Enabled() { return true; }
extern "C" int pur_race_mode(void);     // runtime/pu_ext.c: the online race mode (0 none, 1 PvP, 2 PvE, 3 career)
int RaceModes_Current();             // the PC's numbers: 2 = hot pursuit

// config: runtime/ext/pur_config.cpp (the PC dx11z.ini [pursuit] section, env PUR_<key> on top)
int ReadIniInt(const char *section, const char *key, int def);
bool ReadIniString(const char *section, const char *key, char *out, size_t size);
