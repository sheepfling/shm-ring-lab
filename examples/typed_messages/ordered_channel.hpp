#pragma once

#include "protocol.hpp"
#include "shm_ring_lab/session.hpp"

#include <algorithm>
#include <chrono>
#include <deque>
#include <limits>
#include <map>
#include <optional>
#include <stdexcept>
#include <utility>

namespace typed_messages {

using Clock = std::chrono::steady_clock;
using Bytes = std::vector<std::byte>;
using Lanes = std::vector<shm_ring_lab::Session*>;

struct RawBytesCodec {
    using Message = Bytes;
    static Bytes encode(const Bytes& message) { return message; }
    static std::optional<Bytes> decode(std::span<const std::byte> message) {
        return Bytes(message.begin(), message.end());
    }
};

enum class Progress { idle, progressed, busy, rejected, failed };
enum class ReceiveFailure { gap_timeout, transport, malformed, conflicting, decode };

struct ChannelLimits {
    std::uint32_t max_message_bytes = 1024 * 1024;
    std::size_t sequence_window = 8;
    std::chrono::milliseconds gap_timeout{1000};
};

namespace striped {

inline constexpr std::size_t header_bytes = 20;
inline constexpr auto sequence_limit = std::numeric_limits<std::uint64_t>::max();

inline std::size_t chunk_size(const Lanes& lanes, ChannelLimits limits) {
    if (lanes.empty() || limits.max_message_bytes == 0 || limits.sequence_window == 0 ||
        limits.gap_timeout.count() <= 0) throw std::invalid_argument("invalid striped channel limits");
    const auto* first = lanes.front();
    if (!first) throw std::invalid_argument("null ring");
    const auto capacity = first->options().max_payload_bytes;
    if (capacity <= header_bytes) throw std::invalid_argument("slot too small for fragment header");
    for (std::size_t i = 0; i < lanes.size(); ++i) {
        if (!lanes[i] || lanes[i]->options().max_payload_bytes != capacity ||
            std::find(lanes.begin(), lanes.begin() + static_cast<std::ptrdiff_t>(i), lanes[i]) !=
                lanes.begin() + static_cast<std::ptrdiff_t>(i)) {
            throw std::invalid_argument("expected distinct lanes with equal slot payload sizes");
        }
    }
    return capacity - header_bytes;
}

// Each direction agrees on the lane set, limits, and a fresh session starting at sequence 0.
inline Bytes fragment(std::uint64_t sequence, std::uint32_t total, std::uint32_t index,
                      std::span<const std::byte> bytes) {
    Bytes out;
    out.reserve(header_bytes + bytes.size());
    detail::put(out, 1, 2);
    detail::put(out, 0, 2);
    detail::put(out, sequence, 8);
    detail::put(out, total, 4);
    detail::put(out, index, 4);
    out.insert(out.end(), bytes.begin(), bytes.end());
    return out;
}

} // namespace striped

// Codec: Message type, encode(Message) -> Bytes, decode(span) -> optional<Message>.
// One owner drives each endpoint. Ring ownership and worker scheduling stay outside.
template<class Codec>
class OrderedSender {
public:
    using Message = typename Codec::Message;

    explicit OrderedSender(Lanes lanes, ChannelLimits limits = {})
        : lanes_(std::move(lanes)), limits_(limits), chunk_(striped::chunk_size(lanes_, limits_)) {}

    // Admission only: no fragment is sent until pump(). The caller retains
    // responsibility for its end-to-end deadline and any application ACK.
    Progress submit(const Message& message) {
        if (failed_ || sequence_ == striped::sequence_limit) return Progress::failed;
        if (!pending_.empty()) return Progress::busy;
        auto encoded = Codec::encode(message);
        if (encoded.empty() || encoded.size() > limits_.max_message_bytes) return Progress::rejected;
        pending_ = std::move(encoded);
        return Progress::progressed;
    }

