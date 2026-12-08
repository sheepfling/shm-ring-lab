#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace shm_ring_lab {

using Message = std::vector<std::uint8_t>;

struct Options {
    std::uint32_t capacity = 16;
    std::uint32_t max_payload_bytes = 4096;
};

// Results describe ring operations, not application acknowledgments.
// 'timeout' does not diagnose peer death. 'closed' is graceful writer close
// (after drain when receiving); 'peer_failed' means this session is unusable.
enum class Status {
    ok,
    timeout,
    closed,
    too_large,
    invalid_argument,
    invalid_frame,
    role_in_use,
    peer_failed,
};

const char* to_string(Status status) noexcept;

// The message owns a copy and is meaningful only when status is ok.
struct ReceiveResult {
    Status status = Status::timeout;
    Message message;
};

// One Session describes one SPSC direction. Shared bytes are copied into and
// out of the bounded ring; no process-local pointers cross the mapping.
class Session {
public:
    static Session create(const std::string& name, Options options = {});
    static Session open(const std::string& name);
    // Explicit lifecycle operation only: this cannot detect remote mappings.
    // On POSIX, unlinking while a peer is mapped leaves that peer on the old
    // object and permits a same-name create to split the session namespace.
    // Call only after all peers have exited and can no longer open the name.
    // Windows names disappear after the final mapping/mutex handles close.
    static bool remove(const std::string& name) noexcept;

    Session(Session&&) noexcept;
    Session& operator=(Session&&) noexcept;
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
    ~Session();

    // A session has one writer process and one reader process. Claiming early
    // is useful for readiness handshakes; send/receive also claim implicitly.
    Status claim_writer(std::chrono::milliseconds timeout = std::chrono::seconds(1));
    Status claim_reader(std::chrono::milliseconds timeout = std::chrono::seconds(1));

    // Bytes are copied synchronously. Keep the view valid until send returns.
    // An empty view sends a valid zero-byte message. A nonpositive timeout
    // makes a nonblocking attempt; it does not wait for space or the lock.
    Status send(std::span<const std::byte> bytes, std::chrono::milliseconds timeout);
    Status send(const Message& message, std::chrono::milliseconds timeout);
    ReceiveResult receive(std::chrono::milliseconds timeout);
    // Stops new writes. The reader drains queued messages before receiving
    // Status::closed.
    Status close_writer(std::chrono::milliseconds timeout = std::chrono::seconds(1));

    Options options() const noexcept;

private:
    struct Impl;
    explicit Session(std::unique_ptr<Impl> impl) noexcept;
    std::unique_ptr<Impl> impl_;
};

} // namespace shm_ring_lab
