#pragma once
#include "vif1_dma.h"

namespace dawn::vu {

inline constexpr std::uint32_t d1_chcr = 0x10009000;
inline constexpr std::uint32_t d1_madr = 0x10009010;
inline constexpr std::uint32_t d1_qwc  = 0x10009020;
inline constexpr std::uint32_t d1_tadr = 0x10009030;
inline constexpr std::uint32_t d_ctrl  = 0x1000E000;
inline constexpr std::uint32_t d_stat  = 0x1000E010;

enum class ChannelStatus { idle, dma_disabled, unsupported_mode, active, complete };

struct ChannelResult {
    ChannelStatus status;
    std::optional<DmaResult> dma;
};

class DmacVif1 {
public:
    explicit DmacVif1(Vif1& vif) : vif_(vif) {}
    [[nodiscard]] std::optional<std::uint32_t> read32(std::uint32_t address) const;
    [[nodiscard]] bool write32(std::uint32_t address, std::uint32_t value);
    [[nodiscard]] ChannelResult pump(std::span<const std::byte> ee_ram, std::size_t tag_budget);
    [[nodiscard]] bool irq_pending() const;

private:
    Vif1& vif_;
    std::optional<Vif1DmaChain> chain_;
    std::uint32_t chcr_{};
    std::uint32_t madr_{};
    std::uint32_t qwc_{};
    std::uint32_t tadr_{};
    std::uint32_t control_{};
    std::uint32_t status_{};
};

}

