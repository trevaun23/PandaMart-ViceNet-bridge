// PandaMartViceNet.asi: PandaMart x ViceNet in one VISE plugin. No EXE, no Python, nothing else to run.
//
// A background thread inside the game reads PandaMart's log (logs\play.log next to the build), keeps a ledger of
// what was bought, hired and bribed and what it cost, and tells ViceNet over its local API (localhost:8080):
// events, mod events, memories, a companion's reaction, and for each person around the player who has a reason to
// know, a ViceNet package (behaviour "none") that puts it in their prompt. It also registers NPC actions.
//
// Built with clang + lld-link against msvcrt.dll / kernel32.dll / ws2_32.dll only (build.sh). Copyright (c) 2026
// trevaun23, MIT. Place names, prices, models and log lines come from PandaMart's source (MIT, Leering).

#include <stddef.h>
#include <stdint.h>
#include <stdarg.h>
#include "vise.h"

#ifdef PMVN_TEST
#include "test_shim.h"
#else
// ================================================================ Win32 (kernel32 only, present on every Windows)
// No C runtime at all: msvcrt.dll exports differ between Windows builds and a missing one stops the plugin
// from loading ("Windows error 127"). Everything below is implemented here; ws2_32 is looked up at run time.
typedef int BOOL;
typedef unsigned long DWORD;
typedef void* HANDLE;
typedef struct HINSTANCE__* HMODULE;
#define WINAPI __stdcall
struct SYSTEMTIME { uint16_t y, mo, dow, d, h, mi, s, ms; };
extern "C" {
__declspec(dllimport) DWORD WINAPI GetModuleFileNameA(HMODULE, char*, DWORD);
__declspec(dllimport) DWORD WINAPI GetFileAttributesA(const char*);
__declspec(dllimport) BOOL WINAPI CreateDirectoryA(const char*, void*);
__declspec(dllimport) BOOL WINAPI MoveFileExA(const char*, const char*, DWORD);
__declspec(dllimport) HANDLE WINAPI CreateThread(void*, size_t, DWORD(WINAPI*)(void*), void*, DWORD, DWORD*);
__declspec(dllimport) void WINAPI Sleep(DWORD);
__declspec(dllimport) DWORD WINAPI GetTickCount(void);
__declspec(dllimport) void WINAPI GetLocalTime(SYSTEMTIME*);
__declspec(dllimport) BOOL WINAPI DisableThreadLibraryCalls(HMODULE);
__declspec(dllimport) BOOL WINAPI CloseHandle(HANDLE);
__declspec(dllimport) HANDLE WINAPI CreateFileA(const char*, DWORD, DWORD, void*, DWORD, DWORD, HANDLE);
__declspec(dllimport) BOOL WINAPI ReadFile(HANDLE, void*, DWORD, DWORD*, void*);
__declspec(dllimport) BOOL WINAPI WriteFile(HANDLE, const void*, DWORD, DWORD*, void*);
__declspec(dllimport) DWORD WINAPI SetFilePointer(HANDLE, long, long*, DWORD);
__declspec(dllimport) HANDLE WINAPI GetProcessHeap(void);
__declspec(dllimport) void* WINAPI HeapAlloc(HANDLE, DWORD, size_t);
__declspec(dllimport) void* WINAPI HeapReAlloc(HANDLE, DWORD, void*, size_t);
__declspec(dllimport) BOOL WINAPI HeapFree(HANDLE, DWORD, void*);
__declspec(dllimport) DWORD WINAPI GetEnvironmentVariableA(const char*, char*, DWORD);
__declspec(dllimport) HMODULE WINAPI LoadLibraryA(const char*);
__declspec(dllimport) void* WINAPI GetProcAddress(HMODULE, const char*);
int _fltused = 0;
}
// a 64-bit tick from GetTickCount (which wraps every 49 days)
static uint64_t GetTickCount64() {
    static DWORD last = 0;
    static uint64_t high = 0;
    DWORD t = GetTickCount();
    if (t < last) high += 0x100000000ull;
    last = t;
    return high + t;
}

// ---- memory and strings
extern "C" void* memcpy(void* d, const void* s, size_t n) {
    volatile unsigned char* a = (volatile unsigned char*)d;
    const unsigned char* b = (const unsigned char*)s;
    while (n--) *a++ = *b++;
    return d;
}
extern "C" void* memset(void* d, int c, size_t n) {
    volatile unsigned char* p = (volatile unsigned char*)d;
    while (n--) *p++ = (unsigned char)c;
    return d;
}
static void* malloc(size_t n) { return HeapAlloc(GetProcessHeap(), 0, n ? n : 1); }
static void* realloc(void* p, size_t n) { return p ? HeapReAlloc(GetProcessHeap(), 0, p, n ? n : 1) : malloc(n); }
static void free(void* p) { if (p) HeapFree(GetProcessHeap(), 0, p); }
static size_t strlen(const char* s) { size_t n = 0; while (s[n]) ++n; return n; }
static int tolower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int strcmp(const char* a, const char* b) { while (*a && *a == *b) { ++a; ++b; } return (unsigned char)*a - (unsigned char)*b; }
static int strncmp(const char* a, const char* b, size_t n) {
    for (; n; --n, ++a, ++b) { if (*a != *b || !*a) return (unsigned char)*a - (unsigned char)*b; }
    return 0;
}
static int _stricmp(const char* a, const char* b) {
    while (*a && tolower((unsigned char)*a) == tolower((unsigned char)*b)) { ++a; ++b; }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}
static char* strchr(const char* s, int c) { for (;; ++s) { if (*s == (char)c) return (char*)s; if (!*s) return nullptr; } }
static char* strstr(const char* h, const char* n) {
    if (!*n) return (char*)h;
    for (; *h; ++h) { size_t i = 0; while (n[i] && h[i] == n[i]) ++i; if (!n[i]) return (char*)h; }
    return nullptr;
}
static long strtol(const char* s, char** end, int) {
    while (*s == ' ' || *s == '\t') ++s;
    bool neg = *s == '-';
    if (*s == '-' || *s == '+') ++s;
    long v = 0;
    while (*s >= '0' && *s <= '9') v = v * 10 + (*s++ - '0');
    if (end) *end = (char*)s;
    return neg ? -v : v;
}
static double strtod(const char* s, char** end) {
    const char* st = s;
    while (*s == ' ' || *s == '\t') ++s;
    bool neg = *s == '-';
    if (*s == '-' || *s == '+') ++s;
    double v = 0;
    bool any = false;
    while (*s >= '0' && *s <= '9') { v = v * 10 + (*s++ - '0'); any = true; }
    if (*s == '.') { ++s; double f = 0.1; while (*s >= '0' && *s <= '9') { v += (*s++ - '0') * f; f *= 0.1; any = true; } }
    if (any && (*s == 'e' || *s == 'E')) {
        const char* e = s + 1;
        bool en = *e == '-';
        if (*e == '-' || *e == '+') ++e;
        if (*e >= '0' && *e <= '9') {
            int x = 0;
            while (*e >= '0' && *e <= '9') x = x * 10 + (*e++ - '0');
            while (x--) v = en ? v / 10 : v * 10;
            s = e;
        }
    }
    if (end) *end = (char*)(any ? s : st);
    return neg ? -v : v;
}

// ---- formatting: %s %c %d %ld %lld %u %x with flags '-' '0', width, .precision (and .* for strings), %f
static int _vsnprintf(char* out, size_t cap, const char* f, va_list ap) {
    size_t n = 0;
    auto put = [&](char c) { if (n + 1 < cap) out[n] = c; ++n; };
    for (; *f; ++f) {
        if (*f != '%') { put(*f); continue; }
        ++f;
        bool left = false, zero = false;
        for (;; ++f) { if (*f == '-') left = true; else if (*f == '0') zero = true; else break; }
        int width = 0, prec = -1;
        while (*f >= '0' && *f <= '9') width = width * 10 + (*f++ - '0');
        if (*f == '.') {
            ++f; prec = 0;
            if (*f == '*') { prec = va_arg(ap, int); ++f; }
            else while (*f >= '0' && *f <= '9') prec = prec * 10 + (*f++ - '0');
        }
        int lng = 0;
        while (*f == 'l') { ++lng; ++f; }
        char buf[64];
        const char* str = buf;
        int len = 0;
        switch (*f) {
        case 's': {
            str = va_arg(ap, const char*);
            if (!str) str = "(null)";
            len = (int)strlen(str);
            if (prec >= 0 && len > prec) len = prec;
            zero = false;
            break;
        }
        case 'c': buf[0] = (char)va_arg(ap, int); len = 1; break;
        case 'd': case 'u': case 'x': {
            unsigned long long v;
            bool neg = false;
            if (*f == 'd') {
                long long x = lng >= 2 ? va_arg(ap, long long) : lng == 1 ? va_arg(ap, long) : va_arg(ap, int);
                if (x < 0) { neg = true; v = (unsigned long long)(-(x + 1)) + 1; } else v = (unsigned long long)x;
            } else v = lng >= 2 ? va_arg(ap, unsigned long long) : lng == 1 ? va_arg(ap, unsigned long) : va_arg(ap, unsigned int);
            unsigned base = *f == 'x' ? 16 : 10;
            char t[32];
            int k = 0;
            do { unsigned d = (unsigned)(v % base); t[k++] = (char)(d < 10 ? '0' + d : 'a' + d - 10); v /= base; } while (v);
            if (neg) buf[len++] = '-';
            if (zero && !left) while (len + k < width) buf[len++] = '0';
            while (k) buf[len++] = t[--k];
            break;
        }
        case 'f': {
            double v = va_arg(ap, double);
            if (prec < 0) prec = 6;
            if (prec > 9) prec = 9;
            if (v < 0) { buf[len++] = '-'; v = -v; }
            double r = 0.5;
            for (int i = 0; i < prec; ++i) r /= 10;
            v += r;
            if (v > 9e18) v = 9e18;
            unsigned long long ip = (unsigned long long)v;
            double fr = v - (double)ip;
            char t[24];
            int k = 0;
            do { t[k++] = (char)('0' + ip % 10); ip /= 10; } while (ip);
            while (k) buf[len++] = t[--k];
            if (prec) {
                buf[len++] = '.';
                for (int i = 0; i < prec; ++i) { fr *= 10; int d = (int)fr; if (d > 9) d = 9; buf[len++] = (char)('0' + d); fr -= d; }
            }
            break;
        }
        case '%': buf[0] = '%'; len = 1; break;
        default: buf[0] = '%'; buf[1] = *f; len = 2; if (!*f) { --f; len = 1; } break;
        }
        if (!left) for (int i = len; i < width; ++i) put(' ');
        for (int i = 0; i < len; ++i) put(str[i]);
        if (left) for (int i = len; i < width; ++i) put(' ');
    }
    if (cap) out[n < cap ? n : cap - 1] = 0;
    return (int)n;
}

// ---- files: a tiny FILE on CreateFileA, shared so the game can keep writing its log
struct FILE { HANDLE h; };
static FILE* fopen(const char* path, const char* mode) {
    DWORD acc, disp;
    if (mode[0] == 'r') { acc = 0x80000000; disp = 3; }      // GENERIC_READ, OPEN_EXISTING
    else if (mode[0] == 'a') { acc = 0x40000000; disp = 4; } // GENERIC_WRITE, OPEN_ALWAYS
    else { acc = 0x40000000; disp = 2; }                     // CREATE_ALWAYS
    HANDLE h = CreateFileA(path, acc, 7, nullptr, disp, 0x80, nullptr);
    if (h == (HANDLE)(intptr_t)-1) return nullptr;
    FILE* f = (FILE*)malloc(sizeof(FILE));
    f->h = h;
    if (mode[0] == 'a') SetFilePointer(h, 0, nullptr, 2);
    return f;
}
static int fclose(FILE* f) { CloseHandle(f->h); free(f); return 0; }
static size_t fread(void* b, size_t sz, size_t n, FILE* f) {
    size_t want = sz * n, got = 0;
    while (got < want) {
        DWORD r = 0, chunk = (DWORD)((want - got) > (1u << 30) ? (1u << 30) : (want - got));
        if (!ReadFile(f->h, (char*)b + got, chunk, &r, nullptr) || !r) break;
        got += r;
    }
    return sz ? got / sz : 0;
}
static size_t fwrite(const void* b, size_t sz, size_t n, FILE* f) {
    DWORD w = 0;
    WriteFile(f->h, b, (DWORD)(sz * n), &w, nullptr);
    return sz ? w / sz : 0;
}
static int _fseeki64(FILE* f, long long off, int whence) {
    long hi = (long)(off >> 32);
    SetFilePointer(f->h, (long)(off & 0xffffffff), &hi, (DWORD)whence);
    return 0;
}
static long long _ftelli64(FILE* f) {
    long hi = 0;
    DWORD lo = SetFilePointer(f->h, 0, &hi, 1);
    return ((long long)hi << 32) | lo;
}

// ---- winsock, looked up when first needed
typedef uintptr_t SOCKET;
struct WSADATA { uint16_t v, hv; char d[257], s[129]; uint16_t ms, mu; char* vi; };
struct sockaddr_in { int16_t family; uint16_t port; uint32_t addr; char zero[8]; };
static int(WINAPI* p_WSAStartup)(uint16_t, WSADATA*);
static SOCKET(WINAPI* p_socket)(int, int, int);
static int(WINAPI* p_connect)(SOCKET, const void*, int);
static int(WINAPI* p_send)(SOCKET, const char*, int, int);
static int(WINAPI* p_recv)(SOCKET, char*, int, int);
static int(WINAPI* p_closesocket)(SOCKET);
static int(WINAPI* p_setsockopt)(SOCKET, int, int, const char*, int);
static bool loadWinsock() {
    if (p_recv) return true;
    HMODULE m = LoadLibraryA("ws2_32.dll");
    if (!m) return false;
    p_WSAStartup = (int(WINAPI*)(uint16_t, WSADATA*))GetProcAddress(m, "WSAStartup");
    p_socket = (SOCKET(WINAPI*)(int, int, int))GetProcAddress(m, "socket");
    p_connect = (int(WINAPI*)(SOCKET, const void*, int))GetProcAddress(m, "connect");
    p_send = (int(WINAPI*)(SOCKET, const char*, int, int))GetProcAddress(m, "send");
    p_closesocket = (int(WINAPI*)(SOCKET))GetProcAddress(m, "closesocket");
    p_setsockopt = (int(WINAPI*)(SOCKET, int, int, const char*, int))GetProcAddress(m, "setsockopt");
    int(WINAPI * r)(SOCKET, char*, int, int) = (int(WINAPI*)(SOCKET, char*, int, int))GetProcAddress(m, "recv");
    if (!p_WSAStartup || !p_socket || !p_connect || !p_send || !p_closesocket || !p_setsockopt || !r) return false;
    p_recv = r;
    return true;
}
#define WSAStartup p_WSAStartup
#define socket p_socket
#define connect p_connect
#define send p_send
#define recv p_recv
#define closesocket p_closesocket
#define setsockopt p_setsockopt
#endif
#define INVALID_FILE_ATTRIBUTES ((DWORD)-1)
#ifdef PMVN_TEST
#define PS "/"
#else
#define PS "\\"
#endif

