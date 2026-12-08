#pragma once

#include "protocol.hpp"
#include "shm_ring_lab/session.hpp"

#include <chrono>
#include <stdexcept>

namespace typed_messages {

using Receive = std::variant<Envelope, ProtocolError, shm_ring_lab::Status>;

// In-process adapter, not another daemon. The application owns the two rings.
class RingEndpoint {
public:
    RingEndpoint(shm_ring_lab::Session& incoming, shm_ring_lab::Session& outgoing)
        : incoming_(incoming), outgoing_(outgoing) {
        if (incoming.options().max_payload_bytes < max_frame_bytes ||
            outgoing.options().max_payload_bytes < max_frame_bytes) {
            throw std::invalid_argument("typed V1 requires at least 24 payload bytes per ring");
        }
    }

    shm_ring_lab::Status send(const Envelope& message, std::chrono::milliseconds timeout) {
        if (message.correlation_id == 0) return shm_ring_lab::Status::invalid_argument;
        return outgoing_.send(encode(message), timeout);
    }

    Receive receive(std::chrono::milliseconds timeout) {
        auto frame = incoming_.receive(timeout);
        if (frame.status != shm_ring_lab::Status::ok) return frame.status;
        return std::visit([](auto value) -> Receive { return value; },
                          decode(std::as_bytes(std::span{frame.message})));
    }

private:
    shm_ring_lab::Session& incoming_;
    shm_ring_lab::Session& outgoing_;
};

} // namespace typed_messages
