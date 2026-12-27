#pragma once
#include <windows.h>
#include <cstdint>
#include <utility>

namespace kinoko::io {
// Archive readers allow other readers. Config and save loads also allow writers.
class FileReader final {
    HANDLE handle_;
public:
    FileReader(const char* path, DWORD sharing) noexcept
        : handle_(CreateFileA(path, GENERIC_READ, sharing, nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, nullptr)) {}
    ~FileReader() { close(); }
    FileReader(const FileReader&) = delete;
    FileReader& operator=(const FileReader&) = delete;

    explicit operator bool() const noexcept { return handle_ != INVALID_HANDLE_VALUE; }
    HANDLE get() const noexcept { return handle_; }
    HANDLE detach() noexcept { return std::exchange(handle_, INVALID_HANDLE_VALUE); }
    void close() noexcept { if (*this) CloseHandle(detach()); }
    int64_t size() const noexcept {
        LARGE_INTEGER bytes{};
        return GetFileSizeEx(handle_, &bytes) ? bytes.QuadPart : -1;
    }
    bool read(void* data, DWORD size) const noexcept {
        DWORD count = 0;
        return ReadFile(handle_, data, size, &count, nullptr) && count == size;
    }
};
}
