#include "vu_micro_executor.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <exception>

namespace dawn::vu {

namespace {
enum class Arithmetic { add, sub, mul, madd, min, max };

struct VectorOp {
    Arithmetic kind;
    int broadcast = -1;
    bool accumulator = false;
};

std::optional<VectorOp> vector_op(Opcode op) {
    switch (op) {
    case Opcode::op_MAXx: return VectorOp{Arithmetic::max, 0};
    case Opcode::op_MAXi: return VectorOp{Arithmetic::max, 4};
    case Opcode::op_MINIw: return VectorOp{Arithmetic::min, 3};
    case Opcode::op_MINIi: return VectorOp{Arithmetic::min, 4};
    case Opcode::op_ADDq: return VectorOp{Arithmetic::add, 5};
    case Opcode::op_MULq: return VectorOp{Arithmetic::mul, 5};
    case Opcode::op_ADD: return VectorOp{Arithmetic::add};
    case Opcode::op_SUB: return VectorOp{Arithmetic::sub};
    case Opcode::op_MUL: return VectorOp{Arithmetic::mul};
    case Opcode::op_ADDx: return VectorOp{Arithmetic::add, 0};
    case Opcode::op_ADDy: return VectorOp{Arithmetic::add, 1};
    case Opcode::op_ADDz: return VectorOp{Arithmetic::add, 2};
    case Opcode::op_ADDw: return VectorOp{Arithmetic::add, 3};
    case Opcode::op_ADDi: return VectorOp{Arithmetic::add, 4};
    case Opcode::op_SUBx: return VectorOp{Arithmetic::sub, 0};
    case Opcode::op_SUBw: return VectorOp{Arithmetic::sub, 3};
    case Opcode::op_SUBi: return VectorOp{Arithmetic::sub, 4};
    case Opcode::op_MULx: return VectorOp{Arithmetic::mul, 0};
    case Opcode::op_MULy: return VectorOp{Arithmetic::mul, 1};
    case Opcode::op_MULz: return VectorOp{Arithmetic::mul, 2};
    case Opcode::op_MULw: return VectorOp{Arithmetic::mul, 3};
    case Opcode::op_MULi: return VectorOp{Arithmetic::mul, 4};
    case Opcode::op_MADDw: return VectorOp{Arithmetic::madd, 3};
    case Opcode::op_MADDz: return VectorOp{Arithmetic::madd, 2};
    case Opcode::op_MULAx: return VectorOp{Arithmetic::mul, 0, true};
    case Opcode::op_MULAw: return VectorOp{Arithmetic::mul, 3, true};
    case Opcode::op_MADDAx: return VectorOp{Arithmetic::madd, 0, true};
    case Opcode::op_MADDAy: return VectorOp{Arithmetic::madd, 1, true};
    case Opcode::op_MADDAz: return VectorOp{Arithmetic::madd, 2, true};
    default: return std::nullopt;
    }
}

float operand(std::uint32_t bits) {
    constexpr std::uint32_t sign = 0x80000000u;
    switch (bits & 0x7F800000u) {
    case 0:
        bits &= sign;
        break;
    case 0x7F800000u:
        bits = (bits & sign) | 0x7F7FFFFFu;
        break;
    }
    return std::bit_cast<float>(bits);
}

float calculate(Arithmetic kind, float lhs, float rhs, float acc) {
    switch (kind) {
    case Arithmetic::add: return lhs + rhs;
    case Arithmetic::sub: return lhs - rhs;
    case Arithmetic::mul: return lhs * rhs;
    case Arithmetic::madd: return acc + lhs * rhs;
    case Arithmetic::min:
    case Arithmetic::max: break;
    }
    std::terminate();
}

std::uint32_t float_to_integer(std::uint32_t bits, bool fixed_point) {
    auto number = std::bit_cast<float>(bits);
    if (fixed_point && (bits & 0x7F800000u) != 0x7F800000u) {
        number *= 16.0f;
        bits = std::bit_cast<std::uint32_t>(number);
    }
    if ((bits & 0x7F800000u) >= 0x4F000000u) {
        return bits & 0x80000000u ? 0x80000000u : 0x7FFFFFFFu;
    }
    return static_cast<std::uint32_t>(static_cast<std::int32_t>(number));
}

std::uint32_t select_extreme(Arithmetic kind, std::uint32_t lhs, std::uint32_t rhs) {
    const auto signed_lhs = std::bit_cast<std::int32_t>(lhs);
    const auto signed_rhs = std::bit_cast<std::int32_t>(rhs);
    const bool negative_pair = signed_lhs < 0 && signed_rhs < 0;
    const bool prefer_larger_encoding = (kind == Arithmetic::max) != negative_pair;
    return (prefer_larger_encoding ? signed_lhs >= signed_rhs : signed_lhs <= signed_rhs) ? lhs : rhs;
}

std::uint32_t result_bits(float value, unsigned lane, std::uint16_t& mac) {
    const auto bits = std::bit_cast<std::uint32_t>(value);
    const auto sign = bits & 0x80000000u;
    const auto magnitude = bits & 0x7FFFFFFFu;
    const auto shift = 3 - lane;
    if (sign) {
        mac |= 0x10u << shift;
    }
    if (!magnitude) {
        mac |= 1u << shift;
    } else if (magnitude < 0x00800000u) {
        mac |= 0x101u << shift;
        return sign;
    } else if (magnitude >= 0x7F800000u) {
        mac |= 0x1000u << shift;
        return sign | 0x7F7FFFFFu;
    }
    return bits;
}

std::uint32_t clip_flags(const std::array<std::uint32_t, 4>& source, std::uint32_t bound,
                         std::uint32_t previous) {
    bound = bound & 0x7F800000u ? bound & 0x7FFFFFFFu : 0x007FFFFFu;
    auto clip = (previous << 6) & 0xFFFFFFu;
    for (unsigned lane = 0; lane < 3; ++lane) {
        const auto limit = static_cast<std::int32_t>(bound);
        if (std::bit_cast<std::int32_t>(source[lane]) > limit) {
            clip |= 1u << (2 * lane);
        }
        if (std::bit_cast<std::int32_t>(source[lane] ^ 0x80000000u) > limit) {
            clip |= 2u << (2 * lane);
        }
    }
    return clip;
}

bool uses_divider(Opcode op) {
    return op == Opcode::op_DIV || op == Opcode::op_SQRT || op == Opcode::op_RSQRT;
}

}


MicroExecutor::MicroExecutor(const MicroMemory& memory, GifPath1* gif)
    : memory_(memory), data_(memory.byte_size() / 16), gif_(gif) {
    reset(0);
}

void MicroExecutor::reset(std::uint32_t byte_address) {
    state_ = {};
    vif_.reset();
    state_.vf[0][3] = 0x3F800000u;
    state_.pc = byte_address;
    branch_target_.reset();
    pending_division_.reset();
    vi_delayed_ = false;
    vi_written_ = false;
    end_pending_ = false;
    halted_ = false;
}

void MicroExecutor::start(std::uint32_t byte_address, VifRegisters registers) {
    vif_ = registers;
    state_.pc = byte_address;
    branch_target_.reset();
    end_pending_ = false;
    halted_ = false;
    vi_delayed_ = false;
    vi_written_ = false;
}

bool MicroExecutor::write_data_quad(std::uint32_t quad_index, const DataQuad& value) {
    if (quad_index >= data_.size()) {
        return false;
    }
    data_[quad_index] = value;
    return true;
}

StepResult MicroExecutor::step() {
    const auto address = state_.pc;
    if (halted_) {
        return {StepStatus::halted, address, nullptr};
    }
    const auto* pair = memory_.fetch(address);
    if (!pair) {
        return {StepStatus::missing_instruction, address, nullptr};
    }
    // TODO: M synchronizes with the EE, and D/T can trigger VU interrupts.
    if (pair->upper_word & 0x38000000u) {
        return {StepStatus::unsupported_control_bits, address, pair};
    }
    const bool start_division = uses_divider(pair->lower);
    auto issue_cycle = state_.cycle;
    if (pending_division_ && (start_division || pair->lower == Opcode::op_WAITQ)) {
        issue_cycle = std::max(issue_cycle, pending_division_->ready);
    }
    const bool publish_q = pending_division_ && pending_division_->ready <= issue_cycle;
    const auto visible_q = publish_q ? pending_division_->bits : state_.q_bits;
    std::optional<std::uint32_t> upper_clip;
    unsigned upper_destination = 0;
    DataQuad upper_result{};
    bool accumulator_write = false;
    std::optional<std::uint16_t> upper_mac;
    if (pair->upper == Opcode::op_ABS || pair->upper == Opcode::op_ITOF0 ||
        pair->upper == Opcode::op_FTOI0 || pair->upper == Opcode::op_FTOI4) {
        const auto word = pair->upper_word;
        upper_destination = (word >> 16) & 31u;
        upper_result = state_.vf[upper_destination];
        const auto source = state_.vf[(word >> 11) & 31u];
        for (unsigned lane = 0; lane < 4; ++lane) {
            if (word & (1u << (24 - lane))) {
                switch (pair->upper) {
                case Opcode::op_ABS:
                    upper_result[lane] = source[lane] & 0x7FFFFFFFu;
                    break;
                case Opcode::op_ITOF0:
                    upper_result[lane] = std::bit_cast<std::uint32_t>(static_cast<float>(std::bit_cast<std::int32_t>(source[lane])));
                    break;
                default:
                    upper_result[lane] = float_to_integer(source[lane], pair->upper == Opcode::op_FTOI4);
                    break;
                }
            }
        }
    } else if (pair->upper == Opcode::op_CLIP) {
        const auto word = pair->upper_word;
        upper_clip = clip_flags(state_.vf[(word >> 11) & 31u], state_.vf[(word >> 16) & 31u][3], state_.clip);
    } else if (pair->upper == Opcode::op_OPMULA || pair->upper == Opcode::op_OPMSUB) {
        const auto word = pair->upper_word;
        accumulator_write = pair->upper == Opcode::op_OPMULA;
        upper_destination = accumulator_write ? 0 : (word >> 6) & 31u;
        upper_result = accumulator_write ? state_.acc : state_.vf[upper_destination];
        upper_mac = state_.mac & 0x1111u;
        const auto& lhs = state_.vf[(word >> 11) & 31u];
        const auto& rhs = state_.vf[(word >> 16) & 31u];
        for (unsigned lane = 0; lane < 3; ++lane) {
            const auto product = operand(lhs[(lane + 1) % 3]) * operand(rhs[(lane + 2) % 3]);
            const auto result = accumulator_write ? product : operand(state_.acc[lane]) - product;
            upper_result[lane] = result_bits(result, lane, *upper_mac);
        }
    } else if (const auto op = vector_op(pair->upper)) {
        const auto word = pair->upper_word;
        upper_destination = op->accumulator ? 0 : (word >> 6) & 31u;
        upper_result = op->accumulator ? state_.acc : state_.vf[upper_destination];
        accumulator_write = op->accumulator;
        const bool compare = op->kind == Arithmetic::max || op->kind == Arithmetic::min;
        if (!compare) {
            upper_mac = 0;
        }
        const auto& lhs = state_.vf[(word >> 11) & 31u];
        const auto& rhs = state_.vf[(word >> 16) & 31u];
        for (unsigned lane = 0; lane < 4; ++lane) {
            if (!(word & (1u << (24 - lane)))) {
                continue;
            }
            const auto rhs_bits = op->broadcast < 0 ? rhs[lane] :
                op->broadcast == 4 ? state_.immediate_bits :
                op->broadcast == 5 ? visible_q : rhs[op->broadcast];
            if (compare) {
                upper_result[lane] = select_extreme(op->kind, lhs[lane], rhs_bits);
            } else {
                const auto result = calculate(op->kind, operand(lhs[lane]), operand(rhs_bits), operand(state_.acc[lane]));
                upper_result[lane] = result_bits(result, lane, *upper_mac);
            }
        }
    } else if (pair->upper != Opcode::op_NOP) {
        // Unsupported upper opcode outside the PAL overlay corpus.
        return {StepStatus::unsupported_upper, address, pair};
    }

    std::optional<std::uint32_t> next_branch;
    const auto lower_destination = (pair->lower_word >> 16) & 31u;
    const bool lower_writes_vf = pair->lower == Opcode::op_MOVE || pair->lower == Opcode::op_MR32 ||
        pair->lower == Opcode::op_MFIR || pair->lower == Opcode::op_LQ || pair->lower == Opcode::op_LQI;
    const bool upper_wins = upper_destination && lower_writes_vf && upper_destination == lower_destination;
    const bool clip_conflict = upper_clip && pair->lower == Opcode::op_FCSET;
    const auto new_division = start_division ? std::optional{divide(*pair, issue_cycle)} : std::nullopt;
    const bool vif_read = pair->lower == Opcode::op_XTOP || pair->lower == Opcode::op_XITOP;
    if (vif_read) {
        const auto target = (pair->lower_word >> 16) & 15u;
        if (target && !vif_) {
            return {StepStatus::vif_unbound, address, pair};
        }
        if (target) {
            state_.vi[target] = pair->lower == Opcode::op_XTOP ? vif_->top : vif_->itop;
        }
    } else if (pair->lower == Opcode::op_XGKICK) {
        const auto status = kick_gif(pair->lower_word);
        if (status != StepStatus::advanced) {
            return {status, address, pair};
        }
    } else if (!start_division && !upper_wins && !clip_conflict && !execute_lower(*pair, next_branch)) {
        return {StepStatus::unsupported_lower, address, pair};
    }
    if (accumulator_write) {
        state_.acc = upper_result;
    } else if (upper_destination) {
        state_.vf[upper_destination] = upper_result;
    }

    if (upper_clip) {
        state_.clip = *upper_clip;
    }
    if (publish_q) {
        const auto flags = pending_division_->flags;
        state_.q_bits = visible_q;
        state_.status = (state_.status & 0xFFCFu) | flags | (flags << 6);
        pending_division_.reset();
    }
    if (new_division) {
        pending_division_ = new_division;
    }
    state_.cycle = issue_cycle + 1;
    if (upper_mac) {
        state_.mac = *upper_mac;
        std::uint16_t current = 0;
        for (unsigned flag = 0; flag < 4; ++flag) {
            if (state_.mac & (0xFu << (4 * flag))) {
                current |= 1u << flag;
            }
        }
        state_.status = (state_.status & 0xFFF0u) | current | (current << 6);
    }

    state_.pc = branch_target_.value_or(address + 8) % memory_.byte_size();
    branch_target_ = next_branch;
    vi_delayed_ = vi_written_;
    vi_written_ = false;
    const bool end_bit = (pair->upper_word & 0x40000000u) != 0;
    halted_ = end_pending_ && !end_bit;
    end_pending_ = end_bit;
    return {halted_ ? StepStatus::halted : StepStatus::advanced, address, pair};
}


StepStatus MicroExecutor::kick_gif(std::uint32_t word) {
    if (memory_.byte_size() != 16384) {
        return StepStatus::unsupported_lower;
    }
    if (!gif_) {
        return StepStatus::gif_unbound;
    }
    const auto source_register = (word >> 11) & 15u;
    const auto first = state_.vi[source_register] & 1023u;
    std::size_t length = 0;
    while (length < data_.size()) {
        const auto& tag = data_[(first + length) % data_.size()];
        const auto loops = tag[0] & 0x7FFFu;
        const auto format = (tag[1] >> 26) & 3u;
        const auto register_field = tag[1] >> 28;
        const auto registers = register_field ? register_field : 16u;
        std::uint32_t payload = loops;
        if (format == 0) {
            payload *= registers;
        } else if (format == 1) {
            payload = (payload * registers + 1) / 2;
        }
        if (payload >= data_.size() - length) {
            break;
        }
        length += 1 + payload;
        if (tag[0] & 0x8000u) {
            std::vector<DataQuad> chain;
            chain.reserve(length);
            for (std::size_t index = 0; index < length; ++index) {
                chain.push_back(data_[(first + index) % data_.size()]);
            }
            return gif_->submit(chain) ? StepStatus::advanced : StepStatus::gif_rejected;
        }
    }
    return StepStatus::gif_incomplete_chain;
}

MicroExecutor::Division MicroExecutor::divide(const Pair& pair, std::uint64_t cycle) const {
    const auto word = pair.lower_word;
    const auto fs = state_.vf[(word >> 11) & 31u][(word >> 21) & 3u];
    const auto ft = state_.vf[(word >> 16) & 31u][(word >> 23) & 3u];
    const auto numerator = operand(fs);
    const auto denominator = operand(ft);
    const bool root = pair.lower != Opcode::op_DIV;
    const bool reciprocal_root = pair.lower == Opcode::op_RSQRT;
    std::uint16_t flags = root && (ft & 0x80000000u) ? 0x10 : 0;
    std::uint32_t bits;
    if (pair.lower != Opcode::op_SQRT && denominator == 0.0f) {
        flags |= numerator == 0.0f ? 0x10 : 0x20;
        const auto sign = (reciprocal_root ? fs : fs ^ ft) & 0x80000000u;
        bits = sign | 0x7F7FFFFFu;
    } else {
        const auto divisor = root ? std::sqrt(std::fabs(denominator)) : denominator;
        const auto result = pair.lower == Opcode::op_SQRT ? divisor : numerator / divisor;
        bits = std::bit_cast<std::uint32_t>(operand(std::bit_cast<std::uint32_t>(result)));
    }
    return {cycle + (reciprocal_root ? 13 : 7), bits, flags};
}

bool MicroExecutor::execute_lower(const Pair& pair, std::optional<std::uint32_t>& next_branch) {
    const auto word = pair.lower_word;
    const auto fs = (word >> 11) & 31u;
    const auto ft = (word >> 16) & 31u;
    const auto is = fs & 15u;
    const auto it = ft & 15u;
    const auto id = (word >> 6) & 15u;
    const auto source = state_.vi[is];
    const auto target = state_.vi[it];
    const auto immediate15 = ((word >> 10) & 0x7800u) | (word & 0x7FFu);
    const auto immediate5 = static_cast<int>((word >> 6) & 31u);

    switch (pair.lower) {
    case Opcode::op_WAITQ:
        return true;
    case Opcode::op_FMAND:
        if (it) {
            state_.vi[it] = source & state_.mac;
        }
        return true;
    case Opcode::op_FCAND:
        state_.vi[1] = (state_.clip & word & 0xFFFFFFu) != 0;
        return true;
    case Opcode::op_FCOR:
        state_.vi[1] = ((state_.clip | word) & 0xFFFFFFu) == 0xFFFFFFu;
        return true;
    case Opcode::op_FCSET:
        state_.clip = word & 0xFFFFFFu;
        return true;
    case Opcode::op_FCGET:
        if (it) {
            state_.vi[it] = state_.clip & 0xFFFu;
        }
        return true;
    case Opcode::op_ImmediateI:
        state_.immediate_bits = word;
        return true;
    case Opcode::op_IADD:
        write_vi(id, static_cast<std::uint16_t>(source + target));
        return true;
    case Opcode::op_IAND:
        write_vi(id, source & target);
        return true;
    case Opcode::op_IOR:
        write_vi(id, source | target);
        return true;
    case Opcode::op_IADDI:
        write_vi(it, static_cast<std::uint16_t>(source + (immediate5 ^ 16) - 16));
        return true;
    case Opcode::op_IADDIU:
        write_vi(it, static_cast<std::uint16_t>(source + immediate15));
        return true;
    case Opcode::op_ISUBIU:
        write_vi(it, static_cast<std::uint16_t>(source - immediate15));
        return true;
    case Opcode::op_MTIR: {
        const auto lane = (word >> 21) & 3u;
        write_vi(it, static_cast<std::uint16_t>(state_.vf[fs][lane]));
        return true;
    }
    case Opcode::op_MFIR:
    case Opcode::op_MOVE:
    case Opcode::op_MR32: {
        if (!ft) {
            return true;
        }
        auto lanes = state_.vf[fs];
        if (pair.lower == Opcode::op_MR32) {
            lanes = {lanes[1], lanes[2], lanes[3], lanes[0]};
        } else if (pair.lower == Opcode::op_MFIR) {
            const std::uint32_t bits = source;
            lanes.fill(bits & 0x8000u ? bits | 0xFFFF0000u : bits);
        }
        const auto mask = (word >> 21) & 15u;
        for (unsigned lane = 0; lane < 4; ++lane) {
            if (mask & (8u >> lane)) {
                state_.vf[ft][lane] = lanes[lane];
            }
        }
        return true;
    }
    case Opcode::op_LQ:
    case Opcode::op_LQI:
    case Opcode::op_SQ:
    case Opcode::op_SQI:
    case Opcode::op_SQD:
    case Opcode::op_ILW:
    case Opcode::op_ILWR:
    case Opcode::op_ISW:
    case Opcode::op_ISWR:
        return transfer_memory(pair.lower, word);
    case Opcode::op_B:
    case Opcode::op_BAL:
    case Opcode::op_JR:
    case Opcode::op_JALR:
    case Opcode::op_IBEQ:
    case Opcode::op_IBNE:
    case Opcode::op_IBGTZ:
    case Opcode::op_IBLTZ: {
        const auto s = branch_vi(is);
        const auto t = branch_vi(it);
        const auto signed_s = std::bit_cast<std::int16_t>(s);
        if ((pair.lower == Opcode::op_IBEQ && s != t) ||
            (pair.lower == Opcode::op_IBNE && s == t) ||
            (pair.lower == Opcode::op_IBGTZ && signed_s <= 0) ||
            (pair.lower == Opcode::op_IBLTZ && signed_s >= 0)) {
            return true;
        }
        const bool indirect = pair.lower == Opcode::op_JR || pair.lower == Opcode::op_JALR;
        const int displacement = static_cast<int>((word & 0x7FFu) ^ 0x400u) - 0x400;
        next_branch = indirect ? source * 8u : state_.pc + 8u + static_cast<std::uint32_t>(8 * displacement);
        *next_branch %= memory_.byte_size();
        if ((pair.lower == Opcode::op_BAL || pair.lower == Opcode::op_JALR) && it) {
            state_.vi[it] = static_cast<std::uint16_t>((branch_target_.value_or(state_.pc + 8) + 8) / 8);
        }
        return true;
    }
    default:
        // TODO: Implement flags, division pipelines, and VIF/GS operations.
        return false;
    }
}


void MicroExecutor::write_vi(unsigned reg, std::uint16_t value) {
    if (!reg) {
        return;
    }
    if (!vi_delayed_ || reg != last_vi_) {
        last_vi_ = reg;
        old_vi_ = state_.vi[reg];
    }
    state_.vi[reg] = value;
    vi_written_ = true;
}

std::uint16_t MicroExecutor::branch_vi(unsigned reg) const {
    return vi_delayed_ && last_vi_ == reg ? old_vi_ : state_.vi[reg];
}

bool MicroExecutor::transfer_memory(Opcode op, std::uint32_t word) {
    const auto fs = (word >> 11) & 31u;
    const auto ft = (word >> 16) & 31u;
    const auto is = fs & 15u;
    const auto it = ft & 15u;
    const auto mask = (word >> 21) & 15u;
    const bool load_vector = op == Opcode::op_LQ || op == Opcode::op_LQI;
    const bool load_integer = op == Opcode::op_ILW || op == Opcode::op_ILWR;
    const bool store_vector = op == Opcode::op_SQ || op == Opcode::op_SQI || op == Opcode::op_SQD;
    const bool update_index = op == Opcode::op_LQI || op == Opcode::op_SQI || op == Opcode::op_SQD;
    const auto base = store_vector ? it : is;
    const int immediate = static_cast<int>((word & 0x7FFu) ^ 0x400u) - 0x400;
    const bool has_offset = op == Opcode::op_LQ || op == Opcode::op_SQ ||
        op == Opcode::op_ILW || op == Opcode::op_ISW;
    const int offset = has_offset ? immediate : op == Opcode::op_SQD ? -1 : 0;
    const auto index = static_cast<std::uint16_t>(state_.vi[base] + offset);
    const auto byte_address = static_cast<std::uint32_t>(index) * 16;
    if (memory_.byte_size() == 4096 && (byte_address & 0x4000u)) {
        // TODO: Route the VU0 register window to the live VU1 register file.
        return false;
    }

    auto& quad = data_[index % data_.size()];
    if (load_integer && it && mask) {
        for (unsigned lane = 0; lane < 4; ++lane) {
            if (mask & (8u >> lane)) {
                state_.vi[it] = static_cast<std::uint16_t>(quad[lane]);
            }
        }
    } else if (!load_integer) {
        for (unsigned lane = 0; lane < 4; ++lane) {
            if (!(mask & (8u >> lane))) {
                continue;
            }
            if (load_vector) {
                if (ft) {
                    state_.vf[ft][lane] = quad[lane];
                }
            } else {
                quad[lane] = store_vector ? state_.vf[fs][lane] : state_.vi[it];
            }
        }
    }
    if (update_index) {
        const int delta = op == Opcode::op_SQD ? -1 : 1;
        write_vi(base, static_cast<std::uint16_t>(state_.vi[base] + delta));
    }
    return true;
}

}