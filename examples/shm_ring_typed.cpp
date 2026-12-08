#include "typed_messages/ring_endpoint.hpp"

#include <iostream>
#include <string>
#include <string_view>

using namespace std::chrono_literals;
using namespace typed_messages;
using shm_ring_lab::Session;
using shm_ring_lab::Status;

namespace {

void require(bool valid, const char* reason) {
    if (!valid) throw std::runtime_error(reason);
}

Envelope receive_message(RingEndpoint& endpoint) {
    auto result = endpoint.receive(5s);
    if (const auto* message = std::get_if<Envelope>(&result)) return *message;
    if (const auto* transport = std::get_if<Status>(&result)) {
        throw std::runtime_error(std::string("transport: ") + shm_ring_lab::to_string(*transport));
    }
    throw std::runtime_error("invalid typed frame");
}

void serve(const std::string& requests, const std::string& replies) {
    auto rx = Session::create(requests, {.capacity = 4, .max_payload_bytes = max_frame_bytes});
    auto tx = Session::create(replies, {.capacity = 4, .max_payload_bytes = max_frame_bytes});
    RingEndpoint endpoint(rx, tx);
    std::cout << "Ready\n" << std::flush;
    while (true) {
        const auto result = endpoint.receive(60s);
        if (const auto* status = std::get_if<Status>(&result)) {
            require(*status == Status::closed, "request stream failed or timed out");
            break;
        }
        if (const auto* error = std::get_if<ProtocolError>(&result)) {
            require(*error == ProtocolError::unknown_kind, "unexpected malformed request");
            std::cout << "Rejected unknown kind\n" << std::flush;
            continue; // Teaching policy: this fully consumed, isolated frame gets no reply.
        }
        const auto& message = std::get<Envelope>(result);
        Body reply;
        if (std::holds_alternative<Ping>(message.body)) {
            reply = Pong{};
        } else if (const auto* add = std::get_if<Add>(&message.body)) {
            reply = Total{static_cast<std::uint64_t>(add->left) + add->right};
        } else {
            throw std::runtime_error("reply kind received on request ring");
        }
        require(endpoint.send({message.correlation_id, reply}, 5s) == Status::ok, "send failed");
    }
    require(tx.close_writer() == Status::ok, "reply close failed");
}

void call(const std::string& requests, const std::string& replies) {
    auto tx = Session::open(requests);
    auto rx = Session::open(replies);
    RingEndpoint endpoint(rx, tx);
    auto malformed = encode({99, Ping{}});
    malformed[2] = std::byte{0xff};
    require(tx.send(malformed, 5s) == Status::ok, "send test frame failed");
    require(endpoint.send({1, Ping{}}, 5s) == Status::ok, "send ping failed");
    require(endpoint.send({2, Add{20, 22}}, 5s) == Status::ok, "send add failed");
    require(tx.close_writer() == Status::ok, "request close failed");
    const auto pong = receive_message(endpoint);
    require(pong.correlation_id == 1 && std::holds_alternative<Pong>(pong.body), "invalid pong");
    const auto total = receive_message(endpoint);
    require(total.correlation_id == 2 && std::holds_alternative<Total>(total.body), "invalid total");
    const auto end = endpoint.receive(5s);
    require(std::get_if<Status>(&end) && std::get<Status>(end) == Status::closed, "missing reply EOF");
    std::cout << "pong id=1\ntotal id=2 value=" << std::get<Total>(total.body).value << '\n';
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc == 4 && std::string_view(argv[1]) == "serve") {
            serve(argv[2], argv[3]);
        } else if (argc == 4 && std::string_view(argv[1]) == "call") {
            call(argv[2], argv[3]);
        } else {
            std::cerr << "Usage: shm_ring_typed <serve|call> <requests> <replies>\n";
            return 2;
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
