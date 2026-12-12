#pragma once

#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <unordered_map>

namespace pcxps5 {

enum class OrbisService : std::uint32_t {
    ThreadYield,
    ThreadSleep,
    GetProcessId,
    GetThreadId
};

struct SyscallResult {
    bool succeeded{false};
    std::int64_t value{0};
    std::string error;
};

class OrbisSyscallDispatcher {
public:
    using Handler =
        std::function<SyscallResult(std::span<const std::uint64_t> arguments)>;

    [[nodiscard]] bool register_handler(OrbisService service, Handler handler);
    [[nodiscard]] SyscallResult dispatch(
        OrbisService service,
        std::span<const std::uint64_t> arguments = {}) const;

private:
    std::unordered_map<OrbisService, Handler> handlers_;
};

} // namespace pcxps5
