#pragma once

#include "pcxps5/orbis_syscall_dispatcher.h"

namespace pcxps5 {

[[nodiscard]] bool register_host_system_services(
    OrbisSyscallDispatcher& dispatcher);

} // namespace pcxps5
