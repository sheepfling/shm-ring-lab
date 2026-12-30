#include "shm_ring_lab/session.hpp"
#ifdef SHM_RING_TEST_FRAGMENTS
#include "../examples/typed_messages/ordered_channel.hpp"
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

using namespace std::chrono_literals;
using shm_ring_lab::Session;
using shm_ring_lab::Status;

namespace {

void expect(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

std::string unique_name() {
    static std::uint32_t counter = 0;
#ifdef _WIN32
    const auto pid = static_cast<unsigned long long>(::GetCurrentProcessId());
#else
    const auto pid = static_cast<unsigned long long>(::getpid());
#endif
    return "srl" + std::to_string(pid) + "x" + std::to_string(++counter);
}

std::filesystem::path marker_path(const std::string& name) {
    return std::filesystem::temp_directory_path() / (name + ".ready");
}

void write_text_file(const std::filesystem::path& path, const std::string& contents) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(contents.data(), static_cast<std::streamsize>(contents.size()));
    file.flush();
    expect(static_cast<bool>(file), "failed to write test input/handshake file " + path.string());
}

#ifdef _WIN32

std::wstring widen(const std::string& input) {
    return std::wstring(input.begin(), input.end());
}

std::wstring quote_argument(const std::wstring& arg) {
    std::wstring result = L"\"";
    std::size_t slashes = 0;
    for (wchar_t ch : arg) {
        if (ch == L'\\') {
            ++slashes;
        } else if (ch == L'\"') {
            result.append(slashes * 2 + 1, L'\\');
            result.push_back(L'\"');
            slashes = 0;
        } else {
            result.append(slashes, L'\\');
            result.push_back(ch);
            slashes = 0;
        }
    }
    result.append(slashes * 2, L'\\');
    result.push_back(L'\"');
    return result;
}

class Child {
public:
    Child(const std::string& executable, const std::vector<std::string>& args,
          bool watchdog_group = false, const std::filesystem::path& stdin_file = {},
          bool open_stdin_pipe = false) {
        if (watchdog_group) {
            job_ = ::CreateJobObjectW(nullptr, nullptr);
            if (job_ == nullptr) throw std::runtime_error("CreateJobObjectW failed");
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
            limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
            if (!::SetInformationJobObject(job_, JobObjectExtendedLimitInformation,
                    &limits, sizeof(limits))) {
                const auto error = ::GetLastError();
                ::CloseHandle(job_);
                job_ = nullptr;
                throw std::runtime_error("SetInformationJobObject failed (" + std::to_string(error) + ")");
            }
        }
        std::wstring command = quote_argument(widen(executable));
        for (const auto& arg : args) command += L" " + quote_argument(widen(arg));
        std::vector<wchar_t> mutable_command(command.begin(), command.end());
        mutable_command.push_back(L'\0');
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        HANDLE input_handle = INVALID_HANDLE_VALUE;
        HANDLE stdin_pipe_write = INVALID_HANDLE_VALUE;
        HANDLE null_handle = INVALID_HANDLE_VALUE;
        BOOL inherit_handles = FALSE;
        if (open_stdin_pipe) {
            SECURITY_ATTRIBUTES attributes{};
            attributes.nLength = sizeof(attributes);
            attributes.bInheritHandle = TRUE;
            if (!::CreatePipe(&input_handle, &stdin_pipe_write, &attributes, 0)) {
                const auto error = ::GetLastError();
                if (job_ != nullptr) ::CloseHandle(job_);
                job_ = nullptr;
                throw std::runtime_error("CreatePipe(stdin) failed (" + std::to_string(error) + ")");
            }
            if (!::SetHandleInformation(stdin_pipe_write, HANDLE_FLAG_INHERIT, 0)) {
                const auto error = ::GetLastError();
                ::CloseHandle(input_handle);
                ::CloseHandle(stdin_pipe_write);
                if (job_ != nullptr) ::CloseHandle(job_);
                job_ = nullptr;
                throw std::runtime_error("SetHandleInformation(stdin pipe) failed (" +
                                         std::to_string(error) + ")");
            }
        } else if (!stdin_file.empty()) {
            SECURITY_ATTRIBUTES attributes{};
            attributes.nLength = sizeof(attributes);
            attributes.bInheritHandle = TRUE;
            input_handle = ::CreateFileW(stdin_file.c_str(), GENERIC_READ,
                                         FILE_SHARE_READ, &attributes, OPEN_EXISTING,
                                         FILE_ATTRIBUTE_NORMAL, nullptr);
            if (input_handle == INVALID_HANDLE_VALUE) {
                const auto error = ::GetLastError();
                if (job_ != nullptr) ::CloseHandle(job_);
                job_ = nullptr;
                throw std::runtime_error("CreateFileW(stdin) failed (" + std::to_string(error) + ")");
            }
        }
        if (!stdin_file.empty() || open_stdin_pipe) {
            SECURITY_ATTRIBUTES attributes{};
            attributes.nLength = sizeof(attributes);
            attributes.bInheritHandle = TRUE;
            null_handle = ::CreateFileW(L"NUL", GENERIC_WRITE,
                                        FILE_SHARE_READ | FILE_SHARE_WRITE, &attributes,
                                        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (null_handle == INVALID_HANDLE_VALUE) {
                const auto error = ::GetLastError();
                if (input_handle != INVALID_HANDLE_VALUE) ::CloseHandle(input_handle);
                if (stdin_pipe_write != INVALID_HANDLE_VALUE) ::CloseHandle(stdin_pipe_write);
                if (job_ != nullptr) ::CloseHandle(job_);
                job_ = nullptr;
                throw std::runtime_error("CreateFileW(NUL) failed (" + std::to_string(error) + ")");
            }
            startup.dwFlags = STARTF_USESTDHANDLES;
            startup.hStdInput = input_handle;
            startup.hStdOutput = null_handle;
            startup.hStdError = null_handle;
            inherit_handles = TRUE;
            stdin_write_ = stdin_pipe_write;
        }
        const DWORD flags = CREATE_NO_WINDOW | (job_ != nullptr ? CREATE_SUSPENDED : 0U);
        const BOOL created = ::CreateProcessW(nullptr, mutable_command.data(), nullptr, nullptr,
                                              inherit_handles, flags, nullptr, nullptr,
                                              &startup, &process_);
        const auto create_error = created ? ERROR_SUCCESS : ::GetLastError();
        if (input_handle != INVALID_HANDLE_VALUE) ::CloseHandle(input_handle);
        if (null_handle != INVALID_HANDLE_VALUE) ::CloseHandle(null_handle);
        if (!created) {
            if (stdin_write_ != INVALID_HANDLE_VALUE) ::CloseHandle(stdin_write_);
            stdin_write_ = INVALID_HANDLE_VALUE;
            if (job_ != nullptr) ::CloseHandle(job_);
            job_ = nullptr;
            throw std::runtime_error("CreateProcessW failed (" + std::to_string(create_error) + ")");
        }
        if (job_ != nullptr) {
            if (!::AssignProcessToJobObject(job_, process_.hProcess)) {
                const auto error = ::GetLastError();
                (void)::TerminateProcess(process_.hProcess, 137);
                (void)::WaitForSingleObject(process_.hProcess, 5000);
                ::CloseHandle(process_.hThread);
                ::CloseHandle(process_.hProcess);
                close_stdin();
                ::CloseHandle(job_);
                process_ = {};
                job_ = nullptr;
                throw std::runtime_error("AssignProcessToJobObject failed (" + std::to_string(error) + ")");
            }
            if (::ResumeThread(process_.hThread) == static_cast<DWORD>(-1)) {
                const auto error = ::GetLastError();
                (void)::TerminateJobObject(job_, 137);
                (void)::WaitForSingleObject(process_.hProcess, 5000);
                ::CloseHandle(process_.hThread);
                ::CloseHandle(process_.hProcess);
                close_stdin();
                ::CloseHandle(job_);
                process_ = {};
                job_ = nullptr;
                throw std::runtime_error("ResumeThread failed (" + std::to_string(error) + ")");
            }
        }
        ::CloseHandle(process_.hThread);
        process_.hThread = nullptr;
    }
    Child(const Child&) = delete;
    Child& operator=(const Child&) = delete;
    ~Child() { terminate(); close_stdin(); close_handles(); }

    bool wait_for(std::chrono::milliseconds timeout, int& exit_code) {
        const auto value = ::WaitForSingleObject(process_.hProcess, static_cast<DWORD>(timeout.count()));
        if (value == WAIT_TIMEOUT) return false;
        if (value != WAIT_OBJECT_0) throw std::runtime_error("WaitForSingleObject failed");
        DWORD code = 1;
        if (!::GetExitCodeProcess(process_.hProcess, &code)) throw std::runtime_error("GetExitCodeProcess failed");
        exit_code = static_cast<int>(code);
        finished_ = true;
        return true;
    }
    void terminate() noexcept {
        if (!finished_ && process_.hProcess != nullptr) {
            if (job_ != nullptr) (void)::TerminateJobObject(job_, 137);
            else (void)::TerminateProcess(process_.hProcess, 137);
            (void)::WaitForSingleObject(process_.hProcess, 5000);
            finished_ = true;
        }
    }
    void close_stdin() noexcept {
        if (stdin_write_ != INVALID_HANDLE_VALUE) ::CloseHandle(stdin_write_);
        stdin_write_ = INVALID_HANDLE_VALUE;
    }

private:
    void close_handles() noexcept {
        if (process_.hProcess != nullptr) ::CloseHandle(process_.hProcess);
        process_.hProcess = nullptr;
        if (job_ != nullptr) ::CloseHandle(job_);
        job_ = nullptr;
    }
    PROCESS_INFORMATION process_{};
    HANDLE job_ = nullptr;
    HANDLE stdin_write_ = INVALID_HANDLE_VALUE;
    bool finished_ = false;
};

#else

class Child {
public:
    Child(const std::string& executable, const std::vector<std::string>& args,
          bool watchdog_group = false, const std::filesystem::path& stdin_file = {},
          bool open_stdin_pipe = false)
        : watchdog_group_(watchdog_group) {
        int stdin_pipe[2] = {-1, -1};
        if (open_stdin_pipe && ::pipe(stdin_pipe) != 0) {
            throw std::runtime_error("pipe(stdin) failed");
        }
        pid_ = ::fork();
        if (pid_ < 0) {
            if (stdin_pipe[0] >= 0) ::close(stdin_pipe[0]);
            if (stdin_pipe[1] >= 0) ::close(stdin_pipe[1]);
            throw std::runtime_error("fork failed");
        }
        if (pid_ == 0) {
            if (watchdog_group_) (void)::setpgid(0, 0);
            if (open_stdin_pipe) {
                (void)::close(stdin_pipe[1]);
                if (stdin_pipe[0] != STDIN_FILENO && ::dup2(stdin_pipe[0], STDIN_FILENO) < 0) {
                    ::_exit(126);
                }
                if (stdin_pipe[0] != STDIN_FILENO) (void)::close(stdin_pipe[0]);
            } else if (!stdin_file.empty()) {
                const int input = ::open(stdin_file.c_str(), O_RDONLY);
                if (input < 0) ::_exit(126);
                if (input != STDIN_FILENO) {
                    if (::dup2(input, STDIN_FILENO) < 0) ::_exit(126);
                    (void)::close(input);
                }
            }
            if (open_stdin_pipe || !stdin_file.empty()) {
                const int null_output = ::open("/dev/null", O_WRONLY);
                if (null_output < 0) ::_exit(126);
                if ((null_output != STDOUT_FILENO &&
                     ::dup2(null_output, STDOUT_FILENO) < 0) ||
                    (null_output != STDERR_FILENO &&
                     ::dup2(null_output, STDERR_FILENO) < 0)) {
                    ::_exit(126);
                }
                if (null_output != STDOUT_FILENO && null_output != STDERR_FILENO) {
                    (void)::close(null_output);
                }
            }
            std::vector<std::string> storage;
            storage.reserve(args.size() + 1);
            storage.push_back(executable);
            storage.insert(storage.end(), args.begin(), args.end());
            std::vector<char*> argv;
            argv.reserve(storage.size() + 1);
            for (auto& item : storage) argv.push_back(item.data());
            argv.push_back(nullptr);
            ::execv(executable.c_str(), argv.data());
            ::_exit(127);
        }
        if (open_stdin_pipe) {
            (void)::close(stdin_pipe[0]);
            stdin_write_ = stdin_pipe[1];
        }
        if (watchdog_group_) (void)::setpgid(pid_, pid_);
    }
    Child(const Child&) = delete;
    Child& operator=(const Child&) = delete;
    ~Child() { terminate(); close_stdin(); }

