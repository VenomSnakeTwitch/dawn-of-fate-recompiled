#pragma once

#include <cstddef>
#include <optional>
#include <vector>

#include "vu_programs.h"

namespace dawn::vu {

enum class Unit { vu0, vu1 };

class MicroMemory {
public:
    explicit MicroMemory(Unit unit);

    // Returns false if the packet is misaligned or would exceed this unit's memory.
    [[nodiscard]] bool upload(const Packet& packet);
    [[nodiscard]] const Pair* fetch(std::uint32_t byte_address) const;
    [[nodiscard]] std::uint32_t byte_size() const {
        return static_cast<std::uint32_t>(slots_.size() * pair_bytes);
    }

private:
    static constexpr std::size_t pair_bytes = 8;
    std::vector<std::optional<Pair>> slots_;
};

}

