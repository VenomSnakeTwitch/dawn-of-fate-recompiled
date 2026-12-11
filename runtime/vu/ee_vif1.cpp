#include "ee_vif1.h"
#include "runtime/ps2_memory.h"
#include <algorithm>
#include <cstdlib>
#include <iostream>

namespace dawn::vu {
namespace {
constexpr std::uint32_t vif1_status_bits = (1u << 1) | (1u << 17);
}

EeVif1::EeVif1(PS2Memory& memory, GifPath1* gif) : memory_(memory), vif_(gif, [&memory](bool masked) { memory.setPath3Masked(masked); },
           [&memory] { memory.flushMaskedPath3Packets(); },
           [this](std::span<const std::uint32_t> words, bool high_priority) {
               if (!path2_packets_ && std::getenv("DAWN_TRACE_GS_BOOT")) {
                   std::cerr << "[bootstrap:gif2] first packet words=" << words.size() << " prefix";
                   for (const auto word : words.first(std::min<std::size_t>(words.size(), 12)))
                       std::cerr << " 0x" << std::hex << word;
                   std::cerr << std::dec << '\n';
               }
               memory_.submitGifPacket(GifPathId::Path2,
                   reinterpret_cast<const std::uint8_t*>(words.data()),
                   static_cast<std::uint32_t>(words.size_bytes()), true, high_priority);
               ++path2_packets_;
           }), channel_(vif_) {
    static_cast<void>(channel_.write32(d_ctrl, memory_.readIORegister(d_ctrl)));
    static_cast<void>(channel_.write32(d_stat, memory_.readIORegister(d_stat) & (1u << 17)));
    memory_.setEeMmioHooks(
        [this](std::uint32_t address, std::uint32_t stored) -> std::optional<std::uint32_t> {
            const auto value = channel_.read32(address);
            if (!value || address == d_ctrl) {
                return std::nullopt;
            }
            if (address != d_stat) {
                return value;
            }
            auto merged = (stored & ~(vif1_status_bits | (1u << 31))) | *value;
            if ((merged & (merged >> 16) & 0x3FFu) != 0) {
                merged |= 1u << 31;
            }
            return merged;
        },
        [this](std::uint32_t address, std::uint32_t value) {
            const auto handled = channel_.write32(address, value);
            // Shared registers must also reach the existing handlers for other channels.
            return handled && address != d_ctrl && address != d_stat;
        });
}

EeVif1::~EeVif1() {
    memory_.setEeMmioHooks({}, {});
}

EeVifProgress EeVif1::advance(std::size_t tag_budget, std::size_t vu_budget) {
    const auto ram = std::as_bytes(std::span(memory_.getRDRAM(), memory_.rdramSize()));
    EeVifProgress progress{channel_.pump(ram, tag_budget), std::nullopt};
    if (progress.channel.dma && progress.channel.dma->status == DmaStatus::vu_running) {
        while (vu_budget--) {
            progress.vu = vif_.executor().step();
            if (progress.vu->status != StepStatus::advanced) {
                break;
            }
        }
    }
    return progress;
}

}

