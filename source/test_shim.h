// Linux stand-ins for the Win32 / msvcrt calls, so the plugin's logic can be tested here (g++ -DPMVN_TEST).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <unistd.h>
#include <pthread.h>
#include <time.h>
#include <sys/stat.h>
#define __declspec(x)
#define __stdcall
#define _stricmp strcasecmp
#define _vsnprintf vsnprintf
#define _fseeki64 fseeko
#define _ftelli64 ftello
typedef int BOOL;
typedef unsigned long DWORD;
typedef void* HANDLE;
typedef struct HINSTANCE__* HMODULE;
#define WINAPI
struct SYSTEMTIME { uint16_t y, mo, dow, d, h, mi, s, ms; };
static inline DWORD GetModuleFileNameA(HMODULE, char* b, DWORD n) { snprintf(b, n, "/tmp/pmtest/plugins/PandaMartViceNet.asi"); return strlen(b); }
static inline DWORD GetFileAttributesA(const char* p) { struct stat st; return stat(p, &st) == 0 ? 0 : (DWORD)-1; }
static inline BOOL CreateDirectoryA(const char* p, void*) { return mkdir(p, 0755) == 0; }
static inline BOOL MoveFileExA(const char* a, const char* b, DWORD) { return rename(a, b) == 0; }
struct ThreadArg { DWORD (*fn)(void*); void* arg; };
static void* thr(void* a) { ThreadArg* t = (ThreadArg*)a; t->fn(t->arg); return nullptr; }
static inline HANDLE CreateThread(void*, size_t, DWORD (*fn)(void*), void* arg, DWORD, DWORD*) {
    pthread_t t; static ThreadArg sa; sa = {fn, arg}; ThreadArg* a = &sa; pthread_create(&t, nullptr, thr, a); return (HANDLE)1; }
static inline void Sleep(DWORD ms) { usleep(ms * 1000); }
static inline uint64_t GetTickCount64() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000ull + t.tv_nsec / 1000000; }
static inline void GetLocalTime(SYSTEMTIME* s) { time_t t = time(0); tm m; localtime_r(&t, &m); *s = {(uint16_t)(m.tm_year + 1900), (uint16_t)(m.tm_mon + 1), 0, (uint16_t)m.tm_mday, (uint16_t)m.tm_hour, (uint16_t)m.tm_min, (uint16_t)m.tm_sec, 0}; }
static inline BOOL DisableThreadLibraryCalls(HMODULE) { return 1; }
static inline BOOL CloseHandle(HANDLE) { return 1; }
typedef uintptr_t SOCKET;
struct WSADATA { int x; };
struct sockaddr_in { uint16_t family; uint16_t port; uint32_t addr; char zero[8]; };
extern "C" int sys_socket(int, int, int) __asm__("socket");
extern "C" int sys_connect(int, const void*, unsigned) __asm__("connect");
extern "C" long sys_send(int, const void*, size_t, int) __asm__("send");
extern "C" long sys_recv(int, void*, size_t, int) __asm__("recv");
static inline int WSAStartup(uint16_t, WSADATA*) { return 0; }
static inline SOCKET socket_w(int a, int b, int c) { return (SOCKET)(intptr_t)sys_socket(a, b, c); }
#define socket socket_w
static inline int connect_w(SOCKET s, const void* a, int n) { return sys_connect((int)s, a, n); }
#define connect connect_w
static inline int send_w(SOCKET s, const char* b, int n, int f) { return (int)sys_send((int)s, b, n, f); }
#define send send_w
static inline int recv_w(SOCKET s, char* b, int n, int f) { return (int)sys_recv((int)s, b, n, f); }
#define recv recv_w
static inline int closesocket(SOCKET s) { return close((int)s); }
static inline int setsockopt_w(SOCKET, int, int, const char*, int) { return 0; }
#define setsockopt setsockopt_w
static inline DWORD GetEnvironmentVariableA(const char* n, char* b, DWORD cap) { const char* v = getenv(n); if (!v) return 0; snprintf(b, cap, "%s", v); return strlen(b); }