// ================================================================ strings
struct Str {
    char* p = nullptr;
    size_t n = 0, cap = 0;
    void need(size_t k) {
        if (n + k + 1 <= cap) return;
        size_t c = cap ? cap : 256;
        while (c < n + k + 1) c *= 2;
        p = (char*)realloc(p, c);
        cap = c;
    }
    void add(const char* s, size_t k) {
        need(k);
        memcpy(p + n, s, k);
        n += k;
        p[n] = 0;
    }
    void add(const char* s) { add(s, strlen(s)); }
    void f(const char* fmt, ...) {
        char buf[2048];
        va_list a;
        va_start(a, fmt);
        int k = _vsnprintf(buf, sizeof buf - 1, fmt, a);
        va_end(a);
        if (k < 0) k = sizeof buf - 1;
        buf[k] = 0;
        add(buf, (size_t)k);
    }
    // a JSON string, quoted
    void js(const char* s) {
        add("\"", 1);
        for (; s && *s; ++s) {
            unsigned char c = (unsigned char)*s;
            if (c == '"' || c == '\\') { char e[2] = {'\\', (char)c}; add(e, 2); }
            else if (c == '\n') add("\\n", 2);
            else if (c < 0x20) add(" ", 1);
            else add((const char*)&c, 1);
        }
        add("\"", 1);
    }
    const char* c() const { return p ? p : ""; }
    void clear() { n = 0; if (p) p[0] = 0; }
    void release() { free(p); p = nullptr; n = cap = 0; }
};

static void cpy(char* d, size_t cap, const char* s) {
    size_t i = 0;
    for (; s && s[i] && i + 1 < cap; ++i) d[i] = s[i];
    d[i] = 0;
}
static bool ieq(const char* a, const char* b) { return _stricmp(a, b) == 0; }
static bool icontains(const char* hay, const char* needle) {
    size_t n = strlen(needle);
    for (; *hay; ++hay) {
        size_t i = 0;
        while (i < n && hay[i] && tolower((unsigned char)hay[i]) == tolower((unsigned char)needle[i])) ++i;
        if (i == n) return true;
    }
    return n == 0;
}
static void sfmt(char* d, size_t cap, const char* fmt, ...) {
    va_list a;
    va_start(a, fmt);
    int k = _vsnprintf(d, cap - 1, fmt, a);
    va_end(a);
    d[(k < 0 || (size_t)k >= cap - 1) ? cap - 1 : (size_t)k] = 0;
}
static void usd(char* d, size_t cap, long long v) {
    char t[32], o[48];
    bool neg = v < 0;
    if (neg) v = -v;
    sfmt(t, sizeof t, "%lld", v);
    size_t L = strlen(t), k = 0;
    if (neg) o[k++] = '-';
    o[k++] = '$';
    for (size_t i = 0; i < L; ++i) {
        if (i && (L - i) % 3 == 0) o[k++] = ',';
        o[k++] = t[i];
    }
    o[k] = 0;
    cpy(d, cap, o);
}
// U(v): dollars as text, in a few rotating buffers so several can sit in one printf
static const char* U(long long v) {
    static char b[8][40];
    static int i = 0;
    i = (i + 1) & 7;
    usd(b[i], 40, v);
    return b[i];
}
static long long dollars(const char* s) {
    long long v = 0;
    for (; *s; ++s) {
        if (*s >= '0' && *s <= '9') v = v * 10 + (*s - '0');
        else if (*s != '$' && *s != ',' && *s != '-') break;
    }
    return v;
}

// ================================================================ a small JSON reader
struct J {
    int t = 0; // 0 null 1 bool 2 num 3 str 4 arr 5 obj
    double num = 0;
    char* str = nullptr;
    int n = 0;
    J* kids = nullptr;
    char** keys = nullptr;
};
static void jfree(J* j) {
    if (!j) return;
    free(j->str);
    for (int i = 0; i < j->n; ++i) {
        jfree(&j->kids[i]);
        if (j->keys) free(j->keys[i]);
    }
    free(j->kids);
    free(j->keys);
}
static void* calloc_like();
static const char* jws(const char* s) { while (*s == ' ' || *s == '\n' || *s == '\r' || *s == '\t') ++s; return s; }
static const char* jstr(const char* s, char** out) {
    Str b;
    ++s;
    while (*s && *s != '"') {
        if (*s == '\\' && s[1]) {
            ++s;
            char c = *s;
            if (c == 'n') c = ' ';
            else if (c == 't') c = ' ';
            else if (c == 'u') { c = '?'; for (int i = 0; i < 4 && s[1]; ++i) ++s; }
            b.add(&c, 1);
        } else b.add(s, 1);
        ++s;
    }
    if (*s == '"') ++s;
    *out = b.p ? b.p : (char*)calloc_like();
    return s;
}
static void* calloc_like() { char* p = (char*)malloc(1); p[0] = 0; return p; }
static const char* jparse(const char* s, J* j, int depth) {
    s = jws(s);
    if (depth > 40) return s;
    if (*s == '{' || *s == '[') {
        bool obj = *s == '{';
        j->t = obj ? 5 : 4;
        ++s;
        int cap = 0;
        for (;;) {
            s = jws(s);
            if (*s == (obj ? '}' : ']')) { ++s; break; }
            if (!*s) break;
            if (j->n == cap) {
                cap = cap ? cap * 2 : 8;
                j->kids = (J*)realloc(j->kids, cap * sizeof(J));
                if (obj) j->keys = (char**)realloc(j->keys, cap * sizeof(char*));
            }
            J* k = &j->kids[j->n];
            memset(k, 0, sizeof *k);
            if (obj) {
                if (*s != '"') break;
                s = jstr(s, &j->keys[j->n]);
                s = jws(s);
                if (*s == ':') ++s;
            }
            ++j->n;
            s = jparse(s, k, depth + 1);
            s = jws(s);
            if (*s == ',') ++s;
        }
        return s;
    }
    if (*s == '"') { j->t = 3; return jstr(s, &j->str); }
    if (*s == 't') { j->t = 1; j->num = 1; return s + 4; }
    if (*s == 'f') { j->t = 1; return s + 5; }
    if (*s == 'n') { return s + 4; }
    char* e;
    j->t = 2;
    j->num = strtod(s, &e);
    return e > s ? e : s + 1;
}
static J* jget(J* o, const char* k) {
    if (!o || o->t != 5) return nullptr;
    for (int i = 0; i < o->n; ++i) if (strcmp(o->keys[i], k) == 0) return &o->kids[i];
    return nullptr;
}
static const char* jS(J* o, const char* k) { J* v = jget(o, k); return v && v->t == 3 ? v->str : ""; }
static double jN(J* o, const char* k, double d = -1) { J* v = jget(o, k); return v && (v->t == 2 || v->t == 1) ? v->num : d; }
static bool jB(J* o, const char* k) { J* v = jget(o, k); return v && v->t == 1 && v->num != 0; }

// ================================================================ paths, journal, config
static HMODULE g_module;
static const vise_host_api_v1* g_host;
static char g_dir[600];     // ...\plugins\PandaMartViceNet
static char g_pmDir[600];   // the build folder with logs\play.log
static volatile bool g_stop = false;

static void say(vise_log_level_t lv, const char* m) {
    if (g_host && g_host->log) g_host->log(g_host->ctx, lv, vise_str_view_t{m, strlen(m)});
}
static void path(char* out, size_t cap, const char* name) { sfmt(out, cap, "%s" PS "%s", g_dir, name); }
static bool exists(const char* p) { return GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES; }

static char g_gameTime[40];
static void journal(const char* fmt, ...) {
    char msg[1000];
    va_list a;
    va_start(a, fmt);
    int k = _vsnprintf(msg, sizeof msg - 1, fmt, a);
    va_end(a);
    msg[(k < 0 || k >= (int)sizeof msg - 1) ? sizeof msg - 1 : k] = 0;
    SYSTEMTIME t;
    GetLocalTime(&t);
    char p[400], line[1200];
    sfmt(p, sizeof p, "%s" PS "events-%04d-%02d-%02d.log", g_dir, t.y, t.mo, t.d);
    sfmt(line, sizeof line, "%04d-%02d-%02d %02d:%02d:%02d %s%s%s%s\r\n", t.y, t.mo, t.d, t.h, t.mi, t.s, msg,
         g_gameTime[0] ? " (game: " : "", g_gameTime, g_gameTime[0] ? ")" : "");
    if (FILE* f = fopen(p, "ab")) { fwrite(line, 1, strlen(line), f); fclose(f); }
}

struct Cfg {
    char player[64] = "Jason";
    int port = 0; // 0: 8080..8095
    char pmLog[600] = "";
    bool reactions = true, friendsHear = true, roleMemories = true, guardIntro = true, empire = true, customers = true, neighbours = true;
    long long reactAbove = 10000, friendsAbove = 250000;
} cfg;

static const char* kDefaultIni =
    "; PandaMart ViceNet settings. Edit, save, restart the game.\r\n"
    "player_name = Jason\r\n"
    "; ViceNet's port (0 = find it: 8080 to 8095)\r\nvicenet_port = 0\r\n"
    "; PandaMart's log, only if it isn't found on its own (logs\\play.log of your build)\r\npandamart_log =\r\n"
    "; 1 on, 0 off\r\ncompanion_reactions = 1\r\nreact_above_dollars = 10000\r\n"
    "friends_hear_big_purchases = 1\r\nfriends_hear_above_dollars = 250000\r\n"
    "role_memories = 1\r\nguard_intro = 1\r\ncompanions_know_empire = 1\r\ncustomers_know_owner = 1\r\nneighbours_know_owner = 1\r\n";

static char* readFile(const char* p, size_t* len) {
    FILE* f = fopen(p, "rb");
    if (!f) return nullptr;
    _fseeki64(f, 0, 2);
    long long n = _ftelli64(f);
    _fseeki64(f, 0, 0);
    if (n < 0 || n > (64 << 20)) { fclose(f); return nullptr; }
    char* b = (char*)malloc((size_t)n + 1);
    size_t r = fread(b, 1, (size_t)n, f);
    b[r] = 0;
    fclose(f);
    if (len) *len = r;
    return b;
}
static void writeFile(const char* p, const char* data, size_t n) {
    char tmp[700];
    sfmt(tmp, sizeof tmp, "%s.tmp", p);
    if (FILE* f = fopen(tmp, "wb")) {
        fwrite(data, 1, n, f);
        fclose(f);
        MoveFileExA(tmp, p, 1 /*MOVEFILE_REPLACE_EXISTING*/);
    }
}

// iniEach: calls fn(key, value) for each "key = value" line
template <class F> static void iniEach(char* text, F fn) {
    char* s = text;
    while (s && *s) {
        char* e = strchr(s, '\n');
        if (e) *e = 0;
        char* c = strchr(s, ';'); if (c) *c = 0;
        c = strchr(s, '#'); if (c) *c = 0;
        if (char* eq = strchr(s, '=')) {
            *eq = 0;
            char* k = s; char* v = eq + 1;
            while (*k == ' ' || *k == '\t') ++k;
            while (*v == ' ' || *v == '\t') ++v;
            for (char* z = k + strlen(k); z > k && (z[-1] == ' ' || z[-1] == '\t' || z[-1] == '\r'); --z) z[-1] = 0;
            for (char* z = v + strlen(v); z > v && (z[-1] == ' ' || z[-1] == '\t' || z[-1] == '\r'); --z) z[-1] = 0;
            fn(k, v);
        }
        s = e ? e + 1 : nullptr;
    }
}

static void loadConfig() {
    char p[700];
    path(p, sizeof p, "PandaMartViceNet.ini");
    char* t = readFile(p, nullptr);
    if (!t) { writeFile(p, kDefaultIni, strlen(kDefaultIni)); return; }
    iniEach(t, [](char* k, char* v) {
        bool on = strtol(v, nullptr, 10) != 0;
        if (ieq(k, "player_name") && *v) cpy(cfg.player, sizeof cfg.player, v);
        else if (ieq(k, "vicenet_port")) cfg.port = strtol(v, nullptr, 10);
        else if (ieq(k, "pandamart_log")) cpy(cfg.pmLog, sizeof cfg.pmLog, v);
        else if (ieq(k, "companion_reactions")) cfg.reactions = on;
        else if (ieq(k, "react_above_dollars")) cfg.reactAbove = strtol(v, nullptr, 10);
        else if (ieq(k, "friends_hear_big_purchases")) cfg.friendsHear = on;
        else if (ieq(k, "friends_hear_above_dollars")) cfg.friendsAbove = strtol(v, nullptr, 10);
        else if (ieq(k, "role_memories")) cfg.roleMemories = on;
        else if (ieq(k, "guard_intro")) cfg.guardIntro = on;
        else if (ieq(k, "companions_know_empire")) cfg.empire = on;
        else if (ieq(k, "customers_know_owner")) cfg.customers = on;
        else if (ieq(k, "neighbours_know_owner")) cfg.neighbours = on;
    });
    free(t);
}

// ================================================================ the catalogue (PandaMart's source)
struct Place { const char* name; const char* kind; const char* sub; double x, y; const char* iniKey; const char* dayKey; long long price, perDay; };
static const Place kBusinesses[] = {
    {"Bump & Grind Coffee", "business", "coffee shop", -1371.89, 786.62, "", "", 0, 0},
    {"RON Car Wash - Salton", "business", "car wash", -1986.52, 197.81, "", "", 0, 0},
    {"Riverbank Waterside Bar", "business", "bar", -1220.63, -125.60, "", "", 0, 0},
    {"The Rusty Anchor", "business", "Keys bar", -2245.72, -5276.69, "", "", 0, 0},
    {"Vice Auto Customs", "business", "car tuning shop", -1618.10, 397.96, "", "", 0, 0},
    {"The Vault", "business", "nightclub", -785.22, 487.56, "", "", 0, 0},
    {"Delights Cabaret", "business", "strip club", -6373.50, 3575.50, "", "", 0, 0},
    {"Dynamix Fitness", "business", "gym", -372.50, 1510.60, "", "", 0, 0},
    {"247 - Bayside", "business", "convenience store", -436.56, 1631.85, "", "", 0, 0},
    {"Electric Boulevard", "business", "shop", -372.30, 1557.43, "", "", 0, 0},
    {"Empowered Electronics", "business", "electronics shop", -1311.53, 2890.51, "", "", 0, 0},
    {"Liquor Store", "business", "liquor store", -1293.06, -395.30, "", "", 0, 0},
    {"Peewees - Belville", "business", "diner", -1390.30, 2868.32, "", "", 0, 0},
    {"Salon Belle", "business", "salon", -1303.60, 819.02, "", "", 0, 0},
};
static const char* kBusinessKeys[] = {"larp_business_bump_and_grind_coffee", "larp_business_ron_car_wash_salton", "larp_business_riverbank_waterside_bar",
                                      "larp_business_the_rusty_anchor", "larp_business_vice_auto_customs", "larp_business_the_vault", "larp_business_delights_cabaret",
                                      "larp_business_dynamix_fitness", "larp_business_247_bayside", "larp_business_electric_boulevard", "larp_business_empowered_electronics",
                                      "larp_business_liquor_store_nw_1st", "larp_business_peewees_belville", "larp_business_salon_belle"};