    Progress pump() {
        using shm_ring_lab::Status;
        using namespace std::chrono_literals;
        if (failed_) return Progress::failed;
        if (pending_.empty()) return Progress::idle;
        const auto bytes = std::span<const std::byte>(pending_);
        const auto index = offset_ / chunk_;
        const auto count = std::min(chunk_, bytes.size() - offset_);
        const auto frame = striped::fragment(sequence_, static_cast<std::uint32_t>(bytes.size()),
                                             static_cast<std::uint32_t>(index), bytes.subspan(offset_, count));
        const auto status = lanes_[index % lanes_.size()]->send(frame, 0ms);
        if (status == Status::timeout) return Progress::busy;
        if (status != Status::ok) {
            pending_.clear();
            failed_ = true;
            return Progress::failed;
        }
        offset_ += count;
        if (offset_ == bytes.size()) {
            pending_.clear();
            offset_ = 0;
            ++sequence_;
        }
        return Progress::progressed;
    }

private:
    Lanes lanes_;
    ChannelLimits limits_;
    std::size_t chunk_;
    Bytes pending_;
    std::uint64_t sequence_ = 0;
    std::size_t offset_ = 0;
    bool failed_ = false;
};

template<class Codec>
class OrderedReceiver {
public:
    using Message = typename Codec::Message;

    explicit OrderedReceiver(Lanes lanes, ChannelLimits limits = {})
        : lanes_(std::move(lanes)), limits_(limits), chunk_(striped::chunk_size(lanes_, limits_)),
          deferred_(lanes_.size()) {}

    // Poll exactly one lane without blocking; empty lanes do not stop the rotation.
    Progress pump(Clock::time_point now = Clock::now()) {
        using shm_ring_lab::Status;
        using namespace std::chrono_literals;
        if (expired(now)) return fail(ReceiveFailure::gap_timeout);
        promote(now);
        if (failed_) return Progress::failed;
        // Stop at the queue limit; the sender then sees ordinary ring backpressure.
        if (ready_.size() >= limits_.sequence_window) return Progress::busy;
        const auto lane = cursor_;
        cursor_ = (cursor_ + 1) % lanes_.size();
        auto& deferred = deferred_[lane];
        if (!deferred.empty()) {
            const auto sequence = detail::read(deferred, 4, 8);
            if (sequence >= next_ && sequence - next_ >= limits_.sequence_window) return Progress::idle;
            auto frame = std::exchange(deferred, {});
            return ingest(frame, lane, now);
        }
        const auto result = lanes_[lane]->receive(0ms);
        if (result.status == Status::timeout) return Progress::idle;
        if (result.status != Status::ok) return fail(ReceiveFailure::transport);
        return ingest(std::as_bytes(std::span{result.message}), lane, now);
    }

    // Application API: dispatch one complete semantic value, or pop and own it.
    // A callback exception propagates after consuming that value.
    template<class Callback>
    bool dispatch_one(Callback&& callback, Clock::time_point now = Clock::now()) {
        auto message = try_pop(now);
        if (!message) return false;
        std::forward<Callback>(callback)(std::move(*message));
        return true;
    }

    std::optional<Message> try_pop(Clock::time_point now = Clock::now()) {
        if (expired(now)) fail(ReceiveFailure::gap_timeout);
        promote(now);
        if (ready_.empty()) return std::nullopt;
        auto result = std::move(ready_.front());
        ready_.pop_front();
        return result;
    }

    bool failed() const noexcept { return failed_; }
    std::optional<ReceiveFailure> failure() const noexcept { return failure_; }

private:
    struct Assembly {
        Bytes bytes;
        std::vector<bool> seen;
        std::size_t remaining;
    };

    bool expired(Clock::time_point now) const {
        return gap_since_ && now - *gap_since_ >= limits_.gap_timeout;
    }

    Progress fail(ReceiveFailure reason) {
        failed_ = true;
        failure_ = reason;
        waiting_.clear();
        for (auto& frame : deferred_) frame.clear();
        gap_since_.reset();
        return Progress::failed;
    }

