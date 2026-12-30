#include "shm_ring_lab/session.hpp"

#include "platform/backend.hpp"
#include "protocol.hpp"

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <new>
#include <stdexcept>
#include <string>
#include <thread>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <unistd.h>
#endif

using namespace std::chrono_literals;
using shm_ring_lab::Session;
using shm_ring_lab::Status;

namespace {

void check(Status status, const char* operation) {
    if (status != Status::ok) {
        throw std::runtime_error(std::string(operation) + ": " + shm_ring_lab::to_string(status));
    }
}

std::string message_text(const shm_ring_lab::Message& message) {
    return std::string(message.begin(), message.end());
}

void write_ready(const std::string& path) {
    std::ofstream marker(path, std::ios::binary | std::ios::trunc);
    marker << "ready\n";
    marker.flush();
    if (!marker) throw std::runtime_error("failed to write readiness marker");
}

void wait_for_release(const std::string& path) {
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    while (!std::filesystem::exists(path)) {
        if (std::chrono::steady_clock::now() >= deadline) {
            throw std::runtime_error("release handshake exceeded 5 seconds");
        }
        std::this_thread::sleep_for(5ms);
    }
}

int produce(const std::string& name, std::uint32_t count, const std::string& prefix) {
    auto session = Session::open(name);
    check(session.claim_writer(), "claim_writer");
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto text = prefix + std::to_string(i);
        const auto result = session.send(std::as_bytes(std::span{text}), 5s);
        check(result, "send");
    }
    check(session.close_writer(), "close_writer");
    return 0;
}

int consume(const std::string& name, std::uint32_t count, const std::string& prefix) {
    auto session = Session::open(name);
    check(session.claim_reader(), "claim_reader");
    for (std::uint32_t i = 0; i < count; ++i) {
        auto result = session.receive(5s);
        check(result.status, "receive");
        if (message_text(result.message) != prefix + std::to_string(i)) {
            throw std::runtime_error("message ordering/content mismatch at index " + std::to_string(i));
        }
    }
    const auto closed = session.receive(2s);
    if (closed.status != Status::closed) {
        throw std::runtime_error("reader did not observe clean end-of-stream");
    }
    return 0;
}

int duplex(const std::string& outgoing_name, const std::string& incoming_name,
           const std::string& own_prefix, const std::string& peer_prefix,
           std::uint32_t count) {
    auto endpoint = shm_ring_lab::Duplex::open(outgoing_name, incoming_name);
    auto& outgoing = endpoint.outgoing();
    auto& incoming = endpoint.incoming();
    check(outgoing.claim_writer(), "claim outgoing writer");
    check(incoming.claim_reader(), "claim incoming reader");
    std::string reader_error;
    std::thread receiver([&] {
        try {
            for (std::uint32_t i = 0; i < count; ++i) {
                auto result = incoming.receive(8s);
                check(result.status, "duplex receive");
                if (message_text(result.message) != peer_prefix + std::to_string(i)) {
                    throw std::runtime_error("duplex ordering/content mismatch");
                }
            }
            if (incoming.receive(2s).status != Status::closed) {
                throw std::runtime_error("duplex peer failed to drain and close");
            }
        } catch (const std::exception& error) {
            reader_error = error.what();
        }
    });
    try {
        for (std::uint32_t i = 0; i < count; ++i) {
            const auto text = own_prefix + std::to_string(i);
            check(outgoing.send(std::as_bytes(std::span{text}), 8s), "duplex send");
        }
        check(outgoing.close_writer(), "duplex close writer");
    } catch (...) {
        receiver.join();
        throw;
    }
    receiver.join();
    if (!reader_error.empty()) throw std::runtime_error(reader_error);
    return 0;
}

int claim_and_wait(const std::string& name, const std::string& ready_path) {
    auto session = Session::open(name);
    check(session.claim_reader(), "claim_reader");
    write_ready(ready_path);
    std::this_thread::sleep_for(30s);
    return 0;
}

int hold_role(const std::string& name, const std::string& role, const std::string& ready_path) {
    auto session = Session::open(name);
    const auto status = role == "writer" ? session.claim_writer() : session.claim_reader();
    check(status, "claim held role");
    write_ready(ready_path);
    std::this_thread::sleep_for(30s);
    return 0;
}

int compete_role(const std::string& name, const std::string& role) {
    auto session = Session::open(name);
    const auto status = role == "writer" ? session.claim_writer() : session.claim_reader();
    if (status != Status::role_in_use) {
        throw std::runtime_error("a second process was not rejected from the claimed role");
    }
    return 0;
}

int wait_on_empty_then_receive(const std::string& name, const std::string& ready_path) {
    auto session = Session::open(name);
    check(session.claim_reader(), "claim_reader");
    const auto empty = session.receive(100ms);
    if (empty.status != Status::timeout) {
        throw std::runtime_error("empty receive did not time out");
    }
    write_ready(ready_path);
    const auto message = session.receive(5s);
    check(message.status, "receive after empty timeout");
    if (message_text(message.message) != "wake0") {
        throw std::runtime_error("wrong message after empty timeout");
    }
    if (session.receive(2s).status != Status::closed) {
        throw std::runtime_error("writer close was not observed after empty timeout");
    }
    return 0;
}

