#include <nanobind/nanobind.h>
#include <nanobind/stl/string.h>
#include <shm_ring_lab/session.hpp>

#include <utility>

namespace nb = nanobind;
using namespace shm_ring_lab;
using Milliseconds = std::chrono::milliseconds;
using Unlocked = nb::call_guard<nb::gil_scoped_release>;

namespace {

nb::tuple received(const ReceiveResult& result) {
    if (result.status != Status::ok) return nb::make_tuple(result.status, nb::none());
    return nb::make_tuple(result.status, nb::bytes(result.message.data(), result.message.size()));
}

std::span<const std::byte> view(const nb::bytes& data) {
    return {static_cast<const std::byte*>(data.data()), data.size()};
}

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

    nb::class_<Session>(m, "Session")
        .def_static("create", [](const std::string& name, std::uint32_t slots, std::uint32_t size,
                                 WaitOptions wait) {
            return Session::create(name, {slots, size}, wait);
        }, Unlocked())
        .def_static("open", &Session::open, Unlocked())
        .def_static("remove", &Session::remove, Unlocked())
        .def("_release", [](Session& s) {
            // The Python wrapper excludes concurrent operations. Destroy the
            // mapping now, even if a traceback still references this object.
            Session retired(std::move(s));
        })
        .def("options", &Session::options)
        .def("wait_options", &Session::wait_options)
        .def("claim_writer", [](Session& s, std::int64_t ms) {
            return s.claim_writer(Milliseconds(ms));
        }, Unlocked())
        .def("claim_reader", [](Session& s, std::int64_t ms) {
            return s.claim_reader(Milliseconds(ms));
        }, Unlocked())
        .def("close_writer", [](Session& s, std::int64_t ms) {
            return s.close_writer(Milliseconds(ms));
        }, Unlocked())
        .def("send", [](Session& s, const nb::bytes& data, std::int64_t ms) {
            // Extract the view with the GIL held. The call keeps immutable
            // bytes alive until the synchronous native copy finishes.
            const auto bytes = view(data);
            nb::gil_scoped_release release;
            return s.send(bytes, Milliseconds(ms));
        })
        .def("try_send", [](Session& s, const nb::bytes& data) {
            const auto bytes = view(data);
            nb::gil_scoped_release release;
            return s.try_send(bytes);
        })
        .def("receive", [](Session& s, std::int64_t ms) {
            ReceiveResult result;
            {
                nb::gil_scoped_release release;
                result = s.receive(Milliseconds(ms));
            }
            return received(result);
        })
        .def("try_receive", [](Session& s, std::size_t budget) {
            ReceiveResult result;
            {
                nb::gil_scoped_release release;
                result = s.try_receive(budget);
            }
            return received(result);
        })
        .def("poll", [](Session& s, std::size_t frames, std::size_t budget) {
            PollResult result;
            {
                nb::gil_scoped_release release;
                result = s.poll(frames, budget);
            }
            nb::list messages;
            for (const auto& data : result.messages) messages.append(nb::bytes(data.data(), data.size()));
            return nb::make_tuple(result.status, nb::tuple(messages), result.payload_bytes);
        })
        .def("try_stats", &Session::try_stats, Unlocked());

    m.def("open_duplex", [](const std::string& outgoing, const std::string& incoming,
                            WaitOptions outgoing_wait, WaitOptions incoming_wait) {
        auto pair = [&] {
            nb::gil_scoped_release release;
            return Duplex::open(outgoing, incoming, outgoing_wait, incoming_wait);
        }();
        return nb::make_tuple(std::move(pair.outgoing()), std::move(pair.incoming()));
    });
}
