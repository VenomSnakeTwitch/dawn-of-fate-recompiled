#pragma once
#include "vif1_stream.h"

namespace dawn::vu {

enum class DmaStatus {
    complete, vu_running, tag_budget, invalid_tag, invalid_payload, stack_overflow,
    unsupported_tag, truncated_vif_command, vif_blocked
};

struct DmaResult {
    DmaStatus status;
    std::uint32_t tag_address;
    std::optional<VifResult> vif;
};

class Vif1DmaChain {
public:
    Vif1DmaChain(Vif1& vif, std::uint32_t first_tag, bool transfer_tag_words = false);
    [[nodiscard]] DmaResult pump(std::span<const std::byte> ee_ram, std::size_t tag_budget);

    [[nodiscard]] std::uint32_t next_tag() const { return next_tag_; }

private:
    Vif1& vif_;
    std::uint32_t next_tag_;
    std::uint32_t current_tag_;
    std::array<std::uint32_t, 2> return_addresses_{};
    std::size_t depth_{};
    std::vector<std::uint32_t> pending_;
    bool transfer_tag_words_;
    bool end_{};
    bool waiting_for_vu_{};
};

}