#define NBIZ 14
static const Place kHomes[] = {
    {"Pegassi Penthouse", "home", "", -28.60, -939.30, "", "", 0, 0},
    {"Port Gellhorn Motel Room", "home", "", -5365.56, 3490.00, "", "", 0, 0},
    {"Bayside Apartment", "home", "", -466.60, 1231.90, "", "", 0, 0},
    {"Key Lento House", "home", "", -2349.05, -5566.81, "", "", 0, 0},
    {"Watson Bay House", "home", "", -4580.71, -2932.35, "", "", 0, 0},
    {"Leonida Keys Trailer", "home", "", -2675.45, -6052.9, "", "", 0, 0},
    {"Vice Seven Condo", "home", "", -1025.28, -1013.21, "", "", 0, 0},
    {"Port Gellhorn Motel Suite", "home", "", -5360.31, 3480.52, "", "", 0, 0},
    {"Key Lento Beach House", "home", "", -2321.70, -5526.19, "", "", 0, 0},
    {"RASPUTIN's vacation home", "home", "", -1444.20, 2988.01, "", "", 0, 0},
    {"East Grace House", "home", "", -1419.24, 2989.50, "", "", 0, 0},
    {"Gellhorn Motor Lodge", "home", "", -5352.94, 3467.22, "", "", 0, 0},
    {"Vice Seven Sky Loft", "home", "", -1068.10, -1015.84, "", "", 0, 0},
    {"Star Point House", "home", "", -7435.85, 668.13, "", "", 0, 0},
    {"Little Cuba Upstairs", "home", "", -1138.00, 207.10, "", "", 0, 0},
};
static const char* kHomeKeys[] = {"01c675fb", "16aaabe0", "242f09fb", "2bfc1c7d", "398a64a7", "3bbf01dd", "5c9c70e7", "85e736e9", "cb308c9e",
                                  "504d4801", "504d4802", "504d4803", "504d4804", "504d4805", "504d4806"};
#define NHOME 15
static const Place kGarages[] = {
    {"7th Avenue Garage", "garage", "", -1406.87, -698.48, "", "", 0, 0}, {"Atlantic Court Garage", "garage", "", 1825.42, 1020.52, "", "", 0, 0},
    {"Mitchel Auto Center", "garage", "", -5449.5, 3593.83, "", "", 0, 0}, {"McClane Garage", "garage", "", -2349.46, -3426.35, "", "", 0, 0},
    {"Store n' Bolt", "garage", "", -2919.57, 4216.14, "", "", 0, 0}, {"Wyatt Motors", "garage", "", -2681.13, 4032.7, "", "", 0, 0},
    {"Vela Rota Drive Garage", "garage", "", -6836.04, 16.82, "", "", 0, 0}, {"Bonita Court Garage", "garage", "", 1510.8, 2053.22, "", "", 0, 0},
    {"Domestic Timbers Garage", "garage", "", -1820.44, 442.46, "", "", 0, 0}, {"Scuttlebutt Drive Garage", "garage", "", -2326.72, -5702.18, "", "", 0, 0},
    {"Paradise Garage", "garage", "", -3988.59, -3005.88, "", "", 0, 0}, {"Caledonia Boulevard Garage", "garage", "", -670.73, 1385.55, "", "", 0, 0},
    {"Thompson Court Garage", "garage", "", 1655.13, 443.26, "", "", 0, 0}, {"Shore Court Garage", "garage", "", 1951.15, 862.26, "", "", 0, 0},
    {"Del Rio Boulevard Garage", "garage", "", -978.27, 1382.35, "", "", 0, 0}, {"Southside Storage", "garage", "", -1410.8, -1281.43, "", "", 0, 0},
    {"NE 15th Street Garage", "garage", "", -343.35, 1709.15, "", "", 0, 0}, {"Port Gellhorn Station Garage", "garage", "", -6626.43, 3654.51, "", "", 0, 0},
};
static const Place kOps[] = {
    {"Sunrise RV Park Trailer", "operation", "pills", -3478.90, -4494.40, "", "", 0, 0},
    {"Northern Weed Grow", "operation", "weed", -1384.50, 7121.50, "", "", 0, 0},
    {"June Warehouse", "operation", "half bricks of cocaine", -6500.52, 3558.10, "", "", 0, 0},
    {"Farm Fix Lab", "operation", "ecstasy", -1200.57, 3728.34, "", "", 0, 0},
    {"Palmer Fishing Dock", "operation", "kilos of cocaine", -5355.67, -3131.72, "", "", 0, 0},
    {"Westline Warehouse", "operation", "cannabis vape oil", -4381.25, -250.50, "", "", 0, 0},
    {"Northwood Sawmill", "operation", "skimmed bricks of cocaine", -4019.90, 6880.00, "", "", 0, 0},
};
#define NOPS 7
struct Tier { const char* name; const char* one; const char* weapon; const char* feeKey; const char* wageKey; long long fee, wage; const char* models[3]; };
static const Tier kTiers[] = {
    {"Doorman", "doorman", "pistol", "doorman_fee", "doorman_wage", 5000, 250, {"s_m_x_aa_bouncerlow_00", "s_m_m_aa_bouncerhigh_00", "cs_delights_bouncer"}},
    {"Security detail", "security detail", "submachine gun", "security_detail_fee", "security_detail_wage", 20000, 750, {"s_m_x_privatesecuritybodyguard_00", "s_m_x_aa_privatesecurityhigh_00", "s_m_x_aa_securityguard_00"}},
    {"Private contractor", "private contractor", "carbine rifle", "private_contractor_fee", "private_contractor_wage", 75000, 2500, {"s_m_x_aa_privatesecurityhighend_00", "s_m_x_di_privatesecurity_00", "s_m_x_aa_privatesecurityhigh_00"}},
};
#define CRUISE "the cruise ship"
struct Post { const char* who; const char* home; const char* model; double x, y; const char* pack; };
static const Post kPosts[] = {
    {"housekeeper", "Key Lento House", "s_f_x_aa_mansionstaffhousekeeper_00", -2346.90, -5570.00, ""},
    {"bartender", CRUISE, "cs_hotel_bartender", 417.36, -311.92, "Crew"},
    {"steward", CRUISE, "s_m_x_aa_barstaffformal_00", 248.51, -264.53, "Crew"},
    {"receptionist", CRUISE, "s_f_x_aa_barstaffformal_00", 411.90, -308.57, "Crew"},
    {"terrace housekeeper", CRUISE, "s_f_x_aa_mansionstaffhousekeeper_00", 403.64, -316.00, "Crew"},
    {"housekeeper", "Pegassi Penthouse", "s_f_x_aa_mansionstaffhousekeeper_00", -17.30, -931.40, ""},
    {"housekeeper", "Port Gellhorn Motel Room", "s_f_x_aa_mansionstaffhousekeeper_00", -5366.95, 3489.15, ""},
    {"housekeeper", "Port Gellhorn Motel Suite", "s_f_x_aa_mansionstaffhousekeeper_00", -5361.69, 3479.69, ""},
    {"housekeeper", "Bayside Apartment", "s_f_x_aa_mansionstaffhousekeeper_00", -470.60, 1241.60, ""},
    {"housekeeper", "Watson Bay House", "s_f_x_aa_mansionstaffhousekeeper_00", -4578.20, -2928.60, ""},
    {"housekeeper", "Vice Seven Condo", "s_f_x_aa_mansionstaffhousekeeper_00", 1360.25, 1379.25, ""},
    {"cook", "Vice Seven Condo", "s_m_x_aa_kitchenstaffformal_00", 1356.60, 1384.95, ""},
    {"housekeeper", "Key Lento Beach House", "s_f_x_aa_mansionstaffhousekeeper_00", -2321.20, -5521.80, ""},
    {"butler", "Pegassi Penthouse", "s_m_x_aa_barstaffformal_00", -9.65, -963.02, ""},
    {"housekeeper", "RASPUTIN's vacation home", "s_f_x_aa_mansionstaffhousekeeper_00", -1441.05, 2996.82, ""},
    {"housekeeper", "East Grace House", "s_f_x_aa_mansionstaffhousekeeper_00", -1416.25, 2998.42, ""},
    {"housekeeper", "Gellhorn Motor Lodge", "s_f_x_aa_mansionstaffhousekeeper_00", -5354.33, 3466.37, ""},
    {"housekeeper", "Vice Seven Sky Loft", "s_f_x_aa_mansionstaffhousekeeper_00", -1026.28, -1008.69, ""},
    {"housekeeper", "Star Point House", "s_f_x_aa_mansionstaffhousekeeper_00", -7441.73, 669.36, ""},
    {"housekeeper", "Little Cuba Upstairs", "s_f_x_aa_mansionstaffhousekeeper_00", -1143.42, 205.54, ""},
};
static const char* kCaptainModel = "s_m_x_aa_yachtcaptainmid_00";
struct YRole { const char* role; const char* model; };
static const YRole kYachtRoles[] = {{"Deckhand", "cmp_hotel_m_00"}, {"Bartender", "cs_hotel_bartender"}, {"Steward", "s_f_x_aa_barstaffformal_00"}};
static const char* kYachts[] = {"Yakuruna yacht", "Dibnah yacht"};
static const char* kYachtKeys[] = {"d7bea08e", "20beddd0"};

// pandamart.ini numbers
struct IniNum { char k[48]; double v; };
static IniNum g_ini[400];
static int g_nIni;
static long long iniMoney(const char* key, long long def) {
    if (!key || !*key) return def;
    for (int i = 0; i < g_nIni; ++i) if (ieq(g_ini[i].k, key)) return (long long)g_ini[i].v;
    return def;
}
static void loadPandaIni(const char* dir) {
    char p[700];
    sfmt(p, sizeof p, "%s" PS "pandamart.ini", dir);
    char* t = readFile(p, nullptr);
    if (!t) return;
    g_nIni = 0;
    iniEach(t, [](char* k, char* v) {
        if (g_nIni < 400 && (*v == '-' || (*v >= '0' && *v <= '9'))) { cpy(g_ini[g_nIni].k, 48, k); g_ini[g_nIni].v = strtod(v, nullptr); ++g_nIni; }
    });
    free(t);
}

static const Place* placeByName(const char* n) {
    for (auto& p : kBusinesses) if (ieq(p.name, n)) return &p;
    for (auto& p : kHomes) if (ieq(p.name, n)) return &p;
    for (auto& p : kGarages) if (ieq(p.name, n)) return &p;
    for (auto& p : kOps) if (ieq(p.name, n)) return &p;
    return nullptr;
}
static uint32_t joaat(const char* s) {
    uint32_t h = 0;
    for (; *s; ++s) { h += (unsigned char)*s; h += h << 10; h ^= h >> 6; }
    h += h << 3; h ^= h >> 11; h += h << 15;
    return h;
}
static int tierByName(const char* s) {
    for (int i = 0; i < 3; ++i) if (ieq(kTiers[i].one, s) || ieq(kTiers[i].name, s)) return i;
    return -1;
}

// ================================================================ the ledger
struct Asset {
    char kind[16], name[96], place[96], gt[40], lastCol[40];
    long long paid, wage, collected;
    int known, slot, active;
};
static Asset g_a[600];
static int g_nA;
static long long g_spent, g_earned, g_bribes;
static char g_mainHome[96], g_lastTs[40];
static char g_lastPurchase[300];

static Asset* findA(const char* kind, const char* name, const char* place) {
    for (int i = g_nA - 1; i >= 0; --i) {
        Asset& a = g_a[i];
        if (a.active && !strcmp(a.kind, kind) && (!name || ieq(a.name, name)) && (!place || ieq(a.place, place))) return &a;
    }
    return nullptr;
}
static Asset* ownsName(const char* name) {
    for (int i = g_nA - 1; i >= 0; --i) if (g_a[i].active && ieq(g_a[i].name, name)) return &g_a[i];
    return nullptr;
}
static Asset* addA(const char* kind, const char* name, const char* place, long long paid, int known) {
    if (g_nA >= 600) { // drop the oldest inactive one
        int k = 0;
        while (k < g_nA && g_a[k].active) ++k;
        if (k == g_nA) k = 0;
        memcpy(&g_a[k], &g_a[k + 1], sizeof(Asset) * (g_nA - k - 1));
        --g_nA;
    }
    Asset& a = g_a[g_nA++];
    memset(&a, 0, sizeof a);
    cpy(a.kind, sizeof a.kind, kind);
    cpy(a.name, sizeof a.name, name);
    cpy(a.place, sizeof a.place, place ? place : "");
    cpy(a.gt, sizeof a.gt, g_gameTime);
    a.paid = paid;
    a.known = known;
    a.active = 1;
    return &a;
}
static int guardCount() { int n = 0; for (int i = 0; i < g_nA; ++i) if (g_a[i].active && !strcmp(g_a[i].kind, "guard")) ++n; return n; }

static void saveLedger() {
    Str s;
    s.add("# PandaMart ViceNet ledger: kind|name|place|paid|paid_known|wage|slot|active|game_time|collected|last_collected\n");
    s.f("T|%lld|%lld|%lld\nH|%s\nL|%s\nP|%s\n", g_spent, g_earned, g_bribes, g_mainHome, g_lastTs, g_lastPurchase);
    for (int i = 0; i < g_nA; ++i) {
        Asset& a = g_a[i];
        s.f("A|%s|%s|%s|%lld|%d|%lld|%d|%d|%s|%lld|%s\n", a.kind, a.name, a.place, a.paid, a.known, a.wage, a.slot, a.active, a.gt, a.collected, a.lastCol);
    }
    char p[700];
    path(p, sizeof p, "ledger.txt");
    writeFile(p, s.c(), s.n);
    s.release();
}
static void loadLedger() {
    char p[700];
    path(p, sizeof p, "ledger.txt");
    char* t = readFile(p, nullptr);
    if (!t) return;
    char* s = t;
    while (s && *s) {
        char* e = strchr(s, '\n');
        if (e) *e = 0;
        char* f[16] = {};
        int n = 0;
        for (char* q = s; n < 16;) {
            f[n++] = q;
            char* b = strchr(q, '|');
            if (!b) break;
            *b = 0;
            q = b + 1;
        }
        for (int i = 0; i < n; ++i) { char* r = strchr(f[i], '\r'); if (r) *r = 0; }
        if (!strcmp(f[0], "T") && n >= 4) { g_spent = strtod(f[1], 0); g_earned = strtod(f[2], 0); g_bribes = strtod(f[3], 0); }
        else if (!strcmp(f[0], "H") && n >= 2) cpy(g_mainHome, sizeof g_mainHome, f[1]);
        else if (!strcmp(f[0], "L") && n >= 2) cpy(g_lastTs, sizeof g_lastTs, f[1]);
        else if (!strcmp(f[0], "P") && n >= 2) cpy(g_lastPurchase, sizeof g_lastPurchase, f[1]);
        else if (!strcmp(f[0], "A") && n >= 12 && g_nA < 600) {
            Asset* a = addA(f[1], f[2], f[3], (long long)strtod(f[4], 0), strtol(f[5], 0, 10));
            a->wage = (long long)strtod(f[6], 0); a->slot = strtol(f[7], 0, 10); a->active = strtol(f[8], 0, 10);
            cpy(a->gt, sizeof a->gt, f[9]); a->collected = (long long)strtod(f[10], 0); cpy(a->lastCol, sizeof a->lastCol, f[11]);
        }
        s = e ? e + 1 : nullptr;
    }
    free(t);
}

static const char* paidText(const Asset* a) {
    static char b[4][64];
    static int i = 0;
    i = (i + 1) & 3;
    if (!a) return "an unknown sum";
    if (a->paid == 0) cpy(b[i], 64, a->known ? "nothing (it was free)" : "an unknown sum");
    else if (a->known) usd(b[i], 64, a->paid);
    else sfmt(b[i], 64, "about %s", U(a->paid));
    return b[i];
}

