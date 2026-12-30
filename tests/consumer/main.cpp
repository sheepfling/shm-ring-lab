#include <shm_ring_lab/session.hpp>

#include <chrono>
#include <exception>
#include <iostream>
#include <random>
#include <span>
#include <string>

using namespace std::chrono_literals;
using shm_ring_lab::Message;
using shm_ring_lab::Session;
using shm_ring_lab::Status;

int main() {
    const auto name = "consumer_" + std::to_string(std::random_device{}());
    bool created = false;
    bool passed = false;
    try {
        auto writer = Session::create(name, {2, 16});
        created = true;
        auto reader = Session::open(name);
        const Message bytes{0x00, 0xff, 0x41};
        if (writer.try_send(std::as_bytes(std::span{bytes})) == Status::ok &&
            reader.try_receive(bytes.size() - 1).status == Status::budget_too_small &&
            writer.close_writer(1s) == Status::ok) {
            const auto stats = writer.try_stats();
            auto received = reader.poll(2, bytes.size());
            passed = stats.status == Status::ok && stats.queued_bytes == bytes.size() &&
                     stats.writer_closed && received.status == Status::ok &&
                     received.messages.size() == 1 && received.messages.front() == bytes &&
                     reader.receive(1s).status == Status::closed;
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
    }
    // Both handles have gone out of scope. Never remove a name we failed to create.
    if (created && !Session::remove(name)) {
        std::cerr << "Failed to clean up " << name << '\n';
        return 1;
    }
    if (!passed) std::cerr << "Binary round trip or drain failed\n";
    return passed ? 0 : 1;
}
