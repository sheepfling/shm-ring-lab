#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>

namespace shm_ring_lab::detail::platform {

struct PipeSignals;

struct Mapping {
    std::string name;
    std::shared_ptr<PipeSignals> pipes;
    void* address = nullptr;
    std::size_t mapped_size = 0;
    std::intptr_t object_handle = -1;
    void* sync_handle = nullptr;
#ifdef _WIN32
    void* readable = nullptr;
    void* writable = nullptr;
#endif
};

enum class Waiter : std::uint32_t { none, reader, writer, pipe_reader, pipe_writer };

// Prepare before publishing the registration. Only the waiting handle
// selects a backend. The signalling peer follows the registered role.
bool prepare_pipe(Mapping&, Waiter) noexcept;
bool wait_pipe(Mapping&, Waiter, std::chrono::steady_clock::time_point deadline) noexcept;
void notify_pipe(Mapping&, Waiter) noexcept;
#ifndef _WIN32
bool remove_pipes(const std::string& name) noexcept;
#endif

// Wait only if the registration made under the ring lock is still current.
// A wake, interrupt or timeout always requires the caller to recheck.
bool wait_for_change(Mapping&, std::uint32_t& word, Waiter,
                     std::chrono::nanoseconds timeout) noexcept;
void notify(Mapping&, std::uint32_t& word, Waiter) noexcept;

enum class LockResult { acquired, timeout, abandoned, failed };

class NotReady final : public std::runtime_error {
public:
    explicit NotReady(const std::string& message) : std::runtime_error(message) {}
};

Mapping create(const std::string& canonical_name, std::size_t bytes);
Mapping open(const std::string& canonical_name, std::size_t initial_bytes);
bool ensure_mapped_size(Mapping& mapping, std::size_t required_bytes) noexcept;
void close(Mapping& mapping) noexcept;
bool remove(const std::string& canonical_name) noexcept;
LockResult lock_for(Mapping& mapping, std::chrono::milliseconds timeout) noexcept;
void unlock(Mapping& mapping) noexcept;
std::uint64_t process_id() noexcept;
const char* backend_name() noexcept;

} // namespace shm_ring_lab::detail::platform
