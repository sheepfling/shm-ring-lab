#include <nanobind/nanobind.h>
#include <nanobind/stl/string.h>
#include <shm_ring_lab/session.hpp>

#include <atomic>
#include <chrono>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

namespace nb = nanobind;
using namespace shm_ring_lab;
using Milliseconds = std::chrono::milliseconds;

namespace {

// One local handle. The busy flag rejects overlapping calls, including close()
// during a wait, without blocking the caller. The mapping is released at close
// even if a traceback still references this object.
class BoundSession {
public:
    static BoundSession create(const std::string& name, std::uint32_t slots, std::uint32_t size,
                               WaitOptions wait) {
        std::optional<Session> created;
        {
            nb::gil_scoped_release release;
            created.emplace(Session::create(name, {slots, size}, wait));
        }
        return BoundSession(std::move(*created));
    }

    static BoundSession open(const std::string& name, WaitOptions wait) {
        std::optional<Session> opened;
        {
            nb::gil_scoped_release release;
            opened.emplace(Session::open(name, wait));
        }
        return BoundSession(std::move(*opened));
    }

    static bool remove(const std::string& name) {
        nb::gil_scoped_release release;
        return Session::remove(name);
    }

    BoundSession(BoundSession&& other) noexcept
        : inner_(std::move(other.inner_)), busy_(other.busy_.load()) {
        other.inner_.reset();
        other.busy_.store(false);
    }
    BoundSession& operator=(BoundSession&&) = delete;
    BoundSession(const BoundSession&) = delete;
    BoundSession& operator=(const BoundSession&) = delete;

    void close() {
        Lease lease(*this, false);
        inner_.reset();
    }

    void ensure_open() { Lease lease(*this); }

    Options options() {
        Lease lease(*this);
        return inner_->options();
    }

    WaitOptions wait_options() {
        Lease lease(*this);
        return inner_->wait_options();
    }

    Status claim_writer(std::int64_t ms) {
        Lease lease(*this);
        nb::gil_scoped_release release;
        return inner_->claim_writer(Milliseconds(ms));
    }

    Status claim_reader(std::int64_t ms) {
        Lease lease(*this);
        nb::gil_scoped_release release;
        return inner_->claim_reader(Milliseconds(ms));
    }

    Status close_writer(std::int64_t ms) {
        Lease lease(*this);
        nb::gil_scoped_release release;
        return inner_->close_writer(Milliseconds(ms));
    }

    Status send(const nb::bytes& data, std::int64_t ms) {
        Lease lease(*this);
        const auto bytes = view(data);
        nb::gil_scoped_release release;
        return inner_->send(bytes, Milliseconds(ms));
    }

    Status try_send(const nb::bytes& data) {
        Lease lease(*this);
        const auto bytes = view(data);
        nb::gil_scoped_release release;
        return inner_->try_send(bytes);
    }

    nb::tuple receive(std::int64_t ms) {
        Lease lease(*this);
        auto result = copy_one(SIZE_MAX);
        auto status = nb::cast<Status>(result[0]);
        if (ms <= 0) {
            // Match Session::receive(): a zero deadline reports timeout for
            // both an empty ring and a contended lock.
            if (status == Status::empty || status == Status::would_block) {
                return nb::make_tuple(Status::timeout, nb::none());
            }
            return result;
        }
        if (status == Status::ok || (status != Status::empty && status != Status::would_block)) {
            return result;
        }

        const auto start = std::chrono::steady_clock::now();
        for (;;) {
            const auto elapsed = std::chrono::duration_cast<Milliseconds>(
                std::chrono::steady_clock::now() - start);
            auto left = Milliseconds(ms) - elapsed;
            if (left < Milliseconds::zero()) left = Milliseconds::zero();
            Session::FramePeek peek;
            {
                // Wait without the GIL and without holding the ring lock.
                nb::gil_scoped_release release;
                peek = inner_->inspect_receive(left);
            }
            if (peek.status != Status::ok) return nb::make_tuple(peek.status, nb::none());

            result = copy_one(SIZE_MAX);
            status = nb::cast<Status>(result[0]);
            if (status == Status::ok) return result;
            if (status != Status::would_block && status != Status::empty) return result;
            if (left == Milliseconds::zero()) {
                return nb::make_tuple(Status::timeout, nb::none());
            }
        }
    }

    nb::tuple try_receive(std::size_t budget) {
        Lease lease(*this);
        return copy_one(budget);
    }

    nb::tuple poll(std::size_t frames, std::size_t budget) {
        Lease lease(*this);
        ByteAlloc alloc;
        std::size_t taken = 0;
        std::size_t payload_bytes = 0;
        const auto status = inner_->poll_alloc(frames, budget, &ByteAlloc::allocate, &alloc, taken, payload_bytes);
        if (PyErr_Occurred()) throw nb::python_error();
        if (status != Status::ok) return nb::make_tuple(status, nb::tuple(), 0);
        nb::list messages;
        for (auto& item : alloc.items) messages.append(std::move(item));
        return nb::make_tuple(status, nb::tuple(messages), payload_bytes);
    }

    QueueStats try_stats() {
        Lease lease(*this);
        nb::gil_scoped_release release;
        return inner_->try_stats();
    }

private:
    struct Lease {
        BoundSession& owner;
        bool acquired = false;

        explicit Lease(BoundSession& session, bool require_open = true) : owner(session) {
            bool expected = false;
            if (!owner.busy_.compare_exchange_strong(expected, true, std::memory_order_acquire)) {
                throw std::runtime_error("session is busy");
            }
            acquired = true;
            if (require_open && !owner.inner_) {
                acquired = false;
                owner.busy_.store(false, std::memory_order_release);
                throw std::runtime_error("session is closed");
            }
        }
        Lease(const Lease&) = delete;
        Lease& operator=(const Lease&) = delete;
        ~Lease() {
            if (acquired) owner.busy_.store(false, std::memory_order_release);
        }
    };

public:
    explicit BoundSession(Session session) : inner_(std::move(session)) {}

private:

