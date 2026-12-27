#include "kinoko/game_math.h"
#include <float.h>
#ifdef KINOKO_MATH_AUDIT
#include <windows.h>
#include <cstdio>
#include <new>
#include <string>

namespace {
thread_local bool audit_active = false;
thread_local unsigned audit_previous = 0;

FILE* open_audit_file() noexcept try {
    constexpr DWORD capacity = 32768; // Extended Win32 path, including the terminator.
    std::wstring path(capacity, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, path.data(), capacity);
    if (!length || length >= capacity) return nullptr;
    path.resize(length);
    const auto slash = path.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return nullptr;
    path.replace(slash + 1, std::wstring::npos, L"fp-first-change.txt");
    if (path.size() >= MAX_PATH && path.compare(0, 4, L"\\\\?\\") != 0) {
        if (path.compare(0, 2, L"\\\\") == 0) path.replace(0, 2, L"\\\\?\\UNC\\");
        else path.insert(0, L"\\\\?\\");
    }
    if (path.size() >= capacity) return nullptr;
    FILE* file = nullptr;
    return _wfopen_s(&file, path.c_str(), L"wx") == 0 ? file : nullptr;
} catch (const std::bad_alloc&) {
    return nullptr;
}
}

extern "C" void kinoko_math_checkpoint(const char *phase, uint32_t detail) {
    if (!audit_active) return;
    unsigned current = 0;
    _controlfp_s(&current, 0, 0);
    if ((current & _MCW_RC) == audit_previous) return;
    // The first change consumes the attempt even if the file already exists.
    audit_active = false;
    FILE* file = open_audit_file();
    if (!file) return;
    std::fprintf(file, "phase=%s detail=%08x previous=%08x current=%08x thread=%lu base=%p\n",
        phase, detail, audit_previous, current, GetCurrentThreadId(), GetModuleHandleW(nullptr));
    void *stack[32];
    const auto count = CaptureStackBackTrace(0, 32, stack, nullptr);
    for (USHORT i = 0; i < count; ++i) std::fprintf(file, "%p\n", stack[i]);
    std::fclose(file);
}
#endif

extern "C" uint32_t kinoko_enter_game_math() {
    unsigned int previous = 0, current = 0;
    _controlfp_s(&previous, 0, 0);
    _controlfp_s(&current, _RC_UP, _MCW_RC);
    return previous & _MCW_RC;
}

extern "C" void kinoko_leave_game_math(uint32_t previous_rounding) {
    unsigned int current = 0;
    _controlfp_s(&current, previous_rounding, _MCW_RC);
}

namespace {
class GameRoundingScope {
    const uint32_t previous = kinoko_enter_game_math();
public:
    ~GameRoundingScope() { kinoko_leave_game_math(previous); }
    GameRoundingScope() = default;
    GameRoundingScope(const GameRoundingScope &) = delete;
    GameRoundingScope &operator=(const GameRoundingScope &) = delete;
};
}

extern "C" unsigned long kinoko_run_game_math(unsigned long (__stdcall *update)(void *), void *argument) noexcept(false) {
    GameRoundingScope rounding;
#ifdef KINOKO_MATH_AUDIT
    audit_previous = _RC_UP;
    audit_active = true;
#endif
    return update(argument);
}
