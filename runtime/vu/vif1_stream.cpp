#include "vif1_stream.h"
#include <cstdlib>
#include <iostream>
#include <utility>

namespace dawn::vu {

Vif1::Vif1(GifPath1* gif, std::function<void(bool)> mask_path3,
           std::function<void()> flush_gif,
           std::function<void(std::span<const std::uint32_t>, bool)> direct_gif)
    : executor_(memory_, gif), mask_path3_(std::move(mask_path3)),
      flush_gif_(std::move(flush_gif)), direct_gif_(std::move(direct_gif)) {}

VifResult Vif1::consume(std::span<const std::uint32_t> words) {
    std::size_t pos = 0;
    while (pos < words.size()) {
        const auto cmd = words[pos];
        if (cmd & 0x80000000u) {
            // TODO: Schedule VIF interrupts and command stalls.
            return {VifStatus::unsupported, pos, cmd};
        }
        const auto opcode = cmd >> 24;
        const auto imm = cmd & 0xFFFFu;
        const auto field = (cmd >> 16) & 255u;
        const auto num = field ? field : 256u;
        switch (opcode) {
        case 0x00: // NOP
            break;
        case 0x01: // STCYCL
            cycle_ = static_cast<std::uint16_t>(imm);
            break;
        case 0x02: // OFFSET
            offset_ = imm & 1023u;
            second_buffer_ = false;
            tops_ = base_;
            break;
        case 0x03: // BASE
            base_ = imm & 1023u;
            break;
        case 0x04: // ITOP
            itops_ = imm & 1023u;
            break;
        case 0x05: // STMOD
            mode_ = imm & 3u;
            break;
        case 0x06: // MSKPATH3
            if (!mask_path3_)
                return {VifStatus::unsupported, pos, cmd};
            mask_path3_((imm & 0x8000u) != 0);
            break;
        case 0x10: // FLUSHE
        case 0x11: // FLUSH
        case 0x13: // FLUSHA
            // The currently supported GIF submissions are synchronous. If VU1 is
            // active, leave the flush in the stream until the executor halts.
            if (vu_started_ && !executor_.halted())
                return {VifStatus::vu_busy, pos, cmd};
            if (opcode == 0x13 && flush_gif_)
                flush_gif_();
            break;
        case 0x14: // MSCAL
        case 0x15: // MSCALF
        case 0x17: { // MSCNT
            // GIF submissions are synchronous in this runtime. MSCALF and
            // MSCNT wait for VU1 before launching or resuming from TPC.
            if (opcode != 0x14 && vu_started_ && !executor_.halted())
                return {VifStatus::vu_busy, pos, cmd};
            const auto pc = opcode == 0x17 ? executor_.state().pc : imm * 8u;
            if (!memory_.fetch(pc)) {
                return {VifStatus::invalid_address, pos, cmd};
            }
            executor_.start(pc, {tops_, itops_});
            vu_started_ = true;
            second_buffer_ = !second_buffer_;
            tops_ = (base_ + (second_buffer_ ? offset_ : 0)) & 1023u;
            return {VifStatus::program_started, pos + 1, cmd};
        }
        case 0x4A: { // MPG
            const auto bytes = (imm & 2047u) * 8u;
            if (words.size() - pos - 1 < 2 * num) {
                return {VifStatus::need_words, pos, cmd};
            }
            const auto payload = words.subspan(pos + 1, 2 * num);
            const Packet* match = nullptr;
            for (const auto& packet : packets()) {
                if (packet.destination_byte_offset != bytes || packet.instructions.size() != num) {
                    continue;
                }
                std::size_t index = 0;
                for (const auto& pair : packet.instructions) {
                    if (pair.lower_word != payload[index] || pair.upper_word != payload[index + 1]) {
                        break;
                    }
                    index += 2;
                }
                if (index == payload.size()) {
                    match = &packet;
                    break;
                }
            }
            if (!match) {
                return {VifStatus::unknown_microcode, pos, cmd};
            }
            if (!memory_.upload(*match)) {
                return {VifStatus::invalid_address, pos, cmd};
            }
            pos += 2 * num;
            break;
        }
        case 0x50: // DIRECT
        case 0x51: { // DIRECTHL
            const auto payload_words = 4u * (imm ? imm : 65536u);
            if (words.size() - pos - 1 < payload_words)
                return {VifStatus::need_words, pos, cmd};
            if (!direct_gif_)
                return {VifStatus::unsupported, pos, cmd};
            direct_gif_(words.subspan(pos + 1, payload_words), opcode == 0x51);
            pos += payload_words;
            break;
        }
        case 0x64: // UNPACK V2-32
        case 0x6C: // UNPACK V4-32
        case 0x6E: { // UNPACK V4-8
            const unsigned cycleLength = cycle_ & 255u;
            const unsigned writeLength = (cycle_ >> 8) ? (cycle_ >> 8) : 256u;
            if (mode_ || writeLength > cycleLength) {
                if (std::getenv("DAWN_TRACE_VIF_DMA")) {
                    static thread_local unsigned reports = 0;
                    if (reports++ < 4)
                        std::cerr << "[vif1:unpack] unsupported cycle=0x" << std::hex << cycle_
                                  << " mode=" << static_cast<unsigned>(mode_) << std::dec << '\n';
                }
                return {VifStatus::unsupported, pos, cmd};
            }
            const unsigned wordsPerVector = opcode == 0x64 ? 2u : (opcode == 0x6E ? 1u : 4u);
            const unsigned payloadWords = wordsPerVector * num;
            if (words.size() - pos - 1 < payloadWords) {
                return {VifStatus::need_words, pos, cmd};
            }
            const auto first = (imm + ((imm & 0x8000u) ? tops_ : 0)) & 1023u;
            for (unsigned index = 0; index < num; ++index) {
                const auto source = pos + 1 + wordsPerVector * index;
                DataQuad quad{};
                if (opcode == 0x6E) {
                    for (unsigned lane = 0; lane < quad.size(); ++lane) {
                        const auto component = (words[source] >> (8 * lane)) & 255u;
                        quad[lane] = (imm & 0x4000u) || component < 128u ? component : component | 0xFFFFFF00u;
                    }
                } else if (opcode == 0x64) {
                    // The hardware repeats XY in ZW for V2 uploads.
                    quad = {words[source], words[source + 1], words[source], words[source + 1]};
                } else {
                    quad = {words[source], words[source + 1], words[source + 2], words[source + 3]};
                }
                const auto destination = first + (index / writeLength) * cycleLength + index % writeLength;
                if (!executor_.write_data_quad(destination & 1023u, quad)) {
                    return {VifStatus::invalid_address, pos, cmd};
                }
            }
            pos += payloadWords;
            break;
        }
        default:
            // TODO: Implement other UNPACK modes and further DMA/GIF coordination.
            return {VifStatus::unsupported, pos, cmd};
        }
        ++pos;
    }
    return {VifStatus::complete, pos, 0};
}

}