    Progress ingest(std::span<const std::byte> frame, std::size_t lane, Clock::time_point now) {
        using detail::read;
        if (frame.size() < striped::header_bytes || read(frame, 0, 2) != 1 || read(frame, 2, 2) != 0) {
            return fail(ReceiveFailure::malformed);
        }
        const auto sequence = read(frame, 4, 8);
        const auto total = static_cast<std::size_t>(read(frame, 12, 4));
        const auto index = static_cast<std::size_t>(read(frame, 16, 4));
        if (total == 0 || total > limits_.max_message_bytes || sequence == striped::sequence_limit) {
            return fail(ReceiveFailure::malformed);
        }
        const auto count = 1 + (total - 1) / chunk_;
        if (index >= count || index % lanes_.size() != lane) return fail(ReceiveFailure::malformed);
        const auto start = index * chunk_;
        const auto payload = frame.subspan(striped::header_bytes);
        if (payload.size() != std::min(chunk_, total - start)) return fail(ReceiveFailure::malformed);
        if (sequence < next_) return Progress::idle;
        if (sequence - next_ >= limits_.sequence_window) {
            // Per-lane FIFO means this frame cannot hide an earlier frame on
            // this same lane. Pause just this lane and keep draining the others.
            deferred_[lane].assign(frame.begin(), frame.end());
            promote(now);
            return Progress::busy;
        }
        auto it = waiting_.find(sequence);
        if (it == waiting_.end()) {
            it = waiting_.emplace(sequence, Assembly{Bytes(total), std::vector<bool>(count), count}).first;
        }
        auto& assembly = it->second;
        if (assembly.bytes.size() != total) return fail(ReceiveFailure::conflicting);
        auto destination = std::span{assembly.bytes}.subspan(start, payload.size());
        if (assembly.seen[index]) {
            return std::equal(destination.begin(), destination.end(), payload.begin()) ?
                Progress::idle : fail(ReceiveFailure::conflicting);
        }
        std::copy(payload.begin(), payload.end(), destination.begin());
        assembly.seen[index] = true;
        --assembly.remaining;
        promote(now);
        return failed_ ? Progress::failed : Progress::progressed;
    }

    // Decode only a complete head sequence. A completed later assembly is
    // not an application event, even if its wire bytes are already valid.
    void promote(Clock::time_point now) {
        if (failed_) return;
        while (ready_.size() < limits_.sequence_window) {
            const auto next = waiting_.find(next_);
            if (next == waiting_.end() || next->second.remaining != 0) break;
            auto message = Codec::decode(std::span<const std::byte>(next->second.bytes));
            if (!message) {
                fail(ReceiveFailure::decode);
                return;
            }
            ready_.push_back(std::move(*message));
            waiting_.erase(next);
            ++next_;
            gap_since_.reset();
        }
        const auto next = waiting_.find(next_);
        // A fully assembled front blocked only by our own queue is not a wire gap.
        const bool any_deferred = std::any_of(deferred_.begin(), deferred_.end(),
                                              [](const Bytes& frame) { return !frame.empty(); });
        if (ready_.size() >= limits_.sequence_window || (waiting_.empty() && !any_deferred) ||
            (next != waiting_.end() && next->second.remaining == 0)) {
            gap_since_.reset();
        } else if (!gap_since_) {
            gap_since_ = now;
        }
    }

    Lanes lanes_;
    ChannelLimits limits_;
    std::size_t chunk_;
    std::map<std::uint64_t, Assembly> waiting_;
    std::vector<Bytes> deferred_;
    std::deque<Message> ready_;
    std::optional<ReceiveFailure> failure_;
    std::optional<Clock::time_point> gap_since_;
    std::uint64_t next_ = 0;
    std::size_t cursor_ = 0;
    bool failed_ = false;
};

} // namespace typed_messages
