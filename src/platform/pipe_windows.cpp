#define NOMINMAX
#include <windows.h>

#include "backend.hpp"

#include <map>
#include <mutex>

namespace shm_ring_lab::detail::platform {
namespace {

struct Channel {
    std::wstring name;
    HANDLE server = INVALID_HANDLE_VALUE;
    HANDLE event = nullptr;
    bool connected = false;
    HANDLE client = INVALID_HANDLE_VALUE;

    ~Channel() {
        if (client != INVALID_HANDLE_VALUE) ::CloseHandle(client);
        if (server != INVALID_HANDLE_VALUE) ::CloseHandle(server);
        if (event) ::CloseHandle(event);
    }

    bool prepare() {
        if (server != INVALID_HANDLE_VALUE) return true;
        if (!event) event = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!event) return false;
        server = ::CreateNamedPipeW(name.c_str(),
            PIPE_ACCESS_INBOUND | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
            PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
            1, 0, 4096, 0, nullptr);
        return server != INVALID_HANDLE_VALUE;
    }

    bool attach_client() {
        client = ::CreateFileW(name.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                               SECURITY_SQOS_PRESENT | SECURITY_ANONYMOUS, nullptr);
        if (client == INVALID_HANDLE_VALUE) return false;
        DWORD mode = PIPE_NOWAIT;
        if (::SetNamedPipeHandleState(client, &mode, nullptr, nullptr)) return true;
        ::CloseHandle(client);
        client = INVALID_HANDLE_VALUE;
        return false;
    }

    void signal() {
        // Reopen once if a previous server handle has gone away. A full
        // nonblocking pipe already contains a wakeup, so a short write is fine.
        for (int attempt = 0; attempt < 2; ++attempt) {
            if (client == INVALID_HANDLE_VALUE && !attach_client()) return;
            const char token = 1;
            DWORD written = 0;
            if (::WriteFile(client, &token, 1, &written, nullptr)) return;
            ::CloseHandle(client);
            client = INVALID_HANDLE_VALUE;
        }
    }

    bool wait(std::chrono::steady_clock::time_point deadline) {
        using namespace std::chrono;
        for (;;) {
            const auto left = ceil<milliseconds>(deadline - steady_clock::now()).count();
            if (left <= 0) return true;
            OVERLAPPED op{};
            op.hEvent = event;
            ::ResetEvent(event);
            char tokens[64];
            DWORD received = 0;
            const BOOL done = connected
                ? ::ReadFile(server, tokens, sizeof(tokens), &received, &op)
                : ::ConnectNamedPipe(server, &op);
            DWORD error = done ? ERROR_SUCCESS : ::GetLastError();
            if (error == ERROR_IO_PENDING) {
                const auto result = ::WaitForSingleObject(event, static_cast<DWORD>(left));
                if (result != WAIT_OBJECT_0) ::CancelIoEx(server, &op);
                // Always retire the operation before releasing its stack buffer.
                error = ::GetOverlappedResult(server, &op, &received, TRUE)
                    ? ERROR_SUCCESS : ::GetLastError();
                if (result == WAIT_FAILED) return false;
                if (error == ERROR_OPERATION_ABORTED) return true;
            }
            if (error == ERROR_BROKEN_PIPE || error == ERROR_NO_DATA) {
                ::DisconnectNamedPipe(server);
                connected = false;
                return true; // Peer detached. Recheck the ring and the deadline.
            }
            if (connected) return error == ERROR_SUCCESS;
            if (error != ERROR_SUCCESS && error != ERROR_PIPE_CONNECTED) return false;
            connected = true;
        }
    }
};

} // namespace

struct PipeSignals {
    Channel readable, writable;

    explicit PipeSignals(const std::string& name) {
        DWORD session = 0;
        if (!::ProcessIdToSessionId(::GetCurrentProcessId(), &session)) {
            throw std::runtime_error("cannot identify Windows logon session");
        }
        const auto prefix = L"\\\\.\\pipe\\shuttle-" + std::to_wstring(session) +
                            L"-" + std::wstring(name.begin(), name.end());
        readable.name = prefix + L"-read";
        writable.name = prefix + L"-write";
    }

    Channel& channel(Waiter role) {
        return role == Waiter::pipe_reader ? readable : writable;
    }
};

// Multiple handles in one process can take turns in the same SPSC role.
// Share their connection without extending the lifetime of the session.
// Only the first attachment consults the registry, under the ring lock.
static Channel& channel(Mapping& mapping, Waiter role) {
    if (!mapping.pipes) {
        static std::mutex mutex;
        static std::map<std::string, std::weak_ptr<PipeSignals>> connections;
        const std::lock_guard lock(mutex);
        std::erase_if(connections, [](const auto& item) { return item.second.expired(); });
        auto& connection = connections[mapping.name];
        mapping.pipes = connection.lock();
        if (!mapping.pipes) {
            mapping.pipes = std::make_shared<PipeSignals>(mapping.name);
            connection = mapping.pipes;
        }
    }
    return mapping.pipes->channel(role);
}

bool prepare_pipe(Mapping& mapping, Waiter role) noexcept {
    try {
        return channel(mapping, role).prepare();
    } catch (...) {
        return false;
    }
}

void notify_pipe(Mapping& mapping, Waiter role) noexcept {
    try {
        channel(mapping, role).signal();
    } catch (...) {
        // The frame is already committed. A signal cannot roll it back.
    }
}

bool wait_pipe(Mapping& mapping, Waiter role, std::chrono::steady_clock::time_point deadline) noexcept {
    return mapping.pipes->channel(role).wait(deadline);
}

} // namespace shm_ring_lab::detail::platform
