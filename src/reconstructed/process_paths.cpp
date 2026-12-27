#include "kinoko/base_utilities.h"
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <cwchar>

extern "C" char* kinoko_game_window_slot; // Remaining game-window ABI consumers borrow this HWND.
namespace {
KinokoProcessContext context{};
}

extern "C" const KinokoProcessContext* kinoko_process_context() { return &context; }
extern "C" void kinoko_process_release_window(HWND window) {
    if (context.window != window) return;
    context.window = nullptr;
    kinoko_game_window_slot = nullptr;
}
extern "C" int32_t kinoko_process_initialize(HINSTANCE instance, HWND window) {
    context.instance = instance; // Original 51B060, previously discarded.
    context.window = window;
    kinoko_game_window_slot = reinterpret_cast<char*>(window);
    context.executable_directory[0] = 0;
    wchar_t directory[MAX_PATH];
    const DWORD length = GetModuleFileNameW(nullptr, directory, MAX_PATH);
    if (!length || length >= MAX_PATH) return 0;
    // 408650 checks slash before backslash; module paths normally use backslash.
    auto* separator = std::wcsrchr(directory, L'/');
    if (!separator) separator = std::wcsrchr(directory, L'\\');
    if (!separator) return 0;
    separator[1] = 0;
    if (!SetCurrentDirectoryW(directory)) return 0;
    // The narrow cache is for the legacy ABI only. Never use its potentially
    // lossy conversion to select the directory for relative file operations.
    if (!WideCharToMultiByte(CP_ACP, 0, directory, -1, context.executable_directory,
            MAX_PATH, nullptr, nullptr)) context.executable_directory[0] = 0;
    return 1;
}
extern "C" int32_t kinoko_path_split(const char* path, char* directory, char* file) {
    if (!path || !directory) return EINVAL;
    char drive[MAX_PATH]{};
    char folder[MAX_PATH]{};
    char name[MAX_PATH]{};
    char extension[MAX_PATH]{};
    auto error = _splitpath_s(path, drive, sizeof(drive), folder, sizeof(folder),
        file ? name : nullptr, file ? sizeof(name) : 0,
        file ? extension : nullptr, file ? sizeof(extension) : 0);
    // _splitpath_s bounds each component separately. Check their combined
    // length before concatenation can invoke the CRT invalid parameter handler.
    if (!error && (std::strlen(drive) + std::strlen(folder) >= MAX_PATH ||
        (file && std::strlen(name) + std::strlen(extension) >= MAX_PATH))) error = ERANGE;
    if (error) { directory[0] = 0; if (file) file[0] = 0; return error; }
    if (file) {
        error = strcpy_s(file, MAX_PATH, name);
        if (!error) error = strcat_s(file, MAX_PATH, extension);
        if (error) { directory[0] = 0; return error; }
    }
    error = strcpy_s(directory, MAX_PATH, drive);
    return error ? error : strcat_s(directory, MAX_PATH, folder);
}
