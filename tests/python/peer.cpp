#include <shm_ring_lab/session.hpp>

#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace std::chrono_literals;
using namespace shm_ring_lab;

namespace {
Message frame(unsigned index) {
    if (index == 0) return {};
    if (index == 1) return {0xff, 0, 0x80, 0};
    if (index == 2) {
        Message large(1 << 20);
        for (std::size_t i = 0; i < large.size(); ++i) large[i] = static_cast<std::uint8_t>(i);
        return large;
    }
    return Message(index, static_cast<std::uint8_t>(index));
}

void require(Status status, Status expected = Status::ok) {
    if (status != expected) throw std::runtime_error(to_string(status));
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 4) return 2;
    try {
        auto ring = Session::open(argv[2]);
        if (std::string(argv[1]) == "write") {
            require(ring.claim_writer());
            require(ring.try_send(frame(0)));
            require(ring.try_send(frame(1)));
            require(ring.try_send(frame(2)), Status::would_block);
            std::ofstream(argv[3]) << "ready";
            for (unsigned i = 2; i < 67; ++i) require(ring.send(frame(i), 5s));
            require(ring.close_writer());
        } else if (std::string(argv[1]) == "read") {
            require(ring.claim_reader());
            for (unsigned i = 0; i < 67; ++i) {
                const auto result = ring.receive(5s);
                require(result.status);
                if (result.message != frame(i)) throw std::runtime_error("frame mismatch");
            }
            require(ring.receive(5s).status, Status::closed);
        } else return 2;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
