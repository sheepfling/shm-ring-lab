#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <type_traits>
#include <variant>
#include <vector>

namespace typed_messages {

// These are wire identifiers, not std::variant indexes.
enum class Kind : std::uint16_t { ping = 1, pong = 2, add = 3, total = 4 };

struct Ping {};
struct Pong {};
struct Add { std::uint32_t left; std::uint32_t right; };
struct Total { std::uint64_t value; };
using Body = std::variant<Ping, Pong, Add, Total>;

struct Envelope {
    std::uint64_t correlation_id;
    Body body;
};

enum class ProtocolError {
    short_header, unsupported_version, unknown_kind, invalid_correlation,
    length_mismatch, invalid_body_size,
};
using Decoded = std::variant<Envelope, ProtocolError>;

inline constexpr std::uint16_t version = 1;
inline constexpr std::size_t header_bytes = 16;
inline constexpr std::size_t max_frame_bytes = 24;

namespace detail {
inline void put(std::vector<std::byte>& out, std::uint64_t value, std::size_t count) {
    for (std::size_t byte = 0; byte < count; ++byte) {
        out.push_back(static_cast<std::byte>((value >> (8 * byte)) & 0xff));
    }
}

inline std::uint64_t read(std::span<const std::byte> in, std::size_t offset, std::size_t count) {
    std::uint64_t value = 0;
    for (std::size_t byte = 0; byte < count; ++byte) {
        value |= std::to_integer<std::uint64_t>(in[offset + byte]) << (8 * byte);
    }
    return value;
}
} // namespace detail

// Do not serialize the C++ layout. All integer fields are little-endian.
inline std::vector<std::byte> encode(const Envelope& message) {
    return std::visit([&](const auto& body) {
        using T = std::decay_t<decltype(body)>;
        constexpr Kind kind = [] {
            if constexpr (std::is_same_v<T, Ping>) return Kind::ping;
            else if constexpr (std::is_same_v<T, Pong>) return Kind::pong;
            else if constexpr (std::is_same_v<T, Add>) return Kind::add;
            else {
                static_assert(std::is_same_v<T, Total>);
                return Kind::total;
            }
        }();
        constexpr std::size_t payload = kind == Kind::add || kind == Kind::total ? 8 : 0;
        std::vector<std::byte> out;
        out.reserve(header_bytes + payload);
        detail::put(out, version, 2);
        detail::put(out, static_cast<std::uint16_t>(kind), 2);
        detail::put(out, payload, 4);
        detail::put(out, message.correlation_id, 8);
        if constexpr (std::is_same_v<T, Add>) {
            detail::put(out, body.left, 4);
            detail::put(out, body.right, 4);
        } else if constexpr (std::is_same_v<T, Total>) {
            detail::put(out, body.value, 8);
        }
        return out;
    }, message.body);
}

inline Decoded decode(std::span<const std::byte> frame) {
    if (frame.size() < header_bytes) return ProtocolError::short_header;
    if (detail::read(frame, 0, 2) != version) return ProtocolError::unsupported_version;
    const auto kind = static_cast<Kind>(detail::read(frame, 2, 2));
    const auto size = detail::read(frame, 4, 4);
    const auto correlation = detail::read(frame, 8, 8);
    if (correlation == 0) return ProtocolError::invalid_correlation;
    if (size != frame.size() - header_bytes) return ProtocolError::length_mismatch;
    switch (kind) {
        case Kind::ping:
            if (size != 0) return ProtocolError::invalid_body_size;
            return Envelope{correlation, Ping{}};
        case Kind::pong:
            if (size != 0) return ProtocolError::invalid_body_size;
            return Envelope{correlation, Pong{}};
        case Kind::add:
            if (size != 8) return ProtocolError::invalid_body_size;
            return Envelope{correlation, Add{
                static_cast<std::uint32_t>(detail::read(frame, header_bytes, 4)),
                static_cast<std::uint32_t>(detail::read(frame, header_bytes + 4, 4)),
            }};
        case Kind::total:
            if (size != 8) return ProtocolError::invalid_body_size;
            return Envelope{correlation, Total{detail::read(frame, header_bytes, 8)}};
        default:
            return ProtocolError::unknown_kind;
    }
}

} // namespace typed_messages
