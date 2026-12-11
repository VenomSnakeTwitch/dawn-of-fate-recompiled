#include "dmac_vif1.h"

namespace dawn::vu {
namespace {
constexpr std::uint32_t start = 1u << 8;
constexpr std::uint32_t transfer_tag_words = 1u << 6;
constexpr std::uint32_t vif1_completion = 1u << 1;
constexpr std::uint32_t vif1_mask = vif1_completion << 16;
}

std::optional<std::uint32_t> DmacVif1::read32(std::uint32_t address) const {
    switch (address) {
    case d1_chcr: return chcr_;
    case d1_madr: return madr_;
    case d1_qwc: return qwc_;
    case d1_tadr: return tadr_;
    case d_ctrl: return control_;
    case d_stat: return status_;
    default: return std::nullopt;
    }
}

bool DmacVif1::write32(std::uint32_t address, std::uint32_t value) {
    switch (address) {
    case d1_chcr:
        if (chcr_ & start) {
            if (!(value & start)) {
                chcr_ &= ~start;
                chain_.reset();
            }
            return true;
        }
        chcr_ = value & 0x1FDu;
        return true;
    case d1_madr:
    case d1_qwc:
    case d1_tadr:
        if (!(chcr_ & start)) {
            if (address == d1_madr) madr_ = value & 0xFFFFFFF0u;
            if (address == d1_qwc) qwc_ = value & 0xFFFFu;
            if (address == d1_tadr) tadr_ = value & 0xFFFFFFF0u;
        }
        return true;
    case d_ctrl:
        control_ = value;
        return true;
    case d_stat:
        status_ &= ~(value & vif1_completion);
        status_ ^= value & vif1_mask;
        return true;
    default:
        return false;
    }
}

ChannelResult DmacVif1::pump(std::span<const std::byte> ee_ram, std::size_t tag_budget) {
    if (!(chcr_ & start)) {
        return {ChannelStatus::idle, std::nullopt};
    }
    if (!(control_ & 1u)) {
        return {ChannelStatus::dma_disabled, std::nullopt};
    }
    // TODO: Normal/interleave and device-to-memory mode need separate transfer handling.
    if ((chcr_ & 0xDu) != 0x5u || qwc_ != 0) {
        return {ChannelStatus::unsupported_mode, std::nullopt};
    }
    if (!chain_) {
        chain_.emplace(vif_, tadr_, (chcr_ & transfer_tag_words) != 0);
    }
    const auto result = chain_->pump(ee_ram, tag_budget);
    // The chain consumes each tag once. TADR exposes the next tag address.
    tadr_ = chain_->next_tag();
    if (result.status != DmaStatus::complete) {
        return {ChannelStatus::active, result};
    }
    chcr_ &= ~start;
    status_ |= vif1_completion;
    chain_.reset();
    return {ChannelStatus::complete, result};
}

bool DmacVif1::irq_pending() const {
    return (status_ & (vif1_completion | vif1_mask)) == (vif1_completion | vif1_mask);
}

}