// ================================================================ ViceNet over HTTP (localhost)
static int g_vnPort = 0;
static bool g_wsa = false;

// http: one request; the reply body in *out (if given). HTTP/1.0 so the reply is never chunked. Returns the status.
static int http(const char* method, const char* pathq, const char* body, Str* out, int port = 0, int timeoutMs = 4000) {
#ifndef PMVN_TEST
    if (!loadWinsock()) return 0;
#endif
    if (!g_wsa) { WSADATA w; if (WSAStartup(0x0202, &w) != 0) return 0; g_wsa = true; }
    if (!port) port = g_vnPort;
    if (!port) return 0;
    SOCKET s = socket(2 /*AF_INET*/, 1 /*SOCK_STREAM*/, 6);
    if (s == (SOCKET)~0ull) return 0;
    DWORD to = (DWORD)timeoutMs;
    setsockopt(s, 0xffff, 0x1006 /*SO_RCVTIMEO*/, (const char*)&to, sizeof to);
    setsockopt(s, 0xffff, 0x1005 /*SO_SNDTIMEO*/, (const char*)&to, sizeof to);
    sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.family = 2;
    a.port = (uint16_t)(((port & 0xff) << 8) | ((port >> 8) & 0xff));
    a.addr = 0x0100007f; // 127.0.0.1
    if (connect(s, &a, sizeof a) != 0) { closesocket(s); return 0; }
    Str req;
    size_t bl = body ? strlen(body) : 0;
    req.f("%s /api/v1%s HTTP/1.0\r\nHost: localhost\r\nX-ViceNet-Mod: PandaMartViceNet\r\nAccept: application/json\r\n", method, pathq);
    if (body) req.f("Content-Type: application/json\r\nContent-Length: %d\r\n", (int)bl);
    req.add("Connection: close\r\n\r\n");
    if (body) req.add(body, bl);
    int sent = 0;
    while (sent < (int)req.n) {
        int k = send(s, req.p + sent, (int)req.n - sent, 0);
        if (k <= 0) break;
        sent += k;
    }
    req.release();
    Str resp;
    char buf[2048];
    for (;;) {
        int k = recv(s, buf, sizeof buf, 0);
        if (k <= 0) break;
        resp.add(buf, (size_t)k);
    }
    closesocket(s);
    int status = 0;
    if (resp.n > 12 && !strncmp(resp.p, "HTTP/", 5)) status = strtol(resp.p + 9, nullptr, 10);
    if (out) {
        out->clear();
        const char* b = resp.p ? strstr(resp.p, "\r\n\r\n") : nullptr;
        if (b) out->add(b + 4);
    }
    resp.release();
    return status;
}
static int post(const char* p, Str& body) { return http("POST", p, body.c(), nullptr); }

static bool findViceNet() {
    for (int port = cfg.port ? cfg.port : 8080; port <= (cfg.port ? cfg.port : 8095); ++port) {
        Str o;
        int st = http("GET", "/mods", nullptr, &o, port, 700);
        bool ok = st == 200 && o.n && (o.p[0] == '[' || o.p[0] == '{');
        o.release();
        if (ok) { g_vnPort = port; return true; }
    }
    return false;
}

static void vnEvent(const char* type, const char* text, int importance, int ttlMin) {
    Str b;
    b.add("{\"eventType\":"); b.js(type);
    b.add(",\"description\":"); b.js(text);
    b.f(",\"sourceActor\":\"player\",\"ttlMs\":%d,\"importance\":%d,\"mod\":\"PandaMartViceNet\"}", ttlMin * 60000, importance);
    post("/events/short-lived", b);
    b.release();
}
static void vnModEvent(const char* name, const char* str, double num, const char* text) {
    Str b;
    b.add("{\"event_name\":"); b.js(name); b.add(",\"str_arg\":"); b.js(str);
    b.f(",\"num_arg\":%.0f,\"sender_name\":\"PandaMartViceNet\",\"actor\":\"player\",\"text\":", num); b.js(text); b.add("}");
    post("/events/mod", b);
    b.release();
}
static bool vnMemory(const char* actor, const char* text, double imp, const char* emo) {
    Str b, p;
    b.add("{\"content\":"); b.js(text); b.f(",\"importance\":%.2f,\"emotion\":", imp); b.js(emo); b.add(",\"tags\":[\"pandamart\"]}");
    p.f("/actors/%s/memories", actor);
    int st = post(p.c(), b);
    b.release(); p.release();
    return st == 200;
}
static void vnRespond(const char* npc, const char* trigger) {
    Str b;
    b.add("{\"npc\":"); b.js(npc); b.add(",\"target\":\"player\",\"trigger\":"); b.js(trigger); b.add("}");
    post("/dialogue/respond", b);
    b.release();
}
static void vnPackage(const char* actor, const char* name, bool add) {
    Str b;
    b.add("{\"actor\":"); b.js(actor); b.add(",\"packageName\":"); b.js(name);
    if (add) b.add(",\"priority\":1,\"behaviour\":\"none\",\"removeAfterSeconds\":120,\"mod\":\"PandaMartViceNet\"");
    b.add("}");
    post(add ? "/packages" : "/packages/remove", b);
    b.release();
}
static void vnValue(const char* deco, const char* jsonValue) {
    Str b, p;
    b.f("{\"value\":%s}", jsonValue);
    p.f("/decorators/%s/value", deco);
    post(p.c(), b);
    b.release(); p.release();
}

// ================================================================ the world now
struct Bribe { bool on; long long paid; int stars; double dist; uint64_t start, until; double spots[64][2]; int nSpots; char street[96]; char gt[40]; };
static Bribe g_road, g_look, g_wantedB;
static char g_inside[96], g_guardsWait[40], g_shipCourse[80], g_yachtAboard[60];
static bool g_shipAboard, g_shipKnown, g_helm;
static double g_shipX, g_shipY, g_yX[2], g_yY[2];
static bool g_yKnown[2], g_private[NBIZ];
static bool g_live = false; // false while reading lines written before the plugin started
static uint64_t now() { return GetTickCount64(); }
static void expireBribes() {
    uint64_t t = now();
    if (g_road.on && t > g_road.until + 30000) g_road.on = false;
    if (g_look.on && t > g_look.until + 10000) g_look.on = false;
    if (g_wantedB.on && t > g_wantedB.until) g_wantedB.on = false;
}
static void leftText(char* d, size_t cap, uint64_t until) {
    long long ms = (long long)until - (long long)now();
    if (ms <= 0) cpy(d, cap, "any moment now");
    else if (ms < 90000) sfmt(d, cap, "about %lld seconds", ms / 1000);
    else sfmt(d, cap, "about %lld minutes", (ms + 30000) / 60000);
}

// ================================================================ who is who (filled by scan)
struct Person {
    char id[48], name[64], model[80], role[16], detail[100];
    double x, y, d;
    int slot;
    const Post* post;
};
static Person g_ppl[160];
static int g_nPpl;
static char g_nearestCompanion[48];
static uint64_t g_guardIntro[4];

// ================================================================ reactions
static uint64_t g_lastReact;
static void companionHears(const char* trigger, bool force) {
    if (!cfg.reactions || !g_live || !g_nearestCompanion[0]) return;
    if (!force && now() - g_lastReact < 20000) return;
    g_lastReact = now();
    vnRespond(g_nearestCompanion, trigger);
}
static void wordOfMouth(const char* text) {
    if (!cfg.friendsHear || !g_live) return;
    Str o;
    if (http("GET", "/relationships?actor=player", nullptr, &o) != 200) { o.release(); return; }
    J j;
    jparse(o.c(), &j, 0);
    int n = 0;
    for (int i = 0; i < j.n && n < 8; ++i) {
        const char* lvl = jS(&j.kids[i], "level");
        const char* who = jS(&j.kids[i], "with");
        if (!*who || (strcmp(lvl, "friend") && strcmp(lvl, "close friend"))) continue;
        bool near = false;
        for (int k = 0; k < g_nPpl; ++k) if (!strcmp(g_ppl[k].id, who) && g_ppl[k].d < 40) near = true;
        if (!near && vnMemory(who, text, 0.45, "impressed")) ++n;
    }
    if (n) journal("[memory] %d friend(s) heard: %s", n, text);
    jfree(&j);
    o.release();
}

static void describe(char* d, size_t cap, const Asset* a) {
    const Place* p = placeByName(a->name);
    if (!strcmp(a->kind, "vehicle") || !strcmp(a->kind, "yacht")) sfmt(d, cap, "a %s", a->name);
    else if (!strcmp(a->kind, "home")) sfmt(d, cap, "a home, %s", a->name);
    else if (!strcmp(a->kind, "garage")) sfmt(d, cap, "a garage, %s", a->name);
    else if (!strcmp(a->kind, "business")) sfmt(d, cap, "%s (a %s)", a->name, p ? p->sub : "business");
    else if (!strcmp(a->kind, "operation")) sfmt(d, cap, "a drug operation, %s", a->name);
    else if (!strcmp(a->kind, "cruise_ship")) cpy(d, cap, "a private cruise ship");
    else if (!strcmp(a->kind, "parking_lot")) cpy(d, cap, "a parking lot on the Vice Dock car park");
    else if (!strcmp(a->kind, "crew") && ieq(a->place, CRUISE)) cpy(d, cap, "a full crew for his cruise ship (bartender, steward, receptionist and housekeeper)");
    else if (!strcmp(a->kind, "upgrade")) sfmt(d, cap, "the %s upgrade for %s", a->name, a->place);
    else if (a->place[0]) sfmt(d, cap, "a %s for %s", a->name, a->place);
    else cpy(d, cap, a->name);
}

static void buy(const char* kind, const char* name, const char* place, long long amount, const char* extra) {
    Asset* a = addA(kind, name, place, amount, 1);
    char what[260], text[600];
    describe(what, sizeof what, a);
    sfmt(text, sizeof text, "%s bought %s through PandaMart for %s.%s%s", cfg.player, what, U(amount), extra && *extra ? " " : "", extra ? extra : "");
    g_spent += amount;
    if (strcmp(kind, "fixture") && strcmp(kind, "upgrade")) cpy(g_lastPurchase, sizeof g_lastPurchase, text);
    journal("[purchase] %s", text);
    saveLedger();
    if (!g_live) return;
    vnEvent("pandamart_purchase", text, amount >= 100000 ? 3 : 2, 30);
    vnModEvent("PandaMart_Purchase", name, (double)amount, text);
    if (amount >= cfg.reactAbove && strcmp(kind, "fixture") && strcmp(kind, "upgrade")) {
        char t[700];
        sfmt(t, sizeof t, "*%s just bought %s on his phone through PandaMart for %s.*", cfg.player, what, U(amount));
        companionHears(t, false);
    }
    if (amount >= cfg.friendsAbove && strcmp(kind, "operation")) {
        char t[600];
        sfmt(t, sizeof t, "Word got around that %s bought %s.", cfg.player, what);
        wordOfMouth(t);
    }
}

static void bribe(Bribe& b, const char* kind, const char* text) {
    b.on = true;
    cpy(b.gt, sizeof b.gt, g_gameTime);
    g_spent += b.paid;
    g_bribes += b.paid;
    journal("[bribe] %s", text);
    saveLedger();
    if (!g_live) return;
    vnEvent("pandamart_bribe", text, 3, 15);
    vnModEvent("PandaMart_Bribe", kind, (double)b.paid, text);
    char t[700];
    if (!strcmp(kind, "road"))
        sfmt(t, sizeof t, "*%s just paid the cops %s on his phone to clear the road to his marker. Police cars and officers are holding the cross streets and keeping traffic off: the road is his until he gets there.*", cfg.player, U(b.paid));
    else if (!strcmp(kind, "look"))
        sfmt(t, sizeof t, "*%s just paid the cops %s to look the other way for the next few minutes.*", cfg.player, U(b.paid));
    else
        sfmt(t, sizeof t, "*%s just paid %s to make his %d-star wanted level disappear. The heat is off.*", cfg.player, U(b.paid), b.stars);
    companionHears(t, true);
}

// ================================================================ PandaMart's log lines
// glob: s matches pattern p ('*' captures, lazily) starting anywhere in s. caps get up to 8 captures.
static bool globAt(const char* s, const char* p, char caps[][160], int ci) {
    if (!*p) return true;
    if (*p == '*') {
        const char* lit = p + 1;
        if (!*lit) { cpy(caps[ci], 160, s); return true; }
        size_t ll = 0;
        while (lit[ll] && lit[ll] != '*') ++ll;
        for (const char* q = s; *q; ++q) {
            if (!strncmp(q, lit, ll)) {
                size_t k = (size_t)(q - s);
                if (k >= 160) k = 159;
                memcpy(caps[ci], s, k);
                caps[ci][k] = 0;
                if (globAt(q, lit, caps, ci + 1)) return true;
            }
        }
        return false;
    }
    size_t ll = 0;
    while (p[ll] && p[ll] != '*') ++ll;
    if (strncmp(s, p, ll)) return false;
    return globAt(s + ll, p + ll, caps, ci);
}
static bool glob(const char* s, const char* p, char caps[][160]) {
    char first[64];
    size_t ll = 0;
    while (p[ll] && p[ll] != '*' && ll < 63) { first[ll] = p[ll]; ++ll; }
    first[ll] = 0;
    for (const char* q = s; (q = strstr(q, first)) != nullptr; ++q) {
        if (globAt(q, p, caps, 0)) return true;
        if (!*q) break;
    }
    return false;
}
static bool has(const char* s, const char* sub) { return strstr(s, sub) != nullptr; }

