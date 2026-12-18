// A stand-in VISE host for Wine: loads PandaMartViceNet.asi the way VISE does (LoadLibrary, then
// vise_plugin_init), lets it run, then calls vise_plugin_shutdown.
#include <stddef.h>
#include <stdint.h>
#include "../../vise.h"
typedef void* HANDLE;
typedef struct HINSTANCE__* HMODULE;
extern "C" {
__declspec(dllimport) HMODULE __stdcall LoadLibraryA(const char*);
__declspec(dllimport) void* __stdcall GetProcAddress(HMODULE, const char*);
__declspec(dllimport) unsigned long __stdcall GetLastError(void);
__declspec(dllimport) HANDLE __stdcall GetStdHandle(unsigned long);
__declspec(dllimport) int __stdcall WriteFile(HANDLE, const void*, unsigned long, unsigned long*, void*);
__declspec(dllimport) void __stdcall Sleep(unsigned long);
__declspec(dllimport) void __stdcall ExitProcess(unsigned);
}
static void out(const char* s, size_t n) { unsigned long w; WriteFile(GetStdHandle((unsigned long)-11), s, (unsigned long)n, &w, nullptr); }
static void outz(const char* s) { size_t n = 0; while (s[n]) ++n; out(s, n); }
static void hlog(void*, vise_log_level_t, vise_str_view_t m) { outz("[vise] "); out(m.data, m.len); outz("\n"); }
extern "C" void mainCRTStartup() {
    HMODULE m = LoadLibraryA("PandaMartViceNet.asi");
    if (!m) { char b[16]; unsigned long e = GetLastError(); int k = 0; char t[16]; do { t[k++] = '0' + e % 10; e /= 10; } while (e); int j = 0; while (k) b[j++] = t[--k]; b[j] = 0; outz("LOAD FAILED, Windows error "); outz(b); outz("\n"); ExitProcess(1); }
    outz("loaded\n");
    auto init = (vise_status_t(VISE_CALL*)(const vise_host_api_v1*, vise_plugin_info_v1*))GetProcAddress(m, "vise_plugin_init");
    auto shut = (void(VISE_CALL*)(const vise_host_api_v1*))GetProcAddress(m, "vise_plugin_shutdown");
    if (!init || !shut) { outz("missing exports\n"); ExitProcess(2); }
    static vise_host_api_v1 h;
    h.size = sizeof h; h.abi_major = VISE_ABI_MAJOR; h.abi_minor = VISE_ABI_MINOR; h.log = hlog;
    vise_plugin_info_v1 info;
    if (init(&h, &info) != VISE_OK) { outz("init failed\n"); ExitProcess(3); }
    outz("init ok: "); out(info.name.data, info.name.len); outz(" "); out(info.version.data, info.version.len); outz("\n");
    Sleep(22000);
    shut(&h);
    Sleep(800);
    outz("shutdown ok\n");
    ExitProcess(0);
}
