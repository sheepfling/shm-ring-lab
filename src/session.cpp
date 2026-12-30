#include "shm_ring_lab/session.hpp"

#include "platform/backend.hpp"
#include "protocol.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <new>
#include <stdexcept>
#include <thread>
#include <utility>

namespace shm_ring_lab {
namespace {

using Clock = std::chrono::steady_clock;
constexpr auto kMaximumOperationTimeout = std::chrono::hours(24);
using detail::platform::Waiter;

std::string canonicalize_name(const std::string& name) {
    // 24 characters keeps the derived POSIX shm/semaphore names within the
    // short-name limits used by older Darwin systems.
    if (name.empty() || name.size() > 24) {
        throw std::invalid_argument("session name must contain 1 to 24 ASCII letters, digits, '_' or '-'");
    }
    std::string canonical;
    canonical.reserve(name.size());
    for (unsigned char ch : name) {
        const bool upper = ch >= 'A' && ch <= 'Z';
        const bool lower = ch >= 'a' && ch <= 'z';
        const bool digit = ch >= '0' && ch <= '9';
        if (!(upper || lower || digit || ch == '_' || ch == '-')) {
            throw std::invalid_argument("session name must contain only ASCII letters, digits, '_' or '-'");
        }
        canonical.push_back(static_cast<char>(upper ? ch + ('a' - 'A') : ch));
    }
    return canonical;
}

Clock::time_point deadline_from(std::chrono::milliseconds timeout) noexcept {
    if (timeout < std::chrono::milliseconds::zero()) {
        timeout = std::chrono::milliseconds::zero();
    }
    const auto maximum = std::chrono::duration_cast<std::chrono::milliseconds>(kMaximumOperationTimeout);
    timeout = std::min(timeout, maximum);
    return Clock::now() + timeout;
}

std::chrono::milliseconds bounded_timeout(std::chrono::milliseconds timeout) noexcept {
    if (timeout < std::chrono::milliseconds::zero()) return std::chrono::milliseconds::zero();
    const auto maximum = std::chrono::duration_cast<std::chrono::milliseconds>(kMaximumOperationTimeout);
    return std::min(timeout, maximum);
}

std::chrono::milliseconds remaining_until(Clock::time_point deadline) noexcept {
    const auto now = Clock::now();
    if (now >= deadline) {
        return std::chrono::milliseconds::zero();
    }
    auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now);
    if (remaining == std::chrono::milliseconds::zero()) {
        remaining = std::chrono::milliseconds(1);
    }
    return remaining;
}

detail::platform::LockResult lock_until(detail::platform::Mapping& mapping,
                                        Clock::time_point deadline,
                                        bool allow_nonblocking_try = false) noexcept {
    for (;;) {
        if (Clock::now() >= deadline) {
            if (!allow_nonblocking_try) return detail::platform::LockResult::timeout;
            const auto result = detail::platform::lock_for(mapping, std::chrono::milliseconds::zero());
            return result;
        }
        const auto remaining = remaining_until(deadline);
        const auto slice = std::min(remaining, std::chrono::milliseconds(10));
        const auto result = detail::platform::lock_for(mapping, slice);
        if (result == detail::platform::LockResult::timeout) {
            if (Clock::now() >= deadline) return result;
            continue;
        }
        if (Clock::now() >= deadline && result == detail::platform::LockResult::acquired) {
            detail::platform::unlock(mapping);
            return detail::platform::LockResult::timeout;
        }
        // Preserve Windows WAIT_ABANDONED even if the scheduler returned it
        // just after the deadline; hiding it as a timeout would make the
        // already-acquired mutex appear healthy to the next caller.
        return result;
    }
}

struct Guard {
    detail::platform::Mapping* mapping = nullptr;
    Guard() noexcept = default;
    explicit Guard(detail::platform::Mapping& value) noexcept : mapping(&value) {}
    Guard(const Guard&) = delete;
    Guard& operator=(const Guard&) = delete;
    ~Guard() { if (mapping != nullptr) detail::platform::unlock(*mapping); }
};

// All registration changes and OS signals occur under the ring lock.
// A timed-out registration can cause one redundant signal. The next
// operation always rechecks the queue, even after a successful wake.
void wake(detail::platform::Mapping& mapping, detail::SharedHeader& header) noexcept {
    const auto role = static_cast<Waiter>(std::exchange(header.waiter, 0U));
    if (role == Waiter::pipe_reader || role == Waiter::pipe_writer) {
        detail::platform::notify_pipe(mapping, role);
    } else if (role == Waiter::reader || role == Waiter::writer) {
        detail::platform::notify(mapping, header.waiter, role);
    }
}

void fail(detail::platform::Mapping& mapping, detail::SharedHeader& header) noexcept {
    header.failed = 1;
    wake(mapping, header);
}

struct QueueWait {
    Clock::time_point deadline;
    WaitOptions options;
    std::uint64_t& calls;
    Clock::time_point spin_end{};

