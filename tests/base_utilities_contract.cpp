#include "kinoko/base_utilities.h"
#include "kinoko/critical_section.h"
#include <array>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <stdexcept>
#include <string>

extern "C" { char* kinoko_game_window_slot = nullptr; }
namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
void codecs() {
    // Independent zlib-format fixture for the five bytes "hello".
    const unsigned char compressed[]{0x78,0x9c,0xcb,0x48,0xcd,0xc9,0xc9,0x07,0x00,0x06,0x2c,0x02,0x15};
    std::array<unsigned char, 80> output{};
    require(kinoko_decompress_buffer(compressed, sizeof(compressed), output.data(), 5) == 5,
        "complete stream may exactly fill output");
    require(std::memcmp(output.data(), "hello", 5) == 0, "decode known zlib fixture");
    require(kinoko_decompress_buffer(compressed, sizeof(compressed), output.data(), 4) == 0,
        "insufficient output is rejected");
    require(kinoko_decompress_buffer(compressed, sizeof(compressed) - 4, output.data(), output.size()) == 5,
        "original permits OK with spare output when checksum is absent");
    auto corrupted = std::array<unsigned char, sizeof(compressed)>{};
    std::memcpy(corrupted.data(), compressed, sizeof(compressed)); corrupted.back() ^= 1;
    require(kinoko_decompress_buffer(corrupted.data(), corrupted.size(), output.data(), output.size()) == 0,
        "bad checksum is rejected");
    std::array<unsigned char, 128> encoded{};
    const auto size = kinoko_compress_buffer("hello", 5, encoded.data(), encoded.size());
    require(size > 0 && kinoko_decompress_buffer(encoded.data(), size, output.data(), output.size()) == 5,
        "matching original codec roundtrip");
    require(std::memcmp(output.data(), "hello", 5) == 0, "roundtrip bytes");
    require(kinoko_compress_buffer("", 0, encoded.data(), encoded.size()) > 0, "empty compression accepted");
    require(!kinoko_compress_buffer(nullptr, 5, encoded.data(), encoded.size()), "null input rejected");
    require(!kinoko_compress_buffer("hello", -1, encoded.data(), encoded.size()), "negative length rejected");
    require(!kinoko_compress_buffer("hello", 5, encoded.data(), 1), "compressed output exhaustion rejected");
    require(!kinoko_decompress_buffer(compressed, 0, output.data(), output.size()), "empty decompression rejected");
}
void process_directory() {
    namespace fs = std::filesystem;
    wchar_t executable[MAX_PATH];
    const DWORD length = GetModuleFileNameW(nullptr, executable, MAX_PATH);
    require(length && length < MAX_PATH, "contract executable path");
    const auto expected = fs::path(executable).parent_path();
    const auto previous = fs::current_path();
    fs::current_path(expected.parent_path());
    const auto instance = GetModuleHandleW(nullptr);
    const auto initialized = kinoko_process_initialize(instance, HWND_MESSAGE);
    const auto selected = fs::current_path();
    fs::current_path(previous);
    require(initialized && fs::equivalent(selected, expected), "select the EXE directory before relative reads");
    const auto* context = kinoko_process_context();
    require(context->instance == instance && context->window == HWND_MESSAGE &&
            kinoko_game_window_slot == reinterpret_cast<char*>(HWND_MESSAGE), "publish borrowed window handles");
    kinoko_process_release_window(nullptr);
    require(context->window == HWND_MESSAGE, "ignore an unrelated window");
    kinoko_process_release_window(HWND_MESSAGE);
    require(!context->window && !kinoko_game_window_slot && context->instance == instance,
            "release both window borrows without discarding process state");
    const auto size = std::strlen(context->executable_directory);
    require(size && context->executable_directory[size - 1] == '\\', "cached directory retains its separator");
}
void paths() {
    struct Case { const char* path; const char* directory; const char* file; };
    for (const auto& entry : {
        Case{"C:\\game\\data\\test.pat", "C:\\game\\data\\", "test.pat"},
        Case{"data/actor/test.pat", "data/actor/", "test.pat"},
        Case{"marisaA.dat", "", "marisaA.dat"},
        Case{"C:test.nut", "C:", "test.nut"},
        Case{"data/actor/", "data/actor/", ""}}) {
        char directory[MAX_PATH]{}, file[MAX_PATH]{};
        require(kinoko_path_split(entry.path, directory, file) == 0, "split status");
        require(std::string(directory) == entry.directory && std::string(file) == entry.file,
            "drive/directory and name/extension decomposition");
        std::memset(directory, 0, sizeof(directory));
        require(kinoko_path_split(entry.path, directory, nullptr) == 0 &&
            std::string(directory) == entry.directory, "directory-only path");
    }
    char directory[MAX_PATH]{};
    require(kinoko_path_split(nullptr, directory, nullptr) != 0, "invalid path status");
    const auto prefix = "C:\\" + std::string(MAX_PATH - 5, 'd') + "\\";
    require(kinoko_path_split(prefix.c_str(), directory, nullptr) == 0 && directory == prefix,
        "drive and folder fit with one terminator");
    require(kinoko_path_split((prefix + "\\").c_str(), directory, nullptr) == ERANGE && !*directory,
        "combined drive and folder exceed output");
    char file[MAX_PATH] = "previous";
    const auto long_file = std::string(MAX_PATH - 4, 'n') + ".pat";
    require(kinoko_path_split(long_file.c_str(), directory, file) == ERANGE && !*directory && !*file,
        "combined name and extension exceed output");
}
void locks() {
    struct Storage { unsigned before; KinokoCriticalSection lock; unsigned after; } storage{0xa7a7a7a7, {}, 0xb8b8b8b8};
    auto* self = kinoko_critical_section_construct(&storage.lock);
    require(self == &storage.lock && self->methods == &kinoko_critical_section_methods,
        "constructor publishes original-layout receiver and methods");
    EnterCriticalSection(&self->native);
    require(TryEnterCriticalSection(&self->native) != 0, "Win32 recursion is preserved");
    LeaveCriticalSection(&self->native); LeaveCriticalSection(&self->native);
    // Only bit zero releases storage. Bit one alone must leave this stack object intact.
    require(self->methods->destroy(self, nullptr, 2) == self, "nondeleting virtual destructor receiver");
    require(storage.before == 0xa7a7a7a7 && storage.after == 0xb8b8b8b8, "lock bounds canaries");
    kinoko_critical_section_construct(self);
    kinoko_critical_section_destruct(self);
    auto* heap = static_cast<KinokoCriticalSection*>(std::malloc(sizeof(KinokoCriticalSection)));
    require(heap != nullptr, "heap lock allocation");
    kinoko_critical_section_construct(heap);
    require(heap->methods->destroy(heap, nullptr, 1) == heap, "deleting virtual destructor receiver");
}
}
int main() {
    try { codecs(); process_directory(); paths(); locks(); return 0; }
    catch (const std::exception& error) { std::fprintf(stderr, "%s\n", error.what()); return 1; }
}