    static std::span<const std::byte> view(const nb::bytes& data) {
        return {static_cast<const std::byte*>(data.data()), data.size()};
    }

    nb::tuple copy_one(std::size_t budget) {
        ByteAlloc alloc;
        std::size_t copied = 0;
        // GIL is already held. Allocation and the ring copy share one lock
        // hold; this thread does not acquire the GIL while that lock is held.
        const auto status = inner_->try_receive_alloc(budget, &ByteAlloc::allocate, &alloc, copied);
        if (PyErr_Occurred()) throw nb::python_error();
        if (status != Status::ok) return nb::make_tuple(status, nb::none());
        return nb::make_tuple(Status::ok, std::move(alloc.items.front()));
    }

    struct ByteAlloc {
        std::vector<nb::object> items;

        static std::byte* allocate(void* context, std::size_t size) {
            auto* self = static_cast<ByteAlloc*>(context);
            PyObject* object = PyBytes_FromStringAndSize(nullptr, static_cast<Py_ssize_t>(size));
            if (object == nullptr) return nullptr;
            auto* data = reinterpret_cast<std::byte*>(PyBytes_AsString(object));
            if (data == nullptr && PyErr_Occurred()) {
                Py_DECREF(object);
                return nullptr;
            }
            self->items.push_back(nb::steal(object));
            return data;
        }
    };

    std::optional<Session> inner_;
    std::atomic<bool> busy_{false};
};

} // namespace

NB_MODULE(_native, m) {
    nb::enum_<Status>(m, "Status")
        .value("OK", Status::ok)
        .value("TIMEOUT", Status::timeout)
        .value("CLOSED", Status::closed)
        .value("TOO_LARGE", Status::too_large)
        .value("INVALID_ARGUMENT", Status::invalid_argument)
        .value("INVALID_FRAME", Status::invalid_frame)
        .value("ROLE_IN_USE", Status::role_in_use)
        .value("PEER_FAILED", Status::peer_failed)
        .value("WOULD_BLOCK", Status::would_block)
        .value("EMPTY", Status::empty)
        .value("BUDGET_TOO_SMALL", Status::budget_too_small);

    nb::class_<WaitOptions>(m, "WaitOptions")
        .def("__init__", [](WaitOptions* self, std::uint32_t spin, std::uint32_t interval,
                            const std::string& notification) {
            Notification backend;
            if (notification == "auto") backend = Notification::automatic;
            else if (notification == "native") backend = Notification::native;
            else if (notification == "pipe") backend = Notification::pipe;
            else if (notification == "poll") backend = Notification::poll;
            else throw nb::value_error("notification must be auto, native, pipe or poll");
            new (self) WaitOptions(WaitOptions{spin, interval, backend}.resolved());
        }, nb::arg("spin_us") = WaitOptions{}.spin_us,
           nb::arg("poll_interval_us") = WaitOptions{}.poll_interval_us,
           nb::arg("notification") = "auto")
        .def_prop_ro("notification", [](const WaitOptions& options) {
            if (options.notification == Notification::pipe) return "pipe";
            if (options.notification == Notification::poll) return "poll";
            return "native";
        })
        .def_ro("spin_us", &WaitOptions::spin_us)
        .def_ro("poll_interval_us", &WaitOptions::poll_interval_us);
    nb::class_<Options>(m, "Options")
        .def_ro("capacity", &Options::capacity)
        .def_ro("max_payload_bytes", &Options::max_payload_bytes);
    nb::class_<QueueStats>(m, "QueueStats")
        .def_ro("status", &QueueStats::status)
        .def_ro("queued_frames", &QueueStats::queued_frames)
        .def_ro("queued_bytes", &QueueStats::queued_bytes)
        .def_ro("writer_peak_frames", &QueueStats::writer_peak_frames)
        .def_ro("writer_peak_bytes", &QueueStats::writer_peak_bytes)
        .def_ro("writer_full_events", &QueueStats::writer_full_events)
        .def_ro("writer_closed", &QueueStats::writer_closed)
        .def_ro("wait_calls", &QueueStats::wait_calls);

    nb::class_<BoundSession>(m, "Session")
        .def_static("create", &BoundSession::create)
        .def_static("open", &BoundSession::open)
        .def_static("remove", &BoundSession::remove)
        .def("close", &BoundSession::close)
        .def("_release", &BoundSession::close)
        .def("ensure_open", &BoundSession::ensure_open)
        .def("options", &BoundSession::options)
        .def("wait_options", &BoundSession::wait_options)
        .def("claim_writer", &BoundSession::claim_writer)
        .def("claim_reader", &BoundSession::claim_reader)
        .def("close_writer", &BoundSession::close_writer)
        .def("send", &BoundSession::send)
        .def("try_send", &BoundSession::try_send)
        .def("receive", &BoundSession::receive)
        .def("try_receive", &BoundSession::try_receive)
        .def("poll", &BoundSession::poll)
        .def("try_stats", &BoundSession::try_stats);

    m.def("open_duplex", [](const std::string& outgoing, const std::string& incoming,
                            WaitOptions outgoing_wait, WaitOptions incoming_wait) {
        auto pair = [&] {
            nb::gil_scoped_release release;
            return Duplex::open(outgoing, incoming, outgoing_wait, incoming_wait);
        }();
        return nb::make_tuple(BoundSession(std::move(pair.outgoing())),
                              BoundSession(std::move(pair.incoming())));
    });
}