    Status retry(Guard& guard, detail::SharedHeader& header, Waiter role) noexcept {
        const auto now = Clock::now();
        if (now >= deadline) return Status::timeout;
        if (spin_end == Clock::time_point{}) {
            spin_end = now + std::chrono::microseconds(options.spin_us);
        }
        const bool spin = now < spin_end;
        const bool park = !spin && options.notification != Notification::poll;
        if (park) {
            if (options.notification == Notification::pipe) {
                role = role == Waiter::reader ? Waiter::pipe_reader : Waiter::pipe_writer;
                if (!detail::platform::prepare_pipe(*guard.mapping, role)) return Status::peer_failed;
            }
            header.waiter = static_cast<std::uint32_t>(role);
        }
        if (!spin) ++calls;
        auto& mapping = *std::exchange(guard.mapping, nullptr);
        detail::platform::unlock(mapping);
        if (spin) return Status::ok;

        const auto left = std::chrono::duration_cast<std::chrono::nanoseconds>(deadline - Clock::now());
        if (left.count() <= 0) return Status::timeout;
        if (park) {
            const bool ok = options.notification == Notification::pipe
                ? detail::platform::wait_pipe(mapping, role, deadline)
                : detail::platform::wait_for_change(mapping, header.waiter, role, left);
            if (!ok) return Status::peer_failed;
        } else {
            const std::chrono::nanoseconds interval = std::chrono::microseconds(options.poll_interval_us);
            std::this_thread::sleep_for(std::min(interval, left));
        }
        return Status::ok;
    }
};

Status validate_locked_state(detail::platform::Mapping& mapping,
                             detail::SharedHeader& header,
                             Options expected) noexcept {
    if (header.failed > 1 || header.writer_closed > 1 || header.waiter > static_cast<std::uint32_t>(Waiter::pipe_writer) ||
        header.magic != detail::kProtocolMagic ||
        header.protocol_version != detail::kProtocolVersion ||
        header.header_size != sizeof(detail::SharedHeader) ||
        header.capacity != expected.capacity ||
        header.max_payload_bytes != expected.max_payload_bytes) {
        fail(mapping, header);
        return Status::invalid_frame;
    }
    if (header.failed == 1) return Status::peer_failed;

    std::size_t required_size = 0;
    if (header.capacity < 2 || header.capacity > detail::kMaxCapacity ||
        header.max_payload_bytes == 0 || header.max_payload_bytes > detail::kMaxPayloadBytes ||
        !detail::compute_mapping_size(header.capacity, header.max_payload_bytes, required_size) ||
        header.mapping_size != required_size || required_size > mapping.mapped_size ||
        header.read_index >= header.capacity || header.write_index >= header.capacity ||
        header.count > header.capacity ||
        header.write_index != (header.read_index + header.count) % header.capacity) {
        fail(mapping, header);
        return Status::invalid_frame;
    }
    return Status::ok;
}

Status claim(detail::platform::Mapping& mapping,
             detail::SharedHeader& header,
             std::uint64_t& owner_pid,
             Options expected,
             std::chrono::milliseconds timeout) {
    const auto bounded = bounded_timeout(timeout);
    const auto lock_result = lock_until(mapping, deadline_from(bounded), bounded == std::chrono::milliseconds::zero());
    if (lock_result == detail::platform::LockResult::timeout) {
        return Status::timeout;
    }
    if (lock_result == detail::platform::LockResult::failed) {
        return Status::peer_failed;
    }
    Guard guard(mapping);
    if (lock_result == detail::platform::LockResult::abandoned) {
        fail(mapping, header);
        return Status::peer_failed;
    }
    const auto state = validate_locked_state(mapping, header, expected);
    if (state != Status::ok) return state;
    const auto current_pid = detail::platform::process_id();
    if (owner_pid == 0) {
        owner_pid = current_pid;
        return Status::ok;
    }
    return owner_pid == current_pid ? Status::ok : Status::role_in_use;
}

std::size_t validate_header(const detail::platform::Mapping& mapping, bool require_full_mapping) {
    if (mapping.address == nullptr || mapping.mapped_size < sizeof(detail::SharedHeader)) {
        throw std::runtime_error("shared-memory region is smaller than a protocol header");
    }
    const auto& header = *static_cast<const detail::SharedHeader*>(mapping.address);
    if (header.magic != detail::kProtocolMagic ||
        header.protocol_version != detail::kProtocolVersion ||
        header.header_size != sizeof(detail::SharedHeader)) {
        throw std::runtime_error("shared-memory protocol header is missing or incompatible");
    }
    if (header.capacity < 2 || header.capacity > detail::kMaxCapacity ||
        header.max_payload_bytes == 0 || header.max_payload_bytes > detail::kMaxPayloadBytes) {
        throw std::runtime_error("shared-memory protocol has invalid capacity limits");
    }
    std::size_t required_size = 0;
    if (!detail::compute_mapping_size(header.capacity, header.max_payload_bytes, required_size) ||
        header.mapping_size != required_size ||
        (require_full_mapping && required_size > mapping.mapped_size)) {
        throw std::runtime_error("shared-memory protocol layout size is invalid");
    }
    return required_size;
}

} // namespace

