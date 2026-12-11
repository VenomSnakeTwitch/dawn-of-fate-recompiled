#pragma once

#include <array>

#include "vu_micro_memory.h"

namespace dawn::vu {

using DataQuad = std::array<std::uint32_t, 4>;

struct VifRegisters {
    std::uint16_t top;
    std::uint16_t itop;
};

class GifPath1 {
public:
    virtual ~GifPath1() = default;
    // Consume the complete chain synchronously. False means no data was accepted.
    virtual bool submit(std::span<const DataQuad> chain) = 0;
};

struct MicroState {
    std::array<std::uint16_t, 16> vi{};
    std::array<std::array<std::uint32_t, 4>, 32> vf{};
    std::array<std::uint32_t, 4> acc{};
    std::uint16_t mac{};
    std::uint16_t status{};
    std::uint32_t clip{};
    std::uint32_t q_bits{};
    std::uint64_t cycle{};
    std::uint32_t immediate_bits{};
    std::uint32_t pc{};
};

enum class StepStatus {
    advanced, halted, missing_instruction, unsupported_control_bits, unsupported_upper, unsupported_lower,
    vif_unbound, gif_unbound, gif_incomplete_chain, gif_rejected
};

struct StepResult {
    StepStatus status;
    std::uint32_t address;
    const Pair* instruction;
};

class MicroExecutor {
public:
    explicit MicroExecutor(const MicroMemory& memory, GifPath1* gif = nullptr);
    void start(std::uint32_t byte_address, VifRegisters registers);
    [[nodiscard]] bool write_data_quad(std::uint32_t quad_index, const DataQuad& value);
    void reset(std::uint32_t byte_address);
    [[nodiscard]] StepResult step();
    [[nodiscard]] bool halted() const { return halted_; }
    [[nodiscard]] const MicroState& state() const { return state_; }

private:
    struct Division {
        std::uint64_t ready;
        std::uint32_t bits;
        std::uint16_t flags;
    };
    Division divide(const Pair& pair, std::uint64_t cycle) const;
    std::optional<Division> pending_division_;
    StepStatus kick_gif(std::uint32_t word);
    bool execute_lower(const Pair& pair, std::optional<std::uint32_t>& next_branch);
    bool transfer_memory(Opcode op, std::uint32_t word);
    void write_vi(unsigned reg, std::uint16_t value);
    std::uint16_t branch_vi(unsigned reg) const;

    const MicroMemory& memory_;
    std::vector<DataQuad> data_;
    GifPath1* gif_;
    std::optional<VifRegisters> vif_;
    MicroState state_;
    std::optional<std::uint32_t> branch_target_;
    unsigned last_vi_{};
    std::uint16_t old_vi_{};
    bool vi_written_{};
    bool vi_delayed_{};
    bool end_pending_{};
    bool halted_{};
};

}

