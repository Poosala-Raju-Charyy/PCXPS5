#include "pcxps5/host_system_services.h"

#include <cstdlib>
#include <iostream>

namespace {

void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAILED: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

} // namespace

int main() {
    pcxps5::OrbisSyscallDispatcher dispatcher;
    require(pcxps5::register_host_system_services(dispatcher),
            "host services register");

    const auto yielded = dispatcher.dispatch(pcxps5::OrbisService::ThreadYield);
    require(yielded.succeeded, "thread-yield service succeeds");

    const std::uint64_t unexpected_argument[] = {1};
    const auto bad_call = dispatcher.dispatch(
        pcxps5::OrbisService::ThreadYield, unexpected_argument);
    require(!bad_call.succeeded, "invalid service arguments are rejected");
    require(!bad_call.error.empty(), "invalid service reports an error");

    const std::uint64_t sleep_nanoseconds[] = {1000000};
    const auto slept = dispatcher.dispatch(
        pcxps5::OrbisService::ThreadSleep, sleep_nanoseconds);
    require(slept.succeeded, "thread-sleep service succeeds");

    const auto bad_sleep = dispatcher.dispatch(
        pcxps5::OrbisService::ThreadSleep);
    require(!bad_sleep.succeeded, "thread-sleep rejects missing duration");

    const auto process_id = dispatcher.dispatch(
        pcxps5::OrbisService::GetProcessId);
    require(process_id.succeeded && process_id.value > 0,
            "process-id service succeeds");

    const auto thread_id = dispatcher.dispatch(
        pcxps5::OrbisService::GetThreadId);
    require(thread_id.succeeded && thread_id.value >= 0,
            "thread-id service succeeds");

    const auto unsupported = dispatcher.dispatch(
        static_cast<pcxps5::OrbisService>(0xffff));
    require(!unsupported.succeeded, "unregistered services are rejected");

    return EXIT_SUCCESS;
}