static void stateLines(char* lines) {
    // PandaMart's own state of the save in play: the truth for businesses, operations, guards, ship, lot
    bool biz[NBIZ] = {}, ops[NOPS] = {}, cruise = false, lot = false;
    int guard[4] = {-1, -1, -1, -1};
    char* s = lines;
    while (s && *s) {
        char* e = strstr(s, "; ");
        if (e) *e = 0;
        char w[8][40] = {};
        int n = 0;
        for (char* q = s; *q && n < 8;) {
            while (*q == ' ') ++q;
            if (!*q || *q == '#') break;
            int k = 0;
            while (*q && *q != ' ' && k < 39) w[n][k++] = *q++;
            ++n;
            while (*q && *q != ' ') ++q;
        }
        if (n >= 3 && !strcmp(w[0], "b") && !strcmp(w[2], "1")) {
            const char* nm = strstr(s, "# ");
            for (int i = 0; i < NBIZ; ++i) {
                char h[12];
                sfmt(h, 12, "%08x", joaat(kBusinessKeys[i]));
                if (ieq(h, w[1]) || (nm && ieq(nm + 2, kBusinesses[i].name))) biz[i] = true;
            }
        } else if (n >= 5 && !strcmp(w[0], "e") && !strcmp(w[1], "op") && !strcmp(w[3], "owned") && !strcmp(w[4], "1")) {
            int i = strtol(w[2], 0, 10) - 1;
            if (i >= 0 && i < NOPS) ops[i] = true;
        } else if (n >= 3 && !strcmp(w[0], "g") && strcmp(w[1], "paid")) {
            int sl = strtol(w[1], 0, 10), t = strtol(w[2], 0, 10) - 1;
            if (sl >= 1 && sl <= 3 && t >= 0 && t < 3) guard[sl] = t;
        } else if (!strcmp(w[0], "c")) cruise = true;
        else if (!strcmp(w[0], "l")) lot = true;
        else if (n >= 3 && !strcmp(w[0], "s") && !strcmp(w[1], "main")) {
            for (int i = 0; i < NHOME; ++i) if (ieq(kHomeKeys[i], w[2])) cpy(g_mainHome, sizeof g_mainHome, kHomes[i].name);
        }
        s = e ? e + 2 : nullptr;
    }
    auto sync = [](const char* kind, const char* name, bool want, long long price) {
        Asset* a = findA(kind, name, nullptr);
        if (want && !a) { addA(kind, name, "", price, 0); journal("[save] owns %s (from PandaMart's save)", name); }
        else if (!want && a) { a->active = 0; journal("[save] doesn't own %s in this save", name); }
    };
    for (int i = 0; i < NBIZ; ++i) sync("business", kBusinesses[i].name, biz[i], 0);
    for (int i = 0; i < NOPS; ++i) sync("operation", kOps[i].name, ops[i], 0);
    sync("cruise_ship", "Cruise ship", cruise, iniMoney("cruise_ship", 15000000));
    sync("parking_lot", "Parking lot", lot, 1500000);
    for (int sl = 1; sl <= 3; ++sl) {
        Asset* cur = nullptr;
        for (int i = 0; i < g_nA; ++i) if (g_a[i].active && !strcmp(g_a[i].kind, "guard") && g_a[i].slot == sl) cur = &g_a[i];
        int t = guard[sl];
        if (t >= 0) {
            if (cur && !ieq(cur->name, kTiers[t].name)) { cur->active = 0; cur = nullptr; }
            if (!cur) {
                Asset* a = addA("guard", kTiers[t].name, "", iniMoney(kTiers[t].feeKey, kTiers[t].fee), 0);
                a->slot = sl; a->wage = iniMoney(kTiers[t].wageKey, kTiers[t].wage);
            }
        } else if (cur) cur->active = 0;
    }
    saveLedger();
}

static void parseSpots(const char* s, Bribe& b) {
    for (const char* q = s; (q = strchr(q, '(')) != nullptr && b.nSpots < 64; ++q) {
        char* e;
        double x = strtod(q + 1, &e);
        if (e == q + 1) continue;
        double y = strtod(e, &e);
        b.spots[b.nSpots][0] = x; b.spots[b.nSpots][1] = y; ++b.nSpots;
    }
}

static long long roadMs(double dist) {
    long long base = iniMoney("clear_road_time_base_seconds", 60), per = iniMoney("clear_road_time_metres_per_second", 10), most = iniMoney("clear_road_time_most_minutes", 10) * 60;
    if (per <= 0) per = 10;
    long long sec = base + (long long)dist / per;
    return (sec > most ? most : sec) * 1000;
}

static char g_pendingHouse[96];
static void handleLine(char* raw) {
    // strip colour codes
    char* w = raw;
    for (char* r = raw; *r; ++r) {
        if (*r == 0x1b) { while (*r && !((*r >= 'A' && *r <= 'Z') || (*r >= 'a' && *r <= 'z'))) ++r; if (!*r) break; continue; }
        if (*r != '\r') *w++ = *r;
    }
    *w = 0;
    if (!strchr(raw, ':')) return;
    if (has(raw, "test:") || has(raw, " test ") || has(raw, "probe")) return;
    // the line's own time: skip lines already handled (the time only grows)
    char ts[40] = "";
    if (raw[0] >= '0' && raw[0] <= '9' && raw[4] == '-' && raw[10] == 'T') { int k = 0; while (raw[k] && raw[k] != ' ' && k < 39) { ts[k] = raw[k]; ++k; } ts[k] = 0; }
    char c[8][160];
    memset(c, 0, sizeof c);
    const char* P = cfg.player;
    bool matched = true;
    if (ts[0] && g_lastTs[0] && strcmp(ts, g_lastTs) <= 0 && !has(raw, "mod state:")) return;

    if (glob(raw, "shop house: done: *: bought for $*, mod deed", c)) {
        // the homes PandaMart adds itself (v5+)
        buy(icontains(c[0], "garage") || icontains(c[0], "hangar") ? "garage" : "home", c[0], "", dollars(c[1]), "");
        g_pendingHouse[0] = 0;
    } else if (glob(raw, "shop house: done: *: bought for $*, * garages", c)) {
        const char* kind = icontains(c[0], "garage") || icontains(c[0], "storage") || icontains(c[0], "hangar") || icontains(c[0], "airfield") ? "garage" : "home";
        for (auto& g : kGarages) if (ieq(g.name, c[0])) kind = "garage";
        if (Asset* v = findA("vehicle", c[0], nullptr)) { cpy(v->kind, sizeof v->kind, kind); saveLedger(); }
        else { char ex[80]; long long gn = strtol(c[2], 0, 10); sfmt(ex, sizeof ex, gn ? "It comes with %lld garage spot%s." : "", gn, gn == 1 ? "" : "s"); buy(kind, c[0], "", dollars(c[1]), ex); }
        g_pendingHouse[0] = 0;
    } else if (glob(raw, "shop pay: *: $* taken; now the item", c)) {
        bool prop = placeByName(c[0]) && (strcmp(placeByName(c[0])->kind, "business") != 0);
        if (prop || icontains(c[0], "garage") || icontains(c[0], "hangar") || icontains(c[0], "airfield") || icontains(c[0], "lodge") || icontains(c[0], "loft") || icontains(c[0], "upstairs") || icontains(c[0], "house") || icontains(c[0], "condo") || icontains(c[0], "penthouse") || icontains(c[0], "apartment") || icontains(c[0], "motel") || icontains(c[0], "trailer"))
            cpy(g_pendingHouse, sizeof g_pendingHouse, c[0]); // waits for "shop house: done"
        else buy(icontains(c[0], "yacht") ? "yacht" : "vehicle", c[0], "", dollars(c[1]), "");
    } else if (glob(raw, "business: bought * for $*: cash", c)) {
        buy("business", c[0], "", dollars(c[1]), "");
    } else if (glob(raw, "business: collected $* from *: cash", c)) {
        long long v = dollars(c[0]);
        g_earned += v;
        if (Asset* a = findA("business", c[1], nullptr)) { a->collected += v; cpy(a->lastCol, sizeof a->lastCol, g_gameTime); }
        char t[300];
        sfmt(t, sizeof t, "%s collected %s in takings from %s, the business he owns", P, U(v), c[1]);
        journal("[takings] %s", t);
        saveLedger();
        if (g_live) { vnEvent("pandamart_takings", t, 2, 20); vnModEvent("PandaMart_TakingsCollected", c[1], (double)v, t); }
    } else if (glob(raw, "empire: * is now yours, for $*. Buy supplies next", c) || glob(raw, "empire: Bought * for $*. Buy supplies next", c)) {
        buy("operation", c[0], "", dollars(c[1]), "");
    } else if (glob(raw, "business: daily deposit $* of", c)) {
        g_earned += dollars(c[0]);
        journal("[takings] %s's businesses paid %s into his BuckMe account", P, U(dollars(c[0])));
        saveLedger();
    } else if (glob(raw, "empire: Bought * supplies for * for $*.", c)) {
        g_spent += dollars(c[2]);
        journal("[supplies] %s supplies for %s: %s", c[0], c[1], U(dollars(c[2])));
        saveLedger();
    } else if (glob(raw, "empire: Bought * for * for $*:", c)) {
        buy("upgrade", c[0], c[1], dollars(c[2]), "");
    } else if (glob(raw, "empire: Sold * for $*", c)) {
        long long v = dollars(c[1]);
        g_earned += v;
        char t[400];
        sfmt(t, sizeof t, "%s made a drug sale: sold %s for %s", P, c[0], U(v));
        journal("[sale] %s", t);
        saveLedger();
        if (g_live) { vnEvent("pandamart_drug_sale", t, 2, 15); vnModEvent("PandaMart_DrugSale", c[0], (double)v, t); }
    } else if (glob(raw, "packs: * bought for * for $* (cash", c)) {
        bool staff = ieq(c[0], "Housekeeper") || ieq(c[0], "Cook") || ieq(c[0], "Room service");
        buy(staff ? "staff" : "fixture", c[0], c[1], dollars(c[2]), "");
    } else if (glob(raw, "yacht: * bought for the * for $* (cash", c)) {
        bool crew = false;
        for (auto& r : kYachtRoles) if (ieq(r.role, c[0])) crew = true;
        buy(crew ? "crew" : "fixture", c[0], c[1], dollars(c[2]), "");
    } else if (glob(raw, "cruise: bought for $* (cash", c)) {
        buy("cruise_ship", "Cruise ship", "", dollars(c[0]), "She waits in open water south of Fisher Island, with a captain at the helm.");
    } else if (glob(raw, "cruise: * bought for $* (cash", c)) {
        buy(ieq(c[0], "Crew") ? "crew" : "fixture", c[0], CRUISE, dollars(c[1]), "");
    } else if (glob(raw, "upgrades: * bought for * for $* (cash", c)) {
        buy("upgrade", c[0], c[1], dollars(c[2]), "");
    } else if (glob(raw, "lot: the parking lot bought for $*:", c)) {
        buy("parking_lot", "Parking lot", "", dollars(c[0]), "It has 50 bays on the Vice Dock car park.");
    } else if (glob(raw, "lot: 50 bays added for $*:", c)) {
        g_spent += dollars(c[0]);
        if (Asset* a = findA("parking_lot", nullptr, nullptr)) a->paid += dollars(c[0]);
        journal("[purchase] %s added 50 bays to his parking lot for %s", P, U(dollars(c[0])));
        saveLedger();
    }
    // ---- guards
    else if (glob(raw, "guards: hired a * as guard * for $*", c)) {
        int t = tierByName(c[0]), sl = strtol(c[1], 0, 10);
        long long fee = dollars(c[2]);
        for (int i = 0; i < g_nA; ++i) if (g_a[i].active && !strcmp(g_a[i].kind, "guard") && g_a[i].slot == sl) g_a[i].active = 0;
        Asset* a = addA("guard", t >= 0 ? kTiers[t].name : c[0], "", fee, 1);
        a->slot = sl;
        a->wage = t >= 0 ? iniMoney(kTiers[t].wageKey, kTiers[t].wage) : 0;
        g_spent += fee;
        int n = guardCount();
        char txt[600];
        sfmt(txt, sizeof txt, "%s hired a %s from PandaMart as a bodyguard for %s plus %s a day; he now has %d hired guard%s. The guard is paid security, not one of his friends or crew.",
             P, c[0], U(fee), U(a->wage), n, n == 1 ? "" : "s");
        journal("[guard] %s", txt);
        saveLedger();
        if (g_live) {
            vnEvent("pandamart_guard_hired", txt, 3, 30);
            vnModEvent("PandaMart_GuardHired", a->name, (double)fee, txt);
            char tr[700];
            sfmt(tr, sizeof tr, "*%s just hired a %s on his phone through PandaMart (%s, plus %s a day) and the bodyguard is walking over now. That's paid protection with a %s, not a friend or a new member of the crew.*",
                 P, c[0], U(fee), U(a->wage), t >= 0 ? kTiers[t].weapon : "gun");
            companionHears(tr, true);
            if (sl >= 1 && sl <= 3) g_guardIntro[sl] = now();
        }
    } else if (glob(raw, "guards: guard * (*) dismissed", c) || glob(raw, "guards: guard * (*) died", c) || glob(raw, "guards: wages short: guard * (*) leaves", c)) {
        const char* why = has(raw, "dismissed") ? "dismissed" : has(raw, "died") ? "killed" : "gone (he quit over unpaid wages)";
        int sl = strtol(c[0], 0, 10);
        for (int i = 0; i < g_nA; ++i) if (g_a[i].active && !strcmp(g_a[i].kind, "guard") && g_a[i].slot == sl) g_a[i].active = 0;
        int n = guardCount();
        char txt[400];
        sfmt(txt, sizeof txt, "%s's hired bodyguard (the %s) was %s; %d hired guard%s left.", P, c[1], why, n, n == 1 ? "" : "s");
        journal("[guard] %s", txt);
        saveLedger();
        if (g_live) {
            vnEvent("pandamart_guard_lost", txt, 3, 20);
            vnModEvent("PandaMart_GuardLost", c[1], sl, txt);
            if (!has(raw, "dismissed")) { char tr[500]; sfmt(tr, sizeof tr, "*%s*", txt); companionHears(tr, false); }
        }
    } else if (glob(raw, "guards: wages of $* for * day(s) paid", c)) {
        g_spent += dollars(c[0]);
        journal("[wages] %s in bodyguard wages for %s day(s)", U(dollars(c[0])), c[1]);
        saveLedger();
    } else if (glob(raw, "guards: the player is in *: the guards wait there", c)) {
        cpy(g_guardsWait, sizeof g_guardsWait, c[0]);
    }
    // ---- bribes
    else if (glob(raw, "bribes: paid $* to clear the road (* m to the marker)", c)) {
        memset(&g_road, 0, sizeof g_road);
        g_road.paid = dollars(c[0]);
        g_road.dist = strtod(c[1], 0);
        g_road.start = now();
        g_road.until = now() + roadMs(g_road.dist);
        if (g_live) {
            Str o;
            if (http("POST", "/decorators/get_street/call", "{\"args\":[\"player\"]}", &o) == 200) { J j; jparse(o.c(), &j, 0); cpy(g_road.street, sizeof g_road.street, jS(&j, "value")); jfree(&j); }
            o.release();
        }
        char t[600];
        sfmt(t, sizeof t, "%s paid the police %s through PandaMart to clear the road%s%s to his marker (%.0f m): police cars and officers are holding the cross streets and keeping traffic off until he arrives.",
             P, U(g_road.paid), g_road.street[0] ? " from " : "", g_road.street, g_road.dist);
        bribe(g_road, "road", t);
    } else if (glob(raw, "bribes: paid $* to clear * stars", c)) {
        memset(&g_wantedB, 0, sizeof g_wantedB);
        g_wantedB.paid = dollars(c[0]);
        g_wantedB.stars = strtol(c[1], 0, 10);
        g_wantedB.start = now();
        g_wantedB.until = now() + 10 * 60000;
        char t[400];
        sfmt(t, sizeof t, "%s paid the police %s through PandaMart to wipe his %d-star wanted level.", P, U(g_wantedB.paid), g_wantedB.stars);
        bribe(g_wantedB, "wanted", t);
    } else if (glob(raw, "bribes: paid $* for the look-away", c)) {
        memset(&g_look, 0, sizeof g_look);
        g_look.paid = dollars(c[0]);
        long long mins = iniMoney("look_away_minutes", 5);
        g_look.start = now();
        g_look.until = now() + (uint64_t)mins * 60000;
        char t[400];
        sfmt(t, sizeof t, "%s paid the police %s through PandaMart to look the other way for %lld minutes.", P, U(g_look.paid), mins);
        bribe(g_look, "look", t);
    } else if (glob(raw, "bribes: * side roads to close: *", c)) {
        if (g_road.on) parseSpots(c[1], g_road);
    } else if (glob(raw, "bribes: the road to (* *) kept clear for up to * s", c)) {
        if (g_road.on) g_road.until = g_road.start + (uint64_t)strtol(c[2], 0, 10) * 1000;
    } else if (glob(raw, "across the side road at (* *)", c)) {
        if (g_road.on && g_road.nSpots < 64) { g_road.spots[g_road.nSpots][0] = strtod(c[0], 0); g_road.spots[g_road.nSpots][1] = strtod(c[1], 0); ++g_road.nSpots; }
    } else if (glob(raw, "bribes: the road open again (*)", c)) {
        bool was = g_road.on;
        g_road.on = false;
        journal("[bribe] the road is open again (%s)", c[0]);
        if (g_live && was) { char t[200]; sfmt(t, sizeof t, "The police road closure %s paid for is over; the cross streets are open again.", P); vnEvent("pandamart_road_open", t, 2, 5); vnModEvent("PandaMart_RoadOpen", c[0], 0, t); }
    } else if (has(raw, "bribes: the look-away ended") || has(raw, "bribes: a load ends the look-away")) {
        g_look.on = false;
    } else if (glob(raw, "bribes: the police look away for * min", c)) {
        if (g_look.on) g_look.until = g_look.start + (uint64_t)strtol(c[0], 0, 10) * 60000;
    }
    // ---- places
    else if (glob(raw, "stash: main home * (", c)) {
        cpy(g_mainHome, sizeof g_mainHome, c[0]);
        journal("[home] %s made %s his main home", P, c[0]);
        saveLedger();
    } else if (glob(raw, "rooms: * made private", c) || glob(raw, "rooms: * open again", c)) {
        bool priv = has(raw, "made private");
        for (int i = 0; i < NBIZ; ++i) if (ieq(kBusinesses[i].name, c[0])) g_private[i] = priv;
        if (g_live) {
            char t[300];
            sfmt(t, sizeof t, priv ? "%s, the owner, closed %s to the public: other customers are kept out while he is inside." : "%s opened %s to the public again.", P, c[0]);
            vnEvent("pandamart_business_privacy", t, 3, 15);
        }
    } else if (glob(raw, "shop entry: * entered after", c)) {
        cpy(g_inside, sizeof g_inside, c[0]);
        if (g_live) {
            char t[300];
            if (ownsName(c[0])) sfmt(t, sizeof t, "%s went inside his own place, %s.", P, c[0]);
            else sfmt(t, sizeof t, "%s went inside %s.", P, c[0]);
            vnEvent("pandamart_entered", t, 1, 10);
        }
    } else if (glob(raw, "shop entry: left * after", c) || glob(raw, "shop entry: the player left * another way", c)) {
        g_inside[0] = 0;
        g_guardsWait[0] = 0;
    } else if (glob(raw, "the player put on the top deck at (* *", c)) {
        g_shipAboard = g_shipKnown = true;
        g_shipX = strtod(c[0], 0); g_shipY = strtod(c[1], 0);
        if (g_live) { char t[200]; sfmt(t, sizeof t, "%s went aboard his own cruise ship.", P); vnEvent("pandamart_aboard", t, 1, 10); }
    } else if (has(raw, "cruise: the player put ashore") || has(raw, "cruise: the player left the ship")) {
        g_shipAboard = g_helm = false;
        if (glob(raw, "the ship waits at (* *)", c)) { g_shipX = strtod(c[0], 0); g_shipY = strtod(c[1], 0); g_shipKnown = true; }
    } else if (glob(raw, "cruise: the captain sails to * by ", c)) {
        cpy(g_shipCourse, sizeof g_shipCourse, c[0]);
        journal("[cruise] the captain sails to %s", c[0]);
        if (g_live) { char t[200]; sfmt(t, sizeof t, "%s ordered his cruise ship's captain to sail to %s.", P, c[0]); vnEvent("pandamart_ship_course", t, 2, 20); }
    } else if (glob(raw, "cruise: the captain at (* *", c)) {
        g_shipX = strtod(c[0], 0); g_shipY = strtod(c[1], 0); g_shipKnown = true;
    } else if (has(raw, "cruise: the player at the helm")) {
        g_helm = true;
    } else if (has(raw, "cruise: the player left the helm")) {
        g_helm = false;
    } else if (glob(raw, "yacht: the player put aboard the * at (* *", c) || glob(raw, "yacht: his * delivered at sea at (* *)", c)) {
        for (int i = 0; i < 2; ++i) if (ieq(kYachts[i], c[0])) { g_yX[i] = strtod(c[1], 0); g_yY[i] = strtod(c[2], 0); g_yKnown[i] = true; }
        if (has(raw, "put aboard")) cpy(g_yachtAboard, sizeof g_yachtAboard, c[0]);
    }
    // ---- the save's state
    else if (glob(raw, "mod state: applied; the owners hold * the lines taken: *", c)) {
        // the capture is clipped at 160: take the rest of the line itself
        const char* r = strstr(raw, "the lines taken: ");
        char* copy = (char*)malloc(strlen(r) + 1);
        memcpy(copy, r + 17, strlen(r + 17) + 1);
        stateLines(copy);
        free(copy);
    } else if (has(raw, "mod state: no save was read whole") || (has(raw, "mod state:") && has(raw, "has no state file"))) {
        char none[2] = "";
        stateLines(none);
    } else matched = false;

    if (matched && ts[0] && strcmp(ts, g_lastTs) > 0) { cpy(g_lastTs, sizeof g_lastTs, ts); saveLedger(); }
}

