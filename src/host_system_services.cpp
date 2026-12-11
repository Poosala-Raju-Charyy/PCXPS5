#include "pcxps5/host_system_services.h"

#include <thread>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace pcxps5 {

bool register_host_system_services(OrbisSyscallDispatcher& dispatcher) {
    return dispatcher.register_handler(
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
        });
}

} // namespace pcxps5