int hold_lock(const std::string& name, const std::string& ready_path, const char* release_path) {
    auto mapping = shm_ring_lab::detail::platform::open(name, sizeof(shm_ring_lab::detail::SharedHeader));
    if (shm_ring_lab::detail::platform::lock_for(mapping, 5s) !=
        shm_ring_lab::detail::platform::LockResult::acquired) {
        throw std::runtime_error("test child could not acquire the platform lock");
    }
    write_ready(ready_path);
    // The crash-lock case deliberately abandons the lock.
    if (!release_path) std::_Exit(0);
    wait_for_release(release_path);
    shm_ring_lab::detail::platform::unlock(mapping);
    shm_ring_lab::detail::platform::close(mapping);
    return 0;
}

int corrupt_frame(const std::string& name) {
    auto mapping = shm_ring_lab::detail::platform::open(name, sizeof(shm_ring_lab::detail::SharedHeader));
    if (shm_ring_lab::detail::platform::lock_for(mapping, 2s) !=
        shm_ring_lab::detail::platform::LockResult::acquired) {
        throw std::runtime_error("test child could not acquire the platform lock");
    }
    auto* header = static_cast<shm_ring_lab::detail::SharedHeader*>(mapping.address);
    if (!shm_ring_lab::detail::platform::ensure_mapped_size(mapping,
            static_cast<std::size_t>(header->mapping_size))) {
        throw std::runtime_error("test mapping does not contain its declared ring layout");
    }
    header = static_cast<shm_ring_lab::detail::SharedHeader*>(mapping.address);
    // Append a bad slot, retaining any valid prefix prepared by the test.
    if (header->count >= header->capacity) throw std::runtime_error("test ring is full");
    const auto length = header->max_payload_bytes + 1U;
    auto* slot = static_cast<std::uint8_t*>(mapping.address) +
        shm_ring_lab::detail::slot_offset(header->write_index, header->max_payload_bytes);
    std::memcpy(slot, &length, sizeof(length));
    header->write_index = (header->write_index + 1U) % header->capacity;
    ++header->count;
    shm_ring_lab::detail::platform::unlock(mapping);
    shm_ring_lab::detail::platform::close(mapping);
    return 0;
}

int corrupt_version(const std::string& name) {
    auto mapping = shm_ring_lab::detail::platform::open(name, sizeof(shm_ring_lab::detail::SharedHeader));
    if (shm_ring_lab::detail::platform::lock_for(mapping, 2s) !=
        shm_ring_lab::detail::platform::LockResult::acquired) {
        throw std::runtime_error("test child could not acquire the platform lock");
    }
    auto* header = static_cast<shm_ring_lab::detail::SharedHeader*>(mapping.address);
    header->protocol_version = shm_ring_lab::detail::kProtocolVersion + 1U;
    shm_ring_lab::detail::platform::unlock(mapping);
    shm_ring_lab::detail::platform::close(mapping);
    return 0;
}

int corrupt_layout(const std::string& name) {
    auto mapping = shm_ring_lab::detail::platform::open(name, sizeof(shm_ring_lab::detail::SharedHeader));
    if (shm_ring_lab::detail::platform::lock_for(mapping, 2s) !=
        shm_ring_lab::detail::platform::LockResult::acquired) {
        throw std::runtime_error("test child could not acquire the platform lock");
    }
    auto* header = static_cast<shm_ring_lab::detail::SharedHeader*>(mapping.address);
    header->mapping_size = UINT64_MAX;
    shm_ring_lab::detail::platform::unlock(mapping);
    shm_ring_lab::detail::platform::close(mapping);
    return 0;
}

int corrupt_index(const std::string& name) {
    auto mapping = shm_ring_lab::detail::platform::open(name, sizeof(shm_ring_lab::detail::SharedHeader));
    if (shm_ring_lab::detail::platform::lock_for(mapping, 2s) !=
        shm_ring_lab::detail::platform::LockResult::acquired) {
        throw std::runtime_error("test child could not acquire the platform lock");
    }
    auto* header = static_cast<shm_ring_lab::detail::SharedHeader*>(mapping.address);
    header->write_index = header->capacity;
    shm_ring_lab::detail::platform::unlock(mapping);
    shm_ring_lab::detail::platform::close(mapping);
    return 0;
}

