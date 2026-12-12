#include "vif1_stream.h"
#undef NDEBUG
#include <cassert>
#include <cstdio>

using namespace dawn::vu;
int main() {
    bool path3_masked = false;
    unsigned gif_flushes = 0;
    Vif1 gif_vif(nullptr, [&](bool masked) { path3_masked = masked; }, [&] { ++gif_flushes; });
    constexpr std::uint32_t mask = 0x06008000u;
    constexpr std::uint32_t unmask = 0x06000000u;
    assert(gif_vif.consume({&mask, 1}).status == VifStatus::complete && path3_masked);
    assert(gif_vif.consume({&unmask, 1}).status == VifStatus::complete && !path3_masked);

    constexpr std::uint32_t flush_all = 0x13000000u;
    assert(gif_vif.consume({&flush_all, 1}).status == VifStatus::complete && gif_flushes == 1);

    unsigned direct_packets = 0;
    Vif1 direct_vif(nullptr, {}, {}, [&](std::span<const std::uint32_t> words, bool high_priority) {
        assert(words.size() == 4 && words[0] == 1 && words[3] == 4);
        assert(high_priority == (direct_packets == 1));
        ++direct_packets;
    });
    std::array<std::uint32_t, 5> direct{0x50000001u, 1, 2, 3, 4};
    assert(direct_vif.consume(std::span(direct).first(4)).status == VifStatus::need_words);
    assert(direct_packets == 0);
    assert(direct_vif.consume(direct).status == VifStatus::complete);
    direct[0] = 0x51000001u;
    assert(direct_vif.consume(direct).status == VifStatus::complete && direct_packets == 2);

    bool continued = false;
    std::size_t uploaded = 0;
    for (const auto& packet : packets()) {
        Vif1 vif;
        const std::uint32_t flush = 0x11000000u;
        assert(vif.consume({&flush, 1}).status == VifStatus::complete);
        const auto address = packet.destination_byte_offset / 8;
        std::vector<std::uint32_t> stream{0x4A000000u | (static_cast<std::uint32_t>(packet.instructions.size() & 255u) << 16) | address};
        for (const auto& pair : packet.instructions) {
            stream.push_back(pair.lower_word);
            stream.push_back(pair.upper_word);
        }
        auto partial = vif.consume(std::span(stream).first(stream.size() - 1));
        assert(partial.status == VifStatus::need_words && partial.consumed_words == 0);
        const auto result = vif.consume(stream);
        assert(result.status == VifStatus::complete && result.consumed_words == stream.size());
        stream[1] ^= 1;
        assert(vif.consume(stream).status == VifStatus::unknown_microcode);
        const std::uint32_t start = (uploaded % 2 ? 0x15000000u : 0x14000000u) | address;
        assert(vif.consume({&start, 1}).status == VifStatus::program_started);
        assert(vif.executor().state().pc == packet.destination_byte_offset);
        const auto waiting = vif.consume({&flush, 1});
        assert(waiting.status == VifStatus::vu_busy && waiting.consumed_words == 0);
        constexpr std::uint32_t resume = 0x17000000u;
        const auto busy = vif.consume({&resume, 1});
        assert(busy.status == VifStatus::vu_busy && busy.consumed_words == 0);
        for (std::size_t i = 0; !continued && i + 2 < packet.instructions.size(); ++i) {
            if ((packet.instructions[i].upper_word & 0x40000000u) == 0) continue;
            const auto entry = packet.destination_byte_offset + static_cast<std::uint32_t>(i) * 8u;
            vif.executor().start(entry, {});
            if (vif.executor().step().status != StepStatus::advanced ||
                vif.executor().step().status != StepStatus::halted ||
                vif.executor().state().pc != entry + 16) continue;
            const auto resumed = vif.consume({&resume, 1});
            assert(resumed.status == VifStatus::program_started && resumed.consumed_words == 1);
            assert(vif.executor().state().pc == entry + 16 && !vif.executor().halted());
            continued = true;
        }
        ++uploaded;
    }
    assert(continued);
    bool top_checked = false, unpack_checked = false;
    for (const auto& packet : packets()) {
        for (std::size_t index = 0; index < packet.instructions.size(); ++index) {
            const auto& pair = packet.instructions[index];
            if (pair.upper != Opcode::op_NOP) continue;
            const auto destination = (pair.lower_word >> 16) & 31;
            const auto micro = packet.destination_byte_offset / 8 + index;
            if (!(pair.lower == Opcode::op_XTOP && (destination & 15) && !top_checked) &&
                !(pair.lower == Opcode::op_LQ && destination && (pair.lower_word & (1u << 24)) && !unpack_checked)) continue;
            Vif1 vif;
            const auto count = packet.instructions.size();
            std::vector<std::uint32_t> stream{0x03000010u, 0x02000008u, 0x04000005u, 0x01000101u,
                static_cast<std::uint32_t>(0x4A000000u | ((count & 255u) << 16) | (packet.destination_byte_offset / 8))};
            for (const auto& instruction : packet.instructions) {
                stream.push_back(instruction.lower_word);
                stream.push_back(instruction.upper_word);
            }
            if (pair.lower == Opcode::op_LQ) {
                const auto quad = (pair.lower_word & 1023u);
                stream.insert(stream.end(), {0x01000102u,
                    0x6C028000u | ((quad - 18u) & 1023u),
                    1, 2, 3, 4, 123, 456, 789, 0});
            }
            stream.push_back(0x14000000u | static_cast<std::uint32_t>(micro));
            stream.push_back(0);
            const auto result = vif.consume(stream);
            assert(result.status == VifStatus::program_started && result.consumed_words == stream.size() - 1);
            assert(vif.executor().step().status == StepStatus::advanced);
            if (pair.lower == Opcode::op_XTOP) {
                assert(vif.executor().state().vi[destination & 15] == 16);
                const auto start = stream[stream.size() - 2];
                assert(vif.consume({&start, 1}).status == VifStatus::program_started);
                assert(vif.executor().step().status == StepStatus::advanced);
                assert(vif.executor().state().vi[destination & 15] == 24);
                top_checked = true;
            } else {
                assert(vif.executor().state().vf[destination][0] == 123);
                const auto quad = pair.lower_word & 1023u;
                for (std::uint32_t unsignedFlag : {0u, 0x4000u}) {
                    const std::uint32_t byteStream[]{0x01000101u, 0x6E010000u | unsignedFlag | quad,
                        0xFF017F80u, 0x14000000u | static_cast<std::uint32_t>(micro)};
                    const auto byteResult = vif.consume(byteStream);
                    assert(byteResult.status == VifStatus::program_started && byteResult.consumed_words == 4);
                    assert(vif.executor().step().status == StepStatus::advanced);
                    const DataQuad expected{unsignedFlag ? 128u : 0xFFFFFF80u, 127u, 1u,
                        unsignedFlag ? 255u : 0xFFFFFFFFu};
                    assert(vif.executor().state().vf[destination] == expected);
                }
                const std::uint32_t pairStream[]{0x64010000u | quad, 0x3f800000u, 0x80000000u,
                    0x14000000u | static_cast<std::uint32_t>(micro)};
                const auto splitResult = vif.consume(std::span(pairStream).first(2));
                assert(splitResult.status == VifStatus::need_words && splitResult.consumed_words == 0);
                const auto pairResult = vif.consume(pairStream);
                assert(pairResult.status == VifStatus::program_started && pairResult.consumed_words == 4);
                assert(vif.executor().step().status == StepStatus::advanced);
                const DataQuad replicated{0x3f800000u, 0x80000000u, 0x3f800000u, 0x80000000u};
                assert(vif.executor().state().vf[destination] == replicated);
                unpack_checked = true;
            }
        }
        if (top_checked && unpack_checked) break;
    }
    assert(top_checked && unpack_checked);
    std::printf("%zu original MPG uploads and MSCAL launches checked. TOP alternation and UNPACK read-back passed.\n", uploaded);
}