WaitOptions WaitOptions::resolved() const {
    auto result = *this;
    if (notification == Notification::automatic) {
        result.notification = poll_interval_us ? Notification::poll : Notification::native;
    }
    switch (result.notification) {
    case Notification::native:
    case Notification::pipe:
        if (poll_interval_us) throw std::invalid_argument("poll_interval_us requires polling");
        break;
    case Notification::poll:
        if (!poll_interval_us) result.poll_interval_us = 1000;
        break;
    default:
        throw std::invalid_argument("invalid notification backend");
    }
    return result;
}

struct Session::Impl {
    detail::platform::Mapping mapping;
    detail::SharedHeader* header = nullptr;
    Options configured_options{};
    WaitOptions wait{};

    // For each occupied slot, remember the running payload total before
    // publishing it. Subtracting the prefix at the current head accounts
    // for any number of remote reads without scanning on the send path.
    std::vector<std::uint64_t> bytes_before;
    std::uint64_t published_bytes = 0;
    std::uint32_t peak_frames = 0;
    std::size_t peak_bytes = 0;
    std::uint64_t full_events = 0;
    std::uint64_t wait_calls = 0;

    Status try_lock(Guard& guard) {
        const auto result = detail::platform::lock_for(mapping, std::chrono::milliseconds::zero());
        if (result == detail::platform::LockResult::timeout) return Status::would_block;
        if (result == detail::platform::LockResult::failed) return Status::peer_failed;
        guard.mapping = &mapping;
        if (result == detail::platform::LockResult::abandoned) {
            fail(mapping, *header);
            return Status::peer_failed;
        }
        return validate_locked_state(mapping, *header, configured_options);
    }

    // Caller holds the lock and has validated the header and queue bounds.
    Status frame_at(std::uint32_t index, std::span<const std::uint8_t>& payload) {
        const auto offset = detail::slot_offset(index, header->max_payload_bytes);
        const auto* slot = static_cast<const std::uint8_t*>(mapping.address) + offset;
        std::uint32_t size = 0;
        std::memcpy(&size, slot, sizeof(size));
        if (size > header->max_payload_bytes) {
            fail(mapping, *header);
            return Status::invalid_frame;
        }
        payload = {slot + sizeof(size), size};
        return Status::ok;
    }

    explicit Impl(detail::platform::Mapping value, Options options, WaitOptions policy)
        : mapping(value), configured_options(options), wait(policy) {
        header = static_cast<detail::SharedHeader*>(mapping.address);
    }
    ~Impl() { detail::platform::close(mapping); }
};

Session::Session(std::unique_ptr<Impl> impl) noexcept : impl_(std::move(impl)) {}
Session::Session(Session&&) noexcept = default;
Session& Session::operator=(Session&&) noexcept = default;
Session::~Session() = default;

Session Session::create(const std::string& name, Options options, WaitOptions wait) {
    wait = wait.resolved();
    const auto canonical_name = canonicalize_name(name);
    if (options.capacity < 2 || options.capacity > detail::kMaxCapacity) {
        throw std::invalid_argument("capacity must be between 2 and 4096 slots");
    }
    if (options.max_payload_bytes == 0 || options.max_payload_bytes > detail::kMaxPayloadBytes) {
        throw std::invalid_argument("max_payload_bytes must be between 1 and 1048576");
    }
    std::size_t mapping_size = 0;
    if (!detail::compute_mapping_size(options.capacity, options.max_payload_bytes, mapping_size)) {
        throw std::invalid_argument("requested ring exceeds the 64 MiB mapping limit");
    }

    auto mapping = detail::platform::create(canonical_name, mapping_size);
    std::unique_ptr<Impl> impl;
    try {
        impl = std::make_unique<Impl>(mapping, options, wait);
        const auto lock_result = lock_until(mapping, Clock::now() + std::chrono::seconds(1));
        if (lock_result == detail::platform::LockResult::timeout ||
            lock_result == detail::platform::LockResult::failed) {
            throw std::runtime_error("could not acquire the new session initialization lock");
        }
        Guard guard(mapping);
        if (lock_result == detail::platform::LockResult::abandoned) {
            throw std::runtime_error("new session synchronization object was unexpectedly abandoned");
        }
        auto* header = new (mapping.address) detail::SharedHeader{};
        header->protocol_version = detail::kProtocolVersion;
        header->header_size = static_cast<std::uint32_t>(sizeof(detail::SharedHeader));
        header->mapping_size = mapping_size;
        header->capacity = options.capacity;
        header->max_payload_bytes = options.max_payload_bytes;
        // Publish the ready marker last while holding the named lock. Openers
        // serialize on that same lock and retry while magic remains zero.
        header->magic = detail::kProtocolMagic;
    } catch (...) {
        if (impl) impl.reset();
        else detail::platform::close(mapping);
        // Keep a possibly published partial namespace reserved. Unlinking here
        // could split peers that opened it during initialization; cleanup is an
        // explicit caller action after confirming no peer remains mapped.
        throw;
    }
    return Session(std::move(impl));
}

