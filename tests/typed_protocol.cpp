#include "../examples/typed_messages/protocol.hpp"

#include <array>
#include <iostream>

using namespace typed_messages;

int main() {
    const auto frame = encode({0x0102030405060708, Add{20, 22}});
    constexpr auto golden = std::to_array<unsigned>({
        1, 0, 3, 0, 8, 0, 0, 0, 8, 7, 6, 5, 4, 3, 2, 1,
        20, 0, 0, 0, 22, 0, 0, 0,
    });
    if (frame.size() != golden.size()) return 1;
    for (std::size_t i = 0; i < golden.size(); ++i) {
        if (std::to_integer<unsigned>(frame[i]) != golden[i]) return 2;
    }
    const auto decoded = std::get<Envelope>(decode(frame));
    const auto add = std::get<Add>(decoded.body);
    if (decoded.correlation_id != 0x0102030405060708 || add.left != 20 || add.right != 22) return 3;
    for (std::size_t length = 0; length < frame.size(); ++length) {
        if (!std::holds_alternative<ProtocolError>(decode(std::span{frame}.first(length)))) return 4;
    }
    struct Mutation { std::size_t offset; std::byte byte; ProtocolError result; };
    for (const auto [offset, byte, result] : std::to_array<Mutation>({
             {0, std::byte{2}, ProtocolError::unsupported_version},
             {2, std::byte{0xff}, ProtocolError::unknown_kind},
             {4, std::byte{7}, ProtocolError::length_mismatch},
             {2, std::byte{1}, ProtocolError::invalid_body_size},
         })) {
        auto invalid = frame;
        invalid[offset] = byte;
        if (decode(invalid).index() != 1 || std::get<ProtocolError>(decode(invalid)) != result) return 5;
    }
    auto extra = frame;
    extra.push_back(std::byte{0});
    if (std::get<ProtocolError>(decode(extra)) != ProtocolError::length_mismatch) return 6;
    if (std::get<ProtocolError>(decode(encode({0, Ping{}}))) != ProtocolError::invalid_correlation) return 7;
    const auto total = std::get<Envelope>(decode(encode({1, Total{0xffffffffffffffffULL}})));
    if (std::get<Total>(total.body).value != 0xffffffffffffffffULL) return 8;
    std::cout << "PASS typed envelope wire bytes, truncation, invalid headers and body sizes\n";
}