int create_short_layout(const std::string& name, const std::string& ready_path,
                        const std::string& release_path) {
#ifdef _WIN32
    SYSTEM_INFO system_info{};
    ::GetSystemInfo(&system_info);
    const auto page = static_cast<std::size_t>(system_info.dwPageSize);
#else
    const auto page_value = ::sysconf(_SC_PAGESIZE);
    if (page_value <= 0) throw std::runtime_error("could not query the OS page size");
    const auto page = static_cast<std::size_t>(page_value);
#endif
    if (page == 0 || page > shm_ring_lab::detail::kMaxPayloadBytes) {
        throw std::runtime_error("OS page size exceeds test payload limit");
    }
    std::size_t declared_size = 0;
    if (!shm_ring_lab::detail::compute_mapping_size(2, static_cast<std::uint32_t>(page), declared_size) ||
        declared_size <= page) {
        throw std::runtime_error("test layout calculation failed");
    }
    auto mapping = shm_ring_lab::detail::platform::create(name, page);
    if (shm_ring_lab::detail::platform::lock_for(mapping, 2s) !=
        shm_ring_lab::detail::platform::LockResult::acquired) {
        throw std::runtime_error("test child could not acquire the platform lock");
    }
    auto* header = new (mapping.address) shm_ring_lab::detail::SharedHeader{};
    header->protocol_version = shm_ring_lab::detail::kProtocolVersion;
    header->header_size = static_cast<std::uint32_t>(sizeof(*header));
    header->mapping_size = declared_size;
    header->capacity = 2;
    header->max_payload_bytes = static_cast<std::uint32_t>(page);
    header->magic = shm_ring_lab::detail::kProtocolMagic;
    shm_ring_lab::detail::platform::unlock(mapping);
    try {
        write_ready(ready_path);
        wait_for_release(release_path);
    } catch (...) {
        shm_ring_lab::detail::platform::close(mapping);
        throw;
    }
    shm_ring_lab::detail::platform::close(mapping);
    return 0;
}

int partial_create(const std::string& name, const std::string& ready_path,
                   std::uint32_t delay_ms, bool publish_header) {
    std::size_t bytes = 0;
    if (!shm_ring_lab::detail::compute_mapping_size(2, 16, bytes)) {
        throw std::runtime_error("test layout calculation failed");
    }
    if (publish_header) {
        write_ready(ready_path);
        std::this_thread::sleep_for(std::chrono::milliseconds(delay_ms / 2U));
    }
    auto mapping = shm_ring_lab::detail::platform::create(name, bytes);
    if (!publish_header) {
        write_ready(ready_path);
        std::this_thread::sleep_for(30s);
        return 0;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(delay_ms - delay_ms / 2U));
    if (shm_ring_lab::detail::platform::lock_for(mapping, 2s) !=
        shm_ring_lab::detail::platform::LockResult::acquired) {
        throw std::runtime_error("test initializer could not acquire the platform lock");
    }
    auto* header = new (mapping.address) shm_ring_lab::detail::SharedHeader{};
    header->protocol_version = shm_ring_lab::detail::kProtocolVersion;
    header->header_size = static_cast<std::uint32_t>(sizeof(*header));
    header->mapping_size = bytes;
    header->capacity = 2;
    header->max_payload_bytes = 16;
    header->magic = shm_ring_lab::detail::kProtocolMagic;
    shm_ring_lab::detail::platform::unlock(mapping);
    shm_ring_lab::detail::platform::close(mapping);
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    try {
        if (argc == 5 && std::string(argv[1]) == "produce") {
            return produce(argv[2], static_cast<std::uint32_t>(std::stoul(argv[3])), argv[4]);
        }
        if (argc == 5 && std::string(argv[1]) == "consume") {
            return consume(argv[2], static_cast<std::uint32_t>(std::stoul(argv[3])), argv[4]);
        }
        if (argc == 7 && std::string(argv[1]) == "duplex") {
            return duplex(argv[2], argv[3], argv[4], argv[5], static_cast<std::uint32_t>(std::stoul(argv[6])));
        }
        if (argc == 4 && std::string(argv[1]) == "claim-wait") return claim_and_wait(argv[2], argv[3]);
        if (argc == 5 && std::string(argv[1]) == "hold-role") return hold_role(argv[2], argv[3], argv[4]);
        if (argc == 4 && std::string(argv[1]) == "compete-role") return compete_role(argv[2], argv[3]);
        if (argc == 4 && std::string(argv[1]) == "empty-wait") return wait_on_empty_then_receive(argv[2], argv[3]);
        if (argc == 4 && std::string(argv[1]) == "crash-lock") return hold_lock(argv[2], argv[3], nullptr);
        if (argc == 5 && std::string(argv[1]) == "hold-lock") return hold_lock(argv[2], argv[3], argv[4]);
        if (argc == 3 && std::string(argv[1]) == "corrupt-frame") return corrupt_frame(argv[2]);
        if (argc == 3 && std::string(argv[1]) == "corrupt-version") return corrupt_version(argv[2]);
        if (argc == 3 && std::string(argv[1]) == "corrupt-layout") return corrupt_layout(argv[2]);
        if (argc == 3 && std::string(argv[1]) == "corrupt-index") return corrupt_index(argv[2]);
        if (argc == 5 && std::string(argv[1]) == "short-layout") {
            return create_short_layout(argv[2], argv[3], argv[4]);
        }
        if (argc == 5 && std::string(argv[1]) == "partial-create") {
            return partial_create(argv[2], argv[3], static_cast<std::uint32_t>(std::stoul(argv[4])), true);
        }
        if (argc == 4 && std::string(argv[1]) == "partial-abort") {
            return partial_create(argv[2], argv[3], 0, false);
        }
        return 2;
    } catch (const std::exception& error) {
        std::cerr << "test peer: " << error.what() << '\n';
        return 1;
    }
}
