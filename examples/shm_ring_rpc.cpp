#include "shm_ring_lab/session.hpp"

#include <cstdint>
#include <iostream>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

using namespace std::chrono_literals;
using shm_ring_lab::Session;
using shm_ring_lab::Status;

namespace {

void require(Status actual, Status expected, const char* operation) {
    if (actual != expected) {
        throw std::runtime_error(std::string(operation) + ": " + shm_ring_lab::to_string(actual));
    }
}

std::string add_reply(const shm_ring_lab::Message& request) {
    std::istringstream input(std::string(request.begin(), request.end()));
    input.imbue(std::locale::classic());
    std::string method, extra;
    std::int32_t left{}, right{};
    if (!(input >> method >> left >> right) || method != "add" || input >> extra) {
        return "ERR expected: add <int32> <int32>";
    }
    return "OK " + std::to_string(static_cast<std::int64_t>(left) + right);
}

void serve_one(const std::string& requests, const std::string& replies) {
    auto rx = Session::create(requests, {.capacity = 4, .max_payload_bytes = 256});
    auto tx = Session::create(replies, {.capacity = 4, .max_payload_bytes = 256});
    std::cout << "Ready for one request on " << requests << "; replying on " << replies
              << std::endl;
    const auto request = rx.receive(60s);
    require(request.status, Status::ok, "receive request");
    const auto response = add_reply(request.message);
    require(tx.send(std::as_bytes(std::span{response}), 5s), Status::ok, "send reply");
    require(tx.close_writer(), Status::ok, "close reply writer");
    // The client closes its request writer after sending the one request.
    require(rx.receive(5s).status, Status::closed, "drain request stream");
}

void call_one(const std::string& requests, const std::string& replies,
              std::string_view left, std::string_view right) {
    auto channel = shm_ring_lab::Duplex::open(requests, replies);
    auto& tx = channel.outgoing();
    auto& rx = channel.incoming();
    const std::string request = "add " + std::string(left) + " " + std::string(right);
    require(tx.send(std::as_bytes(std::span{request}), 5s), Status::ok, "send request");
    // Request EOF affects only that ring. The reply can still arrive later.
    require(tx.close_writer(), Status::ok, "close request writer");
    const auto response = rx.receive(5s);
    require(response.status, Status::ok, "receive reply");
    require(rx.receive(5s).status, Status::closed, "drain reply stream");
    const std::string text(response.message.begin(), response.message.end());
    if (!text.starts_with("OK ")) throw std::runtime_error(text);
    std::cout << text.substr(3) << '\n';
}

} // namespace

int main(int argc, char** argv) {
    try {
        const std::string_view mode = argc > 1 ? argv[1] : "";
        if (argc == 4 && mode == "serve") {
            serve_one(argv[2], argv[3]);
            return 0;
        }
        if (argc == 6 && mode == "call") {
            call_one(argv[2], argv[3], argv[4], argv[5]);
            return 0;
        }
        std::cerr << "Usage: shm_ring_rpc serve <requests> <replies>\n"
                     "       shm_ring_rpc call <requests> <replies> <left> <right>\n";
        return 2;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