static char* strrchr_(char* d) {
    char* r = nullptr;
    for (char* q = d; *q; ++q) if (*q == '\\' || *q == '/') r = q;
    return r;
}

// ================================================================ the log file
struct Tail { char path[700]; long long off; bool known; Str part; };
static Tail g_tails[2];
static int g_nTails;

static bool addTail(const char* p) {
    if (g_nTails >= 2 || !exists(p)) return false;
    for (int i = 0; i < g_nTails; ++i) if (ieq(g_tails[i].path, p)) return false;
    cpy(g_tails[g_nTails].path, 700, p);
    g_tails[g_nTails].off = 0;
    g_tails[g_nTails].known = false;
    ++g_nTails;
    return true;
}
// findLogs: PandaMart v5 (phonemod DLL) writes phonemod.log in VODKA's data folder (%LOCALAPPDATA%\larp\data, or a
// portable data folder beside vodka.exe) or beside the DLL in mods; the older PandaMart builds wrote logs\play.log.
static void findLogs() {
    g_nTails = 0;
    if (cfg.pmLog[0] && addTail(cfg.pmLog)) return;
    char p[700], env[400];
    if (GetEnvironmentVariableA("PHONEMOD_LOG", env, sizeof env) && addTail(env)) return;
    if (GetEnvironmentVariableA("LARP_DATA_DIR", env, sizeof env)) { sfmt(p, sizeof p, "%s" PS "phonemod.log", env); if (addTail(p)) return; }
    char d[600];
    cpy(d, sizeof d, g_dir);
    for (int up = 0; up < 5; ++up) {
        char* s = strrchr_(d);
        if (!s) break;
        *s = 0;
        const char* names[] = {"data" PS "phonemod.log", "mods" PS "phonemod.log", "phonemod.log", "logs" PS "play.log.err", "logs" PS "play.log"};
        for (auto n : names) { sfmt(p, sizeof p, "%s" PS "%s", d, n); if (addTail(p)) break; }
        if (!g_pmDir[0]) {
            sfmt(p, sizeof p, "%s" PS "mods" PS "pandamart.ini", d);
            if (exists(p)) { sfmt(g_pmDir, sizeof g_pmDir, "%s" PS "mods", d); loadPandaIni(g_pmDir); }
            else { sfmt(p, sizeof p, "%s" PS "pandamart.ini", d); if (exists(p)) { cpy(g_pmDir, sizeof g_pmDir, d); loadPandaIni(d); } }
        }
        if (g_nTails) return;
    }
    if (GetEnvironmentVariableA("LOCALAPPDATA", env, sizeof env)) {
        sfmt(p, sizeof p, "%s" PS "larp" PS "data" PS "phonemod.log", env);
        addTail(p);
    }
}

static void readTail(Tail& t) {
    FILE* f = fopen(t.path, "rb");
    if (!f) return;
    _fseeki64(f, 0, 2);
    long long size = _ftelli64(f);
    if (size < t.off) { t.off = 0; t.part.clear(); } // the game started over
    if (size == t.off) { fclose(f); t.known = true; return; }
    _fseeki64(f, t.off, 0);
    long long want = size - t.off;
    if (want > (16 << 20)) want = 16 << 20;
    char* b = (char*)malloc((size_t)want + 1);
    size_t r = fread(b, 1, (size_t)want, f);
    fclose(f);
    t.off += (long long)r;
    t.part.add(b, r);
    free(b);
    g_live = t.known; // lines from the first read were written before the plugin started: no reactions for them
    char* s = t.part.p;
    char* last = s;
    for (char* e; s && (e = strchr(s, '\n')) != nullptr; s = e + 1) {
        *e = 0;
        handleLine(s);
        last = e + 1;
    }
    // keep the unfinished line
    Str rest;
    rest.add(last ? last : "");
    t.part.release();
    t.part = rest;
    t.known = true;
    g_live = true;
}

// ================================================================ what each person knows
static const char* ROLE_GUARD = "[PANDAMART] hired bodyguard on the player's payroll";
static const char* ROLE_PAIDCOP = "[PANDAMART] police officer bound by the player's paid bribe";
static const char* ROLE_CLOSURE = "[PANDAMART] holding a cross street the player paid to have closed";
static const char* ROLE_WORKER = "[PANDAMART] works for the player (he owns the place)";

static void companionLine(Str& o) {
    const char* order[] = {"home", "business", "operation", "cruise_ship", "yacht", "garage", "parking_lot", "vehicle"};
    const char* label[] = {"homes", "businesses", "drug operations (keep it quiet)", "cruise ship", "yachts", "garages", "parking lot", "vehicles bought"};
    Str items;
    for (int k = 0; k < 8; ++k) {
        if (k == 2 && !cfg.empire) continue;
        int cnt = 0;
        for (int i = g_nA - 1; i >= 0 && cnt < 6; --i) {
            Asset& a = g_a[i];
            if (!a.active || strcmp(a.kind, order[k])) continue;
            items.add(cnt ? ", " : (items.n ? "; " : ""));
            if (!cnt) { items.add(label[k]); items.add(": "); }
            const Place* p = placeByName(a.name);
            if (k == 0) items.f("%s%s", a.name, ieq(a.name, g_mainHome) ? " (his main home)" : "");
            else if (k == 1 && p) items.f("%s, a %s", a.name, p->sub);
            else if (k == 3) items.add("a private cruise ship with its own captain");
            else items.add(a.name);
            ++cnt;
        }
    }
    if (!items.n) { items.release(); return; }
    o.f("[WHAT HE OWNS] %s owns ", cfg.player);
    o.add(items.c());
    o.add(". (What he paid for any of it, you only know if you remember it.)");
    items.release();
}

static void guardsLine(Str& o) {
    int n = 0;
    Str parts;
    for (int i = 0; i < g_nA; ++i) {
        Asset& a = g_a[i];
        if (!a.active || strcmp(a.kind, "guard")) continue;
        int t = tierByName(a.name);
        parts.f("%sa %s with a %s", n ? ", " : "", t >= 0 ? kTiers[t].one : a.name, t >= 0 ? kTiers[t].weapon : "gun");
        ++n;
    }
    if (!n) { parts.release(); return; }
    o.f("[HIRED PROTECTION] %s has %d PandaMart bodyguard%s on his payroll: %s. They are paid security in suits, not his friends and not part of his crew: "
        "they follow him, ride in his car, keep their guns holstered, only fight when someone attacks him, and wait outside his homes, his yacht and his ship. "
        "You are not one of them: you're with him because you chose to be, not for a wage. Don't confuse yourself with them and don't take orders from them.",
        cfg.player, n, n == 1 ? "" : "s", parts.c());
    if (g_guardsWait[0]) o.f(" Right now they're waiting outside (he is in %s).", g_guardsWait);
    parts.release();
}

static void bribeLine(Str& o, bool police) {
    expireBribes();
    char left[48];
    if (g_road.on) {
        leftText(left, sizeof left, g_road.until);
        if (police) o.f("[PAID ROAD CLOSURE] %s paid the department %s to clear the road to his marker (about %.1f km): units are holding the cross streets and traffic is kept off until he arrives. That road is his until then; he paid for it. Leave him alone and let him through (ends in %s). ", cfg.player, U(g_road.paid), g_road.dist / 1000, left);
        else o.f("[ROAD CLEARED] %s paid off the cops to clear the road to his marker: police cars and officers are holding the cross streets and keeping traffic off until you get there (%s left). The cops won't bother him on the way. ", cfg.player, left);
    }
    if (g_look.on) {
        leftText(left, sizeof left, g_look.until);
        if (police) o.f("[PAID TO LOOK AWAY] %s paid the department %s for the police to look the other way: until it runs out (%s) you ignore him completely, no stops, no chases, no reports, whatever he does. ", cfg.player, U(g_look.paid), left);
        else o.f("[COPS PAID OFF] %s paid off the cops to look the other way; they'll ignore him for %s. ", cfg.player, left);
    }
    if (g_wantedB.on) {
        if (police) o.f("[CHASE CALLED OFF] %s paid %s to have his %d-star wanted level wiped. The pursuit was called off from above: officially there's nothing on him, so you leave him be.", cfg.player, U(g_wantedB.paid), g_wantedB.stars);
        else o.f("[HEAT BOUGHT OFF] %s paid to make a %d-star wanted level go away; the police called it off.", cfg.player, g_wantedB.stars);
    }
}

static void whereLine(Str& o) {
    if (g_inside[0]) {
        if (Asset* a = ownsName(g_inside)) { (void)a; o.f("[HIS PLACE] You are inside %s's own place, %s. He owns it.", cfg.player, g_inside); }
    } else if (g_shipAboard) {
        if (Asset* a = findA("cruise_ship", nullptr, nullptr)) { (void)a; o.f("[HIS SHIP] You are aboard %s's own cruise ship. He owns her and the captain works for him.", cfg.player); }
    } else if (g_yachtAboard[0]) {
        if (Asset* a = ownsName(g_yachtAboard)) { (void)a; o.f("[HIS YACHT] You're on %s's own %s.", cfg.player, g_yachtAboard); }
    }
}

