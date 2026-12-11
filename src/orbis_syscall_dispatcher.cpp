#include "pcxps5/orbis_syscall_dispatcher.h"

#include <utility>

namespace pcxps5 {

bool OrbisSyscallDispatcher::register_handler(
    OrbisService service,
    Handler handler) {
    if (!handler) {
        return false;
    }
    return handlers_.emplace(service, std::move(handler)).second;
}

SyscallResult OrbisSyscallDispatcher::dispatch(
    OrbisService service,
    std::span<const std::uint64_t> arguments) const {
    const auto handler = handlers_.find(service);
    if (handler == handlers_.end()) {
        return {false, 0, "Orbis service is not implemented"};
    }
    return handler->second(arguments);
}

} // namespace pcxps5