Session Session::open(const std::string& name, WaitOptions wait) {
    wait = wait.resolved();
    const auto canonical_name = canonicalize_name(name);
    const auto deadline = Clock::now() + std::chrono::seconds(2);
    detail::platform::Mapping mapping;
    for (;;) {
        try {
            mapping = detail::platform::open(canonical_name, sizeof(detail::SharedHeader));
            break;
        } catch (const detail::platform::NotReady&) {
            if (Clock::now() >= deadline) {
                throw std::runtime_error("timed out waiting for session names to be published");
            }
            std::this_thread::sleep_for(std::min(std::chrono::milliseconds(1), remaining_until(deadline)));
        }
    }
    bool ready = false;
    std::unique_ptr<Impl> impl;
    try {
        while (!ready) {
            const auto lock_result = lock_until(mapping, deadline);
            if (lock_result == detail::platform::LockResult::timeout) {
                throw std::runtime_error("timed out waiting for session initialization or synchronization");
            }
            if (lock_result == detail::platform::LockResult::failed) {
                throw std::runtime_error("session synchronization failed while opening");
            }
            Guard guard(mapping);
            if (lock_result == detail::platform::LockResult::abandoned) {
                if (mapping.mapped_size >= sizeof(detail::SharedHeader)) {
                    auto* header = static_cast<detail::SharedHeader*>(mapping.address);
                    if (header->magic == detail::kProtocolMagic &&
                        header->protocol_version == detail::kProtocolVersion &&
                        header->header_size == sizeof(detail::SharedHeader)) {
                        fail(mapping, *header);
                    }
                }
                throw std::runtime_error("session synchronization owner died; discard this session");
            }
            if (mapping.mapped_size < sizeof(detail::SharedHeader)) {
                throw std::runtime_error("shared-memory region is smaller than a protocol header");
            }
            auto* header = static_cast<detail::SharedHeader*>(mapping.address);
            if (header->magic == 0) {
                guard.mapping = nullptr;
                detail::platform::unlock(mapping);
            } else {
                const auto required_size = validate_header(mapping, false);
                if (!detail::platform::ensure_mapped_size(mapping, required_size)) {
                    throw std::runtime_error("shared-memory object is smaller than its declared layout");
                }
                const auto checked_size = validate_header(mapping, true);
                if (checked_size != required_size) {
                    throw std::runtime_error("shared-memory layout changed while opening");
                }
                const auto* initialized = static_cast<const detail::SharedHeader*>(mapping.address);
                impl = std::make_unique<Impl>(mapping,
                    Options{initialized->capacity, initialized->max_payload_bytes}, wait);
                ready = true;
            }
            if (!ready && Clock::now() >= deadline) {
                throw std::runtime_error("session header remained uninitialized");
            }
            if (!ready) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    } catch (...) {
        if (impl) impl.reset();
        else detail::platform::close(mapping);
        throw;
    }
    return Session(std::move(impl));
}

bool Session::remove(const std::string& name) noexcept {
    try {
        return detail::platform::remove(canonicalize_name(name));
    } catch (...) {
        return false;
    }
}

Status Session::claim_writer(std::chrono::milliseconds timeout) {
    if (!impl_) return Status::invalid_argument;
    return claim(impl_->mapping, *impl_->header, impl_->header->writer_pid,
                 impl_->configured_options, timeout);
}

Status Session::claim_reader(std::chrono::milliseconds timeout) {
    if (!impl_) return Status::invalid_argument;
    return claim(impl_->mapping, *impl_->header, impl_->header->reader_pid,
                 impl_->configured_options, timeout);
}

Status Session::send(const Message& message, std::chrono::milliseconds timeout) {
    return send(std::as_bytes(std::span{message}), timeout);
}

Status Session::send(std::span<const std::byte> bytes, std::chrono::milliseconds timeout) {
    if (!impl_) return Status::invalid_argument;
    if (bytes.size() > impl_->configured_options.max_payload_bytes) return Status::too_large;

    const auto deadline = deadline_from(timeout);
    QueueWait wait{deadline, impl_->wait, impl_->wait_calls};
    bool saw_full = false;
    for (;;) {
        const auto lock_result = lock_until(impl_->mapping, deadline, timeout <= std::chrono::milliseconds::zero());
        if (lock_result == detail::platform::LockResult::timeout) return Status::timeout;
        if (lock_result == detail::platform::LockResult::failed) return Status::peer_failed;
        Guard guard(impl_->mapping);
        if (lock_result == detail::platform::LockResult::abandoned) {
            fail(impl_->mapping, *impl_->header);
            return Status::peer_failed;
        }
        auto& header = *impl_->header;
        const auto state = validate_locked_state(impl_->mapping, header, impl_->configured_options);
        if (state != Status::ok) return state;
        const auto current_pid = detail::platform::process_id();
        if (header.writer_pid == 0) header.writer_pid = current_pid;
        if (header.writer_pid != current_pid) return Status::role_in_use;
        if (header.writer_closed != 0) return Status::closed;

        if (header.count < header.capacity) {
            if (impl_->bytes_before.empty()) impl_->bytes_before.resize(header.capacity);
            impl_->bytes_before[header.write_index] = impl_->published_bytes;
            // Publish in one critical section: write the frame before
            // advancing the index and making the slot visible via count.
            const auto offset = detail::slot_offset(header.write_index, header.max_payload_bytes);
            auto* slot = static_cast<std::uint8_t*>(impl_->mapping.address) + offset;
            const auto payload_size = static_cast<std::uint32_t>(bytes.size());
            std::memcpy(slot, &payload_size, sizeof(payload_size));
            if (!bytes.empty()) {
                std::memcpy(slot + sizeof(payload_size), bytes.data(), bytes.size());
            }
            header.write_index = (header.write_index + 1U) % header.capacity;
            ++header.count;
            impl_->published_bytes += payload_size;
            const auto queued = impl_->published_bytes - impl_->bytes_before[header.read_index];
            impl_->peak_bytes = std::max(impl_->peak_bytes, static_cast<std::size_t>(queued));
            impl_->peak_frames = std::max(impl_->peak_frames, header.count);
            wake(impl_->mapping, header);
            return Status::ok;
        }
        if (!saw_full) {
            ++impl_->full_events;
            saw_full = true;
        }
        const auto retry = wait.retry(guard, header, Waiter::writer);
        if (retry != Status::ok) return retry;
    }
}

Status Session::try_send(const Message& message) {
    return try_send(std::as_bytes(std::span{message}));
}

Status Session::try_send(std::span<const std::byte> bytes) {
    const auto status = send(bytes, std::chrono::milliseconds::zero());
    return status == Status::timeout ? Status::would_block : status;
}

ReceiveResult Session::try_receive(std::size_t max_bytes) {
    auto result = receive_impl(std::chrono::milliseconds::zero(), max_bytes);
    if (result.status == Status::timeout) result.status = Status::would_block;
    return result;
}

ReceiveResult Session::receive(std::chrono::milliseconds timeout) {
    auto result = receive_impl(timeout, SIZE_MAX);
    // Preserve the deadline API's original zero-timeout result.
    if (result.status == Status::empty) result.status = Status::timeout;
    return result;
}

namespace {

Session::FramePeek peek_from(Status status, std::size_t size = 0) {
    return Session::FramePeek{status, size};
}

} // namespace

// Shared wait/inspect path. consume copies into dest and advances the ring.
// dest may be empty only when consume is false or the payload is empty.
Session::FramePeek Session::receive_view(std::chrono::milliseconds timeout,
                                         std::size_t max_bytes, std::span<std::byte> dest, bool consume,
                                         bool map_empty_to_timeout) {
    if (!impl_) return peek_from(Status::invalid_argument);
    auto* impl = impl_.get();
    const auto deadline = deadline_from(timeout);
    QueueWait wait{deadline, impl->wait, impl->wait_calls};
    for (;;) {
        const auto lock_result = lock_until(impl->mapping, deadline, timeout <= std::chrono::milliseconds::zero());
        if (lock_result == detail::platform::LockResult::timeout) return peek_from(Status::timeout);
        if (lock_result == detail::platform::LockResult::failed) return peek_from(Status::peer_failed);
        Guard guard(impl->mapping);
        auto& header = *impl->header;
        if (lock_result == detail::platform::LockResult::abandoned) {
            fail(impl->mapping, header);
            return peek_from(Status::peer_failed);
        }
        const auto state = validate_locked_state(impl->mapping, header, impl->configured_options);
        if (state != Status::ok) return peek_from(state);
        const auto current_pid = detail::platform::process_id();
        if (header.reader_pid == 0) header.reader_pid = current_pid;
        if (header.reader_pid != current_pid) return peek_from(Status::role_in_use);

        if (header.count != 0) {
            std::span<const std::uint8_t> payload;
            const auto status = impl->frame_at(header.read_index, payload);
            if (status != Status::ok) return peek_from(status);
            if (payload.size() > max_bytes) return peek_from(Status::budget_too_small);
            if (!consume) return peek_from(Status::ok, payload.size());
            if (payload.size() > dest.size()) return peek_from(Status::budget_too_small);
            if (!payload.empty()) {
                std::memcpy(dest.data(), payload.data(), payload.size());
            }
            header.read_index = (header.read_index + 1U) % header.capacity;
            --header.count;
            wake(impl->mapping, header);
            return peek_from(Status::ok, payload.size());
        }
        if (header.writer_closed != 0) return peek_from(Status::closed);
        if (timeout <= std::chrono::milliseconds::zero()) {
            return peek_from(map_empty_to_timeout ? Status::timeout : Status::empty);
        }

        const auto retry = wait.retry(guard, header, Waiter::reader);
        if (retry != Status::ok) return peek_from(retry);
    }
}

Session::FramePeek Session::inspect_receive(std::chrono::milliseconds timeout) {
    return receive_view(timeout, SIZE_MAX, {}, false, true);
}

Session::FramePeek Session::try_inspect_receive(std::size_t max_bytes) {
    auto peek = receive_view(std::chrono::milliseconds::zero(), max_bytes, {}, false, false);
    if (peek.status == Status::timeout) peek.status = Status::would_block;
    return peek;
}

Status Session::copy_receive(std::span<std::byte> dest, std::size_t& copied,
                             std::chrono::milliseconds timeout, std::size_t max_bytes) {
    copied = 0;
    const auto result = receive_view(timeout, max_bytes, dest, true, true);
    if (result.status == Status::ok) copied = result.size;
    return result.status;
}

Status Session::try_copy_receive(std::span<std::byte> dest, std::size_t& copied, std::size_t max_bytes) {
    copied = 0;
    auto result = receive_view(std::chrono::milliseconds::zero(), max_bytes, dest, true, false);
    if (result.status == Status::timeout) result.status = Status::would_block;
    if (result.status == Status::ok) copied = result.size;
    return result.status;
}

Status Session::try_receive_alloc(std::size_t max_bytes, ReceiveAlloc alloc, void* context,
                                  std::size_t& copied) {
    copied = 0;
    if (!impl_ || alloc == nullptr) return Status::invalid_argument;
    Guard guard;
    const auto state = impl_->try_lock(guard);
    if (state != Status::ok) return state;
    auto& header = *impl_->header;
    const auto pid = detail::platform::process_id();
    if (header.reader_pid == 0) header.reader_pid = pid;
    if (header.reader_pid != pid) return Status::role_in_use;
    if (header.count == 0) return header.writer_closed ? Status::closed : Status::empty;

    std::span<const std::uint8_t> payload;
    const auto status = impl_->frame_at(header.read_index, payload);
    if (status != Status::ok) return status;
    if (payload.size() > max_bytes) return Status::budget_too_small;
    auto* dest = alloc(context, payload.size());
    if (dest == nullptr) return Status::invalid_argument;
    if (!payload.empty()) std::memcpy(dest, payload.data(), payload.size());
    header.read_index = (header.read_index + 1U) % header.capacity;
    --header.count;
    wake(impl_->mapping, header);
    copied = payload.size();
    return Status::ok;
}

Status Session::receive_alloc(std::chrono::milliseconds timeout, ReceiveAlloc alloc, void* context,
                              std::size_t& copied) {
    auto status = try_receive_alloc(SIZE_MAX, alloc, context, copied);
    if (timeout <= std::chrono::milliseconds::zero()) {
        if (status == Status::empty || status == Status::would_block) return Status::timeout;
        return status;
    }
    if (status != Status::would_block && status != Status::empty) return status;

    const auto deadline = deadline_from(timeout);
    for (;;) {
        status = try_receive_alloc(SIZE_MAX, alloc, context, copied);
        if (status != Status::would_block && status != Status::empty) return status;
        if (Clock::now() >= deadline) return Status::timeout;
        const auto inspected = inspect_receive(remaining_until(deadline));
        if (inspected.status != Status::ok) return inspected.status;
    }
}

Status Session::poll_alloc(std::size_t max_frames, std::size_t max_bytes, ReceiveAlloc alloc,
                           void* context, std::size_t& frames, std::size_t& payload_bytes) {
    frames = 0;
    payload_bytes = 0;
    if (!impl_ || max_frames == 0 || alloc == nullptr) return Status::invalid_argument;
    Guard guard;
    const auto state = impl_->try_lock(guard);
    if (state != Status::ok) return state;
    auto& header = *impl_->header;
    const auto pid = detail::platform::process_id();
    if (header.reader_pid == 0) header.reader_pid = pid;
    if (header.reader_pid != pid) return Status::role_in_use;
    if (header.count == 0) return header.writer_closed ? Status::closed : Status::empty;

    const auto limit = std::min<std::size_t>(max_frames, header.count);
    auto index = header.read_index;
    std::size_t taken = 0;
    std::size_t bytes = 0;
    for (std::size_t i = 0; i < limit; ++i) {
        std::span<const std::uint8_t> payload;
        const auto status = impl_->frame_at(index, payload);
        if (status != Status::ok) return status;
        if (payload.size() > max_bytes - bytes) {
            if (i == 0) return Status::budget_too_small;
            break;
        }
        auto* dest = alloc(context, payload.size());
        if (dest == nullptr) return Status::invalid_argument;
        if (!payload.empty()) std::memcpy(dest, payload.data(), payload.size());
        bytes += payload.size();
        ++taken;
        index = (index + 1U) % header.capacity;
    }
    header.read_index = index;
    header.count -= static_cast<std::uint32_t>(taken);
    wake(impl_->mapping, header);
    frames = taken;
    payload_bytes = bytes;
    return Status::ok;
}

ReceiveResult Session::receive_impl(std::chrono::milliseconds timeout, std::size_t max_bytes) {
    if (!impl_) return {Status::invalid_argument, {}};
    const auto deadline = deadline_from(timeout);
    QueueWait wait{deadline, impl_->wait, impl_->wait_calls};
    for (;;) {
        const auto lock_result = lock_until(impl_->mapping, deadline, timeout <= std::chrono::milliseconds::zero());
        if (lock_result == detail::platform::LockResult::timeout) return {Status::timeout, {}};
        if (lock_result == detail::platform::LockResult::failed) return {Status::peer_failed, {}};
        Guard guard(impl_->mapping);
        auto& header = *impl_->header;
        if (lock_result == detail::platform::LockResult::abandoned) {
            fail(impl_->mapping, header);
            return {Status::peer_failed, {}};
        }
        const auto state = validate_locked_state(impl_->mapping, header, impl_->configured_options);
        if (state != Status::ok) return {state, {}};
        const auto current_pid = detail::platform::process_id();
        if (header.reader_pid == 0) header.reader_pid = current_pid;
        if (header.reader_pid != current_pid) return {Status::role_in_use, {}};

        if (header.count != 0) {
            std::span<const std::uint8_t> payload;
            const auto status = impl_->frame_at(header.read_index, payload);
            if (status != Status::ok) return {status, {}};
            // Validate the shared length first. A caller budget cannot hide
            // a malformed frame or release the head slot for reuse.
            if (payload.size() > max_bytes) return {Status::budget_too_small, {}};
            // Copy before freeing the slot: after release, the producer
            // can reuse this storage immediately.
            Message message(payload.begin(), payload.end());
            header.read_index = (header.read_index + 1U) % header.capacity;
            --header.count;
            wake(impl_->mapping, header);
            return {Status::ok, std::move(message)};
        }
        // A closed writer does not discard anything already in the ring.
        if (header.writer_closed != 0) return {Status::closed, {}};
        if (timeout <= std::chrono::milliseconds::zero()) return {Status::empty, {}};

        const auto retry = wait.retry(guard, header, Waiter::reader);
        if (retry != Status::ok) return {retry, {}};
    }
}

Session::PollPeek Session::inspect_poll(std::size_t max_frames, std::size_t max_bytes) {
    if (!impl_ || max_frames == 0) return {Status::invalid_argument, {}};
    Guard guard;
    const auto state = impl_->try_lock(guard);
    if (state != Status::ok) return {state, {}};
    auto& header = *impl_->header;
    const auto pid = detail::platform::process_id();
    if (header.reader_pid == 0) header.reader_pid = pid;
    if (header.reader_pid != pid) return {Status::role_in_use, {}};
    if (header.count == 0) return {header.writer_closed ? Status::closed : Status::empty, {}};

    PollPeek batch{Status::ok, {}};
    const auto limit = std::min<std::size_t>(max_frames, header.count);
    batch.sizes.reserve(limit);
    auto index = header.read_index;
    for (std::size_t i = 0; i < limit; ++i) {
        std::span<const std::uint8_t> payload;
        const auto status = impl_->frame_at(index, payload);
        if (status != Status::ok) return {status, {}};
        if (payload.size() > max_bytes - batch.payload_bytes) {
            if (i == 0) return {Status::budget_too_small, {}};
            break;
        }
        batch.sizes.push_back(payload.size());
        batch.payload_bytes += payload.size();
        index = (index + 1U) % header.capacity;
    }
    return batch;
}

Status Session::copy_poll(std::span<std::span<std::byte>> dests,
                          std::size_t max_frames, std::size_t max_bytes) {
    if (!impl_ || max_frames == 0) return Status::invalid_argument;
    Guard guard;
    const auto state = impl_->try_lock(guard);
    if (state != Status::ok) return state;
    auto& header = *impl_->header;
    const auto pid = detail::platform::process_id();
    if (header.reader_pid == 0) header.reader_pid = pid;
    if (header.reader_pid != pid) return Status::role_in_use;
    if (header.count == 0) return header.writer_closed ? Status::closed : Status::empty;
    if (dests.empty() || dests.size() > max_frames || dests.size() > header.count) {
        return Status::invalid_argument;
    }

    std::size_t payload_bytes = 0;
    auto index = header.read_index;
    for (std::size_t i = 0; i < dests.size(); ++i) {
        std::span<const std::uint8_t> payload;
        const auto status = impl_->frame_at(index, payload);
        if (status != Status::ok) return status;
        if (payload.size() > max_bytes - payload_bytes) return Status::budget_too_small;
        if (payload.size() > dests[i].size()) return Status::budget_too_small;
        if (!payload.empty()) {
            std::memcpy(dests[i].data(), payload.data(), payload.size());
        }
        payload_bytes += payload.size();
        index = (index + 1U) % header.capacity;
    }
    header.read_index = index;
    header.count -= static_cast<std::uint32_t>(dests.size());
    wake(impl_->mapping, header);
    return Status::ok;
}

PollResult Session::poll(std::size_t max_frames, std::size_t max_bytes) {
    if (!impl_ || max_frames == 0) return {Status::invalid_argument, {}};
    Guard guard;
    const auto state = impl_->try_lock(guard);
    if (state != Status::ok) return {state, {}};
    auto& header = *impl_->header;
    const auto pid = detail::platform::process_id();
    if (header.reader_pid == 0) header.reader_pid = pid;
    if (header.reader_pid != pid) return {Status::role_in_use, {}};
    if (header.count == 0) return {header.writer_closed ? Status::closed : Status::empty, {}};

    PollResult batch{Status::ok, {}};
    const auto limit = std::min<std::size_t>(max_frames, header.count);
    batch.messages.reserve(limit);
    auto index = header.read_index;
    for (std::size_t i = 0; i < limit; ++i) {
        std::span<const std::uint8_t> payload;
        const auto status = impl_->frame_at(index, payload);
        if (status != Status::ok) return {status, {}};
        if (payload.size() > max_bytes - batch.payload_bytes) {
            if (i == 0) return {Status::budget_too_small, {}};
            break;
        }
        batch.messages.emplace_back(payload.begin(), payload.end());
        batch.payload_bytes += payload.size();
        index = (index + 1U) % header.capacity;
    }
    // Advance once, after every copy succeeds. Allocation failure consumes nothing.
    header.read_index = index;
    header.count -= static_cast<std::uint32_t>(batch.messages.size());
    wake(impl_->mapping, header);
    return batch;
}

QueueStats Session::try_stats() const {
    if (!impl_) return {Status::invalid_argument};
    Guard guard;
    const auto state = impl_->try_lock(guard);
    if (state != Status::ok) return {state};
    const auto& header = *impl_->header;
    QueueStats stats{Status::ok};
    stats.queued_frames = header.count;
    auto index = header.read_index;
    for (std::uint32_t i = 0; i < header.count; ++i) {
        std::span<const std::uint8_t> payload;
        const auto status = impl_->frame_at(index, payload);
        if (status != Status::ok) return {status};
        stats.queued_bytes += payload.size();
        index = (index + 1U) % header.capacity;
    }
    stats.writer_peak_frames = impl_->peak_frames;
    stats.writer_peak_bytes = impl_->peak_bytes;
    stats.writer_full_events = impl_->full_events;
    stats.writer_closed = header.writer_closed != 0;
    stats.wait_calls = impl_->wait_calls;
    return stats;
}

Status Session::close_writer(std::chrono::milliseconds timeout) {
    if (!impl_) return Status::invalid_argument;
    const auto bounded = bounded_timeout(timeout);
    const auto lock_result = lock_until(impl_->mapping, deadline_from(bounded), bounded == std::chrono::milliseconds::zero());
    if (lock_result == detail::platform::LockResult::timeout) return Status::timeout;
    if (lock_result == detail::platform::LockResult::failed) return Status::peer_failed;
    Guard guard(impl_->mapping);
    auto& header = *impl_->header;
    if (lock_result == detail::platform::LockResult::abandoned) {
        fail(impl_->mapping, header);
        return Status::peer_failed;
    }
    const auto state = validate_locked_state(impl_->mapping, header, impl_->configured_options);
    if (state != Status::ok) return state;
    const auto current_pid = detail::platform::process_id();
    if (header.writer_pid == 0) header.writer_pid = current_pid;
    if (header.writer_pid != current_pid) return Status::role_in_use;
    header.writer_closed = 1;
    wake(impl_->mapping, header);
    return Status::ok;
}

WaitOptions Session::wait_options() const noexcept {
    return impl_ ? impl_->wait : WaitOptions{};
}

Options Session::options() const noexcept {
    return impl_ ? impl_->configured_options : Options{};
}

Duplex::Duplex(Session outgoing, Session incoming) noexcept
    : outgoing_(std::move(outgoing)), incoming_(std::move(incoming)) {}

Duplex Duplex::open(const std::string& outgoing_name, const std::string& incoming_name,
                    WaitOptions outgoing_wait, WaitOptions incoming_wait) {
    if (canonicalize_name(outgoing_name) == canonicalize_name(incoming_name)) {
        throw std::invalid_argument("duplex requires two distinct session names");
    }
    auto outgoing = Session::open(outgoing_name, outgoing_wait);
    return Duplex(std::move(outgoing), Session::open(incoming_name, incoming_wait));
}

const char* to_string(Status status) noexcept {
    switch (status) {
    case Status::ok: return "ok";
    case Status::timeout: return "timeout";
    case Status::closed: return "closed";
    case Status::too_large: return "too_large";
    case Status::invalid_argument: return "invalid_argument";
    case Status::invalid_frame: return "invalid_frame";
    case Status::role_in_use: return "role_in_use";
    case Status::peer_failed: return "peer_failed";
    case Status::would_block: return "would_block";
    case Status::empty: return "empty";
    case Status::budget_too_small: return "budget_too_small";
    }
    return "unknown";
}

} // namespace shm_ring_lab
