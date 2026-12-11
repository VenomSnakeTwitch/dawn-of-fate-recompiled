#pragma once
#include "dmac_vif1.h"

class PS2Memory;

namespace dawn::vu {

struct EeVifProgress {
    ChannelResult channel;
    std::optional<StepResult> vu;
};

class EeVif1 {
public:
    explicit EeVif1(PS2Memory& memory, GifPath1* gif = nullptr);
    ~EeVif1();
    EeVif1(const EeVif1&) = delete;
    EeVif1& operator=(const EeVif1&) = delete;
    [[nodiscard]] EeVifProgress advance(std::size_t tag_budget, std::size_t vu_budget);
    [[nodiscard]] std::uint64_t path2_packets() const { return path2_packets_; }
    [[nodiscard]] bool irq_pending() const { return channel_.irq_pending(); }

private:
    PS2Memory& memory_;
    Vif1 vif_;
    DmacVif1 channel_;
    std::uint64_t path2_packets_{};
};

}

