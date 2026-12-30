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

enum class Notification { automatic, native, pipe, poll };

// Local to this handle. Zero spin parks immediately. Automatic preserves
// the original convention that a positive poll interval selects polling.
struct WaitOptions {
    std::uint32_t spin_us = 50;
    std::uint32_t poll_interval_us = 0;
    Notification notification = Notification::automatic;

    // Resolve defaults and reject contradictory settings before attaching.
    WaitOptions resolved() const;
};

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
    would_block,
    empty,
    budget_too_small,
};

const char* to_string(Status status) noexcept;

// The message owns a copy and is meaningful only when status is ok.
struct ReceiveResult {
    Status status = Status::timeout;
    Message message;
};

struct PollResult {
    Status status = Status::empty;
    std::vector<Message> messages;
    std::size_t payload_bytes = 0;
};

// Queue occupancy is shared. Writer history belongs to this Session handle.
// Use a single writing handle throughout the session for complete history.
struct QueueStats {
    Status status = Status::would_block;
    std::uint32_t queued_frames = 0;
    std::size_t queued_bytes = 0;
    std::uint32_t writer_peak_frames = 0;
    std::size_t writer_peak_bytes = 0;
    std::uint64_t writer_full_events = 0;
    bool writer_closed = false;
    // Per handle, across both roles. Counts post-spin queue wait attempts,
    // including timed retries and waits that return immediately.
    std::uint64_t wait_calls = 0;
};

// One Session describes one SPSC direction. Shared bytes are copied into and
// out of the bounded ring; no process-local pointers cross the mapping.
class Session {
public:
    static Session create(const std::string& name, Options options = {}, WaitOptions wait = {});
    static Session open(const std::string& name, WaitOptions wait = {});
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

    // One attempt. Lock contention returns would_block in either direction.
    // A full ring also returns would_block. Only ok publishes a frame.
    [[nodiscard]] Status try_send(std::span<const std::byte> bytes);
    [[nodiscard]] Status try_send(const Message& message);
    // empty means the open ring was inspected and had no frame. A frame
    // above max_bytes stays queued and returns budget_too_small. Zero bytes
    // of budget still admits a zero-length frame.
    [[nodiscard]] ReceiveResult try_receive(std::size_t max_bytes = SIZE_MAX);

    // Binding helpers. inspect_* report the next payload size without
    // consuming the frame. copy_* write into caller storage under the ring
    // lock and consume only after every copy succeeds. receive(),
    // try_receive() and poll() keep their existing Message allocations.
    struct FramePeek {
        Status status = Status::timeout;
        std::size_t size = 0;
    };
    [[nodiscard]] FramePeek inspect_receive(std::chrono::milliseconds timeout);
    [[nodiscard]] FramePeek try_inspect_receive(std::size_t max_bytes = SIZE_MAX);
    // dest must be at least the payload size. copied is set only on ok.
    [[nodiscard]] Status copy_receive(std::span<std::byte> dest, std::size_t& copied,
                                      std::chrono::milliseconds timeout,
                                      std::size_t max_bytes = SIZE_MAX);
    [[nodiscard]] Status try_copy_receive(std::span<std::byte> dest, std::size_t& copied,
                                          std::size_t max_bytes = SIZE_MAX);

    struct PollPeek {
        Status status = Status::empty;
        std::vector<std::size_t> sizes;
        std::size_t payload_bytes = 0;
    };
    [[nodiscard]] PollPeek inspect_poll(std::size_t max_frames, std::size_t max_bytes);
    // dests must match the inspected prefix. A mismatch consumes nothing.
    [[nodiscard]] Status copy_poll(std::span<std::span<std::byte>> dests,
                                   std::size_t max_frames, std::size_t max_bytes);

    // Allocate-under-lock helpers for bindings. alloc is invoked with the ring
    // lock held after the payload size is known. A null return consumes nothing.
    using ReceiveAlloc = std::byte* (*)(void* context, std::size_t size);
    [[nodiscard]] Status receive_alloc(std::chrono::milliseconds timeout, ReceiveAlloc alloc,
                                       void* context, std::size_t& copied);
    [[nodiscard]] Status try_receive_alloc(std::size_t max_bytes, ReceiveAlloc alloc,
                                           void* context, std::size_t& copied);
    [[nodiscard]] Status poll_alloc(std::size_t max_frames, std::size_t max_bytes, ReceiveAlloc alloc,
                                    void* context, std::size_t& frames, std::size_t& payload_bytes);

    // One lock attempt. Return the longest FIFO prefix within both bounds.
    // max_frames must be positive. A partial batch is ok, and the next frame
    // stays queued. An oversized first frame returns budget_too_small.
    [[nodiscard]] PollResult poll(std::size_t max_frames, std::size_t max_bytes);

    // One lock attempt, no role claim. Scans queued lengths, never payloads.
    // Inspect the fields only on ok. Full events count send calls that saw a
    // full ring at least once, including calls that subsequently succeeded.
    [[nodiscard]] QueueStats try_stats() const;

    // Stops new writes. The reader drains queued messages before receiving
    // Status::closed.
    Status close_writer(std::chrono::milliseconds timeout = std::chrono::seconds(1));

    Options options() const noexcept;
    WaitOptions wait_options() const noexcept;

private:
    ReceiveResult receive_impl(std::chrono::milliseconds timeout, std::size_t max_bytes);
    FramePeek receive_view(std::chrono::milliseconds timeout, std::size_t max_bytes,
                           std::span<std::byte> dest, bool consume, bool map_empty_to_timeout);
    struct Impl;
    explicit Session(std::unique_ptr<Impl> impl) noexcept;
    std::unique_ptr<Impl> impl_;
};

// The supervisor creates and retains both sessions. Peers open them in
// opposite order. Closing the outgoing writer leaves incoming usable.
class Duplex {
public:
    static Duplex open(const std::string& outgoing_name, const std::string& incoming_name,
                       WaitOptions outgoing_wait = {}, WaitOptions incoming_wait = {});
    Session& outgoing() noexcept { return outgoing_; }
    Session& incoming() noexcept { return incoming_; }

private:
    Duplex(Session outgoing, Session incoming) noexcept;
    Session outgoing_;
    Session incoming_;
};

} // namespace shm_ring_lab
