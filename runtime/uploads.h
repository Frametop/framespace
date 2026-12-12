// Staged texture uploads. A connection holds at most one mapping. Its
// subsequent packets (including COMMIT) stay on the socket until Finish.
#pragma once

#include "world.h"

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <chrono>

namespace world {

// The bytes of a memfd: at least `want` of them, mapped read-only, then the fd closed. Only a
// memfd sealed against shrinking and writing: an app that cut its file short while it's read
// would kill framespace with SIGBUS, and one that wrote to it could change what was checked.
constexpr int kSeals = F_SEAL_SHRINK | F_SEAL_WRITE;

class Mapped {
public:
    Mapped(int fd, size_t want) {
        struct stat st;
        const int seals = fd >= 0 ? fcntl(fd, F_GET_SEALS) : -1;   // -1 for a file that can't be sealed at all
        if (seals >= 0 && (seals & kSeals) == kSeals && fstat(fd, &st) == 0 && S_ISREG(st.st_mode) &&
            size_t(st.st_size) >= want && want > 0) {
            void *p = mmap(nullptr, want, PROT_READ, MAP_PRIVATE, fd, 0);
            if (p != MAP_FAILED) data_ = p, size_ = want;
        }
        if (fd >= 0) close(fd);
    }
    Mapped(const Mapped &) = delete;
    Mapped &operator=(const Mapped &) = delete;
    ~Mapped() {
        if (data_) munmap(data_, size_);
    }
    const uint8_t *data() const { return static_cast<const uint8_t *>(data_); }

private:
    void *data_ = nullptr;
    size_t size_ = 0;
};

// Soft CPU deadline. A single GL call or mesh validation can run over.
// Allow at least one step per tick, even on a busy host.
struct UploadBudget {
    using Clock = std::chrono::steady_clock;
    static constexpr size_t kSlice = 1024 * 1024;
    Clock::time_point until = Clock::now() + std::chrono::microseconds(1500);
    size_t bytes = 2 * kSlice;
    bool available() const { return bytes == 2 * kSlice || (bytes && Clock::now() < until); }
    void charge(size_t n) { bytes -= std::min(bytes, n); }
};

class Upload {
public:
    uint32_t Start(TextureStream &gpu, const ft_texture &t, std::unique_ptr<Mapped> source) {
        stream_ = &gpu;
        width_ = int(t.width);
        height_ = int(t.height);
        row_ = 0;
        handle_ = gpu.Begin(width_, height_);
        if (handle_) source_ = std::move(source);
        return handle_;
    }
    bool pending() const { return bool(source_); }
    bool Step(UploadBudget &budget) {
        if (row_ == height_) {
            budget.bytes = 0;
            source_.reset();
            return stream_->Finish(handle_, width_, height_);
        }
        const size_t stride = size_t(width_) * 4;
        const int n = std::min(height_ - row_, int(UploadBudget::kSlice / stride));
        const auto *p = source_->data() + stride * row_;
        if (!stream_->Rows(handle_, width_, row_, n, p)) return false;
        row_ += n;
        budget.charge(n * stride);
        return true;
    }

private:
    TextureStream *stream_ = nullptr;
    std::unique_ptr<Mapped> source_;
    uint32_t handle_ = 0;
    int width_ = 0, height_ = 0, row_ = 0;
};

}  // namespace world
