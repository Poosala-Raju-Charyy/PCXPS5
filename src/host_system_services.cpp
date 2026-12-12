#include "pcxps5/host_system_services.h"

#include <chrono>
#include <functional>
#include <limits>
#include <thread>

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace pcxps5 {

bool register_host_system_services(OrbisSyscallDispatcher& dispatcher) {
    if (!dispatcher.register_handler(
            OrbisService::ThreadYield,
            [](std::span<const std::uint64_t> arguments) -> SyscallResult {
                if (!arguments.empty()) {
                    return {false, 0, "ThreadYield expects no arguments"};
                }

#ifdef _WIN32
                return {true, ::SwitchToThread() != 0 ? 1 : 0, {}};
#else
                std::this_thread::yield();
                return {true, 0, {}};
#endif
            })) {
        return false;
    }

    if (!dispatcher.register_handler(
            OrbisService::ThreadSleep,
            [](std::span<const std::uint64_t> arguments) -> SyscallResult {
                if (arguments.size() != 1) {
                    return {false, 0, "ThreadSleep expects one nanosecond argument"};
                }
                if (arguments[0] >
                    static_cast<std::uint64_t>(
                        std::numeric_limits<std::chrono::nanoseconds::rep>::max())) {
                    return {false, 0, "ThreadSleep duration is too large"};
                }

#ifdef _WIN32
                const auto milliseconds =
                    (arguments[0] + 999999ULL) / 1000000ULL;
                if (milliseconds >
                    static_cast<std::uint64_t>(
                        std::numeric_limits<DWORD>::max())) {
                    return {false, 0, "ThreadSleep duration is too large"};
                }
                ::Sleep(static_cast<DWORD>(milliseconds));
#else
                std::this_thread::sleep_for(
                    std::chrono::nanoseconds(
                        static_cast<std::chrono::nanoseconds::rep>(arguments[0])));
#endif
                return {true, 0, {}};
            })) {
        return false;
    }

    if (!dispatcher.register_handler(
            OrbisService::GetProcessId,
            [](std::span<const std::uint64_t> arguments) -> SyscallResult {
                if (!arguments.empty()) {
                    return {false, 0, "GetProcessId expects no arguments"};
                }
#ifdef _WIN32
                return {true, ::GetCurrentProcessId(), {}};
#else
                return {true, ::getpid(), {}};
#endif
            })) {
        return false;
    }

    if (!dispatcher.register_handler(
            OrbisService::GetThreadId,
            [](std::span<const std::uint64_t> arguments) -> SyscallResult {
                if (!arguments.empty()) {
                    return {false, 0, "GetThreadId expects no arguments"};
                }
#ifdef _WIN32
                return {true, ::GetCurrentThreadId(), {}};
#else
                const auto id =
                    std::hash<std::thread::id>{}(std::this_thread::get_id());
                if (id >
                    static_cast<std::size_t>(
                        std::numeric_limits<std::int64_t>::max())) {
                    return {true,
                            static_cast<std::int64_t>(
                                id & static_cast<std::size_t>(
                                        std::numeric_limits<std::int64_t>::max())),
                            {}};
                }
                return {true, static_cast<std::int64_t>(id), {}};
#endif
            })) {
        return false;
    }

    return true;
}

} // namespace pcxps5
