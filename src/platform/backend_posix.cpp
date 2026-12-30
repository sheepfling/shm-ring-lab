#include "backend.hpp"

#include <cerrno>
#include <fcntl.h>
#include <semaphore.h>
#include <algorithm>
#include <thread>
#include <chrono>
#include <string>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#if defined(__linux__)
#include <linux/futex.h>
#include <sys/syscall.h>
#elif defined(__APPLE__) && __has_include(<os/os_sync_wait_on_address.h>)
#include <os/os_sync_wait_on_address.h>
#define SHUTTLE_DARWIN_ADDRESS_WAIT 1
#endif

namespace shm_ring_lab::detail::platform {
namespace {

constexpr std::size_t kMaxRegionSize = 64U * 1024U * 1024U;

std::string shared_memory_name(const std::string& name) {
    return "/srl_" + name;
}

std::string semaphore_name(const std::string& name) {
    return "/srlm_" + name;
}

void close_partial(Mapping& mapping) noexcept {
    // Once O_EXCL publishes the shm name, do not unlink it on later failure.
    // An opener may already hold the old object; reusing the name could split
    // that peer from a newly created mapping.
    close(mapping);
}

} // namespace

Mapping create(const std::string& canonical_name, std::size_t bytes) {
    if (bytes == 0 || bytes > kMaxRegionSize) {
        throw std::runtime_error("requested shared-memory region is outside the 64 MiB limit");
    }
    const auto shm_name = shared_memory_name(canonical_name);
    const auto sem_name = semaphore_name(canonical_name);
    Mapping mapping;
    mapping.name = canonical_name;
    const int fd = ::shm_open(shm_name.c_str(), O_CREAT | O_EXCL | O_RDWR, 0600);
    if (fd < 0) {
        throw std::runtime_error("shm_open(create) failed for session '" + canonical_name + "' (errno " + std::to_string(errno) + ")");
    }
    mapping.object_handle = fd;
    mapping.mapped_size = bytes;
    if (::ftruncate(fd, static_cast<off_t>(bytes)) != 0) {
        const int error = errno;
        close_partial(mapping);
        throw std::runtime_error("ftruncate failed (errno " + std::to_string(error) + ")");
    }
    mapping.address = ::mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (mapping.address == MAP_FAILED) {
        mapping.address = nullptr;
        const int error = errno;
        close_partial(mapping);
        throw std::runtime_error("mmap failed (errno " + std::to_string(error) + ")");
    }
    auto* semaphore = ::sem_open(sem_name.c_str(), O_CREAT | O_EXCL, 0600, 1);
    if (semaphore == SEM_FAILED) {
        const int error = errno;
        close_partial(mapping);
        throw std::runtime_error("sem_open(create) failed (errno " + std::to_string(error) + ")");
    }
    mapping.sync_handle = semaphore;
    return mapping;
}

Mapping open(const std::string& canonical_name, std::size_t initial_bytes) {
    if (initial_bytes == 0 || initial_bytes > kMaxRegionSize) {
        throw std::runtime_error("invalid initial mapping size");
    }
    const auto shm_name = shared_memory_name(canonical_name);
    const auto sem_name = semaphore_name(canonical_name);
    Mapping mapping;
    mapping.name = canonical_name;
    const int fd = ::shm_open(shm_name.c_str(), O_RDWR, 0600);
    if (fd < 0) {
        if (errno == ENOENT) throw NotReady("shared-memory name is not published yet");
        throw std::runtime_error("shm_open(open) failed for session '" + canonical_name + "' (errno " + std::to_string(errno) + ")");
    }
    mapping.object_handle = fd;
    struct stat info{};
    if (::fstat(fd, &info) != 0) {
        const int error = errno;
        close(mapping);
        throw std::runtime_error("fstat(shared memory) failed (errno " + std::to_string(error) + ")");
    }
    if (info.st_size == 0) {
        close(mapping);
        throw NotReady("shared-memory creator has not sized the object yet");
    }
    if (info.st_size < 0 || static_cast<std::uint64_t>(info.st_size) > kMaxRegionSize) {
        close(mapping);
        throw std::runtime_error("shared-memory file has an invalid size");
    }
    mapping.mapped_size = static_cast<std::size_t>(info.st_size);
    mapping.address = ::mmap(nullptr, mapping.mapped_size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (mapping.address == MAP_FAILED) {
        mapping.address = nullptr;
        const int error = errno;
        close(mapping);
        throw std::runtime_error("mmap(open) failed (errno " + std::to_string(error) + ")");
    }
    auto* semaphore = ::sem_open(sem_name.c_str(), 0);
    if (semaphore == SEM_FAILED) {
        const int error = errno;
        close(mapping);
        if (error == ENOENT) throw NotReady("synchronization name is not published yet");
        throw std::runtime_error("sem_open(open) failed (errno " + std::to_string(error) + ")");
    }
    mapping.sync_handle = semaphore;
    return mapping;
}

bool ensure_mapped_size(Mapping& mapping, std::size_t required_bytes) noexcept {
    return required_bytes <= mapping.mapped_size && required_bytes <= kMaxRegionSize;
}

void close(Mapping& mapping) noexcept {
    mapping.pipes.reset();
    if (mapping.sync_handle != nullptr) {
        (void)::sem_close(static_cast<sem_t*>(mapping.sync_handle));
        mapping.sync_handle = nullptr;
    }
    if (mapping.address != nullptr) {
        (void)::munmap(mapping.address, mapping.mapped_size);
        mapping.address = nullptr;
    }
    if (mapping.object_handle >= 0) {
        (void)::close(static_cast<int>(mapping.object_handle));
        mapping.object_handle = -1;
    }
    mapping.mapped_size = 0;
}

bool remove(const std::string& canonical_name) noexcept {
    bool okay = remove_pipes(canonical_name);
    if (::shm_unlink(shared_memory_name(canonical_name).c_str()) != 0 && errno != ENOENT) okay = false;
    if (::sem_unlink(semaphore_name(canonical_name).c_str()) != 0 && errno != ENOENT) okay = false;
    return okay;
}

LockResult lock_for(Mapping& mapping, std::chrono::milliseconds timeout) noexcept {
    if (mapping.sync_handle == nullptr) return LockResult::failed;
    auto* semaphore = static_cast<sem_t*>(mapping.sync_handle);
    if (timeout < std::chrono::milliseconds::zero()) timeout = std::chrono::milliseconds::zero();
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    unsigned retries = 0;
    bool first_attempt = true;
    for (;;) {
        if (!first_attempt && std::chrono::steady_clock::now() >= deadline) return LockResult::timeout;
        first_attempt = false;
        const int result = ::sem_trywait(semaphore);
        if (result == 0) return LockResult::acquired;
        if (errno == EINTR) continue;
        if (errno != EAGAIN) return LockResult::failed;
        if (std::chrono::steady_clock::now() >= deadline) return LockResult::timeout;
        // A spinner can briefly race the publisher for the lock. Avoid a
        // millisecond sleep for a critical section that is already ending.
        if (++retries <= 32) {
            std::this_thread::yield();
            continue;
        }
        std::this_thread::sleep_for(std::min(std::chrono::milliseconds(1),
            std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now())));
    }
}

bool wait_for_change(Mapping&, std::uint32_t& word, Waiter role,
                     std::chrono::nanoseconds timeout) noexcept {
    const auto expected = static_cast<std::uint32_t>(role);
#if defined(__linux__)
    const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(timeout);
    const timespec ts{static_cast<time_t>(seconds.count()),
                      static_cast<long>((timeout - seconds).count())};
    const auto result = ::syscall(SYS_futex, &word, FUTEX_WAIT, expected, &ts, nullptr, 0);
    return result == 0 || errno == EAGAIN || errno == EINTR || errno == ETIMEDOUT;
#else
#if defined(SHUTTLE_DARWIN_ADDRESS_WAIT)
    if (__builtin_available(macOS 14.4, *)) {
        const int result = os_sync_wait_on_address_with_timeout(
            &word, expected, sizeof(word), OS_SYNC_WAIT_ON_ADDRESS_SHARED,
            OS_CLOCK_MACH_ABSOLUTE_TIME, static_cast<std::uint64_t>(timeout.count()));
        return result >= 0 || errno == EINTR || errno == ETIMEDOUT || errno == EFAULT;
    }
#else
    (void)word;
    (void)expected;
#endif
    // Preserve older deployment targets without a shared address wait API.
    std::this_thread::sleep_for(std::min(timeout, std::chrono::nanoseconds(1000000)));
    return true;
#endif
}

void notify(Mapping&, std::uint32_t& word, Waiter) noexcept {
#if defined(__linux__)
    (void)::syscall(SYS_futex, &word, FUTEX_WAKE, 1, nullptr, nullptr, 0);
#elif defined(SHUTTLE_DARWIN_ADDRESS_WAIT)
    if (__builtin_available(macOS 14.4, *)) {
        (void)os_sync_wake_by_address_all(&word, sizeof(word), OS_SYNC_WAKE_BY_ADDRESS_SHARED);
    }
#else
    (void)word;
#endif
}

void unlock(Mapping& mapping) noexcept {
    if (mapping.sync_handle != nullptr) {
        (void)::sem_post(static_cast<sem_t*>(mapping.sync_handle));
    }
}

std::uint64_t process_id() noexcept {
    return static_cast<std::uint64_t>(::getpid());
}

const char* backend_name() noexcept {
#if defined(__APPLE__)
    return "POSIX shm_open + named semaphore (macOS)";
#else
    return "POSIX shm_open + named semaphore";
#endif
}

} // namespace shm_ring_lab::detail::platform
