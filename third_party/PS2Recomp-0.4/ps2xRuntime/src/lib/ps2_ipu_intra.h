#pragma once

#include "ps2_ipu_intra_tables.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <span>

namespace ps2_ipu
{
    enum class SymbolStatus { value, endOfBlock, needInput, invalid };

    struct BitWindow
    {
        uint32_t bits; // Available bits in the most significant positions.
        unsigned available;

        uint32_t prefix(unsigned length) const { return length ? bits >> (32 - length) : 0; }
    };

    struct CoefficientSymbol
    {
        SymbolStatus status = SymbolStatus::invalid;
        unsigned length = 0;
        unsigned run = 0;
        int level = 0;
    };

    inline CoefficientSymbol readDcDifference(BitWindow input, bool chroma)
    {
        const std::span<const Vlc> table = chroma ? std::span<const Vlc>(dcChroma) : std::span<const Vlc>(dcLum);
        for (const auto& code : table)
        {
            if (input.available < code.bits || input.prefix(code.bits) != code.code)
                continue;
            const auto length = static_cast<unsigned>(code.bits + code.level);
            if (input.available < length)
                return {SymbolStatus::needInput};
            const auto range = 1u << code.level;
            int value = static_cast<int>(input.prefix(length) & (range - 1));
            if (code.level && value < static_cast<int>(range / 2))
                value -= static_cast<int>(range - 1);
            return {SymbolStatus::value, length, 0, value};
        }
        return {input.available < 11 ? SymbolStatus::needInput : SymbolStatus::invalid};
    }

    inline CoefficientSymbol readIntraAc(BitWindow input, bool mpeg1, bool alternateVlc)
    {
        const bool useAlternate = !mpeg1 && alternateVlc;
        const std::span<const Vlc> table = useAlternate ? std::span<const Vlc>(ac2) : std::span<const Vlc>(ac1);
        for (size_t index = 0; index < table.size(); ++index)
        {
            const auto code = table[index];
            if (input.available < code.bits || input.prefix(code.bits) != code.code)
                continue;
            if (index == table.size() - 1)
                return {SymbolStatus::endOfBlock, code.bits};
            if (index != table.size() - 2)
            {
                if (input.available <= code.bits)
                    return {SymbolStatus::needInput};
                const unsigned length = code.bits + 1;
                return {SymbolStatus::value, length, code.run,
                        (input.prefix(length) & 1u) ? -code.level : code.level};
            }
            const unsigned runLength = code.bits + 6;
            const unsigned length = runLength + (mpeg1 ? 8 : 12);
            if (input.available < length)
                return {SymbolStatus::needInput};
            const auto run = input.prefix(runLength) & 63u;
            const auto levelWidth = mpeg1 ? 8u : 12u;
            const auto range = 1u << levelWidth;
            const auto raw = input.prefix(length) & (range - 1);
            int level = raw >= range / 2 ? static_cast<int>(raw) - static_cast<int>(range) : static_cast<int>(raw);
            if (mpeg1 && (raw == 0 || raw == 128))
            {
                if (input.available < length + 8)
                    return {SymbolStatus::needInput};
                level = static_cast<int>(input.prefix(length + 8) & 255u) + (raw ? -256 : 0);
                return {SymbolStatus::value, length + 8, run, level};
            }
            return {level ? SymbolStatus::value : SymbolStatus::invalid, length, run, level};
        }
        return {input.available < 16 ? SymbolStatus::needInput : SymbolStatus::invalid};
    }

    inline int inverseQuantizeIntraAc(int level, unsigned scale, uint8_t matrix, bool mpeg1)
    {
        const auto sign = level < 0 ? -1 : 1;
        auto magnitude = (level * sign * static_cast<int>(scale) * matrix) / 16;
        if (mpeg1)
            magnitude = std::max(1, (magnitude - 1) | 1);
        return std::clamp(sign * magnitude, -2048, 2047);
    }
    inline constexpr uint8_t zigzagScan[]{
         0,  1,  8, 16,  9,  2,  3, 10, 17, 24, 32, 25, 18, 11,  4,  5,
        12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13,  6,  7, 14, 21, 28,
        35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
        58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63,
    };
    inline constexpr uint8_t alternateScan[]{
         0,  8, 16, 24,  1,  9,  2, 10, 17, 25, 32, 40, 48, 56, 57, 49,
        41, 33, 26, 18,  3, 11,  4, 12, 19, 27, 34, 42, 50, 58, 35, 43,
        51, 59, 20, 28,  5, 13,  6, 14, 21, 29, 36, 44, 52, 60, 37, 45,
        53, 61, 22, 30,  7, 15, 23, 31, 38, 46, 54, 62, 39, 47, 55, 63,
    };
    inline constexpr uint8_t nonlinearScale[]{
         0,  1,  2,  3,  4,  5,  6,  7,  8, 10, 12, 14, 16, 18, 20, 22,
        24, 28, 32, 36, 40, 44, 48, 52, 56, 64, 72, 80, 88, 96, 104, 112,
    };

    inline void inverseDct(const std::array<int, 64>& coefficients, uint16_t* output,
                           unsigned stride)
    {
        static const auto basis = [] {
            std::array<std::array<double, 8>, 8> values{};
            for (unsigned sample = 0; sample < 8; ++sample)
                for (unsigned frequency = 0; frequency < 8; ++frequency)
                    values[sample][frequency] = frequency == 0 ? std::sqrt(0.125) :
                        0.5 * std::cos((2 * sample + 1) * frequency * std::numbers::pi / 16);
            return values;
        }();

        std::array<double, 64> horizontal{};
        for (unsigned row = 0; row < 8; ++row)
            for (unsigned x = 0; x < 8; ++x)
                for (unsigned u = 0; u < 8; ++u)
                    horizontal[row * 8 + x] += coefficients[row * 8 + u] * basis[x][u];

        for (unsigned y = 0; y < 8; ++y)
        {
            for (unsigned x = 0; x < 8; ++x)
            {
                double pixel = 0;
                for (unsigned v = 0; v < 8; ++v)
                    pixel += horizontal[v * 8 + x] * basis[y][v];
                output[y * stride + x] = static_cast<uint16_t>(std::clamp(std::lround(pixel), 0L, 255L));
            }
        }
    }

}
