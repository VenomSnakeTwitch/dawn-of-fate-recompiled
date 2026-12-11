#include "vu_micro_memory.h"

namespace dawn::vu {

MicroMemory::MicroMemory(Unit unit)
    : slots_((unit == Unit::vu0 ? 4096 : 16384) / pair_bytes) {}

bool MicroMemory::upload(const Packet& packet) {
    const auto address = packet.destination_byte_offset;
    const auto first = address / pair_bytes;
    if (address % pair_bytes || first >= slots_.size() ||
        packet.instructions.size() > slots_.size() - first) {
        return false;
    }
    for (std::size_t index = 0; index < packet.instructions.size(); ++index) {
        slots_[first + index] = packet.instructions[index];
    }
    return true;
}

const Pair* MicroMemory::fetch(std::uint32_t byte_address) const {
    const auto index = byte_address / pair_bytes;
    if (byte_address % pair_bytes || index >= slots_.size() || !slots_[index]) {
        return nullptr;
    }
    return &*slots_[index];
}

}