// contextFor: the person's lines (each becomes one package); returns how many.
static int contextFor(const Person& p, Str out[], int max) {
    int n = 0;
    auto next = [&]() -> Str& { out[n].clear(); return out[n]; };
    auto keep = [&]() { if (out[n].n && n < max - 1) ++n; };
    const char* P = cfg.player;
    if (!strcmp(p.role, "companion")) {
        companionLine(next()); keep();
        guardsLine(next()); keep();
        bribeLine(next(), false); keep();
        whereLine(next()); keep();
    } else if (!strcmp(p.role, "guard")) {
        next().add(ROLE_GUARD); keep();
        int t = tierByName(p.detail);
        Asset* me = nullptr;
        Str others;
        for (int i = 0; i < g_nA; ++i) if (g_a[i].active && !strcmp(g_a[i].kind, "guard")) {
            if (g_a[i].slot == p.slot) me = &g_a[i];
            else { int ot = tierByName(g_a[i].name); others.f("%sa %s", others.n ? ", " : "", ot >= 0 ? kTiers[ot].one : g_a[i].name); }
        }
        Str& s = next();
        s.f("[HIRED BODYGUARD] You are a %s, a professional bodyguard %s hired through PandaMart for %s plus %s a day, paid at midnight. %s is your client and pays your wage; you don't know him personally and you're not his friend or part of his crew: it's a job. "
            "You stay with him, ride in his car, keep your %s holstered and only fight when someone attacks him; you never start a fight and never bring the police down on him. You wait outside his homes, his yacht and his ship. ",
            t >= 0 ? kTiers[t].one : p.detail, P, paidText(me), U(me ? me->wage : 0), P, t >= 0 ? kTiers[t].weapon : "gun");
        if (others.n) s.f("The rest of the detail: %s. ", others.c());
        Str comp;
        for (int i = 0; i < g_nPpl; ++i) if (!strcmp(g_ppl[i].role, "companion")) comp.f("%s%s", comp.n ? ", " : "", g_ppl[i].name);
        if (comp.n) s.f("The people with him who aren't security (%s) are his own companions, friends he chose, not colleagues of yours: protect them too, but you take orders only from %s.", comp.c(), P);
        comp.release(); others.release();
        keep();
        bribeLine(next(), false); keep();
    } else if (!strcmp(p.role, "employee")) {
        next().add(ROLE_WORKER); keep();
        Asset* a = findA("business", p.detail, nullptr);
        const Place* b = placeByName(p.detail);
        if (a && b) {
            Str& s = next();
            s.f("[YOUR BOSS OWNS THIS PLACE] You work at %s, a %s. %s owns it", p.detail, b->sub, P);
            if (a->gt[0]) s.f(" (since %s)", a->gt);
            s.add(": he's the owner and your boss, so treat him like the owner, not a customer. He comes by to collect the takings.");
            Str ups;
            for (int i = 0; i < g_nA; ++i) if (g_a[i].active && !strcmp(g_a[i].kind, "upgrade") && ieq(g_a[i].place, p.detail)) ups.f("%s%s", ups.n ? ", " : "", g_a[i].name);
            if (ups.n) s.f(" He has paid for upgrades here: %s.", ups.c());
            ups.release();
            if (a->lastCol[0]) s.f(" He last came by to collect the takings on %s.", a->lastCol);
            for (int i = 0; i < NBIZ; ++i) if (g_private[i] && ieq(kBusinesses[i].name, p.detail)) s.add(" He has had the place closed to the public while he's inside: no other customers.");
            keep();
        }
    } else if (!strcmp(p.role, "patron")) {
        Asset* a = findA("business", p.detail, nullptr);
        const Place* b = placeByName(p.detail);
        if (a && b) { next().f("[LOCAL KNOWLEDGE] This %s, %s, belongs to %s. People who come here know he's the owner.", b->sub, p.detail, P); keep(); }
    } else if (!strcmp(p.role, "neighbour")) {
        if (Asset* a = findA("home", p.detail, nullptr)) { (void)a; next().f("[NEIGHBOURHOOD] %s owns %s, right here; you've seen him come and go.", P, p.detail); keep(); }
    } else if (!strcmp(p.role, "staff") && p.post) {
        next().add(ROLE_WORKER); keep();
        Asset* h = findA("home", p.post->home, nullptr);
        Str& s = next();
        s.f("[YOUR EMPLOYER] You are %s's %s at %s; he hired you.", P, p.post->who, p.post->home);
        if (h) s.f(" He owns this home%s.", ieq(g_mainHome, p.post->home) ? " and it's his main home" : "");
        s.add(" He's your employer: you're here whenever he's home and you serve him meals. Be professional with him and his guests.");
        keep();
    } else if (!strcmp(p.role, "captain")) {
        next().add(ROLE_WORKER); keep();
        Asset* ship = findA("cruise_ship", nullptr, nullptr);
        Asset* crew = findA("crew", "Crew", CRUISE);
        Str& s = next();
        (void)ship;
        s.f("[YOUR SHIP AND YOUR EMPLOYER] You are the captain of %s's private cruise ship. He owns her outright. He is the owner and your employer; you sail where he tells you "
            "(south of Fisher Island, the open sea, east of Fisher Island, off Dalton Island, off the Keys or Port Vice City harbour) and you treat him as the owner, never as a passenger.", P);
        if (crew) s.add(" He also hired a crew: a bartender, a steward, a receptionist and a housekeeper.");
        for (int i = 0; i < g_nA; ++i) if (g_a[i].active && !strcmp(g_a[i].kind, "fixture") && ieq(g_a[i].place, CRUISE)) s.f(" Aboard he has added the %s.", g_a[i].name);
        if (g_helm) s.add(" Right now he has taken the helm himself.");
        else if (g_shipCourse[0]) s.f(" Your last orders from him: sail to %s.", g_shipCourse);
        if (g_shipAboard) s.add(" He is aboard now.");
        keep();
    } else if (!strcmp(p.role, "ship_crew")) {
        next().add(ROLE_WORKER); keep();
        Asset* ship = findA("cruise_ship", nullptr, nullptr);
        Asset* crew = findA("crew", "Crew", CRUISE);
        (void)ship; (void)crew;
        next().f("[YOUR EMPLOYER] You are the %s on %s's private cruise ship; he owns the ship and hired the crew. He's your employer: treat him as the owner, not a passenger.",
                 p.post ? p.post->who : "crew member", P);
        keep();
    } else if (!strcmp(p.role, "yacht_crew")) {
        next().add(ROLE_WORKER); keep();
        char yacht[64], role[32];
        cpy(yacht, sizeof yacht, p.detail);
        char* bar = strchr(yacht, '|');
        cpy(role, sizeof role, bar ? bar + 1 : "crew");
        if (bar) *bar = 0;
        next().f("[YOUR EMPLOYER] You are the %s on %s's %s. He owns the yacht and hired you: he's the owner and your employer.", role, P, yacht);
        keep();
    } else if (!strcmp(p.role, "closure_cop")) {
        next().add(ROLE_PAIDCOP); keep();
        next().add(ROLE_CLOSURE); keep();
        char left[48];
        leftText(left, sizeof left, g_road.until);
        next().f("[PAID ROAD CLOSURE: YOUR POST] %s paid the department %s (through PandaMart) to have this route shut for him. Police cars and officers are holding every cross street so the road %s%s to his marker (about %.1f km) stays empty until he gets there. "
                 "You and your car are blocking one of those cross streets. Until he arrives that road is his: he paid for the privilege. Don't stop him, chase him, ticket him or report him; wave him through and keep civilians and traffic off the road. It ends when he reaches his marker or in %s.",
                 P, U(g_road.paid), g_road.street[0] ? "from " : "", g_road.street, g_road.dist / 1000, left);
        keep();
    } else if (!strcmp(p.role, "paid_cop")) {
        next().add(ROLE_PAIDCOP); keep();
        bribeLine(next(), true); keep();
    }
    return n;
}

static bool roleMemory(const Person& p, char* out, size_t cap) {
    const char* P = cfg.player;
    if (!strcmp(p.role, "guard")) {
        for (int i = 0; i < g_nA; ++i) if (g_a[i].active && !strcmp(g_a[i].kind, "guard") && g_a[i].slot == p.slot) {
            int t = tierByName(g_a[i].name);
            sfmt(out, cap, "%s hired me through PandaMart as his %s for %s plus %s a day. He's my client; I'm his paid bodyguard.", P, t >= 0 ? kTiers[t].one : g_a[i].name, paidText(&g_a[i]), U(g_a[i].wage));
            return true;
        }
    } else if (!strcmp(p.role, "employee")) {
        if (Asset* a = findA("business", p.detail, nullptr)) { (void)a; sfmt(out, cap, "%s owns %s, where I work. He's my boss now.", P, p.detail); return true; }
    } else if (!strcmp(p.role, "staff") && p.post) {
        sfmt(out, cap, "I work for %s as the %s at his %s; he hired me through PandaMart.", P, p.post->who, p.post->home); return true;
    } else if (!strcmp(p.role, "captain")) {
        if (Asset* a = findA("cruise_ship", nullptr, nullptr)) { (void)a; sfmt(out, cap, "%s owns the cruise ship I captain; he's the owner and my employer.", P); return true; }
    } else if (!strcmp(p.role, "ship_crew")) {
        sfmt(out, cap, "%s owns the cruise ship I crew and he hired me; he's the owner, not a passenger.", P); return true;
    } else if (!strcmp(p.role, "yacht_crew")) {
        sfmt(out, cap, "I'm crew on %s's yacht; he hired me and he owns the boat.", P); return true;
    } else if (!strcmp(p.role, "closure_cop") && g_road.on) {
        sfmt(out, cap, "We held the cross streets for %s: he paid the department %s to have the road to his destination cleared until he got there.", P, U(g_road.paid)); return true;
    }
    return false;
}

// ================================================================ packages: what's applied now
struct Applied { char id[48]; char* names[8]; int n; uint64_t at; bool seen; };
static Applied g_ap[200];
static int g_nAp;
static char* g_memo[800];
static int g_nMemo;

static Applied* appliedFor(const char* id, bool make) {
    for (int i = 0; i < g_nAp; ++i) if (!strcmp(g_ap[i].id, id)) return &g_ap[i];
    if (!make || g_nAp >= 200) return nullptr;
    Applied* a = &g_ap[g_nAp++];
    memset(a, 0, sizeof *a);
    cpy(a->id, sizeof a->id, id);
    return a;
}
static void dropApplied(int i) {
    for (int k = 0; k < g_ap[i].n; ++k) { vnPackage(g_ap[i].id, g_ap[i].names[k], false); free(g_ap[i].names[k]); }
    g_ap[i] = g_ap[--g_nAp];
}
static char* dup(const char* s) { size_t n = strlen(s); char* d = (char*)malloc(n + 1); memcpy(d, s, n + 1); return d; }

// ================================================================ the scan: who is who
static double d2(double ax, double ay, double bx, double by) {
    double dx = ax - bx, dy = ay - by, v = dx * dx + dy * dy, r = v > 1 ? v / 2 : 1;
    for (int i = 0; i < 30; ++i) r = (r + v / r) / 2;
    return v <= 0 ? 0 : r;
}
static bool isGuardModel(const char* m, int tier) {
    for (int k = 0; k < 3; ++k) if (ieq(kTiers[tier].models[k], m)) return true;
    return false;
}