    bool wait_for(std::chrono::milliseconds timeout, int& exit_code) {
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        for (;;) {
            int status = 0;
            const auto result = ::waitpid(pid_, &status, WNOHANG);
            if (result == pid_) {
                finished_ = true;
                exit_code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
                return true;
            }
            if (result < 0 && errno != EINTR) throw std::runtime_error("waitpid failed");
            if (std::chrono::steady_clock::now() >= deadline) return false;
            std::this_thread::sleep_for(5ms);
        }
    }
    void terminate() noexcept {
        if (!finished_ && pid_ > 0) {
            (void)::kill(watchdog_group_ ? -pid_ : pid_, SIGKILL);
            const auto deadline = std::chrono::steady_clock::now() + 5s;
            for (;;) {
                int status = 0;
                const auto result = ::waitpid(pid_, &status, WNOHANG);
                if (result == pid_ || (result < 0 && errno != EINTR)) break;
                if (std::chrono::steady_clock::now() >= deadline) {
                    std::fprintf(stderr,
                                 "child %ld did not reap within 5 seconds after SIGKILL; "
                                 "leaving final cleanup to the operating system\n",
                                 static_cast<long>(pid_));
                    break;
                }
                std::this_thread::sleep_for(5ms);
            }
            finished_ = true;
        }
    }
    void close_stdin() noexcept {
        if (stdin_write_ >= 0) ::close(stdin_write_);
        stdin_write_ = -1;
    }

private:
    pid_t pid_ = -1;
    int stdin_write_ = -1;
    bool finished_ = false;
    bool watchdog_group_ = false;
};

#endif

void wait_success(Child& child, std::chrono::milliseconds timeout, const char* description) {
    int code = -1;
    expect(child.wait_for(timeout, code), std::string(description) + " exceeded its process deadline");
    expect(code == 0, std::string(description) + " exited with code " + std::to_string(code));
}

void wait_marker(const std::filesystem::path& path) {
    const auto deadline = std::chrono::steady_clock::now() + 3s;
    while (!std::filesystem::exists(path)) {
        if (std::chrono::steady_clock::now() >= deadline) {
            throw std::runtime_error("child readiness handshake exceeded 3 seconds");
        }
        std::this_thread::sleep_for(5ms);
    }
}

void test_fifo_wraparound_and_shutdown(const std::string& peer) {
    const auto name = unique_name();
    {
        auto owner = Session::create(name, {4, 32});
        Child consumer(peer, {"consume", name, "300", "item-"});
        std::this_thread::sleep_for(30ms);
        Child producer(peer, {"produce", name, "300", "item-"});
        wait_success(producer, 12s, "producer");
        wait_success(consumer, 12s, "consumer");
    }
    expect(Session::remove(name), "cleanup after FIFO test failed");
}

void test_empty_timeout(const std::string& peer) {
    const auto name = unique_name();
    const auto marker = marker_path(name);
    {
        auto owner = Session::create(name, {2, 32});
        Child consumer(peer, {"empty-wait", name, marker.string()});
        wait_marker(marker);
        Child producer(peer, {"produce", name, "1", "wake"});
        wait_success(producer, 5s, "empty-timeout producer");
        wait_success(consumer, 5s, "empty-timeout consumer");
    }
    std::filesystem::remove(marker);
    expect(Session::remove(name), "cleanup after empty test failed");
}

void exercise_wait_policy(shm_ring_lab::Notification backend) {
    using shm_ring_lab::Message;
    const auto name = unique_name();
    {
        auto tx = Session::create(name, {2, 8}, {.spin_us = 0, .notification = backend});
        auto rx = Session::open(name, {.spin_us = 0, .notification = backend});
        auto polling = Session::open(name, {.spin_us = 5, .poll_interval_us = 1000});
        expect(tx.wait_options().notification == backend && rx.wait_options().notification == backend &&
               polling.wait_options().notification == shm_ring_lab::Notification::poll &&
               tx.wait_options().spin_us == 0 && rx.wait_options().poll_interval_us == 0 &&
               polling.wait_options().spin_us == 5 && polling.wait_options().poll_interval_us == 1000,
               "wait policy leaked across handles");
        expect(polling.receive(5ms).status == Status::timeout, "polling deadline failed");
        expect(rx.try_receive().status == Status::empty && rx.try_stats().wait_calls == 0,
               "try_receive entered a wait");
        expect(rx.receive(5ms).status == Status::timeout, "parked receive did not time out");
        expect(rx.try_stats().wait_calls >= 1 && tx.try_stats().wait_calls == 0,
               "expected per-handle wait counts");
        const Message frame{42};
        expect(tx.try_send(frame) == Status::ok && tx.try_send(frame) == Status::ok,
               "failed to fill queue after timeout");
        expect(tx.send(frame, 5ms) == Status::timeout, "parked send did not time out");

        expect(tx.try_stats().writer_full_events == 1, "retry changed full-event count");
        auto writer = std::async(std::launch::async, [&] { return tx.send(frame, 2s); });
        std::this_thread::sleep_for(25ms);
        expect(rx.poll(2, 2).messages.size() == 2, "batch drain failed");
        expect(writer.get() == Status::ok && rx.try_receive().message == frame,
               "batch drain did not wake a parked writer");

        // Any retained signal from the earlier timeout must only cause a recheck.
        expect(rx.receive(5ms).status == Status::timeout, "stale wake bypassed queue predicate");
        auto reader = std::async(std::launch::async, [&] { return rx.receive(2s); });
        std::this_thread::sleep_for(25ms);
        expect(tx.close_writer() == Status::ok, "close failed");
        expect(reader.get().status == Status::closed, "close did not wake a parked reader");
    }
    expect(Session::remove(name), "cleanup after wait policy test failed");
}

void test_wait_policy(const std::string&) {
    using shm_ring_lab::Notification;
    exercise_wait_policy(Notification::native);
    exercise_wait_policy(Notification::pipe);

    const auto name = unique_name();
    {
        auto owner = Session::create(name, {2, 8});
        auto writer = Session::open(name, {.spin_us = 0, .notification = Notification::poll});
        expect(writer.wait_options().poll_interval_us == 1000, "default polling interval changed");
        for (int i = 0; i < 3; ++i) {
            auto reader = Session::open(name, {.spin_us = 0, .notification = Notification::pipe});
            expect(reader.try_receive().status == Status::empty, "pipe try_receive should be immediate");
            auto read = std::async(std::launch::async, [&] { return reader.receive(2s); });
            std::this_thread::sleep_for(20ms);
            auto& sender = i % 2 == 0 ? owner : writer;
            expect(sender.try_send(shm_ring_lab::Message{7}) == Status::ok, "mixed backend send failed");
            expect(read.get().message == shm_ring_lab::Message{7}, "mixed backend wake failed");
        }
    }
    expect(Session::remove(name), "pipe cleanup failed");
    {
        auto recreated = Session::create(name, {}, {.spin_us = 0, .notification = Notification::pipe});
        expect(recreated.receive(5ms).status == Status::timeout, "recreated pipe saw stale data");
    }
    expect(Session::remove(name), "recreated pipe cleanup failed");
}

void test_full_timeout_and_idle_peer_death(const std::string& peer) {
    const auto name = unique_name();
    const auto marker = marker_path(name);
    {
        auto session = Session::create(name, {2, 4});
        expect(session.claim_writer() == Status::ok, "writer role claim failed");
        Child consumer(peer, {"claim-wait", name, marker.string()});
        wait_marker(marker);
        const std::uint8_t value = 7;
        expect(session.send(std::as_bytes(std::span{&value, 1}), 500ms) == Status::ok, "first full-test send failed");
        expect(session.send(std::as_bytes(std::span{&value, 1}), 500ms) == Status::ok, "second full-test send failed");
        const auto start = std::chrono::steady_clock::now();
        expect(session.send(std::as_bytes(std::span{&value, 1}), 150ms) == Status::timeout, "full ring did not apply backpressure");
        expect(std::chrono::steady_clock::now() - start < 1s, "full-ring timeout was not bounded");
        consumer.terminate(); // registered reader exits without draining the full ring
        const auto dead_start = std::chrono::steady_clock::now();
        expect(session.send(std::as_bytes(std::span{&value, 1}), 150ms) == Status::timeout, "dead idle reader did not remain bounded");
        expect(std::chrono::steady_clock::now() - dead_start < 1s, "dead-peer send exceeded its deadline");
    }
    std::filesystem::remove(marker);
    expect(Session::remove(name), "cleanup after peer-death test failed");
}

void test_single_attempt_flow_control(const std::string& peer) {
    using shm_ring_lab::Message;
    const auto data_name = unique_name();
    const auto control_name = unique_name();
    const auto ready = marker_path(data_name);
    const auto release = marker_path(control_name);
    std::filesystem::remove(ready);
    std::filesystem::remove(release);
    {
        auto data = Session::create(data_name, {2, 4});
        auto control = Session::create(control_name, {2, 4});
        expect(data.try_receive().status == Status::empty, "open ring should be empty");
        expect(data.receive(0ms).status == Status::timeout, "legacy empty receive changed");
        expect(data.try_send(Message(5)) == Status::too_large, "oversized try_send accepted");

        Child holder(peer, {"hold-lock", data_name, ready.string(), release.string()});
        wait_marker(ready);
        expect(data.try_receive().status == Status::would_block, "contended read reported empty");
        expect(data.poll(1, 4).status == Status::would_block, "contended poll reported empty");
        expect(data.try_stats().status == Status::would_block, "contended observation succeeded");
        expect(data.try_send(Message{9}) == Status::would_block, "contended write succeeded");
        write_text_file(release, "release");
        wait_success(holder, 3s, "lock holder");

        const Message first{0, 0xff, 1, 2};
        const Message next{3};
        expect(data.try_send(std::as_bytes(std::span{first})) == Status::ok, "first send failed");
        expect(data.try_send(Message{}) == Status::ok, "zero-byte send failed");
        expect(data.try_send(next) == Status::would_block, "full ring admitted another frame");
        expect(data.send(next, 0ms) == Status::timeout, "legacy full send changed");

        // The control process must finish before we release any data capacity.
        Child producer(peer, {"produce", control_name, "1", "ctl"});
        wait_success(producer, 3s, "independent control producer");
        const auto progress = control.try_receive();
        expect(progress.status == Status::ok && progress.message == Message{'c', 't', 'l', '0'},
               "control did not progress while data was full");

        const auto short_read = data.try_receive(first.size() - 1);
        expect(short_read.status == Status::budget_too_small && short_read.message.empty(), "partial receive");
        expect(data.try_send(next) == Status::would_block, "short read freed a slot");
        const auto exact = data.try_receive(first.size());
        expect(exact.status == Status::ok && exact.message == first, "head lost after short read");
        expect(data.try_send(next) == Status::ok, "retry after drain failed");
        expect(data.close_writer() == Status::ok, "close failed");
        expect(data.try_send(next) == Status::closed, "closed writer accepted a frame");
        const auto zero = data.try_receive(0);
        expect(zero.status == Status::ok && zero.message.empty(), "zero-byte frame lost");
        expect(data.try_receive(0).status == Status::budget_too_small, "closed ring skipped head");
        const auto last = data.try_receive();
        expect(last.status == Status::ok && last.message == next, "retry payload changed");
        expect(data.try_receive().status == Status::closed, "missing close or duplicate retry");
        const auto stats = data.try_stats();
        expect(stats.status == Status::ok && stats.writer_full_events == 3,
               "expected two blocked attempts and one deadline send on a full ring");
    }
    std::filesystem::remove(ready);
    std::filesystem::remove(release);
    expect(Session::remove(data_name), "data ring cleanup failed");
    expect(Session::remove(control_name), "control ring cleanup failed");
}

void test_binding_copy_helpers(const std::string& peer) {
    using shm_ring_lab::Message;
    const auto name = unique_name();
    {
        auto writer = Session::create(name, {3, 8});
        auto reader = Session::open(name);
        expect(writer.try_send(Message{1, 2, 3}) == Status::ok, "copy-helper send failed");
        expect(writer.try_send(Message{}) == Status::ok, "empty copy-helper send failed");

        const auto peek = reader.try_inspect_receive(8);
        expect(peek.status == Status::ok && peek.size == 3, "inspect consumed or mis-sized the head");
        expect(reader.try_stats().queued_frames == 2, "inspect removed a frame");

        // Windows headers define `small` as a macro for `char`.
        std::array<std::byte, 2> short_dest{};
        std::size_t copied = 99;
        expect(reader.try_copy_receive(short_dest, copied, 8) == Status::budget_too_small && copied == 0,
               "short destination consumed the frame");
        expect(reader.try_inspect_receive(8).size == 3, "short copy lost the head");

        std::array<std::byte, 8> dest{};
        expect(reader.try_copy_receive(dest, copied, 8) == Status::ok && copied == 3 &&
               dest[0] == std::byte{1} && dest[2] == std::byte{3}, "copy_receive payload mismatch");
        const auto empty = reader.inspect_receive(0ms);
        expect(empty.status == Status::ok && empty.size == 0, "empty frame inspect failed");
        expect(reader.try_copy_receive(dest, copied, 0) == Status::ok && copied == 0,
               "empty copy_receive failed");

        expect(writer.try_send(Message{4, 5}) == Status::ok && writer.try_send(Message{6}) == Status::ok,
               "poll-helper setup failed");
        const auto batch = reader.inspect_poll(2, 8);
        expect(batch.status == Status::ok && batch.sizes == std::vector<std::size_t>{2, 1} &&
               batch.payload_bytes == 3, "inspect_poll changed the prefix");
        expect(reader.try_stats().queued_frames == 2, "inspect_poll consumed frames");
        std::array<std::byte, 2> first{};
        std::array<std::byte, 1> second{};
        std::span<std::byte> dests[] = {first, second};
        expect(reader.copy_poll(dests, 2, 8) == Status::ok && first[0] == std::byte{4} &&
               second[0] == std::byte{6}, "copy_poll payload mismatch");
        expect(reader.try_receive().status == Status::empty, "copy_poll left a copied frame");

        expect(writer.try_send(Message{7, 8, 9}) == Status::ok, "alloc-helper send failed");
        const auto fail_alloc = [](void*, std::size_t) -> std::byte* { return nullptr; };
        copied = 0;
        expect(reader.try_receive_alloc(8, fail_alloc, nullptr, copied) == Status::invalid_argument &&
               copied == 0, "failed allocation reported success");
        const auto kept = reader.try_receive();
        expect(kept.status == Status::ok && kept.message == Message{7, 8, 9},
               "failed allocation consumed the frame");

        expect(writer.try_send(Message{}) == Status::ok, "empty alloc-helper send failed");
        expect(reader.try_receive_alloc(8, fail_alloc, nullptr, copied) == Status::invalid_argument &&
               copied == 0, "null allocation consumed an empty frame");
        const auto empty_kept = reader.try_receive();
        expect(empty_kept.status == Status::ok && empty_kept.message.empty(),
               "empty frame lost after failed allocation");

        std::byte scratch{};
        const auto ok_alloc = [](void* context, std::size_t) -> std::byte* {
            return static_cast<std::byte*>(context);
        };
        expect(writer.try_send(Message{}) == Status::ok, "empty alloc success setup failed");
        expect(reader.try_receive_alloc(0, ok_alloc, &scratch, copied) == Status::ok && copied == 0,
               "empty alloc receive failed");
    }
    expect(Session::remove(name), "copy-helper cleanup failed");

    const auto contended = unique_name();
    const auto ready = marker_path(contended);
    const auto release = marker_path(contended + "r");
    std::filesystem::remove(ready);
    std::filesystem::remove(release);
    {
        auto session = Session::create(contended, {2, 8});
        Child holder(peer, {"hold-lock", contended, ready.string(), release.string()});
        wait_marker(ready);
        std::size_t copied = 0;
        std::byte scratch{};
        const auto ok_alloc = [](void* context, std::size_t) -> std::byte* {
            return static_cast<std::byte*>(context);
        };
        expect(session.receive_alloc(0ms, ok_alloc, &scratch, copied) == Status::timeout,
               "zero-timeout receive_alloc reported contention as backpressure");
        expect(session.try_receive_alloc(8, ok_alloc, &scratch, copied) == Status::would_block,
               "try_receive_alloc lost would_block under contention");
        write_text_file(release, "release");
        wait_success(holder, 3s, "copy-helper lock holder");
    }
    std::filesystem::remove(ready);
    std::filesystem::remove(release);
    expect(Session::remove(contended), "contended copy-helper cleanup failed");
}

void test_batch_and_stats(const std::string& peer) {
    using shm_ring_lab::Message;
    const auto name = unique_name();
    {
        auto writer = Session::create(name, {3, 8});
        auto reader = Session::open(name);
        expect(reader.poll(0, 1).status == Status::invalid_argument, "zero frame limit accepted");
        expect(reader.poll(1, 0).status == Status::empty, "empty poll failed");
        const Message first{1, 2}, second{3, 4, 5}, last{6, 7, 8, 9};
        expect(writer.try_send(first) == Status::ok && writer.try_send(Message{}) == Status::ok &&
               writer.try_send(second) == Status::ok, "batch setup failed");
        expect(writer.send(last, 20ms) == Status::timeout, "full send did not time out");
        const auto initial = reader.try_stats();
        expect(initial.status == Status::ok && initial.queued_frames == 3 && initial.queued_bytes == 5 &&
               initial.writer_peak_frames == 0 && initial.writer_full_events == 0 && !initial.writer_closed,
               "reader must see live occupancy and its own history");
        expect(reader.poll(SIZE_MAX, 1).status == Status::budget_too_small, "short budget lost head");
        const auto one = reader.poll(1, SIZE_MAX);
        expect(one.status == Status::ok && one.messages == std::vector<Message>{first} &&
               one.payload_bytes == 2, "frame limit ignored");
        expect(writer.try_send(last) == Status::ok, "wrapped send failed");
        const auto wrapped = writer.try_stats();
        expect(wrapped.status == Status::ok && wrapped.queued_frames == 3 && wrapped.queued_bytes == 7 &&
               wrapped.writer_peak_frames == 3 && wrapped.writer_peak_bytes == 7 &&
               wrapped.writer_full_events == 1, "wrong wrapped occupancy or per-call backpressure");
        const auto zeros = reader.poll(3, 0);
        expect(zeros.status == Status::ok && zeros.payload_bytes == 0 &&
               zeros.messages == std::vector<Message>{Message{}}, "zero budget dropped empty frame");
        const auto partial = reader.poll(2, 6);
        expect(partial.status == Status::ok && partial.payload_bytes == 3 &&
               partial.messages == std::vector<Message>{second}, "byte limit ignored");
        expect(writer.try_send(first) == Status::ok && writer.close_writer() == Status::ok,
               "could not close with pending frames");
        const auto tail = reader.poll(SIZE_MAX, SIZE_MAX);
        expect(tail.status == Status::ok && tail.messages == std::vector<Message>{last, first} &&
               tail.payload_bytes == 6, "wrong drained batch");
        expect(reader.poll(1, 0).status == Status::closed, "missing EOF after batch");
        const auto drained = writer.try_stats();
        expect(drained.status == Status::ok && drained.writer_closed && drained.queued_frames == 0 &&
               drained.queued_bytes == 0 && drained.writer_peak_frames == 3 && drained.writer_peak_bytes == 7,
               "drain erased writer history");
    }
    expect(Session::remove(name), "batch cleanup failed");

    const auto remote = unique_name();
    {
        auto observer = Session::create(remote, {2, 8});
        expect(observer.try_stats().status == Status::ok, "fresh observation failed");
        Child producer(peer, {"produce", remote, "2", "p"});
        wait_success(producer, 3s, "observed producer");
        const auto snapshot = observer.try_stats();
        expect(snapshot.status == Status::ok && snapshot.queued_bytes == 4 && snapshot.queued_frames == 2 &&
               snapshot.writer_closed, "incorrect cross-process snapshot");
        Child consumer(peer, {"consume", remote, "2", "p"});
        wait_success(consumer, 3s, "observed consumer");
    }
    expect(Session::remove(remote), "observer cleanup failed");

    for (bool inspect : {false, true}) {
        const auto bad = unique_name();
        {
            auto session = Session::create(bad, {2, 4});
            expect(session.try_send(Message{1}) == Status::ok, "failed to prepare valid prefix");
            Child corrupt(peer, {"corrupt-frame", bad});
            wait_success(corrupt, 3s, "bad batch injector");
            if (inspect) {
                expect(session.try_stats().status == Status::invalid_frame, "counted corrupt length");
            } else {
                const auto batch = session.poll(2, 1);
                expect(batch.status == Status::invalid_frame && batch.messages.empty() &&
                       batch.payload_bytes == 0, "malformed batch returned partial data");
            }
            expect(session.poll(1, 4).status == Status::peer_failed, "corrupt session remained usable");
        }
        expect(Session::remove(bad), "malformed batch cleanup failed");
    }
}

void test_dead_lock_owner_requires_recreate(const std::string& peer) {
    const auto name = unique_name();
    const auto replacement = unique_name();
    const auto marker = marker_path(name);
    {
        auto owner = Session::create(name, {2, 16});
        Child crashed(peer, {"crash-lock", name, marker.string()});
        wait_marker(marker);
        int code = -1;
        expect(crashed.wait_for(3s, code) && code == 0, "lock-owner crash helper did not exit");
        const auto start = std::chrono::steady_clock::now();
        bool rejected = false;
        try {
            auto opened = Session::open(name);
            (void)opened;
        } catch (const std::runtime_error&) {
            rejected = true;
        }
        expect(rejected, "abandoned synchronization state was treated as usable");
        expect(std::chrono::steady_clock::now() - start < 3s,
               "dead synchronization owner blocked beyond the bound");
    }
    std::filesystem::remove(marker);
    expect(Session::remove(name), "cleanup after dead-lock-owner test failed");
    {
        auto fresh = Session::create(replacement, {2, 16});
        const std::uint8_t value = 4;
        expect(fresh.send(std::as_bytes(std::span{&value, 1}), 200ms) == Status::ok,
               "fresh-session recreation policy did not restore operation");
    }
    expect(Session::remove(replacement), "cleanup of replacement session failed");
}

void test_initialization_gate(const std::string& peer) {
    const auto name = unique_name();
    const auto marker = marker_path(name);
    {
        Child initializer(peer, {"partial-create", name, marker.string(), "300"});
        wait_marker(marker);
        const auto start = std::chrono::steady_clock::now();
        auto opened = Session::open(name);
        expect(opened.options().capacity == 2 && opened.options().max_payload_bytes == 16,
               "opener observed incomplete creator options");
        expect(std::chrono::steady_clock::now() - start < 2s,
               "opener exceeded the initialization deadline");
        wait_success(initializer, 2s, "delayed initializer");
    }
    std::filesystem::remove(marker);
    expect(Session::remove(name), "cleanup after initialization race failed");

    const auto aborted_name = unique_name();
    const auto aborted_marker = marker_path(aborted_name);
    Child abandoned_creator(peer, {"partial-abort", aborted_name, aborted_marker.string()});
    wait_marker(aborted_marker);
    const auto start = std::chrono::steady_clock::now();
    bool rejected = false;
    try {
        auto incomplete = Session::open(aborted_name);
        (void)incomplete;
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    expect(rejected, "incomplete shared-memory header was accepted");
    expect(std::chrono::steady_clock::now() - start < 3s,
           "incomplete initialization wait exceeded its bound");
    abandoned_creator.terminate();
    std::filesystem::remove(aborted_marker);
    expect(Session::remove(aborted_name), "cleanup after aborted initialization failed");
}

void test_role_ownership(const std::string& peer) {
    for (const auto* role : {"writer", "reader"}) {
        const auto name = unique_name();
        const auto marker = marker_path(name);
        {
            auto owner = Session::create(name, {2, 16});
            Child holder(peer, {"hold-role", name, role, marker.string()});
            wait_marker(marker);
            if (std::string(role) == "reader") {
                expect(owner.poll(1, 16).status == Status::role_in_use, "poll bypassed the reader role");
            }
            Child competitor(peer, {"compete-role", name, role});
            wait_success(competitor, 3s, "duplicate-role competitor");
            holder.terminate();
        }
        std::filesystem::remove(marker);
        expect(Session::remove(name), std::string("cleanup after duplicate ") + role + " test failed");
    }
}

void test_size_and_frame_validation(const std::string& peer) {
    const auto collision_name = unique_name();
    {
        auto first = Session::create(collision_name, {2, 4});
        bool collision_rejected = false;
        try {
            auto duplicate = Session::create(collision_name, {2, 4});
            (void)duplicate;
        } catch (const std::runtime_error&) {
            collision_rejected = true;
        }
        expect(collision_rejected, "exclusive create reused an active name");
        expect(first.send(std::span<const std::byte>{}, 100ms) == Status::ok,
               "failed duplicate create damaged the original session");
    }
    expect(Session::remove(collision_name), "cleanup after exclusive-create test failed");

    const auto case_name = unique_name();
    auto mixed_case_name = case_name;
    mixed_case_name.front() = 'S';
    {
        auto owner = Session::create(mixed_case_name, {2, 4});
        auto opener = Session::open(case_name);
        expect(opener.options().capacity == 2, "same-name opener rejected a valid session");
    }
    expect(Session::remove(case_name), "cleanup after name-normalization test failed");

    const auto size_name = unique_name();
    {
        auto session = Session::create(size_name, {2, 4});
        const std::uint8_t oversize[5] = {1, 2, 3, 4, 5};
        expect(session.send(std::as_bytes(std::span{oversize}), 10ms) == Status::too_large,
               "oversized outgoing frame was accepted");
        expect(session.send(std::span<const std::byte>{}, 10ms) == Status::ok,
               "zero-byte frame was rejected");
        auto empty = session.receive(10ms);
        expect(empty.status == Status::ok && empty.message.empty(),
               "zero-byte frame did not round trip");

        std::byte payload[] = {std::byte{0xff}, std::byte{0x00}, std::byte{0xa5},
                               std::byte{0x80}, std::byte{0x01}, std::byte{0xff}};
        auto slice = std::span{payload}.subspan(1, 4);
        expect(session.send(slice, 10ms) == Status::ok,
               "maximum-sized binary slice was rejected");
        payload[2] = std::byte{0x42};
        auto binary = session.receive(10ms);
        expect(binary.status == Status::ok && binary.message == shm_ring_lab::Message{0x00, 0xa5, 0x80, 0x01},
               "send did not copy the exact byte slice before returning");

        expect(session.send(shm_ring_lab::Message{0x07}, 10ms) == Status::ok, "Message convenience send failed");
        auto owned = session.receive(10ms);
        expect(owned.status == Status::ok && owned.message == shm_ring_lab::Message{0x07},
               "Message convenience overload changed the payload");
    }
    expect(Session::remove(size_name), "cleanup after size test failed");

    const auto frame_name = unique_name();
    {
        auto owner = Session::create(frame_name, {2, 4});
        Child corrupter(peer, {"corrupt-frame", frame_name});
        wait_success(corrupter, 3s, "invalid-frame injector");
        auto reader = Session::open(frame_name);
        const auto frame = reader.try_receive(0);
        expect(frame.status == Status::invalid_frame,
               "oversized frame from shared memory was not rejected");
        expect(reader.receive(10ms).status == Status::peer_failed,
               "session was not failed after invalid shared frame");
    }
    expect(Session::remove(frame_name), "cleanup after invalid-frame test failed");

    const auto version_name = unique_name();
    {
        auto owner = Session::create(version_name, {2, 4});
        Child corrupter(peer, {"corrupt-version", version_name});
        wait_success(corrupter, 3s, "protocol-version injector");
        bool rejected = false;
        try {
            auto incompatible = Session::open(version_name);
            (void)incompatible;
        } catch (const std::runtime_error&) {
            rejected = true;
        }
        expect(rejected, "incompatible protocol version was accepted");
    }
    expect(Session::remove(version_name), "cleanup after version test failed");

    const auto layout_name = unique_name();
    {
        auto owner = Session::create(layout_name, {2, 4});
        auto already_open = Session::open(layout_name);
        Child corrupter(peer, {"corrupt-layout", layout_name});
        wait_success(corrupter, 3s, "protocol-layout injector");
        expect(owner.send(std::span<const std::byte>{}, 100ms) == Status::invalid_frame,
               "already-open session used a corrupted layout");
        expect(already_open.send(std::span<const std::byte>{}, 100ms) == Status::peer_failed,
               "failed session was not rejected after corrupted layout");
        bool rejected = false;
        try {
            auto incompatible = Session::open(layout_name);
            (void)incompatible;
        } catch (const std::runtime_error&) {
            rejected = true;
        }
        expect(rejected, "hostile declared mapping size was accepted");
    }
    expect(Session::remove(layout_name), "cleanup after layout test failed");

    const auto missing_name = unique_name();
    std::string missing_error;
    const auto missing_start = std::chrono::steady_clock::now();
    try {
        auto missing = Session::open(missing_name);
        (void)missing;
    } catch (const std::runtime_error& error) {
        missing_error = error.what();
    }
    expect(missing_error == "timed out waiting for session names to be published",
           "missing-name control produced an unexpected rejection: " + missing_error);
    expect(std::chrono::steady_clock::now() - missing_start < 3s,
           "missing-name timeout control exceeded its bound");

    const auto short_name = unique_name();
    const auto short_ready = marker_path(short_name);
    const auto short_release = std::filesystem::temp_directory_path() /
                               (short_name + ".release");
    std::string short_layout_error;
    std::filesystem::remove(short_ready);
    std::filesystem::remove(short_release);
    try {
        {
            Child short_mapping(peer, {"short-layout", short_name,
                                       short_ready.string(), short_release.string()});
            wait_marker(short_ready);
            try {
                auto invalid = Session::open(short_name);
                (void)invalid;
            } catch (const std::runtime_error& error) {
                short_layout_error = error.what();
            }
            write_text_file(short_release, "release\n");
            wait_success(short_mapping, 3s, "short-mapping injector");
        }
    } catch (...) {
        std::filesystem::remove(short_ready);
        std::filesystem::remove(short_release);
        (void)Session::remove(short_name);
        throw;
    }
    const bool short_removed = Session::remove(short_name);
    std::filesystem::remove(short_ready);
    std::filesystem::remove(short_release);
    expect(short_layout_error == "shared-memory object is smaller than its declared layout",
           "short-layout mapping produced an unexpected rejection: " + short_layout_error);
    expect(short_removed, "cleanup after short-mapping test failed");

    const auto index_name = unique_name();
    {
        auto session = Session::create(index_name, {2, 4});
        Child corrupter(peer, {"corrupt-index", index_name});
        wait_success(corrupter, 3s, "ring-index injector");
        expect(session.send(std::span<const std::byte>{}, 100ms) == Status::invalid_frame,
               "out-of-range ring index was not rejected");
        expect(session.receive(100ms).status == Status::peer_failed,
               "session was not failed after a corrupt index");
    }
    expect(Session::remove(index_name), "cleanup after ring-index test failed");

    bool limits_rejected = false;
    try {
        auto impossible = Session::create(unique_name(), {4096, 1024U * 1024U});
        (void)impossible;
    } catch (const std::invalid_argument&) {
        limits_rejected = true;
    }
    expect(limits_rejected, "oversized capacity/payload product was not rejected");
}

void test_duplex_directional_channels(const std::string& peer) {
    bool rejected = false;
    try {
        (void)shm_ring_lab::Duplex::open("same", "SAME");
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    expect(rejected, "duplex accepted two names for a single ring");
    const auto a_to_b = unique_name();
    const auto b_to_a = unique_name();
    {
        auto first = Session::create(a_to_b, {4, 32});
        auto second = Session::create(b_to_a, {4, 32});
        Child endpoint_a(peer, {"duplex", a_to_b, b_to_a, "A-", "B-", "100"});
        Child endpoint_b(peer, {"duplex", b_to_a, a_to_b, "B-", "A-", "100"});
        wait_success(endpoint_a, 12s, "duplex endpoint A");
        wait_success(endpoint_b, 12s, "duplex endpoint B");
    }
    expect(Session::remove(a_to_b), "cleanup of A-to-B direction failed");
    expect(Session::remove(b_to_a), "cleanup of B-to-A direction failed");
}

void test_duplex_cli_teardown(const std::string& peer, const std::string& demo) {
    const auto failed_outgoing = unique_name();
    const auto failed_incoming = unique_name();
    const auto failed_input = std::filesystem::temp_directory_path() /
                              (failed_outgoing + ".input");
    try {
        {
            auto outgoing = Session::create(failed_outgoing, {2, 4});
            auto incoming = Session::create(failed_incoming, {2, 4});
            write_text_file(failed_input, "12345\n");
            Child failing(demo, {"duplex", failed_outgoing, failed_incoming},
                          false, failed_input);
            const auto start = std::chrono::steady_clock::now();
            int exit_code = -1;
            expect(failing.wait_for(3s, exit_code),
                   "duplex CLI hung after an oversized outbound message with an idle open input ring");
            expect(std::chrono::steady_clock::now() - start < 3s,
                   "duplex CLI send-error teardown exceeded its 3-second bound");
            expect(exit_code != 0, "duplex CLI returned success after an oversized outbound message");
        }
        std::filesystem::remove(failed_input);
        expect(Session::remove(failed_outgoing), "cleanup of failed duplex outgoing session failed");
        expect(Session::remove(failed_incoming), "cleanup of failed duplex incoming session failed");
    } catch (...) {
        std::filesystem::remove(failed_input);
        (void)Session::remove(failed_outgoing);
        (void)Session::remove(failed_incoming);
        throw;
    }

    const auto invalid_outgoing = unique_name();
    const auto invalid_incoming = unique_name();
    const auto duplex_ready = marker_path(invalid_outgoing);
    std::filesystem::remove(duplex_ready);
    try {
        {
            auto outgoing = Session::create(invalid_outgoing, {2, 16});
            auto incoming = Session::create(invalid_incoming, {2, 16});
            expect(outgoing.claim_reader() == Status::ok,
                   "could not claim outgoing reader for receive-error test");
            Child failing(demo, {"duplex", invalid_outgoing, invalid_incoming, duplex_ready.string()},
                          false, {}, true);
            wait_marker(duplex_ready);
            Child corrupter(peer, {"corrupt-frame", invalid_incoming});
            wait_success(corrupter, 3s, "invalid incoming-frame injector");

            const auto start = std::chrono::steady_clock::now();
            int exit_code = -1;
            expect(failing.wait_for(3s, exit_code),
                   "duplex CLI stayed blocked on idle open stdin after an incoming receive failure");
            expect(std::chrono::steady_clock::now() - start < 3s,
                   "duplex receive-error teardown exceeded its 3-second bound");
            expect(exit_code != 0, "duplex CLI returned success after an incoming receive failure");
            expect(outgoing.receive(100ms).status == Status::closed,
                   "duplex receive failure did not close the outgoing writer");
        }
        std::filesystem::remove(duplex_ready);
        expect(Session::remove(invalid_outgoing), "cleanup of receive-error outgoing session failed");
        expect(Session::remove(invalid_incoming), "cleanup of receive-error incoming session failed");
    } catch (...) {
        std::filesystem::remove(duplex_ready);
        (void)Session::remove(invalid_outgoing);
        (void)Session::remove(invalid_incoming);
        throw;
    }

    const auto clean_outgoing = unique_name();
    const auto clean_incoming = unique_name();
    const auto clean_input = std::filesystem::temp_directory_path() /
                             (clean_outgoing + ".input");
    try {
        {
            auto outgoing = Session::create(clean_outgoing, {2, 4});
            auto incoming = Session::create(clean_incoming, {2, 4});
            write_text_file(clean_input, "ping\n");
            Child clean(demo, {"duplex", clean_outgoing, clean_incoming},
                        false, clean_input);
            expect(outgoing.receive(2s).status == Status::ok,
                   "duplex CLI did not send its input");
            expect(outgoing.receive(2s).status == Status::closed,
                   "duplex CLI did not close its outgoing direction at EOF");
            int premature_exit = 0;
            expect(!clean.wait_for(150ms, premature_exit),
                   "duplex CLI exited before its peer could reply");
            const char reply[] = "ack";
            for (int frame = 0; frame < 3; ++frame) {
                expect(incoming.send(std::as_bytes(std::span{reply}.first(sizeof(reply) - 1)), 2s) == Status::ok,
                       "duplex CLI did not drain a late reply");
            }
            expect(incoming.close_writer(100ms) == Status::ok,
                   "clean duplex control could not close its inbound writer");
            wait_success(clean, 3s, "duplex CLI clean-close control");
        }
        std::filesystem::remove(clean_input);
        expect(Session::remove(clean_outgoing), "cleanup of clean duplex outgoing session failed");
        expect(Session::remove(clean_incoming), "cleanup of clean duplex incoming session failed");
    } catch (...) {
        std::filesystem::remove(clean_input);
        (void)Session::remove(clean_outgoing);
        (void)Session::remove(clean_incoming);
        throw;
    }

    const auto flood_outgoing = unique_name();
    const auto flood_incoming = unique_name();
    const auto flood_input = std::filesystem::temp_directory_path() /
                             (flood_outgoing + ".input");
    constexpr std::uint32_t flood_capacity = 64;
    std::atomic<bool> keep_flooding{true};
    std::atomic<std::uint32_t> successful_flood_sends{0};
    std::thread flooder;
    bool sustained_input_seen_while_alive = false;
    bool flood_child_exited = false;
    std::chrono::milliseconds flood_child_runtime{0};
    int flood_exit_code = -1;
    try {
        {
            auto outgoing = Session::create(flood_outgoing, {2, 4});
            auto incoming = Session::create(flood_incoming, {flood_capacity, 4});
            write_text_file(flood_input, "one\ntwo\ntri\n");
            const auto child_start = std::chrono::steady_clock::now();
            Child failing(demo, {"duplex", flood_outgoing, flood_incoming},
                          false, flood_input);
            try {
                flooder = std::thread([&] {
                    const std::uint8_t message = 1;
                    while (keep_flooding.load()) {
                        const auto status = incoming.send(std::as_bytes(std::span{&message, 1}), 100ms);
                        if (status == Status::ok) {
                            successful_flood_sends.fetch_add(1);
                        } else if (status != Status::timeout) {
                            return;
                        }
                    }
                });

                const auto child_deadline = child_start + 8s;
                while (std::chrono::steady_clock::now() < child_deadline) {
                    if (failing.wait_for(10ms, flood_exit_code)) {
                        flood_child_exited = true;
                        break;
                    }
                    if (successful_flood_sends.load() >= flood_capacity * 2) {
                        sustained_input_seen_while_alive = true;
                    }
                }
                flood_child_runtime = std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - child_start);
                if (!flood_child_exited) failing.terminate();
            } catch (...) {
                keep_flooding.store(false);
                if (flooder.joinable()) flooder.join();
                throw;
            }
            keep_flooding.store(false);
            flooder.join();
        }
        std::filesystem::remove(flood_input);
        expect(Session::remove(flood_outgoing), "cleanup of flood duplex outgoing session failed");
        expect(Session::remove(flood_incoming), "cleanup of flood duplex incoming session failed");
    } catch (...) {
        keep_flooding.store(false);
        if (flooder.joinable()) flooder.join();
        std::filesystem::remove(flood_input);
        (void)Session::remove(flood_outgoing);
        (void)Session::remove(flood_incoming);
        throw;
    }
    expect(sustained_input_seen_while_alive,
           "continuous-input duplex regression did not sustain inbound sends while the demo was alive");
    expect(flood_child_runtime >= 4s,
           "continuous-input duplex regression did not reach the outgoing backpressure timeout");
    expect(flood_child_exited,
           "duplex CLI hung after an outbound timeout while inbound messages kept arriving");
    expect(flood_exit_code != 0,
           "duplex CLI returned success after its outbound send timed out");
}

void test_rpc_example(const std::string& rpc) {
    const auto requests = unique_name();
    const auto replies = unique_name();
    try {
        Child server(rpc, {"serve", requests, replies}, true);
        auto endpoint = shm_ring_lab::Duplex::open(requests, replies);
        auto& tx = endpoint.outgoing();
        auto& rx = endpoint.incoming();
        const std::string request = "add 20 22";
        expect(tx.send(std::as_bytes(std::span{request}), 2s) == Status::ok, "send RPC request");
        expect(tx.close_writer() == Status::ok, "close RPC request writer");
        const auto response = rx.receive(2s);
        expect(response.status == Status::ok &&
                   std::string(response.message.begin(), response.message.end()) == "OK 42",
               "unexpected RPC response");
        expect(rx.receive(2s).status == Status::closed, "RPC reply stream did not close");
        wait_success(server, 3s, "RPC server");
    } catch (...) {
        (void)Session::remove(requests);
        (void)Session::remove(replies);
        throw;
    }
    const bool requests_removed = Session::remove(requests);
    const bool replies_removed = Session::remove(replies);
    expect(requests_removed && replies_removed, "RPC cleanup failed");
}

#ifdef SHM_RING_TEST_TYPED
void test_typed_example(const std::string& demo) {
    const auto requests = unique_name();
    const auto replies = unique_name();
    try {
        Child server(demo, {"serve", requests, replies}, true);
        Child client(demo, {"call", requests, replies}, true);
        wait_success(client, 10s, "typed example client");
        wait_success(server, 3s, "typed example server");
    } catch (...) {
        (void)Session::remove(requests);
        (void)Session::remove(replies);
        throw;
    }
    const bool requests_removed = Session::remove(requests);
    const bool replies_removed = Session::remove(replies);
    expect(requests_removed && replies_removed, "typed example cleanup failed");
}

#endif

#ifdef SHM_RING_TEST_FRAGMENTS
struct Blob { typed_messages::Bytes bytes; };
struct SampleCodec {
    using Message = std::variant<typed_messages::Ping, Blob>;
    static typed_messages::Bytes encode(const Message& message) {
        typed_messages::Bytes wire{std::byte{1}};
        if (const auto* blob = std::get_if<Blob>(&message)) {
            wire[0] = std::byte{2};
            wire.insert(wire.end(), blob->bytes.begin(), blob->bytes.end());
        }
        return wire;
    }
    static std::optional<Message> decode(std::span<const std::byte> wire) {
        if (wire.size() == 1 && wire[0] == std::byte{1}) return typed_messages::Ping{};
        if (!wire.empty() && wire[0] == std::byte{2}) return Blob{{wire.begin() + 1, wire.end()}};
        return std::nullopt;
    }
};

void test_ordered_channel() {
    using namespace typed_messages;
    const auto exercise = [](auto fn, std::uint32_t capacity = 2) {
        const auto first = unique_name();
        const auto second = unique_name();
        try {
            auto lane0 = Session::create(first, {.capacity = capacity, .max_payload_bytes = 64});
            auto lane1 = Session::create(second, {.capacity = capacity, .max_payload_bytes = 64});
            fn(lane0, lane1);
        } catch (...) {
            (void)Session::remove(first);
            (void)Session::remove(second);
            throw;
        }
        const bool first_removed = Session::remove(first);
        const bool second_removed = Session::remove(second);
        expect(first_removed && second_removed, "striped session cleanup failed");
    };
    const Blob original{Bytes(200, std::byte{0xab})};
    for (const std::size_t window : {1U, 8U}) {
        exercise([window](Session& first, Session& second) {
            OrderedSender<SampleCodec> sender({&first, &second}, {.sequence_window = window});
            OrderedReceiver<SampleCodec> receiver({&first, &second}, {.sequence_window = window});
            for (int i = 0; i < 9; ++i) {
                expect(sender.submit(Ping{}) == Progress::progressed &&
                       sender.pump() == Progress::progressed, "send small skewed messages");
            }
            const Blob large{Bytes(44, std::byte{0x34})};
            expect(sender.submit(large) == Progress::progressed &&
                   sender.pump() == Progress::progressed && sender.pump() == Progress::progressed,
                   "send two-fragment tail");
            expect(receiver.pump() == Progress::progressed && receiver.try_pop().has_value(), "first message");
            expect(receiver.pump() == Progress::busy && !receiver.failed(), "tail should park outside the window");
            int pings = 0;
            bool saw_blob = false;
            for (int i = 0; i < 30 && !saw_blob; ++i) {
                expect(receiver.pump() != Progress::failed, "normal lane skew killed the channel");
                if (auto value = receiver.try_pop()) {
                    if (std::holds_alternative<Ping>(*value)) {
                        ++pings;
                    } else {
                        expect(pings == 8 && std::get<Blob>(*value).bytes == large.bytes,
                               "future tail delivered out of order");
                        saw_blob = true;
                    }
                }
            }
            expect(saw_blob, "parked tail was not replayed");
        }, 16);
    }
    exercise([](Session& first, Session& second) {
        OrderedSender<RawBytesCodec> sender({&first, &second});
        OrderedReceiver<RawBytesCodec> receiver({&first, &second});
        const Bytes message(60, std::byte{0xff});
        expect(sender.submit(message) == Progress::progressed, "submit untyped bytes");
        expect(sender.pump() == Progress::progressed && sender.pump() == Progress::progressed,
               "split untyped bytes");
        expect(receiver.pump() == Progress::progressed && !receiver.try_pop(), "raw partial message leaked");
        expect(receiver.pump() == Progress::progressed && receiver.try_pop() == message,
               "reassembled raw bytes differ");
    });
    exercise([](Session& first, Session& second) {
        OrderedSender<SampleCodec> sender({&first, &second}, {.max_message_bytes = 45});
        OrderedReceiver<SampleCodec> receiver({&first, &second}, {.max_message_bytes = 45});
        expect(sender.submit(Blob{Bytes(45)}) == Progress::rejected, "oversize encoded value was accepted");
        expect(sender.submit(Blob{Bytes(43)}) == Progress::progressed, "exact single-fragment limit");
        expect(sender.pump() == Progress::progressed && sender.pump() == Progress::idle, "44 bytes require one fragment");
        expect(receiver.pump() == Progress::progressed && receiver.try_pop().has_value(), "44 bytes did not decode");
        expect(sender.submit(Blob{Bytes(44)}) == Progress::progressed, "one byte over fragment limit");
        expect(sender.pump() == Progress::progressed && sender.pump() == Progress::progressed &&
               sender.pump() == Progress::idle, "45 bytes require two fragments");
        expect(receiver.pump() == Progress::progressed && !receiver.try_pop(), "partial message delivered");
        expect(receiver.pump() == Progress::progressed && receiver.try_pop().has_value(), "45 bytes did not decode");
        const auto old = SampleCodec::encode(Ping{});
        expect(first.send(striped::fragment(0, 1, 0, old), 10ms) == Status::ok, "inject old sequence");
        expect(receiver.pump() == Progress::idle && receiver.pump() == Progress::idle &&
               !receiver.try_pop() && !receiver.failed(), "old sequence was delivered twice");
    });
    exercise([&](Session& first, Session& second) {
        OrderedSender<SampleCodec> sender({&first, &second});
        OrderedReceiver<SampleCodec> receiver({&first, &second});
        expect(sender.submit(original) == Progress::progressed, "submit fat data");
        expect(sender.submit(Ping{}) == Progress::busy, "must keep only one active send");
        for (int i = 0; i < 4; ++i) expect(sender.pump() == Progress::progressed, "fill both lanes");
        expect(sender.pump() == Progress::busy, "bounded ring backpressure");
        expect(receiver.pump() == Progress::progressed, "drain a lane");
        expect(sender.pump() == Progress::progressed, "resume exactly where blocked");
        for (int i = 0; i < 4; ++i) expect(receiver.pump() == Progress::progressed, "assemble fat data");
        expect(receiver.dispatch_one([&](const SampleCodec::Message& value) {
            expect(std::get<Blob>(value).bytes == original.bytes, "callback received changed bytes");
        }), "missing callback");
        expect(!receiver.try_pop(), "duplicate semantic delivery");
    });
    exercise([&](Session& first, Session& second) {
        const auto now = Clock::time_point{};
        OrderedReceiver<SampleCodec> receiver({&first, &second});
        const auto send = [](Session& lane, const Bytes& frame) {
            expect(lane.send(frame, 10ms) == Status::ok, "send injected frame");
        };
        const auto encoded = SampleCodec::encode(Blob{Bytes(61, std::byte{0x45})});
        const auto ping = SampleCodec::encode(Ping{});
        // Sequence 1 and the tail of sequence 0 arrive before the head of sequence 0.
        send(first, striped::fragment(1, 1, 0, ping));
        send(second, striped::fragment(0, 62, 1, std::span{encoded}.subspan(44)));
        expect(receiver.pump(now) == Progress::progressed && !receiver.try_pop(now), "released sequence 1 early");
        expect(receiver.pump(now) == Progress::progressed && !receiver.try_pop(now), "released partial frame");
        send(first, striped::fragment(0, 62, 0, std::span{encoded}.first(44)));
        expect(receiver.pump(now) == Progress::progressed, "resume ordered queue");
        const auto blob = receiver.try_pop(now);
        const auto message = receiver.try_pop(now);
        expect(blob && std::get<Blob>(*blob).bytes == Bytes(61, std::byte{0x45}), "sequence 0 not first");
        expect(message && std::holds_alternative<Ping>(*message), "sequence 1 not second");
    });
    exercise([](Session& first, Session& second) {
        const auto now = Clock::time_point{};
        OrderedReceiver<SampleCodec> receiver({&first, &second}, {.sequence_window = 1});
        const auto ping = SampleCodec::encode(Ping{});
        expect(first.send(striped::fragment(0, 1, 0, ping), 10ms) == Status::ok, "fill semantic queue");
        expect(receiver.pump(now) == Progress::progressed, "first queued semantic message");
        expect(first.send(striped::fragment(1, 1, 0, ping), 10ms) == Status::ok, "queue second message");
        expect(receiver.pump(now) == Progress::busy, "front did not apply backpressure");
        expect(receiver.try_pop(now).has_value(), "first semantic message lost");
        expect(receiver.pump(now) == Progress::idle, "empty lane");
        expect(receiver.pump(now) == Progress::progressed, "did not resume after semantic pop");
        expect(receiver.try_pop(now).has_value(), "second semantic message lost");
        expect(first.send(striped::fragment(3, 1, 0, ping), 10ms) == Status::ok, "inject far future");
        expect(receiver.pump(now) == Progress::idle, "empty lane before window check");
        expect(receiver.pump(now) == Progress::busy && !receiver.failed(), "future frame should defer its lane");
        expect(receiver.pump(now + 1000ms) == Progress::failed &&
               receiver.failure() == ReceiveFailure::gap_timeout, "absent head did not expire");
    });
    exercise([](Session& first, Session& second) {
        OrderedReceiver<SampleCodec> receiver({&first, &second});
        constexpr std::size_t chunk = 44;
        const Bytes head(chunk, std::byte{2});
        Bytes conflict = head;
        conflict.back() = std::byte{3};
        expect(first.send(striped::fragment(0, 60, 0, head), 10ms) == Status::ok, "send head");
        expect(first.send(striped::fragment(0, 60, 0, head), 10ms) == Status::ok, "send duplicate");
        expect(receiver.pump() == Progress::progressed, "consume head");
        expect(receiver.pump() == Progress::idle, "empty lane before duplicate check");
        expect(receiver.pump() == Progress::idle, "identical duplicate not ignored");
        expect(first.send(striped::fragment(0, 60, 0, conflict), 10ms) == Status::ok, "send conflict");
        expect(receiver.pump() == Progress::idle, "empty lane before conflict");
        expect(receiver.pump() == Progress::failed, "conflicting duplicate accepted");
        expect(!receiver.try_pop(), "partial or conflicting message leaked");
    });
    exercise([](Session& first, Session& second) {
        const auto now = Clock::time_point{};
        OrderedReceiver<SampleCodec> receiver({&first, &second}, {.gap_timeout = 20ms});
        const auto ping = SampleCodec::encode(Ping{});
        expect(first.send(striped::fragment(1, 1, 0, ping), 10ms) == Status::ok, "send with missing prefix");
        expect(receiver.pump(now) == Progress::progressed, "record observed gap");
        expect(!receiver.try_pop(now + 19ms) && !receiver.failed(), "early gap timeout");
        expect(receiver.pump(now + 20ms) == Progress::failed &&
                   receiver.failure() == ReceiveFailure::gap_timeout,
               "gap did not fail closed with a distinct reason");
        expect(!receiver.try_pop(now + 20ms), "silently skipped missing sequence");
    });
}

void exchange_ordered(typed_messages::Lanes outgoing, typed_messages::Lanes incoming,
                      const std::filesystem::path& ready, const std::filesystem::path& peer_ready,
                      std::byte mine, std::byte peer) {
    using namespace typed_messages;
    OrderedSender<SampleCodec> sender(std::move(outgoing));
    OrderedReceiver<SampleCodec> receiver(std::move(incoming));
    const Bytes payload(220, mine); // With the kind byte, six fragments over 44-byte chunks.
    expect(sender.submit(Blob{payload}) == Progress::progressed, "submit duplex payload");
    for (int i = 0; i < 4; ++i) expect(sender.pump() == Progress::progressed, "fill duplex lanes");
    expect(sender.pump() == Progress::busy, "duplex send did not encounter backpressure");
    write_text_file(ready, "ready");
    wait_marker(peer_ready); // Both directions are now blocked until someone reads.

    const Bytes expected(220, peer);
    const auto deadline = Clock::now() + 3s;
    bool sent = false;
    bool received = false;
    while (Clock::now() < deadline) {
        const auto outgoing_status = sender.pump();
        const auto incoming_status = receiver.pump();
        expect(outgoing_status != Progress::failed && incoming_status != Progress::failed,
               "duplex ordered channel failed");
        sent = sent || outgoing_status == Progress::idle;
        if (auto message = receiver.try_pop()) {
            expect(!received && std::get<Blob>(*message).bytes == expected, "changed or duplicate duplex payload");
            received = true;
        }
        if (sent && received) return;
        if (outgoing_status != Progress::progressed && incoming_status != Progress::progressed) {
            std::this_thread::sleep_for(1ms);
        }
    }
    throw std::runtime_error("duplex pumps did not make progress before the deadline");
}

void test_ordered_duplex(const std::string& executable) {
    const std::array names{unique_name(), unique_name(), unique_name(), unique_name()};
    const auto ready = marker_path(names[0]);
    const auto peer_ready = marker_path(names[2]);
    const auto cleanup = [&] {
        std::filesystem::remove(ready);
        std::filesystem::remove(peer_ready);
        bool ok = true;
        for (const auto& name : names) ok = Session::remove(name) && ok;
        return ok;
    };
    try {
        constexpr shm_ring_lab::Options config{.capacity = 2, .max_payload_bytes = 64};
        auto outgoing0 = Session::create(names[0], config);
        auto outgoing1 = Session::create(names[1], config);
        auto incoming0 = Session::create(names[2], config);
        auto incoming1 = Session::create(names[3], config);
        Child peer(executable, {"--ordered-duplex-peer", names[2], names[3], names[0], names[1],
                                peer_ready.string(), ready.string()}, true);
        exchange_ordered({&outgoing0, &outgoing1}, {&incoming0, &incoming1}, ready, peer_ready,
                         std::byte{0x12}, std::byte{0x34});
        wait_success(peer, 5s, "ordered duplex peer");
    } catch (...) {
        (void)cleanup();
        throw;
    }
    expect(cleanup(), "ordered duplex cleanup failed");
}
#endif

} // namespace

int main(int argc, char** argv) {
#ifdef SHM_RING_TEST_FRAGMENTS
    if ((argc == 2 && std::string(argv[1]) == "--ordered-duplex") ||
        (argc == 8 && std::string(argv[1]) == "--ordered-duplex-peer")) {
        try {
            if (argc == 2) {
                test_ordered_duplex(std::filesystem::absolute(argv[0]).string());
            } else {
                auto outgoing0 = Session::open(argv[2]);
                auto outgoing1 = Session::open(argv[3]);
                auto incoming0 = Session::open(argv[4]);
                auto incoming1 = Session::open(argv[5]);
                exchange_ordered({&outgoing0, &outgoing1}, {&incoming0, &incoming1},
                                 argv[6], argv[7], std::byte{0x34}, std::byte{0x12});
            }
            return 0;
        } catch (const std::exception& error) {
            std::cerr << "Ordered duplex: " << error.what() << '\n';
            return 1;
        }
    }
    if (argc == 2 && std::string(argv[1]) == "--ordered-channel") {
        try {
            test_ordered_channel();
            return 0;
        } catch (const std::exception& error) {
            std::cerr << "Ordered channel: " << error.what() << '\n';
            return 1;
        }
    }
#endif
#ifdef SHM_RING_TEST_TYPED
    if (argc == 3 && std::string(argv[1]) == "--typed-demo") {
        try {
            test_typed_example(argv[2]);
            return 0;
        } catch (const std::exception& error) {
            std::cerr << "Typed example: " << error.what() << '\n';
            return 1;
        }
    }
#endif
    if (argc == 3 && std::string(argv[1]) == "--rpc-demo") {
        try {
            test_rpc_example(argv[2]);
            return 0;
        } catch (const std::exception& error) {
            std::cerr << "RPC example: " << error.what() << '\n';
            return 1;
        }
    }
    struct TestCase {
        const char* id;
        const char* description;
        void (*run)(const std::string&);
        void (*run_with_demo)(const std::string&, const std::string&) = nullptr;
    };
    const std::vector<TestCase> tests = {
        {"fifo", "FIFO ordering, wraparound, and shutdown", test_fifo_wraparound_and_shutdown},
        {"empty", "empty receive timeout", test_empty_timeout},
        {"wait", "wait settings, timeout, batch and close notifications", test_wait_policy},
        {"full", "full backpressure and idle peer death", test_full_timeout_and_idle_peer_death},
        {"try", "single-attempt flow control and byte budgets", test_single_attempt_flow_control},
        {"batch", "batch limits and queue observations", test_batch_and_stats},
        {"copy", "inspect and copy helpers leave frames queued until copied", test_binding_copy_helpers},
        {"dead-lock", "dead synchronization owner and recreate policy", test_dead_lock_owner_requires_recreate},
        {"initialization", "creator/opener initialization gate", test_initialization_gate},
        {"roles", "duplicate producer/consumer role rejection", test_role_ownership},
        {"validation", "payload and hostile protocol validation", test_size_and_frame_validation},
        {"duplex", "duplex independent directions", test_duplex_directional_channels},
        {"duplex-cli", "duplex CLI error teardown under idle/flood input and clean close", nullptr,
         test_duplex_cli_teardown},
    };

    if (argc == 5 && std::string(argv[1]) == "--case") {
        const std::string id = argv[2];
        const auto found = std::find_if(tests.begin(), tests.end(), [&](const TestCase& test) {
            return id == test.id;
        });
        if (found == tests.end()) return 2;
        try {
            if (found->run != nullptr) found->run(argv[3]);
            else if (found->run_with_demo != nullptr) found->run_with_demo(argv[3], argv[4]);
            else return 2;
            return 0;
        } catch (const std::exception& error) {
            std::cerr << "worker " << found->id << ": " << error.what() << '\n';
            return 1;
        }
    }
    if (argc != 3) {
        std::cerr << "usage: shm_ring_tests <test-peer-executable> <demo-executable>\n";
        return 2;
    }
    const std::string peer = argv[1];
    const std::string demo = argv[2];
    const auto executable = std::filesystem::absolute(argv[0]).string();
    int failures = 0;
    for (const auto& test : tests) {
        try {
            // Each scenario is isolated in a worker process. The parent owns
            // an independent watchdog; POSIX process groups / Windows jobs
            // ensure a timed-out worker cannot strand its endpoint children.
            Child worker(executable, {"--case", test.id, peer, demo}, true);
            wait_success(worker, 10s, test.description);
            std::cout << "PASS " << test.description << '\n';
        } catch (const std::exception& error) {
            ++failures;
            std::cerr << "FAIL " << test.description << ": " << error.what() << '\n';
        }
    }
    std::cout << (tests.size() - static_cast<std::size_t>(failures)) << "/" << tests.size()
              << " correctness scenarios passed\n";
    return failures == 0 ? 0 : 1;
}
