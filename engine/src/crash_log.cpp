#include "crash_log.hpp"
#include "version.hpp"

#include <cstdio>
#include <cstring>
#include <ctime>
#include <cstdint>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace maupiti {
namespace {
char g_path[1024] = "maupiti_crash.log";

FILE* open_log() {
    FILE* f = std::fopen(g_path, "a");
    if (!f) return nullptr;
    const std::time_t t = std::time(nullptr);
    char stamp[64];
    std::strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M:%S", std::localtime(&t));
    std::fprintf(f, "[%s] v%s : ", stamp, MAUPITI_VERSION);
    return f;
}

#ifdef _WIN32
LONG WINAPI on_crash(EXCEPTION_POINTERS* ep) {
    if (FILE* f = open_log()) {
        const auto* r = ep->ExceptionRecord;
        const auto addr = reinterpret_cast<uintptr_t>(r->ExceptionAddress);
        HMODULE mod = nullptr;
        char name[MAX_PATH] = "?";
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCSTR>(r->ExceptionAddress), &mod);
        if (mod) GetModuleFileNameA(mod, name, sizeof name);
        std::fprintf(f, "plantage : code %08lX à l'adresse %p (%s + 0x%llX)", r->ExceptionCode, r->ExceptionAddress,
                     name, static_cast<unsigned long long>(addr - reinterpret_cast<uintptr_t>(mod)));
        if (r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r->NumberParameters >= 2)
            std::fprintf(f, ", %s de 0x%llX", r->ExceptionInformation[0] ? "écriture" : "lecture",
                         static_cast<unsigned long long>(r->ExceptionInformation[1]));
        std::fprintf(f, ", fil %lu\n", GetCurrentThreadId());
        std::fclose(f);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}
#endif
}  // namespace

void install_crash_log() {
#ifdef _WIN32
    char exe[MAX_PATH];
    const DWORD n = GetModuleFileNameA(nullptr, exe, sizeof exe);
    if (n > 0 && n < sizeof exe) {
        char* slash = std::strrchr(exe, '\\');
        if (slash) {
            slash[1] = 0;
            std::snprintf(g_path, sizeof g_path, "%smaupiti_crash.log", exe);
        }
    }
    SetUnhandledExceptionFilter(on_crash);
#endif
}

void crash_note(const std::string& what) {
    if (FILE* f = open_log()) {
        std::fprintf(f, "%s\n", what.c_str());
        std::fclose(f);
    }
}
}  // namespace maupiti