static void scan() {
    Str st, ac;
    if (http("GET", "/game/state", nullptr, &st) != 200) { st.release(); return; }
    if (http("GET", "/actors", nullptr, &ac) != 200) { st.release(); ac.release(); return; }
    J js, ja;
    jparse(st.c(), &js, 0);
    jparse(ac.c(), &ja, 0);
    J* pl = jget(&js, "player");
    if (pl && *jS(pl, "name")) cpy(cfg.player, sizeof cfg.player, jS(pl, "name"));
    J* sn = jget(&js, "snapshot");
    if (J* ck = jget(sn, "clock")) {
        static const char* mon[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
        int m = (int)jN(ck, "mon", 0);
        if (m < 0 || m > 11) m = 11;
        sfmt(g_gameTime, sizeof g_gameTime, "%s %d, %02d:%02d", mon[m], (int)jN(ck, "day", 1), (int)jN(ck, "h", 0), (int)jN(ck, "m", 0));
    }
    J* peds = jget(sn, "peds");
    expireBribes();

    g_nPpl = 0;
    for (int i = 0; i < ja.n && g_nPpl < 160; ++i) {
        J* a = &ja.kids[i];
        const char* id = jS(a, "UUID");
        if (!*id || !strcmp(id, "player") || jB(a, "isDead")) continue;
        Person& p = g_ppl[g_nPpl];
        memset(&p, 0, sizeof p);
        cpy(p.id, sizeof p.id, id);
        cpy(p.name, sizeof p.name, jS(a, "name"));
        cpy(p.model, sizeof p.model, jS(a, "modelName"));
        p.d = jN(a, "distance", 999);
        for (int k = 0; peds && k < peds->n; ++k) if (!strcmp(jS(&peds->kids[k], "id"), id)) { p.x = jN(&peds->kids[k], "x", 0); p.y = jN(&peds->kids[k], "y", 0); }
        if (jB(a, "isFollower") || jB(a, "isBodyguard")) cpy(p.role, sizeof p.role, "companion");
        else if (jB(a, "isPolice")) cpy(p.role, sizeof p.role, "?police");
        else {
            // remember whether they look like they work here (for a business)
            const char* g = jS(a, "group");
            const char* occ = jS(a, "occupation");
            bool work = jB(a, "atWork") || icontains(g, "SERVICE") || icontains(g, "BOUNCER") || icontains(g, "SECURITY") ||
                        icontains(occ, "bartend") || icontains(occ, "barista") || icontains(occ, "dancer") || icontains(occ, "stripper") || icontains(occ, "waiter") ||
                        icontains(occ, "waitress") || icontains(occ, "bouncer") || icontains(occ, "mechanic") || icontains(occ, "cashier") || icontains(occ, "dj") ||
                        icontains(occ, "car wash") || icontains(p.model, "stripper") || icontains(p.model, "bartend") || icontains(p.model, "staff");
            cpy(p.role, sizeof p.role, work ? "?work" : "?");
        }
        ++g_nPpl;
    }
    // sort by distance (insertion)
    for (int i = 1; i < g_nPpl; ++i) { Person t = g_ppl[i]; int k = i - 1; while (k >= 0 && g_ppl[k].d > t.d) { g_ppl[k + 1] = g_ppl[k]; --k; } g_ppl[k + 1] = t; }
    auto open = [](Person& p) { return p.role[0] == '?'; };
    auto set = [](Person& p, const char* r, const char* det) { cpy(p.role, sizeof p.role, r); cpy(p.detail, sizeof p.detail, det ? det : ""); };

    // hired guards: the nearest people in a hired tier's suit, one per guard
    for (int i = 0; i < g_nA; ++i) {
        Asset& g = g_a[i];
        if (!g.active || strcmp(g.kind, "guard")) continue;
        int t = tierByName(g.name);
        if (t < 0) continue;
        for (int k = 0; k < g_nPpl; ++k) {
            Person& p = g_ppl[k];
            if (p.d > 80) break;
            if (open(p) && strcmp(p.role, "?police") && isGuardModel(p.model, t)) { set(p, "guard", g.name); p.slot = g.slot; break; }
        }
    }
    // the captain
    if (findA("cruise_ship", nullptr, nullptr))
        for (int k = 0; k < g_nPpl; ++k)
            if (open(g_ppl[k]) && ieq(g_ppl[k].model, kCaptainModel) && (g_shipAboard || (g_shipKnown && d2(g_ppl[k].x, g_ppl[k].y, g_shipX, g_shipY) < 250))) { set(g_ppl[k], "captain", CRUISE); break; }
    // staff at their posts
    for (auto& po : kPosts) {
        bool owned = !strcmp(po.home, CRUISE) ? findA("crew", "Crew", CRUISE) != nullptr : findA("staff", nullptr, po.home) != nullptr;
        if (!owned) continue;
        for (int k = 0; k < g_nPpl; ++k)
            if (open(g_ppl[k]) && ieq(g_ppl[k].model, po.model) && d2(g_ppl[k].x, g_ppl[k].y, po.x, po.y) <= 12) {
                set(g_ppl[k], !strcmp(po.home, CRUISE) ? "ship_crew" : "staff", po.home);
                g_ppl[k].post = &po;
                break;
            }
    }
    // yacht crew
    for (int y = 0; y < 2; ++y) {
        if (!g_yKnown[y]) continue;
        for (auto& r : kYachtRoles) {
            if (!findA("crew", r.role, kYachts[y])) continue;
            for (int k = 0; k < g_nPpl; ++k)
                if (open(g_ppl[k]) && ieq(g_ppl[k].model, r.model) && d2(g_ppl[k].x, g_ppl[k].y, g_yX[y], g_yY[y]) < 60) {
                    char det[100]; sfmt(det, sizeof det, "%s|%s", kYachts[y], r.role);
                    set(g_ppl[k], "yacht_crew", det);
                    break;
                }
        }
    }
    // police
    for (int k = 0; k < g_nPpl; ++k) {
        Person& p = g_ppl[k];
        if (strcmp(p.role, "?police")) continue;
        bool closure = false;
        if (g_road.on) for (int s = 0; s < g_road.nSpots; ++s) if (d2(p.x, p.y, g_road.spots[s][0], g_road.spots[s][1]) <= 40) closure = true;
        if (closure) set(p, "closure_cop", "");
        else if ((g_road.on || g_look.on || g_wantedB.on) && p.d <= 250) set(p, "paid_cop", "");
        else set(p, "", "");
    }
    // his businesses: staff and customers
    for (auto& b : kBusinesses) {
        if (!findA("business", b.name, nullptr)) continue;
        for (int k = 0; k < g_nPpl; ++k) {
            Person& p = g_ppl[k];
            if (!open(p) || d2(p.x, p.y, b.x, b.y) > 45) continue;
            if (!strcmp(p.role, "?work")) set(p, "employee", b.name);
            else if (cfg.customers) set(p, "patron", b.name);
        }
    }
    // neighbours
    if (cfg.neighbours)
        for (auto& h : kHomes) {
            if (!findA("home", h.name, nullptr)) continue;
            for (int k = 0; k < g_nPpl; ++k) if (open(g_ppl[k]) && d2(g_ppl[k].x, g_ppl[k].y, h.x, h.y) <= 30) set(g_ppl[k], "neighbour", h.name);
        }
    g_nearestCompanion[0] = 0;
    for (int k = 0; k < g_nPpl; ++k) {
        if (open(g_ppl[k])) g_ppl[k].role[0] = 0;
        if (!g_nearestCompanion[0] && !strcmp(g_ppl[k].role, "companion") && g_ppl[k].d < 30) cpy(g_nearestCompanion, sizeof g_nearestCompanion, g_ppl[k].id);
    }

    // packages: add what's new, remove what's stale, refresh every minute (they expire after 2)
    for (int i = 0; i < g_nAp; ++i) g_ap[i].seen = false;
    Str lines[8];
    for (int k = 0; k < g_nPpl; ++k) {
        Person& p = g_ppl[k];
        if (!p.role[0]) continue;
        int n = contextFor(p, lines, 8);
        if (!n) continue;
        Applied* a = appliedFor(p.id, true);
        if (!a) continue;
        a->seen = true;
        bool refresh = now() - a->at > 60000;
        for (int i = 0; i < a->n;) { // stale
            bool keep = false;
            for (int j = 0; j < n; ++j) if (!strcmp(a->names[i], lines[j].c())) keep = true;
            if (!keep) { vnPackage(a->id, a->names[i], false); free(a->names[i]); a->names[i] = a->names[--a->n]; }
            else ++i;
        }
        for (int j = 0; j < n; ++j) {
            bool had = false;
            for (int i = 0; i < a->n; ++i) if (!strcmp(a->names[i], lines[j].c())) had = true;
            if (!had && a->n < 8) { a->names[a->n++] = dup(lines[j].c()); vnPackage(a->id, lines[j].c(), true); }
            else if (had && refresh) vnPackage(a->id, lines[j].c(), true);
        }
        if (refresh) a->at = now();
        // the first time they take a lasting role: a memory of who he is to them
        char key[200], mem[600];
        sfmt(key, sizeof key, "%s|%s|%s", p.id, p.role, p.detail);
        bool done = false;
        for (int i = 0; i < g_nMemo; ++i) if (!strcmp(g_memo[i], key)) done = true;
        if (!done && cfg.roleMemories && roleMemory(p, mem, sizeof mem) && vnMemory(p.id, mem, 0.7, "respectful")) {
            if (g_nMemo < 800) g_memo[g_nMemo++] = dup(key);
            journal("[memory] %s (%s): %s", p.name, p.role, mem);
        }
        // a guard just hired reports in when he walks up
        if (!strcmp(p.role, "guard") && cfg.guardIntro && p.slot >= 1 && p.slot <= 3 && g_guardIntro[p.slot] && p.d < 15) {
            if (now() - g_guardIntro[p.slot] < 90000) {
                char tr[300];
                sfmt(tr, sizeof tr, "*You just reached %s, the client who hired you through PandaMart. Report in, briefly and professionally.*", cfg.player);
                vnRespond(p.id, tr);
            }
            g_guardIntro[p.slot] = 0;
        }
    }
    for (int i = 0; i < 8; ++i) lines[i].release();
    for (int i = 0; i < g_nAp;) { if (!g_ap[i].seen) dropApplied(i); else ++i; }

    // values other prompts can read
    char v[400];
    sfmt(v, sizeof v, "%lld", g_spent); vnValue("pm_total_spent", v);
    sfmt(v, sizeof v, "%d", guardCount()); vnValue("pm_guard_count", v);
    { Str s; s.js(g_mainHome); vnValue("pm_main_home", s.c()); s.release(); }
    { Str s; s.js(g_lastPurchase); vnValue("pm_last_purchase", s.c()); s.release(); }

    // status.txt: what is owned and who knows what
    Str o;
    o.f("PandaMart ViceNet - %s (game: %s)\r\nViceNet: localhost:%d   PandaMart log: %s\r\nSpent %s, earned %s, bribes %s. Main home: %s\r\n\r\nOWNED AND HIRED\r\n",
        cfg.player, g_gameTime, g_vnPort, g_nTails ? g_tails[0].path : "(not found)", U(g_spent), U(g_earned), U(g_bribes), g_mainHome);
    for (int i = 0; i < g_nA; ++i) if (g_a[i].active) o.f("  %-12s %-32s %-26s %s %s\r\n", g_a[i].kind, g_a[i].name, g_a[i].place, paidText(&g_a[i]), g_a[i].gt);
    o.add("\r\nPEOPLE AROUND WHO KNOW\r\n");
    for (int i = 0; i < g_nAp; ++i) {
        const char* nm = g_ap[i].id;
        for (int k = 0; k < g_nPpl; ++k) if (!strcmp(g_ppl[k].id, nm)) nm = g_ppl[k].name;
        o.f("  %s\r\n", nm);
        for (int k = 0; k < g_ap[i].n; ++k) o.f("     - %s\r\n", g_ap[i].names[k]);
    }
    char sp[700];
    path(sp, sizeof sp, "status.txt");
    writeFile(sp, o.c(), o.n);
    o.release();
    jfree(&js); jfree(&ja);
    st.release(); ac.release();
}

// ================================================================ registration
static void registerAll() {
    Str b;
    b.add("{\"name\":\"PandaMartViceNet\",\"version\":\"2.1.0\",\"author\":\"trevaun23\",\"description\":\"PandaMart x ViceNet: purchases, ownership, hired protection, bribes and staff, known to the people of Vice City\"}");
    post("/mods/register", b);
    const char* schemas[][2] = {{"pandamart_purchase", "PandaMart purchase"}, {"pandamart_bribe", "PandaMart bribe"}, {"pandamart_guard_hired", "Bodyguard hired"},
                                {"pandamart_guard_lost", "Bodyguard lost"}, {"pandamart_takings", "Takings collected"}, {"pandamart_drug_sale", "Drug sale"},
                                {"pandamart_road_open", "Road closure over"}, {"pandamart_business_privacy", "Business privacy"}, {"pandamart_entered", "Entered own property"},
                                {"pandamart_aboard", "Aboard own ship"}, {"pandamart_ship_course", "Ship course"}};
    for (auto& s : schemas) {
        b.clear();
        b.add("{\"eventType\":"); b.js(s[0]); b.add(",\"displayName\":"); b.js(s[1]);
        b.add(",\"isEphemeral\":true,\"defaultTTLMs\":1800000,\"fields\":[{\"name\":\"text\",\"type\":\"string\"}],\"formatTemplates\":{\"compact\":\"{{ data.text }}\"}}");
        post("/schemas", b);
    }
    const char* values[][3] = {{"pm_total_spent", "Dollars the player has spent through PandaMart", "0"}, {"pm_guard_count", "PandaMart bodyguards hired now", "0"},
                               {"pm_main_home", "The player's main home (PandaMart)", "\"\""}, {"pm_last_purchase", "The player's last PandaMart purchase", "\"\""}};
    for (auto& v : values) {
        b.clear();
        b.add("{\"name\":"); b.js(v[0]); b.add(",\"mode\":\"value\",\"value\":"); b.add(v[2]); b.add(",\"category\":\"PandaMart\",\"description\":"); b.js(v[1]); b.add("}");
        post("/decorators", b);
    }
    // actions: ViceNet runs them itself (game executors); who may do them is the role package they carry
    struct A { const char* name; const char* desc; const char* cmd; const char* target; const char* role; const char* param; };
    A acts[] = {
        {"PandaMart_WaveThrough", "You're a cop and {{ player.name }} paid the department through PandaMart: turn to him and wave him through without stopping him.", "face", "player", ROLE_PAIDCOP, nullptr},
        {"PandaMart_HonorPayoff", "You're a cop and {{ player.name }} has paid off the department: stand down, drop any pursuit or confrontation and leave him alone.", "calm_down", "player", ROLE_PAIDCOP, nullptr},
        {"PandaMart_HoldCrossStreet", "You're holding a cross street {{ player.name }} paid to have closed: stay at your post by your car and keep traffic and people off his road.", "wait", "", ROLE_CLOSURE, nullptr},
        {"PandaMart_GuardCheckIn", "You're {{ player.name }}'s hired bodyguard: turn to your client to check in or take an instruction.", "face", "player", ROLE_GUARD, nullptr},
        {"PandaMart_GuardStepUp", "You're {{ player.name }}'s hired bodyguard: step up to someone crowding or bothering your client and put yourself between them.", "approach", "{{ params.target }}", ROLE_GUARD, "who to step up to: a name or description of someone nearby"},
        {"PandaMart_GreetOwner", "The owner, {{ player.name }}, is here and you work for him (his business, his home, his ship or his yacht): go over and greet him properly.", "approach", "player", ROLE_WORKER, nullptr},
    };
    int ok = 0;
    for (auto& a : acts) {
        b.clear();
        b.add("{\"name\":"); b.js(a.name); b.add(",\"description\":"); b.js(a.desc);
        b.add(",\"category\":\"PandaMart\",\"defaultPriority\":6,\"tags\":[\"pandamart\"],\"parameterMapping\":[{\"type\":\"speaker\"}");
        if (a.param) { b.add(",{\"type\":\"dynamic\",\"name\":\"target\",\"description\":"); b.js(a.param); b.add("}"); }
        b.add("],\"executor\":{\"type\":\"game\",\"command\":"); b.js(a.cmd); b.add(",\"target\":"); b.js(a.target); b.add("}");
        b.add(",\"eligibilityRules\":[{\"logicalOperator\":\"AND\",\"required\":true,\"conditions\":[{\"decoratorName\":\"has_package\",\"arguments\":[\"currentActor\",");
        b.js(a.role); b.add("],\"comparisonOperator\":\"==\",\"expectedValue\":true}]}]}");
        if (post("/actions", b) == 200) ++ok;
    }
    b.release();
    // ViceNet (re)started: its packages are gone
    while (g_nAp) { for (int k = 0; k < g_ap[g_nAp - 1].n; ++k) free(g_ap[g_nAp - 1].names[k]); --g_nAp; }
    journal("[vicenet] registered on port %d: %d actions", g_vnPort, ok);
}
static bool stillRegistered() {
    Str o;
    int st = http("GET", "/actions/PandaMart_WaveThrough", nullptr, &o);
    bool r = st == 200 && strstr(o.c(), "\"registered\":true");
    o.release();
    return r;
}

// ================================================================ the thread
static DWORD WINAPI worker(void*) {
    loadConfig();
    loadLedger();
    uint64_t lastFind = 0, lastScan = 0, lastCheck = 0;
    bool registered = false;
    journal("[start] PandaMart ViceNet 2.1 (inside the game, no EXE)");
    while (!g_stop) {
        uint64_t t = now();
        if (!g_nTails && t - lastFind > 5000) {
            lastFind = t;
            findLogs();
            if (g_nTails) journal("[start] PandaMart log: %s", g_tails[0].path);
        }
        for (int i = 0; i < g_nTails; ++i) readTail(g_tails[i]);
        if (!registered) {
            if (t - lastCheck > 5000) {
                lastCheck = t;
                if (findViceNet()) { registerAll(); registered = true; }
            }
        } else if (t - lastCheck > 15000) {
            lastCheck = t;
            if (!stillRegistered()) { registered = false; g_vnPort = 0; }
        }
        if (registered && t - lastScan > 3000) { lastScan = t; scan(); }
        for (int i = 0; i < 5 && !g_stop; ++i) Sleep(100);
    }
    return 0;
}

// ================================================================ VISE
extern "C" __declspec(dllexport) vise_status_t VISE_CALL vise_plugin_init(const vise_host_api_v1* host, vise_plugin_info_v1* info) {
    if (!host || host->abi_major != VISE_ABI_MAJOR || host->size < offsetof(vise_host_api_v1, register_tick)) return VISE_ERR_ABI_MISMATCH;
    g_host = host;
    if (info) {
        static const char nm[] = "PandaMartViceNet", ver[] = "2.1.0", au[] = "trevaun23";
        info->size = sizeof(*info);
        info->abi_major = VISE_ABI_MAJOR;
        info->abi_minor = VISE_ABI_MINOR;
        info->name = vise_str_view_t{nm, sizeof(nm) - 1};
        info->version = vise_str_view_t{ver, sizeof(ver) - 1};
        info->author = vise_str_view_t{au, sizeof(au) - 1};
    }
    // our folder: <plugins>\PandaMartViceNet (made if missing)
    char me[600];
    DWORD n = GetModuleFileNameA(g_module, me, sizeof me);
    if (!n || n >= sizeof me) return VISE_ERR_INTERNAL;
    char* s = strrchr_(me);
    if (s) *s = 0;
    sfmt(g_dir, sizeof g_dir, "%s" PS "PandaMartViceNet", me);
    CreateDirectoryA(g_dir, nullptr);
    HANDLE h = CreateThread(nullptr, 0, worker, nullptr, 0, nullptr);
    if (h) CloseHandle(h);
    say(VISE_LOG_INFO, "PandaMartViceNet: running inside the game (no EXE). See plugins\\PandaMartViceNet\\status.txt");
    return VISE_OK;
}
extern "C" __declspec(dllexport) void VISE_CALL vise_plugin_shutdown(const vise_host_api_v1*) {
    g_stop = true;
    g_host = nullptr;
}
extern "C" BOOL WINAPI DllMain(HMODULE m, DWORD reason, void*) {
    if (reason == 1) { g_module = m; DisableThreadLibraryCalls(m); }
    return 1;
}
