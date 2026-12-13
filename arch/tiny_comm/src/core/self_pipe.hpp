#ifndef ARCH_COMM_SRC_CORE_SELF_PIPE_HPP
#define ARCH_COMM_SRC_CORE_SELF_PIPE_HPP

#include <fcntl.h>
#include <unistd.h>

namespace comm {
namespace detail {

// Internal RAII owner of the self-pipe used to wake select/poll event loops.
//
// No internal locking; the owning loop upholds these preconditions:
// - open()/close() run under the loop's external lock, never concurrently
//   with wake()/drain() or with each other;
// - wake() is a no-op before open(); afterwards it may be called from any
//   thread, concurrently with other wake() calls only;
// - drain() runs on the event-loop thread only.
class SelfPipe {
public:
    SelfPipe() = default;
    ~SelfPipe() { close(); }

    SelfPipe(const SelfPipe&) = delete;
    SelfPipe& operator=(const SelfPipe&) = delete;
    SelfPipe(SelfPipe&&) = delete;
    SelfPipe& operator=(SelfPipe&&) = delete;

    // Idempotent: creates the pipe once, keeps existing flags and sets
    // O_NONBLOCK on both ends; on failure rolls back and closes both fds.
    bool open();

    // Idempotent: closes both fds and resets them to -1.
    void close();

    bool isOpen() const { return read_fd_ != -1 && write_fd_ != -1; }
    int readFd() const { return read_fd_; }

    // No-op before open(); writes one wake byte, ignoring EAGAIN when the
    // pipe buffer is already full.
    void wake() const;

    // Non-blocking loop read draining any pending wake bytes.
    void drain() const;

private:
    int read_fd_{-1};
    int write_fd_{-1};
};

inline bool SelfPipe::open() {
    if (isOpen()) {
        return true;
    }
    int fds[2] = {-1, -1};
    if (::pipe(fds) != 0) {
        return false;
    }
    for (int i = 0; i < 2; ++i) {
        int flags = ::fcntl(fds[i], F_GETFL, 0);
        if (flags == -1 || ::fcntl(fds[i], F_SETFL, flags | O_NONBLOCK) == -1) {
            ::close(fds[0]);
            ::close(fds[1]);
            return false;
        }
    }
    read_fd_ = fds[0];
    write_fd_ = fds[1];
    return true;
}

inline void SelfPipe::close() {
    if (read_fd_ != -1) {
        ::close(read_fd_);
        read_fd_ = -1;
    }
    if (write_fd_ != -1) {
        ::close(write_fd_);
        write_fd_ = -1;
    }
}

inline void SelfPipe::wake() const {
    const int fd = write_fd_;
    if (fd != -1) {
        const char byte = 'w';
        const ssize_t n = ::write(fd, &byte, 1);
        (void)n; // Ignore EAGAIN when pipe buffer is already full
    }
}

inline void SelfPipe::drain() const {
    char buf[128];
    while (::read(read_fd_, buf, sizeof(buf)) > 0) {
    }
}

} // namespace detail
} // namespace comm

#endif // ARCH_COMM_SRC_CORE_SELF_PIPE_HPP