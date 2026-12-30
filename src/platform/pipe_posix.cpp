#include "backend.hpp"

#include <cerrno>
#include <fcntl.h>
#include <poll.h>
#include <sys/stat.h>
#include <unistd.h>

namespace shm_ring_lab::detail::platform {
namespace {

std::string directory() {
    return "/tmp/shuttle-ipc-" + std::to_string(::geteuid());
}

std::string fifo_path(const std::string& dir, const std::string& name, Waiter role) {
    return dir + (role == Waiter::pipe_reader ? "/read-" : "/write-") + name;
}

bool private_dir(const std::string& dir) {
    struct stat info{};
    if (::lstat(dir.c_str(), &info) != 0) return false;
    if (!S_ISDIR(info.st_mode) || info.st_uid != ::geteuid() || (info.st_mode & 0077)) {
        errno = EACCES;
        return false;
    }
    return true;
}

bool owned_fifo(const struct stat& info) {
    return S_ISFIFO(info.st_mode) && info.st_uid == ::geteuid() && (info.st_mode & 0077) == 0;
}

struct Channel {
    int rx = -1;
    int tx = -1;

    ~Channel() {
        if (tx >= 0) ::close(tx);
        if (rx >= 0) ::close(rx);
    }

    bool attach(const std::string& name, Waiter role, bool create) {
        if (rx >= 0) return true;
        const auto dir = directory();
        if (create && ::mkdir(dir.c_str(), 0700) != 0 && errno != EEXIST) return false;
        if (!private_dir(dir)) return false;
        const auto path = fifo_path(dir, name, role);
        if (create && ::mkfifo(path.c_str(), 0600) != 0 && errno != EEXIST) return false;
        struct stat info{};
        if (::lstat(path.c_str(), &info) != 0 || !owned_fifo(info)) return false;

        // Every attached process keeps both ends open. An exiting peer cannot
        // cause SIGPIPE on write or make a sleeping reader loop on EOF.
        constexpr int flags = O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW;
        const int reader = ::open(path.c_str(), O_RDONLY | flags);
        if (reader < 0) return false;
        const int writer = ::open(path.c_str(), O_WRONLY | flags);
        struct stat a{}, b{};
        if (writer < 0 || ::fstat(reader, &a) || ::fstat(writer, &b) ||
            !owned_fifo(a) || !owned_fifo(b) || a.st_dev != b.st_dev || a.st_ino != b.st_ino) {
            if (writer >= 0) ::close(writer);
            ::close(reader);
            return false;
        }
        rx = reader;
        tx = writer;
        return true;
    }
};

} // namespace

struct PipeSignals {
    Channel readable, writable;

    Channel& channel(Waiter role) {
        return role == Waiter::pipe_reader ? readable : writable;
    }
};

static bool attach(Mapping& mapping, Waiter role, bool create) noexcept {
    try {
        if (!mapping.pipes) mapping.pipes = std::make_shared<PipeSignals>();
        return mapping.pipes->channel(role).attach(mapping.name, role, create);
    } catch (...) {
        return false;
    }
}

bool prepare_pipe(Mapping& mapping, Waiter role) noexcept {
    return attach(mapping, role, true);
}

void notify_pipe(Mapping& mapping, Waiter role) noexcept {
    if (!attach(mapping, role, false)) return;
    const auto fd = mapping.pipes->channel(role).tx;
    const char token = 1;
    // EAGAIN means a readable token is already pending. No blocking writes
    // while holding the ring lock, even after a timeout races publication.
    while (::write(fd, &token, 1) < 0 && errno == EINTR) {}
}

bool wait_pipe(Mapping& mapping, Waiter role, std::chrono::steady_clock::time_point deadline) noexcept {
    using namespace std::chrono;
    pollfd fd{mapping.pipes->channel(role).rx, POLLIN, 0};
    const auto left = ceil<milliseconds>(deadline - steady_clock::now()).count();
    if (left <= 0) return true;
    const int result = ::poll(&fd, 1, static_cast<int>(left));
    if (result < 0) return errno == EINTR;
    if (result == 0) return true;
    if (!(fd.revents & POLLIN)) return false;
    char tokens[64];
    const auto n = ::read(fd.fd, tokens, sizeof(tokens));
    return n > 0 || (n < 0 && (errno == EINTR || errno == EAGAIN));
}

bool remove_pipes(const std::string& name) noexcept {
    try {
        const auto dir = directory();
        if (!private_dir(dir)) return errno == ENOENT;
        bool ok = true;
        for (const auto role : {Waiter::pipe_reader, Waiter::pipe_writer}) {
            const auto path = fifo_path(dir, name, role);
            struct stat info{};
            if (::lstat(path.c_str(), &info) == 0) {
                if (!owned_fifo(info) || (::unlink(path.c_str()) != 0 && errno != ENOENT)) ok = false;
            } else if (errno != ENOENT) {
                ok = false;
            }
        }
        return ok;
    } catch (...) {
        return false;
    }
}

} // namespace shm_ring_lab::detail::platform
