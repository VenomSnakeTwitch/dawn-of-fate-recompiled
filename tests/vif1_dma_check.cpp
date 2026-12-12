#include "ee_vif1.h"
#include "runtime/ps2_memory.h"
#include "../third_party/PS2Recomp-0.4/ps2xRuntime/src/lib/ps2_ipu_intra.h"
#undef NDEBUG
#include <algorithm>
#include <array>
#include <cassert>
#include <cstring>
#include <chrono>
#include <thread>
#include <cstdio>

using namespace dawn::vu;

int main() {
    {
        using namespace ps2_ipu;
        const auto bits = [](std::uint32_t value, unsigned length) {
            return BitWindow{value << (32 - length), length};
        };
        const auto dc = readDcDifference(bits(0b0101, 4), false);
        assert(dc.status == SymbolStatus::value && dc.length == 4 && dc.level == -2);
        const auto chroma = readDcDifference(bits(0b00, 2), true);
        assert(chroma.status == SymbolStatus::value && chroma.level == 0);
        const auto ac = readIntraAc(bits(0b111, 3), false, false);
        assert(ac.status == SymbolStatus::value && ac.run == 0 && ac.level == -1);
        assert(readIntraAc(bits(0b11, 2), false, false).status == SymbolStatus::needInput);
        assert(readIntraAc(bits(0b10, 2), false, false).status == SymbolStatus::endOfBlock);
        assert(readIntraAc(bits(0b0110, 4), false, true).status == SymbolStatus::endOfBlock);
        const auto escape = readIntraAc(bits((1u << 18) | (3u << 12) | 0xFFEu, 24), false, false);
        assert(escape.status == SymbolStatus::value && escape.run == 3 && escape.level == -2);
        assert(inverseQuantizeIntraAc(-2, 4, 16, false) == -8);
        assert(inverseQuantizeIntraAc(2, 4, 16, true) == 7);
        assert(inverseQuantizeIntraAc(2047, 112, 255, false) == 2047);
        std::array<int, 64> coefficients{};
        std::array<std::uint16_t, 64> pixels{};
        coefficients[0] = 1024;
        coefficients[1] = 128;
        inverseDct(coefficients, pixels.data(), 8);
        assert(pixels[0] > 128 && pixels[7] < 128);
        assert(pixels[0] == pixels[56] && pixels[0] + pixels[7] == 256);
    }
    {
        PS2Memory ee;
        assert(ee.initialize(1024));
        constexpr std::uint32_t pmode = 0x12000000;
        assert(ee.gsWriteCount() == 0);
        ee.write64(pmode, 0x0123456789ABCDEFu);
        assert(ee.gsWriteCount() == 1);
        assert(ee.gs().pmode == 0x0123456789ABCDEFu);
        ee.write32(pmode + 4, 0x11223344u);
        assert(ee.gsWriteCount() == 2);
        assert(ee.gs().pmode == 0x1122334489ABCDEFu);

        constexpr std::uint32_t smode2 = 0x12000020;
        constexpr std::uint32_t csr = 0x12001000;
        constexpr std::uint32_t field = 1u << 13;
        ee.write64(smode2, 1);
        assert((ee.read32(csr) & field) == 0);
        ee.setGsVblankField(true);
        assert((ee.read64(csr) & field) != 0);
        ee.write64(csr, 0);
        assert((ee.read32(csr) & field) != 0);
        ee.setGsVblankField(false);
        ee.write32(csr, field);
        assert((ee.read64(csr) & field) == 0);
        ee.write64(smode2, 0);
        assert((ee.read32(csr) & field) != 0);
    }

    {
        PS2Memory ee;
        assert(ee.initialize(1024));
        constexpr std::uint32_t cmd = 0x10002000;
        constexpr std::uint32_t bp = 0x10002020;
        // Motion codes 0, +1, -1, then differential vectors +1 and -1.
        ee.write128(0x10007010, _mm_set_epi64x(0, 0x60A7));
        constexpr std::array<std::uint32_t, 5> commands{0x38000000, 0x38000000, 0x38000000, 0x3C000000, 0x3C000000};
        constexpr std::array<std::uint32_t, 5> values{0x00010000, 0x00020001, UINT32_MAX, 0x00020001, UINT32_MAX};
        constexpr std::array<std::uint32_t, 5> positions{1, 4, 7, 9, 11};
        for (size_t i = 0; i < commands.size(); ++i) {
            ee.write32(cmd, commands[i]);
            assert(ee.read64(cmd) == values[i]);
            assert((ee.read32(bp) & 0x7f) == positions[i]);
        }
    }

    {
        PS2Memory ee;
        assert(ee.initialize(1024));
        constexpr std::uint32_t cmd = 0x10002000;
        constexpr std::uint32_t ctrl = 0x10002010;
        constexpr std::uint32_t bp = 0x10002020;
        constexpr std::uint32_t top = 0x10002030;
        constexpr std::uint32_t fifo = 0x10007010;
        ee.write32(cmd, 0x40000004);
        assert(ee.read64(cmd) == (std::uint64_t{1} << 63));
        assert((ee.read32(ctrl) >> 31) == 1);
        ee.write128(fifo, _mm_set_epi64x(0, 0x0000008967452301));
        assert(ee.read64(cmd) == 0x12345678);
        assert(ee.read32(top) == 0x12345678);
        assert((ee.read32(bp) & 0x7f) == 4);
        ee.write32(cmd, 0x40000000);
        assert(ee.read32(cmd) == 0x12345678);
        ee.write32(cmd, 0x40000004);
        assert(ee.read32(cmd) == 0x23456789);
        ee.write32(cmd, 0x7c);
        ee.write128(fifo, _mm_set_epi64x(0x0C00000000000000u, 0));
        ee.write32(cmd, 0x40000000);
        assert((ee.read64(cmd) >> 63) == 1);
        ee.write128(fifo, _mm_set_epi64x(0, 0x0000000000563412));
        assert(ee.read32(cmd) == 0xC1234560);
        ee.write32(ctrl, 0x40000000);
        assert(ee.read64(cmd) == 0 && ee.read32(bp) == 0);
        constexpr std::uint32_t chcr = 0x1000B400;
        constexpr std::uint32_t madr = 0x1000B410;
        constexpr std::uint32_t qwc = 0x1000B420;
        constexpr std::uint32_t dstat = 0x1000E010;
        ee.write32(0x100, 0x78563412);
        ee.write32(madr, 0x100);
        ee.write32(qwc, 9);
        ee.write32(chcr, 0x100);
        assert(ee.read32(qwc) == 1 && ee.read32(madr) == 0x180);
        assert((ee.read32(chcr) & 0x100) != 0 && (ee.read32(dstat) & 0x10) == 0);
        ee.write32(chcr, 0x104);
        assert(ee.read32(chcr) == 0x100 && ee.read32(qwc) == 1);
        ee.write32(cmd, 0x40000000);
        assert(ee.read32(cmd) == 0x12345678);
        for (int advance = 0; advance < 3; ++advance)
            ee.write32(cmd, 0x4000003f);
        assert(ee.read32(qwc) == 0 && ee.read32(madr) == 0x190);
        assert((ee.read32(chcr) & 0x100) == 0 && (ee.read32(dstat) & 0x10) != 0);

        ee.write32(ctrl, 0x40000000);
        for (auto command : {0x50000000u, 0x58000000u, 0x60000000u}) {
            const int quadwords = command == 0x60000000u ? 2 : 4;
            ee.write32(cmd, command);
            for (int i = 0; i < quadwords; ++i) {
                assert((ee.read32(ctrl) >> 31) == 1);
                ee.write128(fifo, _mm_set1_epi8(0x10));
            }
            assert((ee.read32(ctrl) >> 31) == 0);
        }
        ee.write128(fifo, _mm_set_epi64x(0, 0xB3010000));
        ee.write32(cmd, 0x40000000);
        assert(ee.read64(cmd) == 0x000001B3);

        ee.write32(ctrl, 0x40000000);
        ee.write32(cmd, 0x30000000);
        assert((ee.read64(cmd) >> 63) == 1);
        // Codewords 1, 011, and 00000001000, followed by invalid zero padding.
        ee.write128(fifo, _mm_set_epi64x(0, 0x10B0));
        assert(ee.read64(cmd) == 0x00010001);
        ee.write32(cmd, 0x30000000);
        assert(ee.read64(cmd) == 0x00030002);
        ee.write32(cmd, 0x30000000);
        assert(ee.read64(cmd) == 0x000B0023);
        assert((ee.read32(bp) & 0x7f) == 15);
        ee.write32(cmd, 0x30000000);
        assert(ee.read64(cmd) == 0 && (ee.read32(ctrl) & 0x4000) != 0);

        ee.write32(ctrl, 0x41000000);
        ee.write128(fifo, _mm_set_epi64x(0, 0xA0));
        ee.write32(cmd, 0x34000000);
        assert(ee.read64(cmd) == 1);
        ee.write32(cmd, 0x34000000);
        assert(ee.read64(cmd) == 17 && (ee.read32(bp) & 0x7f) == 3);
        ee.write32(ctrl, 0x42000000);
        ee.write128(fifo, _mm_set_epi64x(0, 0x80));
        ee.write32(cmd, 0x34000000);
        assert(ee.read64(cmd) == 138 && (ee.read32(bp) & 0x7f) == 1);
        ee.write32(ctrl, 0x43000000);
        ee.write128(fifo, _mm_set_epi64x(0, 0x80));
        ee.write32(cmd, 0x34000000);
        assert(ee.read64(cmd) == 0x0002008C && (ee.read32(bp) & 0x7f) == 2);

        ee.write32(ctrl, 0x40000000);
        ee.write32(cmd, 0x2C020000);
        assert((ee.read32(ctrl) >> 31) == 1);
        // Four luma and two chroma blocks with zero DC difference and end-of-block.
        ee.write128(fifo, _mm_set_epi64x(0, 0xb30100002022a594));
        constexpr std::uint32_t outputChcr = 0x1000B000;
        constexpr std::uint32_t outputMadr = 0x1000B010;
        constexpr std::uint32_t outputQwc = 0x1000B020;
        for (unsigned transfer = 0; transfer < 2; ++transfer) {
            ee.write32(outputMadr, 0x100 + transfer * 384);
            ee.write32(outputQwc, 24);
            ee.write32(outputChcr, 0x100);
            assert(ee.read32(outputQwc) == 0 && (ee.read32(outputChcr) & 0x100) == 0);
            assert((ee.read32(dstat) & 8) != 0);
        }
        assert((ee.read32(ctrl) >> 31) == 0);
        assert((ee.read32(ctrl) & 0x8000) != 0 && ee.read32(top) == 0x000001B3);
        for (std::uint32_t address = 0x100; address < 0x400; address += 2)
            assert(ee.read16(address) == 128);

        ee.write32(ctrl, 0x40000000);
        ee.write128(fifo, _mm_set_epi64x(0, 0xb30100002022a594));
        constexpr std::uint32_t dmaEnableRead = 0x1000F520;
        constexpr std::uint32_t dmaEnableWrite = 0x1000F590;
        ee.write32(dmaEnableWrite, 0x10000);
        assert(ee.read32(dmaEnableRead) == 0x10000);
        ee.write32(outputMadr, 0x80001800);
        ee.write32(outputQwc, 48);
        ee.write32(outputChcr, 0x100);
        ee.write32(cmd, 0x2C020000);
        assert(ee.read32(outputMadr) == 0x80001800 && ee.read32(outputQwc) == 48);
        assert(ee.read16(0x70001800) == 0);
        ee.write32(dmaEnableWrite, 0);
        assert(ee.read32(dmaEnableRead) == 0);
        assert(ee.read32(outputMadr) == 0x80001B00 && ee.read32(outputQwc) == 0);
        for (std::uint32_t address = 0x70001800; address < 0x70001B00; address += 2)
            assert(ee.read16(address) == 128);

        // Stream two planar 4:2:0 macroblocks through the real DMA channels.
        ee.write32(ctrl, 0x40000000);
        for (std::uint32_t i = 0; i < 384; ++i) {
            ee.write8(0x100 + i, i < 256 ? 16 : 128);
            ee.write8(0x280 + i, i < 256 ? 235 : 128);
        }
        ee.write32(madr, 0x100);
        ee.write32(qwc, 48);
        ee.write32(chcr, 0x100);
        ee.write32(outputMadr, 0x80001800);
        ee.write32(outputQwc, 128);
        ee.write32(outputChcr, 0x100);
        ee.write32(cmd, 0x70000002);
        assert(ee.read32(qwc) == 0 && ee.read32(outputQwc) == 0);
        assert((ee.read32(ctrl) >> 31) == 0);
        for (std::uint32_t offset = 0; offset < 1024; offset += 4) {
            assert(ee.read32(0x70001800 + offset) == 0x80000000u);
            assert(ee.read32(0x70001C00 + offset) == 0x80FFFFFFu);
        }

        // Limited-range BT.601 red and a high second alpha threshold.
        for (std::uint32_t i = 0; i < 384; ++i)
            ee.write8(0x100 + i, i < 256 ? 81 : i < 320 ? 90 : 240);
        ee.write32(cmd, 0x90FF0000);
        ee.write32(outputMadr, 0x80001800);
        ee.write32(outputQwc, 64);
        ee.write32(outputChcr, 0x100);
        ee.write32(cmd, 0x70000001);
        ee.write32(madr, 0x100);
        ee.write32(qwc, 24);
        ee.write32(chcr, 0x100);
        assert(ee.read32(outputQwc) == 0 && ee.read32(0x70001800) == 0x400000FEu);
    }
    Vif1 vif;
    std::vector<std::uint32_t> ram(1024);
    const auto memory = std::as_bytes(std::span(ram));
    // CALL -> CNT -> RET -> NEXT -> REF -> REFE. All payloads here are VIF NOPs.
    ram[0] = 0x50000000;
    ram[1] = 64;
    ram[4] = 0x20000000;
    ram[5] = 112;
    ram[16] = 0x10000001;
    ram[24] = 0x60000000;
    ram[28] = 0x30000001;
    ram[29] = 256;
    ram[32] = 0x00000001;
    ram[33] = 272;
    Vif1DmaChain flow(vif, 0);
    auto result = flow.pump(memory, 2);
    assert(result.status == DmaStatus::tag_budget && result.tag_address == 96);
    result = flow.pump(memory, 4);
    assert(result.status == DmaStatus::complete && result.tag_address == 128);

    Vif1DmaChain unaligned(vif, 12);
    assert(unaligned.pump(memory, 1).status == DmaStatus::invalid_tag);
    ram[0] = 0x7000FFFF;
    Vif1DmaChain oversized(vif, 0);
    assert(oversized.pump(memory, 1).status == DmaStatus::invalid_payload);
    ram[0] = 0x50000000;
    ram[1] = 0;
    Vif1DmaChain recursive(vif, 0);
    assert(recursive.pump(memory, 3).status == DmaStatus::stack_overflow);
    ram[0] = 0x70000000;
    ram[2] = 0x6C010000;
    Vif1DmaChain truncated(vif, 0, true);
    assert(truncated.pump(memory, 1).status == DmaStatus::truncated_vif_command);

    bool resumed = false;
    for (const auto& packet : packets()) {
        for (std::size_t n = 0; n + 1 < packet.instructions.size(); ++n) {
            if (!(packet.instructions[n].upper_word & 0x40000000u) ||
                (packet.instructions[n + 1].upper_word & 0x40000000u)) continue;
            const auto start = packet.destination_byte_offset / 8 + n;
            const auto command = static_cast<std::uint32_t>(0x4A000000u |
                ((packet.instructions.size() & 255u) << 16) | (packet.destination_byte_offset / 8));
            // TTE sends the MPG header and first lower word. The upper word
            // and remaining pairs follow via a second tag's REF payload.
            std::fill(ram.begin(), ram.end(), 0);
            ram[0] = 0x10000000;
            ram[2] = command;
            ram[3] = packet.instructions[0].lower_word;
            ram[5] = 256;
            ram[6] = packet.instructions[0].upper_word;
            ram[7] = packet.instructions[1].lower_word;
            std::vector<std::uint32_t> rest;
            for (std::size_t i = 1; i < packet.instructions.size(); ++i) {
                if (i > 1) rest.push_back(packet.instructions[i].lower_word);
                rest.push_back(packet.instructions[i].upper_word);
            }
            rest.push_back(0x14000000u | static_cast<std::uint32_t>(start));
            while (rest.size() % 4) rest.push_back(0);
            ram[4] = 0x30000000u | static_cast<std::uint32_t>(rest.size() / 4);
            std::copy(rest.begin(), rest.end(), ram.begin() + 64);
            ram[8] = 0x70000000;
            PS2Memory ee;
            assert(ee.initialize(ram.size() * sizeof(ram.front())));
            for (std::size_t i = 0; i < ram.size(); ++i) {
                ee.write32(static_cast<std::uint32_t>(4 * i), ram[i]);
            }
            EeVif1 link(ee);
            ee.write32(d1_tadr, 0);
            ee.write32(d1_chcr, 0x145);
            ee.write32(d_stat, (1u << 17) | (1u << 18));
            assert(link.advance(3, 0).channel.status == ChannelStatus::dma_disabled);
            ee.write32(d_ctrl, 1);
            const auto launched = link.advance(3, 0);
            assert(launched.channel.status == ChannelStatus::active && launched.channel.dma);
            assert(launched.channel.dma->status == DmaStatus::vu_running && launched.channel.dma->vif);
            assert(launched.channel.dma->tag_address == 16 && ee.read32(d1_tadr) == 32);
            assert(ee.read32(d1_chcr) == 0x145 && !link.irq_pending());
            const auto first = link.advance(3, 1);
            if (!first.vu || first.vu->status != StepStatus::advanced) continue;
            const auto second = link.advance(3, 1);
            if (!second.vu || second.vu->status != StepStatus::halted) continue;
            assert(link.advance(3, 1).channel.status == ChannelStatus::complete);
            assert(ee.read32(d1_chcr) == 0x45 && link.irq_pending());
            assert(ee.read32(d_stat) == ((1u << 31) | (1u << 18) | (1u << 17) | 2u));
            ee.write32(d_stat, 1u << 17);
            assert(!link.irq_pending() && ee.read32(d_stat) == ((1u << 18) | 2u));
            ee.write32(d_stat, 2u);
            assert(ee.read32(d_stat) == (1u << 18));
            assert(link.advance(3, 1).channel.status == ChannelStatus::idle);

            resumed = true;
            break;
        }
        if (resumed) break;
    }
    assert(resumed);
    // A DIRECT command begins in TTE and its GIF packet spans two DMA tags.
    PS2Memory direct_ee;
    assert(direct_ee.initialize(256));
    EeVif1 direct_link(direct_ee);
    constexpr std::array<std::uint32_t, 8> packet{
        0x8001u, 0x10000000u, 0xEu, 0u, // PACKED A+D, one register, EOP
        0x12345678u, 0u, 0x3Du, 0u,     // FOGCOL write
    };
    unsigned submissions = 0;
    direct_ee.setGifPacketCallback([&](const std::uint8_t* bytes, std::uint32_t size) {
        assert(size == sizeof(packet));
        assert(std::memcmp(bytes, packet.data(), size) == 0);
        ++submissions;
    });
    direct_ee.write32(0, 0x10000001u); // CNT, one inline qword
    direct_ee.write32(12, 0x50000002u); // TTE: NOP, DIRECT(2)
    for (unsigned i = 0; i < 4; ++i)
        direct_ee.write32(16 + 4 * i, packet[i]);
    direct_ee.write32(32, 0x70000001u); // END, one inline qword
    // TTE bits are global for the chain. These two words precede the END payload.
    direct_ee.write32(40, packet[4]);
    direct_ee.write32(44, packet[5]);
    direct_ee.write32(48, packet[6]);
    direct_ee.write32(52, packet[7]);
    direct_ee.write32(d_ctrl, 1);
    direct_ee.write32(d1_chcr, 0x145);
    const auto pending_direct = direct_link.advance(1, 0);
    assert(pending_direct.channel.dma && pending_direct.channel.dma->status == DmaStatus::tag_budget);
    assert(submissions == 0 && direct_link.path2_packets() == 0);
    assert(direct_link.advance(1, 0).channel.status == ChannelStatus::complete);
    assert(direct_link.advance(1, 0).channel.status == ChannelStatus::idle);
    assert(submissions == 1 && direct_link.path2_packets() == 1);

    // PAL V2-32: the REF tag carries UNPACK in its upper transfer word.
    {
        PS2Memory unpack_ee;
        assert(unpack_ee.initialize(256));
        EeVif1 unpack_link(unpack_ee);
        unpack_ee.write32(0, 0x30000002u); // REF, two external qwords
        unpack_ee.write32(4, 0x80u);
        unpack_ee.write32(8, 0x01000101u); // STCYCL: one write per cycle
        unpack_ee.write32(12, 0x6404800eu);
        for (unsigned i = 0; i < 8; ++i)
            unpack_ee.write32(0x80 + 4 * i, 0x3f800000u + i);
        unpack_ee.write32(16, 0x70000000u); // END, no payload
        unpack_ee.write32(24, 0x06008000u); // MSKPATH3 verifies command framing
        unpack_ee.write32(d_ctrl, 1);
        unpack_ee.write32(d1_chcr, 0x145);
        const auto ref = unpack_link.advance(1, 0);
        assert(ref.channel.dma && ref.channel.dma->status == DmaStatus::tag_budget);
        assert(!unpack_ee.isPath3Masked());
        assert(unpack_link.advance(1, 0).channel.status == ChannelStatus::complete);
        assert(unpack_ee.isPath3Masked());
    }

    // Tag-transfer words reach the same GIF mask as the legacy VIF handler.
    PS2Memory mask_ee;
    assert(mask_ee.initialize(256));
    mask_ee.write32(0, 0x70000000u);
    mask_ee.write32(8, 0x06008000u);
    mask_ee.write32(16, 0x70000000u);
    mask_ee.write32(24, 0x06000000u);
    EeVif1 mask_link(mask_ee);
    mask_ee.write32(d_ctrl, 1);
    mask_ee.write32(d1_tadr, 0);
    mask_ee.write32(d1_chcr, 0x145);
    assert(mask_link.advance(1, 0).channel.status == ChannelStatus::complete);
    assert(mask_ee.isPath3Masked());
    mask_ee.write32(d1_tadr, 16);
    mask_ee.write32(d1_chcr, 0x145);
    assert(mask_link.advance(1, 0).channel.status == ChannelStatus::complete);
    assert(!mask_ee.isPath3Masked());

    constexpr std::uint32_t count0 = 0x10000000;
    constexpr std::uint32_t mode0 = 0x10000010;
    mask_ee.write32(count0, 0x1234);
    assert(mask_ee.read32(count0) == 0x1234);
    mask_ee.write32(mode0, 0x82); // BUSCLK / 256, enabled
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
    mask_ee.write32(mode0, 0);
    const auto stopped_count = mask_ee.read32(count0);
    assert(stopped_count != 0x1234);
    assert(mask_ee.read32(count0) == stopped_count);
    mask_ee.write32(count0, 0xFFF0);
    mask_ee.write32(mode0, 0x282); // BUSCLK / 256, overflow notification enabled
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
    mask_ee.write32(mode0, 0);
    assert(mask_ee.read32(mode0) & 0x800);
    mask_ee.write32(mode0, 0x800);
    assert((mask_ee.read32(mode0) & 0x800) == 0);


    std::puts("DMA tag routing, guards, split original MPG, MMIO start, VU resume and completion IRQ passed.");
}

