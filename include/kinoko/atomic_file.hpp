#pragma once
#include <windows.h>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <string>
#include <utility>

namespace kinoko::io {
// Save to a sibling first: no failed write, flush, close or replacement may
// truncate the previous file. Exclusive creation prevents temporary-name races.
class AtomicFile final {
    HANDLE handle_ = INVALID_HANDLE_VALUE;
    std::filesystem::path target_, temporary_;
    bool owns_temporary_ = false;
    bool failed_ = false;
public:
    explicit AtomicFile(const char* path) noexcept {
        if (!path || !*path) return;
        try {
            // Commit and cleanup must use the same directory as the original open.
            // A relative ANSI filename may live below a Unicode EXE directory.
            target_ = std::filesystem::absolute(path);
            const auto directory = target_.parent_path();
            const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
            static std::atomic<uint64_t> sequence{0};
            for (unsigned attempt = 0; attempt < 64; ++attempt) {
                const auto name = L".kinoko-save-" + std::to_wstring(stamp) + L"-" +
                    std::to_wstring(sequence.fetch_add(1, std::memory_order_relaxed)) + L".tmp";
                temporary_ = directory / name;
                handle_ = CreateFileW(temporary_.c_str(), GENERIC_WRITE, 0, nullptr,
                    CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
                if (handle_ != INVALID_HANDLE_VALUE) { owns_temporary_ = true; return; }
                const auto error = GetLastError();
                if (error != ERROR_FILE_EXISTS && error != ERROR_ALREADY_EXISTS) return;
            }
        } catch (...) {
            // Path conversion/allocation failures have the same save-failure ABI.
        }
    }
    ~AtomicFile() {
        if (handle_ != INVALID_HANDLE_VALUE) CloseHandle(handle_);
        if (owns_temporary_) DeleteFileW(temporary_.c_str());
    }
    AtomicFile(const AtomicFile&) = delete;
    AtomicFile& operator=(const AtomicFile&) = delete;
    explicit operator bool() const noexcept { return handle_ != INVALID_HANDLE_VALUE && !failed_; }
    bool write(const void* data, uint32_t size) noexcept {
        if (handle_ == INVALID_HANDLE_VALUE || failed_) return false;
        DWORD count = 0;
        failed_ = (!data && size) || (size &&
            (!WriteFile(handle_, data, size, &count, nullptr) || count != size));
        return !failed_;
    }
    bool commit() noexcept {
        if (handle_ == INVALID_HANDLE_VALUE || failed_) return false;
        const bool flushed = FlushFileBuffers(handle_) != 0;
        const bool closed = CloseHandle(std::exchange(handle_, INVALID_HANDLE_VALUE)) != 0;
        if (!flushed || !closed || !MoveFileExW(temporary_.c_str(), target_.c_str(),
                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return false;
        owns_temporary_ = false;
        return true;
    }
};
}
