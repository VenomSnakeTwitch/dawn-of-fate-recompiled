#include "runtime/ps2_memory.h"
#include "ps2_log.h"
#include "ps2_ipu_intra.h"
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <cstring>
#include <stdexcept>
#include <algorithm>
#include <string>
#include <vector>

namespace
{
    constexpr uint32_t ipuCommand = 0x10002000u;
    constexpr uint32_t ipuControl = 0x10002010u;
    constexpr uint32_t ipuBitPointer = 0x10002020u;
    constexpr uint32_t ipuTop = 0x10002030u;
    constexpr uint32_t ipuInputFifo = 0x10007010u;
    constexpr uint32_t ipuOutputChcr = 0x1000B000u;
    constexpr uint32_t ipuOutputMadr = 0x1000B010u;
    constexpr uint32_t ipuOutputQwc = 0x1000B020u;
    constexpr uint32_t ipuInputChcr = 0x1000B400u;
    constexpr uint32_t ipuInputMadr = 0x1000B410u;
    constexpr uint32_t ipuInputQwc = 0x1000B420u;
    constexpr uint32_t dmaStart = 0x100u;
    constexpr uint32_t dmacEnableRead = 0x1000F520u;
    constexpr uint32_t dmacEnableWrite = 0x1000F590u;
    constexpr uint32_t dmacSuspend = 1u << 16;
    constexpr size_t ipuFifoQuadwords = 8;
    constexpr size_t quadwordBytes = 16;

    constexpr uint32_t ipuBusy = 1u << 31;
    constexpr uint32_t ipuReset = 1u << 30;
    constexpr uint32_t ipuErrorCode = 1u << 14;
    constexpr uint32_t ipuStartCode = 1u << 15;
    constexpr uint32_t ipuMpeg1 = 1u << 23;

    struct MpegAddressCode
    {
        uint16_t code;
        uint8_t bits;
    };

    // MPEG-1/2 macroblock_address_increment, followed by escape and stuffing.
    constexpr MpegAddressCode mpegAddressCodes[]{
        {1, 1}, {3, 3}, {2, 3}, {3, 4}, {2, 4}, {3, 5}, {2, 5}, {7, 7}, {6, 7},
        {11, 8}, {10, 8}, {9, 8}, {8, 8}, {7, 8}, {6, 8},
        {23, 10}, {22, 10}, {21, 10}, {20, 10}, {19, 10}, {18, 10},
        {35, 11}, {34, 11}, {33, 11}, {32, 11}, {31, 11}, {30, 11},
        {29, 11}, {28, 11}, {27, 11}, {26, 11}, {25, 11}, {24, 11},
        {8, 11}, {15, 11},
    };

    constexpr uint32_t timer0Count = 0x10000000;
    constexpr uint32_t timer0Mode = 0x10000010;
    constexpr uint32_t timer0Compare = 0x10000020;
    constexpr uint32_t timerCounting = 1u << 7;
    constexpr uint32_t timerGate = 1u << 2;
    constexpr uint32_t timerZeroReturn = 1u << 6;
    constexpr uint32_t timerTargetInterrupt = 1u << 8;
    constexpr uint32_t timerOverflowInterrupt = 1u << 9;
    constexpr uint32_t timerTargetReached = 1u << 10;
    constexpr uint32_t timerOverflowReached = 1u << 11;

    struct MpegMacroblockCode
    {
        uint8_t prefix;
        uint8_t bits;
        uint8_t mode;
    };
    constexpr uint8_t mbIntra = 1, mbPattern = 2, mbBackward = 4;
    constexpr uint8_t mbForward = 8, mbQuant = 16, mbFrameMotion = 128;
    constexpr MpegMacroblockCode intraModes[]{{1, 1, mbIntra}, {1, 2, mbIntra | mbQuant}};
    constexpr MpegMacroblockCode predictedModes[]{
        {1, 1, mbForward | mbPattern}, {1, 2, mbPattern}, {1, 3, mbForward},
        {3, 5, mbIntra}, {2, 5, mbForward | mbPattern | mbQuant},
        {1, 5, mbPattern | mbQuant}, {1, 6, mbIntra | mbQuant},
    };
    constexpr MpegMacroblockCode bidirectionalModes[]{
        {2, 2, mbForward | mbBackward}, {3, 2, mbForward | mbBackward | mbPattern},
        {2, 3, mbBackward}, {3, 3, mbBackward | mbPattern},
        {2, 4, mbForward}, {3, 4, mbForward | mbPattern},
        {3, 5, mbIntra}, {2, 5, mbForward | mbBackward | mbPattern | mbQuant},
        {3, 6, mbForward | mbPattern | mbQuant}, {2, 6, mbBackward | mbPattern | mbQuant},
        {1, 6, mbIntra | mbQuant},
    };

    uint64_t hostBusTick()
    {
        constexpr uint64_t busHz = 147456000;
        const auto nanos = std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
        return static_cast<uint64_t>(nanos / 1000000000) * busHz +
               static_cast<uint64_t>(nanos % 1000000000) * busHz / 1000000000;
    }

    inline void inRange(uint32_t offset, size_t bytes, size_t regionSize, const char *op, uint32_t address)
    {
        if (static_cast<uint64_t>(offset) + static_cast<uint64_t>(bytes) > static_cast<uint64_t>(regionSize))
        {
            throw std::runtime_error(std::string(op) + " out-of-bounds at address: 0x" + std::to_string(address));
        }
    }

    template <typename T>
    inline T loadScalar(const uint8_t *base, uint32_t offset, size_t regionSize, const char *op, uint32_t address)
    {
        inRange(offset, sizeof(T), regionSize, op, address);
        T value{};
        std::memcpy(&value, base + offset, sizeof(T));
        return value;
    }

    template <typename T>
    inline void storeScalar(uint8_t *base, uint32_t offset, size_t regionSize, T value, const char *op, uint32_t address)
    {
        inRange(offset, sizeof(T), regionSize, op, address);
        std::memcpy(base + offset, &value, sizeof(T));
    }

    inline bool isGsPrivReg(uint32_t addr)
    {
        return addr >= PS2_GS_PRIV_REG_BASE && addr < PS2_GS_PRIV_REG_BASE + PS2_GS_PRIV_REG_SIZE;
    }

    inline uint64_t *gsRegPtr(GSRegisters &gs, uint32_t addr)
    {
        // Support both 64-bit base offsets and +4 dword aliases.
        uint32_t off = (addr - PS2_GS_PRIV_REG_BASE) & ~0x7u;
        switch (off)
        {
        case 0x0000:
            return &gs.pmode;
        case 0x0010:
            return &gs.smode1;
        case 0x0020:
            return &gs.smode2;
        case 0x0030:
            return &gs.srfsh;
        case 0x0040:
            return &gs.synch1;
        case 0x0050:
            return &gs.synch2;
        case 0x0060:
            return &gs.syncv;
        case 0x0070:
            return &gs.dispfb1;
        case 0x0080:
            return &gs.display1;
        case 0x0090:
            return &gs.dispfb2;
        case 0x00A0:
            return &gs.display2;
        case 0x00B0:
            return &gs.extbuf;
        case 0x00C0:
            return &gs.extdata;
        case 0x00D0:
            return &gs.extwrite;
        case 0x00E0:
            return &gs.bgcolor;
        case 0x1000:
            return &gs.csr;
        case 0x1010:
            return &gs.imr;
        case 0x1040:
            return &gs.busdir;
        case 0x1080:
            return &gs.siglblid;
        default:
            return nullptr;
        }
    }

}

// Helpers for GS VRAM addressing (PSMCT32 path).
static inline uint32_t gs_vram_offset(uint32_t basePage, uint32_t x, uint32_t y, uint32_t fbw)
{
    // basePage is in 2048-byte units; fbw is in blocks of 64 pixels.
    uint32_t strideBytes = fbw * 64 * 4;
    return basePage * 2048 + y * strideBytes + x * 4;
}

PS2Memory::PS2Memory()
    : m_rdram(nullptr), m_scratchpad(nullptr), iop_ram(nullptr), m_seenGifCopy(false), m_gsVRAM(nullptr)
{
    ps2SetScratchpadHostPtr(nullptr);
}

PS2Memory::~PS2Memory()
{
    if (m_rdram)
    {
        delete[] m_rdram;
        m_rdram = nullptr;
    }

    if (m_scratchpad)
    {
        ps2SetScratchpadHostPtr(nullptr);
        delete[] m_scratchpad;
        m_scratchpad = nullptr;
    }

    if (m_gsVRAM)
    {
        delete[] m_gsVRAM;
        m_gsVRAM = nullptr;
    }

    if (m_vu1Code)
    {
        delete[] m_vu1Code;
        m_vu1Code = nullptr;
    }
    if (m_vu1Data)
    {
        delete[] m_vu1Data;
        m_vu1Data = nullptr;
    }

    if (iop_ram)
    {
        delete[] iop_ram;
        iop_ram = nullptr;
    }
}

bool PS2Memory::initialize(size_t ramSize)
{
    auto cleanup = [this]()
    {
        delete[] m_rdram;
        delete[] m_scratchpad;
        delete[] iop_ram;
        delete[] m_gsVRAM;
        delete[] m_vu1Code;
        delete[] m_vu1Data;
        m_rdram = nullptr;
        m_rdramSize = 0;
        m_scratchpad = nullptr;
        ps2SetScratchpadHostPtr(nullptr);
        iop_ram = nullptr;
        m_gsVRAM = nullptr;
        m_vu1Code = nullptr;
        m_vu1Data = nullptr;
    };

    cleanup();
    m_seenGifCopy = false;
    m_dmaStartCount.store(0, std::memory_order_relaxed);
    m_gifCopyCount.store(0, std::memory_order_relaxed);
    m_gsWriteCount.store(0, std::memory_order_relaxed);
    m_timer0BusTick = hostBusTick();
    m_timer0Count = 0;
    m_timer0Mode = 0;
    m_timer0Compare = 0;
    m_vifWriteCount.store(0, std::memory_order_relaxed);
    m_codeRegions.clear();
    m_path3Masked = false;
    m_path3MaskedFifo.clear();
    m_vif1PendingPath2ImageQwc = 0u;
    m_vif1PendingPath2DirectHl = false;

    try
    {
        // Allocate main RAM
        m_rdram = new uint8_t[ramSize];
        m_rdramSize = ramSize;
        std::memset(m_rdram, 0, ramSize);

        // Allocate scratchpad
        m_scratchpad = new uint8_t[PS2_SCRATCHPAD_SIZE];
        std::memset(m_scratchpad, 0, PS2_SCRATCHPAD_SIZE);
        ps2SetScratchpadHostPtr(m_scratchpad);

        // Initialize EE TLB entries (R5900 has 48 entries).
        m_tlbEntries.assign(48, TLBEntry{0, 0, 0, false});

        // Allocate IOP RAM
        iop_ram = new uint8_t[2 * 1024 * 1024]; // 2MB

        // Initialize IOP RAM with zeros
        std::memset(iop_ram, 0, 2 * 1024 * 1024);

        // Initialize I/O registers
        m_ioRegisters.clear();
        m_ipuInput.clear();
        m_ipuBitOffset = 0;
        m_ipuPending.reset();
        m_ipuIntraMatrix.fill(0);
        m_ipuNonIntraMatrix.fill(0);
        m_ipuVqTable.fill(0);
        m_ipuDcPred.fill(128);
        m_ipuBlock = m_ipuScanPosition = 0;
        m_ipuOutputOffset = 0;
        m_ipuThreshold[0] = m_ipuThreshold[1] = 0;

        // Initialize GS registers
        memset(&gs_regs, 0, sizeof(gs_regs));
        setGsVblankField(false);
        gs_regs.dispfb1 = (0ULL << 0) | (10ULL << 9) | (0ULL << 15) | (0ULL << 32) | (0ULL << 43);
        gs_regs.display1 = (0ULL << 0) | (0ULL << 12) | (0ULL << 23) | (0ULL << 27) | (639ULL << 32) | (447ULL << 44);
        gs_regs.dispfb2 = gs_regs.dispfb1;
        gs_regs.display2 = gs_regs.display1;

        // Allocate GS VRAM (4MB)
        m_gsVRAM = new uint8_t[PS2_GS_VRAM_SIZE];
        std::memset(m_gsVRAM, 0, PS2_GS_VRAM_SIZE);

        m_vu1Code = new uint8_t[PS2_VU1_CODE_SIZE];
        m_vu1Data = new uint8_t[PS2_VU1_DATA_SIZE];
        std::memset(m_vu1Code, 0, PS2_VU1_CODE_SIZE);
        std::memset(m_vu1Data, 0, PS2_VU1_DATA_SIZE);

        // Initialize VIF registers
        memset(&vif0_regs, 0, sizeof(vif0_regs));
        memset(&vif1_regs, 0, sizeof(vif1_regs));

        // Initialize DMA registers
        memset(dma_regs, 0, sizeof(dma_regs));

        return true;
    }
    catch (const std::exception &e)
    {
        std::cerr << "Error initializing PS2 memory: " << e.what() << std::endl;
        cleanup();
        return false;
    }
}

bool PS2Memory::isScratchpad(uint32_t address) const
{
    return ps2IsScratchpadAddress(address);
}

uint32_t PS2Memory::translateAddress(uint32_t virtualAddress)
{
    if (isScratchpad(virtualAddress))
    {
        return ps2ScratchpadOffset(virtualAddress);
    }

    // EE uncached aliases of main RAM (per PS2 memory map):
    //   0x20000000-0x3FFFFFFF -> 32MB mirror of RDRAM
    // This includes the accelerated window rooted at 0x30100000.
    if (virtualAddress >= 0x20000000u && virtualAddress < 0x40000000u)
    {
        return virtualAddress & PS2_RAM_MASK;
    }

    // KSEG0/KSEG1 direct-mapped window.
    if (virtualAddress >= 0x80000000 && virtualAddress < 0xC0000000)
    {
        return virtualAddress & 0x1FFFFFFF;
    }

    // In this runtime, low segments are treated as physical-style addresses already.
    if (virtualAddress < 0x80000000)
    {
        return virtualAddress;
    }

    // KSEG2/KSEG3 are TLB mapped.
    if (virtualAddress >= 0xC0000000)
    {
        for (const auto &entry : m_tlbEntries)
        {
            if (entry.valid)
            {
                // PageMask uses bits [24:13]. Build an address-level mask (plus 4KB base page bits).
                const uint32_t mask = entry.mask & 0x01FFE000u;
                const uint32_t compareMask = ~(mask | 0xFFFu);
                if ((virtualAddress & compareMask) == (entry.vpn & compareMask))
                {
                    // TLB hit
                    const uint32_t pageOffsetMask = mask | 0xFFFu;
                    const uint32_t physBase = entry.pfn << 12;
                    return physBase | (virtualAddress & pageOffsetMask);
                }
            }
        }
        throw std::runtime_error("TLB miss for address: 0x" + std::to_string(virtualAddress));
    }

    return virtualAddress;
}

bool PS2Memory::tlbRead(uint32_t index, uint32_t &vpn, uint32_t &pfn, uint32_t &mask, bool &valid) const
{
    if (index >= m_tlbEntries.size())
    {
        return false;
    }

    const TLBEntry &entry = m_tlbEntries[index];
    vpn = entry.vpn;
    pfn = entry.pfn;
    mask = entry.mask;
    valid = entry.valid;
    return true;
}

bool PS2Memory::tlbWrite(uint32_t index, uint32_t vpn, uint32_t pfn, uint32_t mask, bool valid)
{
    if (index >= m_tlbEntries.size())
    {
        return false;
    }

    TLBEntry &entry = m_tlbEntries[index];
    entry.vpn = vpn & 0xFFFFF000u;
    entry.pfn = pfn & 0x000FFFFFu;
    entry.mask = mask & 0x01FFE000u;
    entry.valid = valid;
    return true;
}

int32_t PS2Memory::tlbProbe(uint32_t vpn) const
{
    const uint32_t normalizedVpn = vpn & 0xFFFFF000u;
    for (uint32_t i = 0; i < static_cast<uint32_t>(m_tlbEntries.size()); ++i)
    {
        const TLBEntry &entry = m_tlbEntries[i];
        if (!entry.valid)
        {
            continue;
        }

        const uint32_t mask = entry.mask & 0x01FFE000u;
        const uint32_t compareMask = ~(mask | 0xFFFu);
        if ((normalizedVpn & compareMask) == (entry.vpn & compareMask))
        {
            return static_cast<int32_t>(i);
        }
    }

    return -1;
}

uint8_t PS2Memory::read8(uint32_t address)
{
    const bool scratch = isScratchpad(address);
    uint32_t physAddr = translateAddress(address);

    if (scratch)
    {
        return m_scratchpad[physAddr];
    }
    if (physAddr < PS2_RAM_SIZE)
    {
        return m_rdram[physAddr];
    }
    else if (physAddr >= PS2_IO_BASE && physAddr < PS2_IO_BASE + PS2_IO_SIZE)
    {
        uint32_t regAddr = physAddr & ~0x3;
        uint32_t value = readIORegister(regAddr);
        uint32_t shift = (physAddr & 3) * 8;
        return static_cast<uint8_t>((value >> shift) & 0xFF);
    }

    return 0;
}

uint16_t PS2Memory::read16(uint32_t address)
{
    if (address & 1)
    {
        throw std::runtime_error("Unaligned 16-bit read at address: 0x" + std::to_string(address));
    }

    const bool scratch = isScratchpad(address);
    uint32_t physAddr = translateAddress(address);

    if (scratch)
    {
        return loadScalar<uint16_t>(m_scratchpad, physAddr, PS2_SCRATCHPAD_SIZE, "read16 scratchpad", address);
    }
    if (physAddr < PS2_RAM_SIZE)
    {
        return loadScalar<uint16_t>(m_rdram, physAddr, PS2_RAM_SIZE, "read16 rdram", address);
    }
    else if (physAddr >= PS2_IO_BASE && physAddr < PS2_IO_BASE + PS2_IO_SIZE)
    {
        uint32_t regAddr = physAddr & ~0x3;
        uint32_t value = readIORegister(regAddr);
        uint32_t shift = (physAddr & 2) * 8;
        return static_cast<uint16_t>((value >> shift) & 0xFFFF);
    }

    return 0;
}

uint32_t PS2Memory::read32(uint32_t address)
{
    if (address & 3)
    {
        throw std::runtime_error("Unaligned 32-bit read at address: 0x" + std::to_string(address));
    }

    if (isGsPrivReg(address))
    {
        uint64_t *reg = gsRegPtr(gs_regs, address);
        if (!reg)
            return 0;
        uint32_t off = address & 7;
        const uint64_t val = reg == &gs_regs.csr ? readGsCsr() : *reg;
        return (uint32_t)(val >> (off * 8));
    }

    const bool scratch = isScratchpad(address);
    uint32_t physAddr = translateAddress(address);

    if (scratch)
    {
        return loadScalar<uint32_t>(m_scratchpad, physAddr, PS2_SCRATCHPAD_SIZE, "read32 scratchpad", address);
    }
    if (physAddr < PS2_RAM_SIZE)
    {
        return loadScalar<uint32_t>(m_rdram, physAddr, PS2_RAM_SIZE, "read32 rdram", address);
    }
    else if (physAddr >= PS2_IO_BASE && physAddr < PS2_IO_BASE + PS2_IO_SIZE)
    {
        return readIORegister(physAddr);
    }

    return 0;
}

uint64_t PS2Memory::readGsCsr() const
{
    constexpr uint64_t field = 1u << 13;
    const bool interlaced = (gs_regs.smode2 & 1u) != 0;
    const bool odd = !interlaced || m_gsOddField.load(std::memory_order_relaxed);
    return (gs_regs.csr & ~field) | (odd ? field : 0u);
}

uint64_t PS2Memory::read64(uint32_t address)
{
    if (address & 7)
    {
        throw std::runtime_error("Unaligned 64-bit read at address: 0x" + std::to_string(address));
    }

    if (isGsPrivReg(address))
    {
        uint64_t *reg = gsRegPtr(gs_regs, address);
        if (reg == &gs_regs.csr)
            return readGsCsr();
        return reg ? *reg : 0;
    }

    const bool scratch = isScratchpad(address);
    uint32_t physAddr = translateAddress(address);

    if (scratch)
    {
        return loadScalar<uint64_t>(m_scratchpad, physAddr, PS2_SCRATCHPAD_SIZE, "read64 scratchpad", address);
    }
    if (physAddr < PS2_RAM_SIZE)
    {
        return loadScalar<uint64_t>(m_rdram, physAddr, PS2_RAM_SIZE, "read64 rdram", address);
    }

    if (physAddr == ipuCommand)
        return readIORegister(ipuCommand) | ((m_ipuPending && ((*m_ipuPending >> 28) == 4 || (*m_ipuPending >> 28) == 3)) ? uint64_t{1} << 63 : 0);

    // 64-bit IO read: compose from the two adjacent 32-bit IO register slots
    // to avoid any side-effects from read32 handlers.
    if (address >= PS2_IO_BASE && address < (PS2_IO_BASE + PS2_IO_SIZE))
    {
        uint32_t lo = m_ioRegisters.count(address) ? m_ioRegisters[address] : 0u;
        uint32_t hi = m_ioRegisters.count(address + 4) ? m_ioRegisters[address + 4] : 0u;
        return static_cast<uint64_t>(lo) | (static_cast<uint64_t>(hi) << 32);
    }
    return (uint64_t)read32(address) | ((uint64_t)read32(address + 4) << 32);
}

__m128i PS2Memory::read128(uint32_t address)
{
    if (address & 15)
    {
        throw std::runtime_error("Unaligned 128-bit read at address: 0x" + std::to_string(address));
    }

    const bool scratch = isScratchpad(address);
    uint32_t physAddr = translateAddress(address);

    if (scratch)
    {
        inRange(physAddr, sizeof(__m128i), PS2_SCRATCHPAD_SIZE, "read128 scratchpad", address);
        return _mm_loadu_si128(reinterpret_cast<__m128i *>(&m_scratchpad[physAddr]));
    }
    if (physAddr < PS2_RAM_SIZE)
    {
        inRange(physAddr, sizeof(__m128i), PS2_RAM_SIZE, "read128 rdram", address);
        return _mm_loadu_si128(reinterpret_cast<__m128i *>(&m_rdram[physAddr]));
    }

    // 128-bit reads are primarily for quad-word loads in the EE, which are only valid for RAM areas
    // Return zeroes for unsupported areas
    return _mm_setzero_si128();
}

void PS2Memory::write8(uint32_t address, uint8_t value)
{
    const bool scratch = isScratchpad(address);
    uint32_t physAddr = translateAddress(address);

    if (scratch)
    {
        m_scratchpad[physAddr] = value;
    }
    else if (physAddr < PS2_RAM_SIZE)
    {
        m_rdram[physAddr] = value;
    }
    else if (physAddr >= PS2_IO_BASE && physAddr < PS2_IO_BASE + PS2_IO_SIZE)
    {
        if (physAddr == 0x1000F180u)
        {
            static const bool traceSerial = std::getenv("DAWN_TRACE_SERIAL") != nullptr;
            if (traceSerial)
                std::cerr.put(static_cast<char>(value));
        }
        // IO registers - handle byte writes by modifying the appropriate byte in the word
        uint32_t regAddr = physAddr & ~0x3;
        uint32_t shift = (physAddr & 3) * 8;
        uint32_t mask = ~(0xFF << shift);
        uint32_t newValue = (m_ioRegisters[regAddr] & mask) | ((uint32_t)value << shift);
        writeIORegister(regAddr, newValue);
    }
}

void PS2Memory::write16(uint32_t address, uint16_t value)
{
    if (address & 1)
    {
        throw std::runtime_error("Unaligned 16-bit write at address: 0x" + std::to_string(address));
    }

    const bool scratch = isScratchpad(address);
    uint32_t physAddr = translateAddress(address);

    if (scratch)
    {
        storeScalar<uint16_t>(m_scratchpad, physAddr, PS2_SCRATCHPAD_SIZE, value, "write16 scratchpad", address);
    }
    else if (physAddr < PS2_RAM_SIZE)
    {
        storeScalar<uint16_t>(m_rdram, physAddr, PS2_RAM_SIZE, value, "write16 rdram", address);
    }
    else if (physAddr >= PS2_IO_BASE && physAddr < PS2_IO_BASE + PS2_IO_SIZE)
    {
        uint32_t regAddr = physAddr & ~0x3;
        uint32_t shift = (physAddr & 2) * 8;
        uint32_t mask = ~(0xFFFF << shift);
        uint32_t newValue = (m_ioRegisters[regAddr] & mask) | ((uint32_t)value << shift);
        writeIORegister(regAddr, newValue);
    }
}

void PS2Memory::write32(uint32_t address, uint32_t value)
{
    if (address & 3)
    {
        throw std::runtime_error("Unaligned 32-bit write at address: 0x" + std::to_string(address));
    }

    if (isGsPrivReg(address))
    {
        uint64_t *reg = gsRegPtr(gs_regs, address);
        if (reg)
        {
            uint32_t off = address & 7;
            const uint32_t regOff = (address - PS2_GS_PRIV_REG_BASE) & ~0x7u;
            if (regOff == 0x1000u && off == 0u)
            {
                // CSR low dword: bits 0..1 are write-one-to-clear status bits.
                constexpr uint32_t kW1cMask = 0x3u;
                uint64_t current = *reg;
                uint32_t oldLow = static_cast<uint32_t>(current & 0xFFFFFFFFull);
                uint32_t mergedLow = (oldLow & kW1cMask) | (value & ~kW1cMask);
                current = (current & 0xFFFFFFFF00000000ull) | static_cast<uint64_t>(mergedLow);
                current &= ~static_cast<uint64_t>(value & kW1cMask);
                *reg = current;
            }
            else
            {
                uint64_t mask = 0xFFFFFFFFULL << (off * 8);
                uint64_t newVal = (*reg & ~mask) | ((uint64_t)value << (off * 8));
                *reg = newVal;
            }
            m_gsWriteCount.fetch_add(1, std::memory_order_relaxed);
        }
        return;
    }

    const bool scratch = isScratchpad(address);
    uint32_t physAddr = translateAddress(address);

    if (scratch)
    {
        storeScalar<uint32_t>(m_scratchpad, physAddr, PS2_SCRATCHPAD_SIZE, value, "write32 scratchpad", address);
    }
    else if (physAddr < PS2_RAM_SIZE)
    {
        // Check if this might be code modification
        markModified(address, 4);

        storeScalar<uint32_t>(m_rdram, physAddr, PS2_RAM_SIZE, value, "write32 rdram", address);
    }
    else if (physAddr >= PS2_IO_BASE && physAddr < PS2_IO_BASE + PS2_IO_SIZE)
    {
        writeIORegister(physAddr, value);
    }
}

void PS2Memory::write64(uint32_t address, uint64_t value)
{
    if (address & 7)
    {
        throw std::runtime_error("Unaligned 64-bit write at address: 0x" + std::to_string(address));
    }

    if (isGsPrivReg(address))
    {
        uint64_t *reg = gsRegPtr(gs_regs, address);
        if (reg)
        {
            const uint32_t regOff = (address - PS2_GS_PRIV_REG_BASE) & ~0x7u;
            if (regOff == 0x1000u)
            {
                // CSR: bits 0..1 are write-one-to-clear status bits.
                constexpr uint64_t kW1cMask = 0x3ull;
                uint64_t next = (*reg & kW1cMask) | (value & ~kW1cMask);
                next &= ~(value & kW1cMask);
                *reg = next;
            }
            else
            {
                *reg = value;
            }
            m_gsWriteCount.fetch_add(1, std::memory_order_relaxed);
        }
        return;
    }

    const bool scratch = isScratchpad(address);
    uint32_t physAddr = translateAddress(address);

    if (scratch)
    {
        storeScalar<uint64_t>(m_scratchpad, physAddr, PS2_SCRATCHPAD_SIZE, value, "write64 scratchpad", address);
    }
    else if (physAddr < PS2_RAM_SIZE)
    {
        markModified(address, 8);
        storeScalar<uint64_t>(m_rdram, physAddr, PS2_RAM_SIZE, value, "write64 rdram", address);
    }
    else
    {
        write32(address, (uint32_t)value);
        write32(address + 4, (uint32_t)(value >> 32));
    }
}

void PS2Memory::write128(uint32_t address, __m128i value)
{
    if (address & 15)
    {
        throw std::runtime_error("Unaligned 128-bit write at address: 0x" + std::to_string(address));
    }

    const bool scratch = isScratchpad(address);
    uint32_t physAddr = translateAddress(address);

    if (scratch)
    {
        inRange(physAddr, sizeof(__m128i), PS2_SCRATCHPAD_SIZE, "write128 scratchpad", address);
        _mm_storeu_si128(reinterpret_cast<__m128i *>(&m_scratchpad[physAddr]), value);
    }
    else if (physAddr < PS2_RAM_SIZE)
    {
        markModified(address, 16);
        inRange(physAddr, sizeof(__m128i), PS2_RAM_SIZE, "write128 rdram", address);
        _mm_storeu_si128(reinterpret_cast<__m128i *>(&m_rdram[physAddr]), value);
    }
    else if (physAddr == ipuInputFifo)
    {
        if (m_ipuInput.size() < ipuFifoQuadwords * quadwordBytes)
        {
            uint8_t bytes[16];
            _mm_storeu_si128(reinterpret_cast<__m128i*>(bytes), value);
            m_ipuInput.insert(m_ipuInput.end(), bytes, bytes + 16);
            serviceIpuCommand();
        }
    }
    else
    {
        // Non-RAM 128-bit stores are modeled as two 64-bit stores.
        uint64_t lo = _mm_extract_epi64(value, 0);
        uint64_t hi = _mm_extract_epi64(value, 1);

        write64(address, lo);
        write64(address + 8, hi);
    }
}

void PS2Memory::updateTimer0(uint64_t busTick)
{
    const auto source = m_timer0Mode & 3u;
    if (!(m_timer0Mode & timerCounting) || (m_timer0Mode & timerGate) || source == 3)
        return;

    constexpr uint32_t dividers[]{1, 16, 256};
    const uint32_t divider = dividers[source];
    const uint64_t ticks = (busTick - m_timer0BusTick) / divider;
    if (!ticks)
        return;
    m_timer0BusTick += ticks * divider;

    const uint64_t oldCount = m_timer0Count;
    uint64_t next = oldCount + ticks;
    bool overflow = next >= 0x10000u;
    const auto distance = (m_timer0Compare + 0x10000u - m_timer0Count) & 0xFFFFu;
    if (ticks >= (distance ? distance : 0x10000u) && (m_timer0Mode & timerTargetInterrupt))
    {
        m_timer0Mode |= timerTargetReached;
        if ((m_timer0Mode & timerZeroReturn) && m_timer0Compare)
        {
            next = (ticks - (distance ? distance : 0x10000u)) % m_timer0Compare;
            overflow = oldCount >= m_timer0Compare;
        }
    }
    if (overflow && (m_timer0Mode & timerOverflowInterrupt))
        m_timer0Mode |= timerOverflowReached;
    m_timer0Count = static_cast<uint32_t>(next) & 0xFFFFu;
}

void PS2Memory::refillIpuInputFromDma()
{
    if (m_ioRegisters[dmacEnableRead] & dmacSuspend)
        return;

    auto& chcr = m_ioRegisters[ipuInputChcr];
    if ((chcr & dmaStart) == 0 || (chcr & 0xCu) != 0)
        return; // TODO: IPU input source chains and interleave mode.

    auto& madr = m_ioRegisters[ipuInputMadr];
    auto& qwc = m_ioRegisters[ipuInputQwc];
    const auto physical = madr & PS2_RAM_MASK;
    const auto freeQuadwords = ipuFifoQuadwords - m_ipuInput.size() / quadwordBytes;
    const auto available = std::min<size_t>(qwc, freeQuadwords);
    const auto bytes = available * quadwordBytes;
    if ((madr & ~PS2_RAM_MASK) != 0 || (madr & (quadwordBytes - 1)) != 0 ||
        physical > m_rdramSize || bytes > m_rdramSize - physical || !m_rdram)
        return;

    m_ipuInput.insert(m_ipuInput.end(), m_rdram + physical, m_rdram + physical + bytes);
    madr += static_cast<uint32_t>(bytes);
    qwc -= static_cast<uint32_t>(available);
    if (qwc == 0)
    {
        chcr &= ~dmaStart;
        raiseDStatChannel(4);
    }
}

uint32_t PS2Memory::peekIpuBits(uint32_t offset, uint32_t count) const
{
    uint32_t data = 0;
    for (uint32_t bit = offset; bit < offset + count; ++bit)
        data = (data << 1) | ((m_ipuInput[bit / 8] >> (7 - bit % 8)) & 1u);
    return data;
}

void PS2Memory::releaseIpuInputQuadwords()
{
    while (m_ipuBitOffset >= 128 && m_ipuInput.size() >= quadwordBytes)
    {
        m_ipuInput.erase(m_ipuInput.begin(), m_ipuInput.begin() + quadwordBytes);
        m_ipuBitOffset -= 128;
    }
    refillIpuInputFromDma();
}

void PS2Memory::transferIpuOutputToDma(const uint8_t* source, size_t size)
{
    if (m_ioRegisters[dmacEnableRead] & dmacSuspend)
        return;

    auto& chcr = m_ioRegisters[ipuOutputChcr];
    auto& madr = m_ioRegisters[ipuOutputMadr];
    auto& qwc = m_ioRegisters[ipuOutputQwc];
    if ((chcr & dmaStart) == 0 || (chcr & 0xCu) != 0)
        return; // TODO: IPU output modes beyond normal DMA.

    const auto remaining = (size - m_ipuOutputOffset) / quadwordBytes;
    const auto blocks = std::min<size_t>(qwc, remaining);
    const auto bytes = blocks * quadwordBytes;
    const bool scratchpad = (madr & 0x80000000u) != 0;
    const auto offset = madr & 0x7FFFFFFFu;
    auto* const destination = scratchpad ? m_scratchpad : m_rdram;
    const size_t capacity = scratchpad ? PS2_SCRATCHPAD_SIZE : m_rdramSize;
    if ((offset & (quadwordBytes - 1)) || offset > capacity ||
        bytes > capacity - offset || !destination)
        return;

    if (bytes)
    {
        if (!scratchpad)
            markModified(offset, static_cast<uint32_t>(bytes));
        std::memcpy(destination + offset,
                    source + m_ipuOutputOffset, bytes);
        madr += static_cast<uint32_t>(bytes);
        qwc -= static_cast<uint32_t>(blocks);
        m_ipuOutputOffset += bytes;
    }
    if (qwc == 0)
    {
        chcr &= ~dmaStart;
        raiseDStatChannel(3);
    }
    static const bool traceIpu = std::getenv("DAWN_TRACE_IPU") != nullptr;
    if (bytes && traceIpu)
    {
        static std::atomic<unsigned> samples{0};
        if (samples.fetch_add(1, std::memory_order_relaxed) < 16)
            std::cerr << "[ipu:output] bytes=" << bytes << " macroblock_bytes=" << m_ipuOutputOffset
                      << " remaining_qwc=" << qwc << std::endl;
    }
}

void PS2Memory::serviceIpuIntraBlock(uint32_t command)
{
    using namespace ps2_ipu;
    auto& control = m_ioRegisters[ipuControl];
    const bool mpeg1 = (control & ipuMpeg1) != 0;
    const unsigned precision = std::min(2u, (control >> 16) & 3u);
    const auto scaleCode = (command >> 16) & 31u;
    const unsigned scale = (control & (1u << 22)) ? nonlinearScale[scaleCode] : scaleCode * 2;
    const auto& scan = (control & (1u << 20)) ? alternateScan : zigzagScan;

    while (m_ipuBlock < 6)
    {
        releaseIpuInputQuadwords();
        const auto size = m_ipuInput.size() * 8;
        if (m_ipuBitOffset >= size)
            return;
        const auto available = static_cast<unsigned>(std::min<size_t>(32, size - m_ipuBitOffset));
        const BitWindow bits{peekIpuBits(m_ipuBitOffset, available) << (32 - available), available};
        const auto symbol = m_ipuScanPosition == 0 ? readDcDifference(bits, m_ipuBlock >= 4) :
            readIntraAc(bits, mpeg1, (control & (1u << 21)) != 0);
        if (symbol.status == SymbolStatus::needInput)
            return;
        if (symbol.status == SymbolStatus::invalid ||
            (m_ipuScanPosition && symbol.status == SymbolStatus::value &&
             m_ipuScanPosition + symbol.run >= 64))
        {
            static const bool traceIpu = std::getenv("DAWN_TRACE_IPU") != nullptr;
            if (traceIpu)
            {
                static std::atomic<unsigned> samples{0};
                if (samples.fetch_add(1, std::memory_order_relaxed) < 16)
                    std::cerr << "[ipu:bdec-error] block=" << m_ipuBlock << " scan=" << m_ipuScanPosition
                              << " bits=0x" << std::hex << bits.bits << std::dec
                              << " available=" << bits.available << std::endl;
            }
            control |= ipuErrorCode;
            m_ipuPending.reset();
            return;
        }

        m_ipuBitOffset += symbol.length;
        if (m_ipuScanPosition == 0)
        {
            const unsigned component = m_ipuBlock < 4 ? 0 : m_ipuBlock - 3;
            auto& predictor = m_ipuDcPred[component];
            predictor = std::clamp(predictor + symbol.level, -2048, 2047);
            m_ipuCoefficients.fill(0);
            m_ipuCoefficients[0] = predictor * static_cast<int>(1u << (3 - precision));
            m_ipuScanPosition = 1;
            continue;
        }
        if (symbol.status == SymbolStatus::value)
        {
            m_ipuScanPosition += symbol.run;
            m_ipuCoefficients[scan[m_ipuScanPosition]] =
                inverseQuantizeIntraAc(symbol.level, scale, m_ipuIntraMatrix[m_ipuScanPosition], mpeg1);
            ++m_ipuScanPosition;
            continue;
        }
        if (!mpeg1)
        {
            int parity = 0;
            for (const int coefficient : m_ipuCoefficients)
                parity ^= coefficient & 1;
            m_ipuCoefficients[63] ^= (parity ^ 1);
        }

        const bool interlaced = (command & (1u << 25)) != 0;
        const unsigned lumaStride = interlaced ? 32 : 16;
        const unsigned offset = m_ipuBlock < 4 ?
            (m_ipuBlock % 2) * 8 + (m_ipuBlock / 2) * (interlaced ? 16 : 128) :
            256 + (m_ipuBlock - 4) * 64;
        inverseDct(m_ipuCoefficients, m_ipuMacroblock.data() + offset,
                   m_ipuBlock < 4 ? lumaStride : 8);
        ++m_ipuBlock;
        m_ipuScanPosition = 0;
    }

    if ((control & (0x3Fu << 8)) != (0x3Fu << 8))
    {
        static const bool traceIpu = std::getenv("DAWN_TRACE_IPU") != nullptr;
        if (traceIpu)
        {
            static std::atomic<unsigned> samples{0};
            if (samples.fetch_add(1, std::memory_order_relaxed) < 16)
                std::cerr << "[ipu:bdec] six blocks decoded, bit=0x" << std::hex
                          << m_ipuBitOffset << std::dec << std::endl;
        }
    }
    control = (control & ~(0x3Fu << 8)) | (0x3Fu << 8);
    transferIpuOutputToDma(reinterpret_cast<const uint8_t*>(m_ipuMacroblock.data()),
                           sizeof(m_ipuMacroblock));
    if (m_ipuOutputOffset != sizeof(m_ipuMacroblock))
        return;

    releaseIpuInputQuadwords();
    if (m_ipuBitOffset + 8 > m_ipuInput.size() * 8)
        return;

    if (peekIpuBits(m_ipuBitOffset, 8) == 0)
    {
        m_ipuBitOffset = (m_ipuBitOffset + 7) & ~7u;
        while (true)
        {
            releaseIpuInputQuadwords();
            if (m_ipuBitOffset + 24 > m_ipuInput.size() * 8)
                return;
            const auto prefix = peekIpuBits(m_ipuBitOffset, 24);
            if (prefix)
            {
                control |= prefix == 1 ? ipuStartCode : ipuErrorCode;
                break;
            }
            m_ipuBitOffset += 8;
        }
    }

    if (m_ipuBitOffset + 32 > m_ipuInput.size() * 8)
        return;
    m_ioRegisters[ipuTop] = peekIpuBits(m_ipuBitOffset, 32);
    m_ipuPending.reset();
}

void PS2Memory::serviceIpuCsc()
{
    while (m_ipuCscRemaining)
    {
        if (m_ipuCscInputSize < m_ipuCscInput.size())
        {
            releaseIpuInputQuadwords();
            const auto availableBits = m_ipuInput.size() * 8;
            if (m_ipuBitOffset + 8 > availableBits)
                return;
            const auto bytes = std::min(m_ipuCscInput.size() - m_ipuCscInputSize,
                                        (availableBits - m_ipuBitOffset) / 8);
            for (size_t byte = 0; byte < bytes; ++byte)
            {
                m_ipuCscInput[m_ipuCscInputSize++] =
                    static_cast<uint8_t>(peekIpuBits(m_ipuBitOffset, 8));
                m_ipuBitOffset += 8;
            }
            if (m_ipuCscInputSize < m_ipuCscInput.size())
                continue;

            static const bool traceCscInput = std::getenv("DAWN_TRACE_IPU") != nullptr;
            const auto totalBlocks = *m_ipuPending & 0x7ffu;
            const auto block = totalBlocks - m_ipuCscRemaining;
            if (traceCscInput && (block == 0 || block == totalBlocks / 2 || m_ipuCscRemaining == 1))
            {
                const auto nonzero = [](auto begin, auto end) {
                    return std::count_if(begin, end, [](uint8_t sample) { return sample != 0; });
                };
                const auto y = m_ipuCscInput.begin();
                const auto cb = y + 256;
                const auto cr = cb + 64;
                std::cerr << "[ipu:csc-input] block=" << block << '/' << totalBlocks
                          << " nonzero_y=" << nonzero(y, cb)
                          << " nonzero_cb=" << nonzero(cb, cr)
                          << " nonzero_cr=" << nonzero(cr, m_ipuCscInput.end()) << '\n';
            }

            for (unsigned y = 0; y < 16; ++y)
            {
                for (unsigned x = 0; x < 16; ++x)
                {
                    const unsigned pixel = y * 16 + x;
                    const unsigned uv = y / 2 * 8 + x / 2;
                    const int luminance = (149 * std::max(0, int(m_ipuCscInput[pixel]) - 16)) >> 6;
                    const int cb = int(m_ipuCscInput[256 + uv]) - 128;
                    const int cr = int(m_ipuCscInput[320 + uv]) - 128;
                    const auto saturate = [](int channel) {
                        return static_cast<uint8_t>(std::clamp((channel + 1) >> 1, 0, 255));
                    };
                    auto* rgba = m_ipuRgbOutput.data() + pixel * 4;
                    rgba[0] = saturate(luminance + ((204 * cr) >> 6));
                    rgba[1] = saturate(luminance + ((-104 * cr) >> 6) + ((-50 * cb) >> 6));
                    rgba[2] = saturate(luminance + ((258 * cb) >> 6));
                    const auto maxChannel = std::max({rgba[0], rgba[1], rgba[2]});
                    rgba[3] = maxChannel < m_ipuThreshold[1] ? 0x40 : 0x80;
                    if (maxChannel < m_ipuThreshold[0])
                        std::fill_n(rgba, 4, 0);
                }
            }
        }

        transferIpuOutputToDma(m_ipuRgbOutput.data(), m_ipuRgbOutput.size());
        if (m_ipuOutputOffset < m_ipuRgbOutput.size())
            return;

        --m_ipuCscRemaining;
        m_ipuCscInputSize = m_ipuOutputOffset = 0;
    }
    if (std::getenv("DAWN_TRACE_IPU"))
    {
        std::cerr << "[ipu:csc-complete] d_stat=0x" << std::hex << m_ioRegisters[0x1000E010u]
                  << std::dec << " input_qwc=" << m_ioRegisters[ipuInputQwc]
                  << " output_qwc=" << m_ioRegisters[ipuOutputQwc] << '\n';
    }
    m_ipuPending.reset();
}

void PS2Memory::serviceIpuCommand()
{
    if (!m_ipuPending)
        return;

    releaseIpuInputQuadwords();
    const auto command = *m_ipuPending;
    const auto opcode = command >> 28;
    if (opcode == 2)
    {
        serviceIpuIntraBlock(command);
        return;
    }
    if (opcode == 7)
    {
        serviceIpuCsc();
        return;
    }
    if (opcode == 5 || opcode == 6)
    {
        const auto matrix = (command & (1u << 27)) ? m_ipuNonIntraMatrix.data() : m_ipuIntraMatrix.data();
        const auto table = opcode == 5 ? matrix : m_ipuVqTable.data();
        const auto length = opcode == 5 ? m_ipuIntraMatrix.size() : m_ipuVqTable.size();
        if (m_ipuBitOffset + length * 8 > m_ipuInput.size() * 8)
            return;

        for (size_t byte = 0; byte < length; ++byte)
        {
            table[byte] = static_cast<uint8_t>(peekIpuBits(m_ipuBitOffset, 8));
            m_ipuBitOffset += 8;
        }
        m_ipuPending.reset();
        return;
    }
    if (m_ipuBitOffset + 32 > m_ipuInput.size() * 8)
    {
        static const bool traceIpu = std::getenv("DAWN_TRACE_IPU") != nullptr;
        if (traceIpu)
        {
            static std::atomic<unsigned> samples[16]{};
            static const bool traceResume = std::getenv("DAWN_TRACE_IPU_RESUME") != nullptr;
            static std::atomic<unsigned> inactiveSamples[16]{};
            const bool inactive = (m_ioRegisters[ipuInputChcr] & dmaStart) == 0;
            const bool traceInactive = traceResume && inactive &&
                inactiveSamples[opcode].fetch_add(1, std::memory_order_relaxed) < 256;
            if (samples[opcode].fetch_add(1, std::memory_order_relaxed) < 16 || traceInactive)
                std::cerr << "[ipu:read-wait] command=0x" << std::hex << command
                          << " madr=0x" << m_ioRegisters[ipuInputMadr]
                          << " chcr=0x" << m_ioRegisters[ipuInputChcr] << std::dec
                          << " qwc=" << m_ioRegisters[ipuInputQwc]
                          << " buffered_bytes=" << m_ipuInput.size()
                          << " bit=" << m_ipuBitOffset << std::endl;
        }
        return;
    }

    uint32_t consumed = 0;
    uint32_t data = 0;
    if (opcode == 3)
    {
        const auto table = (command >> 26) & 3u;
        if (table == 1)
        {
            const auto pictureType = (m_ioRegisters[ipuControl] >> 24) & 7u;
            const auto prefix = peekIpuBits(m_ipuBitOffset, 6);
            const auto match = [&](const auto& codes)
            {
                for (const auto& code : codes)
                {
                    if ((prefix >> (6 - code.bits)) != code.prefix)
                        continue;
                    data = code.mode;
                    consumed = code.bits;
                    break;
                }
            };
            switch (pictureType)
            {
            case 0:
            case 1:
                match(intraModes);
                break;
            case 2:
                match(predictedModes);
                if (data & mbForward)
                    data |= mbFrameMotion;
                break;
            case 3:
                match(bidirectionalModes);
                if (consumed)
                    data |= mbFrameMotion | (consumed << 16);
                break;
            default:
                break; // TODO: D-picture mode.
            }
        }
        else if (table == 2)
        {
            // MPEG motion_code VLC, indexed by absolute magnitude.
            constexpr std::array<unsigned, 17> codes{1, 1, 1, 1, 3, 5, 4, 3, 11, 10, 9, 17, 16, 15, 14, 13, 12};
            constexpr std::array<unsigned, 17> lengths{1, 2, 3, 4, 6, 7, 7, 7, 9, 9, 9, 10, 10, 10, 10, 10, 10};
            const auto prefix = peekIpuBits(m_ipuBitOffset, 11);
            for (size_t magnitude = 0; magnitude < codes.size(); ++magnitude)
            {
                const auto length = lengths[magnitude];
                if ((prefix >> (11 - length)) != codes[magnitude])
                    continue;
                const auto value = static_cast<int32_t>(magnitude);
                const bool negative = value != 0 && ((prefix >> (10 - length)) & 1u);
                consumed = length + (value != 0 ? 1u : 0u);
                data = static_cast<uint32_t>(negative ? -value : value) | (length << 16);
                break;
            }
        }
        else if (table == 3)
        {
            const auto prefix = peekIpuBits(m_ipuBitOffset, 2);
            consumed = prefix < 2 ? 1u : 2u;
            const int32_t vector = prefix < 2 ? 0 : prefix == 2 ? 1 : -1;
            data = static_cast<uint32_t>(vector) | (consumed << 16);
        }
        else
        {
            const auto prefix = peekIpuBits(m_ipuBitOffset, 11);
            const size_t count = (m_ioRegisters[ipuControl] & ipuMpeg1) ?
                std::size(mpegAddressCodes) : std::size(mpegAddressCodes) - 1;
            for (size_t index = 0; index < count; ++index)
            {
                const auto code = mpegAddressCodes[index];
                if ((prefix >> (11 - code.bits)) != code.code)
                    continue;
                consumed = code.bits;
                // The IPU returns MPEG escape and stuffing as 35 and 34 respectively.
                const auto increment = index == 33 ? 35u : index == 34 ? 34u : static_cast<uint32_t>(index) + 1;
                data = (consumed << 16) | increment;
                break;
            }
        }
        if (m_ipuBitOffset + consumed + 32 > m_ipuInput.size() * 8)
            return;
        if (consumed == 0)
            m_ioRegisters[ipuControl] |= ipuErrorCode;
    }
    const auto top = peekIpuBits(m_ipuBitOffset + consumed, 32);
    m_ipuBitOffset += consumed;
    m_ioRegisters[ipuCommand] = opcode == 3 ? data : top;
    m_ioRegisters[ipuTop] = top;
    m_ipuPending.reset();

    static const bool traceIpu = std::getenv("DAWN_TRACE_IPU") != nullptr;
    if (traceIpu)
    {
        static std::atomic<unsigned> fdecSamples{0};
        static std::atomic<unsigned> vdecSamples{0};
        auto& samples = opcode == 3 ? vdecSamples : fdecSamples;
        if (samples.fetch_add(1, std::memory_order_relaxed) < 16)
            std::cerr << (opcode == 3 ? "[ipu:vdec]" : "[ipu:fdec]")
                      << " data=0x" << std::hex << m_ioRegisters[ipuCommand]
                      << " bit=0x" << m_ipuBitOffset << std::dec << std::endl;
    }
}

bool PS2Memory::writeIORegister(uint32_t address, uint32_t value)
{
    if (address == 0x10002000u || address == 0x10002010u ||
        address == 0x1000B000u || address == 0x1000B400u)
    {
        static const bool traceIpu = std::getenv("DAWN_TRACE_IPU") != nullptr;
        if (traceIpu)
        {
            // Frequent DMA writes must not hide a later decoder opcode.
            static std::atomic<unsigned> commandSamples[16]{};
            static std::atomic<unsigned> registerSamples{0};
            auto& samples = address == ipuCommand ? commandSamples[value >> 28] : registerSamples;
            static const unsigned limit = std::getenv("DAWN_TRACE_IPU_RESUME") ? 256 : 16;
            if (samples.fetch_add(1, std::memory_order_relaxed) < limit)
            {
                std::cerr << "[ipu:mmio] address=0x" << std::hex << address
                          << " value=0x" << value
                          << " in_chcr=0x" << m_ioRegisters[ipuInputChcr]
                          << " in_madr=0x" << m_ioRegisters[ipuInputMadr] << std::dec
                          << " in_qwc=" << m_ioRegisters[ipuInputQwc]
                          << " buffered_bytes=" << m_ipuInput.size()
                          << " bit=" << m_ipuBitOffset << '\n';
            }
        }
    }
    if (m_eeMmioWrite && m_eeMmioWrite(address, value))
        return true;

    if (address == timer0Count || address == timer0Mode || address == timer0Compare)
    {
        std::lock_guard lock(m_timer0Mutex);
        const auto now = hostBusTick();
        updateTimer0(now);
        if (address == timer0Count)
            m_timer0Count = value & 0xFFFFu;
        else if (address == timer0Mode)
            m_timer0Mode = ((m_timer0Mode & 0xC00u) & ~value) | (value & 0x3FFu);
        else
            m_timer0Compare = value & 0xFFFFu;
        m_timer0BusTick = now;
        return true;
    }

    if (isGsPrivReg(address))
    {
        m_ioRegisters[address] = value;
        if (uint64_t *reg = gsRegPtr(gs_regs, address))
        {
            const uint32_t off = address & 7u;
            const uint32_t regOff = (address - PS2_GS_PRIV_REG_BASE) & ~0x7u;
            if (regOff == 0x1000u && off == 0u)
            {
                constexpr uint32_t kW1cMask = 0x3u;
                uint64_t current = *reg;
                uint32_t oldLow = static_cast<uint32_t>(current & 0xFFFFFFFFull);
                uint32_t mergedLow = (oldLow & kW1cMask) | (value & ~kW1cMask);
                current = (current & 0xFFFFFFFF00000000ull) | static_cast<uint64_t>(mergedLow);
                current &= ~static_cast<uint64_t>(value & kW1cMask);
                *reg = current;
            }
            else
            {
                const uint64_t mask = 0xFFFFFFFFull << (off * 8u);
                *reg = (*reg & ~mask) | (static_cast<uint64_t>(value) << (off * 8u));
            }
        }
        m_gsWriteCount.fetch_add(1, std::memory_order_relaxed);
        return true;
    }

    if (address >= ipuCommand && address <= ipuTop)
    {
        if (address == ipuControl)
        {
            m_ioRegisters[address] = value & ~(ipuBusy | ipuReset);
            if (value & ipuReset)
            {
                m_ipuInput.clear();
                m_ipuBitOffset = 0;
                m_ipuPending.reset();
                m_ioRegisters[ipuCommand] = 0;
                m_ioRegisters[ipuTop] = 0;
                m_ipuThreshold[0] = m_ipuThreshold[1] = 0;
            }
        }
        else if (address == ipuCommand)
        {
            const auto opcode = value >> 28;
            m_ioRegisters[ipuControl] &= ~(ipuErrorCode | ipuStartCode);
            switch (opcode)
            {
            case 0: // BCLR
                m_ipuInput.clear();
                m_ipuBitOffset = value & 0x7Fu;
                m_ipuPending.reset();
                break;
            case 2: // BDEC, intra macroblock
                if ((value & (1u << 27)) == 0)
                {
                    // TODO: decode inter macroblocks and coded block patterns.
                    m_ipuPending.reset();
                    m_ioRegisters[ipuControl] |= ipuErrorCode;
                    break;
                }
                m_ipuBlock = m_ipuScanPosition = 0;
                m_ipuOutputOffset = 0;
                m_ioRegisters[ipuControl] &= ~(0x3Fu << 8);
                if (value & (1u << 26))
                    m_ipuDcPred.fill(128 << std::min(2u, (m_ioRegisters[ipuControl] >> 16) & 3u));
                m_ioRegisters[ipuTop] = 0;
                [[fallthrough]];
            case 3: // VDEC, macroblock address increment or type
            case 4: // FDEC
            case 5: // SETIQ
            case 6: // SETVQ
                if ((value >> 28) != 6)
                    m_ipuBitOffset += value & 0x3Fu;
                m_ipuPending = value;
                serviceIpuCommand();
                break;
            case 7: // CSC, RGB32 output
                if (value & (1u << 27))
                {
                    // TODO: CSC RGB16 conversion and dithering.
                    m_ipuPending.reset();
                    m_ioRegisters[ipuControl] |= ipuErrorCode;
                    break;
                }
                m_ipuCscInputSize = m_ipuOutputOffset = 0;
                m_ipuCscRemaining = value & 0x7FFu;
                if (std::getenv("DAWN_TRACE_IPU"))
                {
                    std::cerr << "[ipu:csc] macroblocks=" << m_ipuCscRemaining
                              << " in_chcr=0x" << std::hex << m_ioRegisters[ipuInputChcr]
                              << " in_madr=0x" << m_ioRegisters[ipuInputMadr]
                              << " in_tadr=0x" << m_ioRegisters[ipuInputChcr + 0x30]
                              << " out_chcr=0x" << m_ioRegisters[ipuOutputChcr]
                              << " out_madr=0x" << m_ioRegisters[ipuOutputMadr] << std::dec
                              << " in_qwc=" << m_ioRegisters[ipuInputQwc]
                              << " out_qwc=" << m_ioRegisters[ipuOutputQwc] << std::endl;
                }
                m_ipuPending = value;
                serviceIpuCommand();
                break;
            case 9: // SETTH
                m_ipuThreshold[0] = value & 0x1FFu;
                m_ipuThreshold[1] = (value >> 16) & 0x1FFu;
                m_ipuPending.reset();
                break;
            default:
                // TODO: implement other macroblock decoding commands and PACK.
                m_ipuPending.reset();
                m_ioRegisters[address] = value;
                break;
            }
        }
        return true;
    }

    if (address == dmacEnableWrite)
    {
        const auto previous = m_ioRegisters[dmacEnableRead];
        m_ioRegisters[dmacEnableWrite] = value;
        m_ioRegisters[dmacEnableRead] = value;
        if ((previous & dmacSuspend) && !(value & dmacSuspend))
        {
            refillIpuInputFromDma();
            serviceIpuCommand();
        }
        return true;
    }

    if (address == ipuInputChcr || address == ipuOutputChcr)
    {
        auto& current = m_ioRegisters[address];
        if (current & dmaStart)
        {
            if (!(value & dmaStart))
                current &= ~dmaStart;
            return true;
        }
    }

    if (address == 0x1000E010u)
    {
        const uint32_t current = m_ioRegisters.count(address) ? m_ioRegisters[address] : 0u;
        uint32_t status = current & 0x3FFu;
        uint32_t mask = (current >> 16) & 0x3FFu;

        // D_STAT low bits are W1C status, high bits [16..25] toggle masks on write-one.
        status &= ~(value & 0x3FFu);
        mask ^= ((value >> 16) & 0x3FFu);

        uint32_t next = (current & ~((0x3FFu) | (0x3FFu << 16) | (1u << 31)));
        next |= status | (mask << 16);
        if ((status & mask) != 0u)
            next |= (1u << 31);
        static const bool traceIpuResume = std::getenv("DAWN_TRACE_IPU_RESUME") != nullptr;
        constexpr uint32_t ipuMaskBits = (1u << 19) | (1u << 20);
        if (traceIpuResume && ((current ^ next) & ipuMaskBits))
        {
            std::cerr << "[ipu:dstat-mask] write=0x" << std::hex << value
                      << " before=0x" << current << " after=0x" << next
                      << " in_chcr=0x" << readIORegister(ipuInputChcr)
                      << std::dec << " in_qwc=" << readIORegister(ipuInputQwc) << std::endl;
        }
        m_ioRegisters[address] = next;
        return true;
    }

    m_ioRegisters[address] = value;

    if (address >= 0x10003C00u && address < 0x10003E00u)
    {
        m_vifWriteCount.fetch_add(1, std::memory_order_relaxed);

        switch (address)
        {
        case 0x10003C10u:     // VIF1_FBRST
            if (value & 0x1u) // RST
            {
                std::memset(&vif1_regs, 0, sizeof(vif1_regs));
                m_vif1PendingPath2ImageQwc = 0u;
                m_vif1PendingPath2DirectHl = false;
            }
            if (value & 0x8u) // STC
            {
                vif1_regs.stat &= ~((1u << 8) | (1u << 9) | (1u << 10) | (1u << 11) | (1u << 12) | (1u << 13));
            }
            break;
        case 0x10003C30u:
            vif1_regs.mark = value & 0xFFFFu;
            vif1_regs.stat &= ~(1u << 6); // clear MRK flag on CPU write
            break;
        case 0x10003C40u:
            vif1_regs.cycle = value & 0xFFFFu;
            break;
        case 0x10003C50u:
            vif1_regs.mode = value & 0x3u;
            break;
        case 0x10003C60u:
            vif1_regs.num = value & 0xFFu;
            break;
        case 0x10003C70u:
            vif1_regs.mask = value;
            break;
        case 0x10003C80u:
            vif1_regs.code = value;
            break;
        case 0x10003C90u:
            vif1_regs.itops = value & 0x3FFu;
            break;
        case 0x10003CA0u:
            vif1_regs.base = value & 0x3FFu;
            break;
        case 0x10003CB0u:
            vif1_regs.ofst = value & 0x3FFu;
            break;
        case 0x10003CC0u:
            vif1_regs.tops = value & 0x3FFu;
            break;
        case 0x10003CD0u:
            vif1_regs.itop = value & 0x3FFu;
            break;
        case 0x10003CE0u:
            vif1_regs.top = value & 0x3FFu;
            break;
        default:
            break;
        }

        return true;
    }

    if (address >= 0x10003800u && address < 0x10003A00u)
    {
        m_vifWriteCount.fetch_add(1, std::memory_order_relaxed);
        return true;
    }

    if (address >= 0x10008000 && address < 0x1000F000)
    {
        if ((address & 0xFF) == 0x00 && (value & 0x100))
        {
            const auto dctrlIt = m_ioRegisters.find(0x1000E000u);
            const bool dmacEnabled = (dctrlIt == m_ioRegisters.end()) || ((dctrlIt->second & 0x1u) != 0u);
            if (!dmacEnabled)
            {
                return true;
            }

            const uint32_t channelBase = address & 0xFFFFFF00;
            const uint32_t madr = m_ioRegisters[channelBase + 0x10];
            const uint32_t qwc = m_ioRegisters[channelBase + 0x20];
            m_dmaStartCount.fetch_add(1, std::memory_order_relaxed);

            if (channelBase == ipuOutputChcr)
            {
                static const bool traceIpu = std::getenv("DAWN_TRACE_IPU") != nullptr;
                if (traceIpu)
                {
                    static std::atomic<unsigned> samples{0};
                    if (samples.fetch_add(1, std::memory_order_relaxed) < 16)
                        std::cerr << "[ipu:output-start] destination=0x" << std::hex << madr
                                  << std::dec << " qwc=" << qwc << " decoded_blocks=" << m_ipuBlock << std::endl;
                }
                serviceIpuCommand();
                return true;
            }
            if (channelBase == ipuInputChcr)
            {
                refillIpuInputFromDma();
                serviceIpuCommand();
                static const bool traceIpu = std::getenv("DAWN_TRACE_IPU") != nullptr;
                if (traceIpu)
                {
                    static std::atomic<unsigned> samples{0};
                    if (samples.fetch_add(1, std::memory_order_relaxed) < 16)
                        std::cerr << "[ipu:dma] source=0x" << std::hex << madr
                                  << std::dec << " requested_qwc=" << qwc
                                  << " remaining_qwc=" << m_ioRegisters[ipuInputQwc]
                                  << " fifo_bytes=" << m_ipuInput.size() << std::endl;
                }
                return true;
            }

            if ((channelBase == 0x1000A000 || channelBase == 0x10009000) && m_gsVRAM)
            {
                auto enqueueTransfer = [&](uint32_t srcAddr, uint32_t qwCount)
                {
                    if (qwCount == 0)
                        return;
                    const bool scratch = isScratchpad(srcAddr);
                    PendingTransfer pt;
                    pt.fromScratchpad = scratch;
                    pt.srcAddr = srcAddr;
                    pt.qwc = qwCount;
                    if (channelBase == 0x1000A000)
                        m_pendingGifTransfers.push_back(pt);
                    else if (channelBase == 0x10009000)
                        m_pendingVif1Transfers.push_back(pt);
                };

                uint32_t chcr = value;
                uint32_t mode = (chcr >> 2) & 0x3;

                if (mode == 0 && qwc > 0)
                {
                    enqueueTransfer(madr, qwc);
                }
                else if (mode == 1)
                {
                    uint32_t tagAddr = m_ioRegisters[channelBase + 0x30];
                    uint32_t asr0 = m_ioRegisters[channelBase + 0x40];
                    uint32_t asr1 = m_ioRegisters[channelBase + 0x50];
                    uint32_t asp = (chcr >> 4) & 0x3u;
                    const bool tieEnabled = (chcr & (1u << 7)) != 0u;
                    const int kMaxChainTags = 4096;
                    std::vector<uint8_t> chainBuf;

                    auto appendData = [&](uint32_t srcAddr, uint32_t qwCount)
                    {
                        const uint64_t bytes64 = static_cast<uint64_t>(qwCount) * 16ull;
                        uint32_t bytes = (bytes64 > 0xFFFFFFFFull) ? 0xFFFFFFFFu : static_cast<uint32_t>(bytes64);
                        const bool scratch = isScratchpad(srcAddr);
                        uint32_t src = 0; 
                        src = translateAddress(srcAddr); 
                        const uint8_t *base2;
                        uint32_t maxSz2;
                        if (scratch)
                        {
                            base2 = m_scratchpad;
                            maxSz2 = PS2_SCRATCHPAD_SIZE;
                        }
                        else
                        {
                            base2 = m_rdram;
                            maxSz2 = PS2_RAM_SIZE;
                        }
                        if (src >= maxSz2)
                            return;
                        if (src + bytes > maxSz2)
                            bytes = maxSz2 - src;
                        if (bytes == 0)
                            return;
                        chainBuf.insert(chainBuf.end(), base2 + src, base2 + src + bytes);
                    };

                    auto appendCompactVif1TagData = [&](uint32_t localTagAddr, uint32_t qwCount)
                    {
                        uint32_t tagPhys = 0u;
                        const bool tagScratch = isScratchpad(localTagAddr); 
                        tagPhys = translateAddress(localTagAddr);
                        
                        const uint8_t *localBase = tagScratch ? m_scratchpad : m_rdram;
                        const uint32_t localMax = tagScratch ? PS2_SCRATCHPAD_SIZE : PS2_RAM_SIZE;
                        if (tagPhys + 16u > localMax)
                            return;

                        // VIF1 packet helpers embed 8 bytes of VIF stream in the DMAtag's upper half.
                        chainBuf.insert(chainBuf.end(), localBase + tagPhys + 8u, localBase + tagPhys + 16u);
                        appendData(localTagAddr + 16u, qwCount);
                    };

                    int tagsProcessed = 0;

                    while (tagsProcessed < kMaxChainTags)
                    {
                        const uint32_t currentTagAddr = tagAddr;
                        const bool tagInSPR = isScratchpad(tagAddr);
                        uint32_t physTag = 0;
                        try
                        {
                            physTag = translateAddress(tagAddr);
                        }
                        catch (...)
                        {
                            break;
                        }
                        const uint8_t *tagBase;
                        uint32_t tagMax;
                        if (tagInSPR)
                        {
                            tagBase = m_scratchpad;
                            tagMax = PS2_SCRATCHPAD_SIZE;
                        }
                        else
                        {
                            tagBase = m_rdram;
                            tagMax = PS2_RAM_SIZE;
                        }
                        if (physTag + 16 > tagMax)
                            break;

                        const uint8_t *tp = tagBase + physTag;
                        uint64_t tag = loadScalar<uint64_t>(tp, 0, 16, "dma chain tag", tagAddr);
                        uint16_t tagQwc = static_cast<uint16_t>(tag & 0xFFFF);
                        uint32_t id = static_cast<uint32_t>((tag >> 28) & 0x7);
                        const bool irq = ((tag >> 31) & 0x1ull) != 0ull;
                        uint32_t addr = static_cast<uint32_t>((tag >> 32) & 0x7FFFFFFF);
                        ++tagsProcessed;

                        uint32_t dataAddr = 0;
                        bool hasPayload = (tagQwc > 0);
                        bool endChain = false;

                        switch (id)
                        {
                        case 0:
                            dataAddr = addr;
                            tagAddr = tagAddr + 16;
                            endChain = true;
                            break;
                        case 1:
                            dataAddr = tagAddr + 16;
                            tagAddr = dataAddr + static_cast<uint32_t>(tagQwc) * 16u;
                            break;
                        case 2:
                            dataAddr = tagAddr + 16;
                            tagAddr = addr;
                            break;
                        case 3:
                        case 4:
                            dataAddr = addr;
                            tagAddr = tagAddr + 16;
                            break;
                        case 5:
                            dataAddr = tagAddr + 16;
                            {
                                const uint32_t retAddr = dataAddr + static_cast<uint32_t>(tagQwc) * 16u;
                                if (asp == 0u)
                                {
                                    asr0 = retAddr;
                                    asp = 1u;
                                }
                                else if (asp == 1u)
                                {
                                    asr1 = retAddr;
                                    asp = 2u;
                                }
                            }
                            tagAddr = addr;
                            break;
                        case 6:
                            dataAddr = tagAddr + 16;
                            if (asp == 2u)
                            {
                                tagAddr = asr1;
                                asp = 1u;
                            }
                            else if (asp == 1u)
                            {
                                tagAddr = asr0;
                                asp = 0u;
                            }
                            else
                            {
                                endChain = true;
                            }
                            break;
                        case 7:
                            dataAddr = tagAddr + 16;
                            endChain = true;
                            break;
                        default:
                            hasPayload = false;
                            endChain = true;
                            break;
                        }

                        if (hasPayload)
                        {
                            const bool compactVif1LocalPayload =
                                (channelBase == 0x10009000u) &&
                                (id == 1u || id == 2u || id == 5u || id == 6u || id == 7u);
                            if (compactVif1LocalPayload)
                                appendCompactVif1TagData(currentTagAddr, tagQwc);
                            else
                                appendData(dataAddr, tagQwc);
                        }
                        if (irq && tieEnabled)
                            endChain = true;
                        if (endChain)
                            break;
                    }

                    m_ioRegisters[channelBase + 0x30] = tagAddr;
                    m_ioRegisters[channelBase + 0x40] = asr0;
                    m_ioRegisters[channelBase + 0x50] = asr1;
                    chcr = (chcr & ~(0x3u << 4)) | ((asp & 0x3u) << 4);
                    m_ioRegisters[channelBase + 0x00] = chcr;

                    if (!chainBuf.empty())
                    {
                        PendingTransfer pt;
                        pt.fromScratchpad = false;
                        pt.srcAddr = 0;
                        pt.qwc = 0;
                        pt.chainData = std::move(chainBuf);
                        if (channelBase == 0x1000A000)
                        {
                            m_pendingGifTransfers.push_back(std::move(pt));
                        }
                        else if (channelBase == 0x10009000)
                        {
                            m_pendingVif1Transfers.push_back(std::move(pt));
                        }
                    }
                    // else if (channelBase == 0x10009000u)
                    // {

                    // }
                }
                else if (qwc > 0)
                {
                    enqueueTransfer(madr, qwc);
                }

                const bool autoProcessTransfers =
                    (channelBase == 0x1000A000u) ? (m_gifPacketCallback || m_gifArbiter != nullptr) : true;
                if (autoProcessTransfers)
                {
                    processPendingTransfers();
                }
            }
        }
        return true;
    }

    if (address >= 0x10000000 && address < 0x10010000)
    {
        if (address >= 0x10000200 && address < 0x10000300)
        {
            return true;
        }
        if (address >= 0x10000000 && address < 0x10000100)
        {
            return true;
        }
    }

    return false;
}

void PS2Memory::processPendingTransfers()
{
    const bool hadGif = !m_pendingGifTransfers.empty();
    for (size_t idx = 0; idx < m_pendingGifTransfers.size(); ++idx)
    {
        auto &p = m_pendingGifTransfers[idx];
        if (!p.chainData.empty())
        {
            m_seenGifCopy = true;
            m_gifCopyCount.fetch_add(1, std::memory_order_relaxed);
            submitGifPacket(GifPathId::Path3, p.chainData.data(), static_cast<uint32_t>(p.chainData.size()), false);
        }
        else if (p.qwc > 0)
        {
            const uint64_t bytes64 = static_cast<uint64_t>(p.qwc) * 16ull;
            uint32_t sizeBytes = (bytes64 > 0xFFFFFFFFull) ? 0xFFFFFFFFu : static_cast<uint32_t>(bytes64);
            uint32_t srcPhys = 0;
            try
            {
                srcPhys = translateAddress(p.srcAddr);
            }
            catch (const std::exception &)
            {
                continue;
            }
            if (p.fromScratchpad)
            {
                if (srcPhys + sizeBytes <= PS2_SCRATCHPAD_SIZE && sizeBytes >= 16)
                {
                    m_seenGifCopy = true;
                    m_gifCopyCount.fetch_add(1, std::memory_order_relaxed);
                    submitGifPacket(GifPathId::Path3, m_scratchpad + srcPhys, sizeBytes, false);
                }
            }
            else if (srcPhys < PS2_RAM_SIZE)
            {
                if (static_cast<uint64_t>(srcPhys) + sizeBytes > PS2_RAM_SIZE)
                    sizeBytes = PS2_RAM_SIZE - srcPhys;
                if (sizeBytes >= 16)
                {
                    m_seenGifCopy = true;
                    m_gifCopyCount.fetch_add(1, std::memory_order_relaxed);
                    submitGifPacket(GifPathId::Path3, m_rdram + srcPhys, sizeBytes, false);
                }
            }
        }
    }
    m_pendingGifTransfers.clear();

    const bool hadVif1 = !m_pendingVif1Transfers.empty();
    for (auto &p : m_pendingVif1Transfers)
    {
        if (!p.chainData.empty())
        {
            processVIF1Data(p.chainData.data(), static_cast<uint32_t>(p.chainData.size()));
        }
        else if (p.qwc > 0)
        {
            uint32_t srcPhys = 0;
            const uint64_t bytes64 = static_cast<uint64_t>(p.qwc) * 16ull;
            uint32_t sizeBytes = (bytes64 > 0xFFFFFFFFull) ? 0xFFFFFFFFu : static_cast<uint32_t>(bytes64);
            try
            {
                srcPhys = translateAddress(p.srcAddr);
            }
            catch (const std::exception &)
            {
                continue;
            }
            if (p.fromScratchpad)
            {
                if (srcPhys + sizeBytes <= PS2_SCRATCHPAD_SIZE && sizeBytes > 0u)
                    processVIF1Data(m_scratchpad + srcPhys, sizeBytes);
            }
            else if (srcPhys < PS2_RAM_SIZE)
            {
                if (srcPhys + sizeBytes > PS2_RAM_SIZE)
                    sizeBytes = PS2_RAM_SIZE - srcPhys;
                if (sizeBytes > 0)
                    processVIF1Data(srcPhys, sizeBytes);
            }
        }
    }
    m_pendingVif1Transfers.clear();

    if (m_gifArbiter)
        m_gifArbiter->drain();

    static constexpr uint32_t GIF_CHANNEL = 0x1000A000;
    static constexpr uint32_t VIF1_CHANNEL = 0x10009000;
    if (hadGif)
    {
        raiseDStatChannel(2u); // GIF channel
        m_ioRegisters[GIF_CHANNEL + 0x00] &= ~0x100u;
        m_ioRegisters[GIF_CHANNEL + 0x20] = 0;
    }
    if (hadVif1)
    {
        raiseDStatChannel(1u); // VIF1 channel
        m_ioRegisters[VIF1_CHANNEL + 0x00] &= ~0x100u;
        m_ioRegisters[VIF1_CHANNEL + 0x20] = 0;
    }
}

void PS2Memory::raiseDStatChannel(uint32_t channelBit)
{
    auto& dstat = m_ioRegisters[0x1000E010u];
    dstat |= 1u << channelBit;
    const uint32_t status = dstat & 0x3FFu;
    const uint32_t mask = (dstat >> 16) & 0x3FFu;
    dstat = (dstat & ~(1u << 31)) | (((status & mask) != 0u) ? 1u << 31 : 0u);
}

void PS2Memory::flushMaskedPath3Packets(bool drainImmediately)
{
    if (m_path3Masked || m_path3MaskedFifo.empty())
    {
        if (m_gifArbiter && drainImmediately)
            m_gifArbiter->drain();
        return;
    }

    auto emit = [&](const uint8_t *packetData, uint32_t packetSize)
    {
        if (m_gifArbiter)
            m_gifArbiter->submit(GifPathId::Path3, packetData, packetSize, false);
        else if (m_gifPacketCallback)
            m_gifPacketCallback(packetData, packetSize);
    };

    for (const auto &packet : m_path3MaskedFifo)
    {
        if (packet.size() >= 16u)
            emit(packet.data(), static_cast<uint32_t>(packet.size()));
    }
    m_path3MaskedFifo.clear();

    if (m_gifArbiter && drainImmediately)
        m_gifArbiter->drain();
}

void PS2Memory::setPath3Masked(bool masked)
{
    const bool wasMasked = m_path3Masked;
    m_path3Masked = masked;
    if (wasMasked && !masked)
        flushMaskedPath3Packets();
}

void PS2Memory::submitGifPacket(GifPathId pathId, const uint8_t *data, uint32_t sizeBytes, bool drainImmediately, bool path2DirectHl)
{
    if (!data || sizeBytes < 16)
        return;

    if (pathId == GifPathId::Path3)
    {
        if (m_path3Masked)
        {
            m_path3MaskedFifo.emplace_back(data, data + sizeBytes);
            return;
        }
        flushMaskedPath3Packets(false);
    }

    if (m_gifArbiter)
        m_gifArbiter->submit(pathId, data, sizeBytes, path2DirectHl);
    else if (m_gifPacketCallback)
        m_gifPacketCallback(data, sizeBytes);

    if (m_gifArbiter && drainImmediately)
        m_gifArbiter->drain();
}

void PS2Memory::processGIFPacket(uint32_t srcPhysAddr, uint32_t qwCount)
{
    if (!m_rdram || qwCount == 0)
        return;
    const uint64_t bytes64 = static_cast<uint64_t>(qwCount) * 16ull;
    uint32_t sizeBytes = (bytes64 > 0xFFFFFFFFull) ? 0xFFFFFFFFu : static_cast<uint32_t>(bytes64);
    if (srcPhysAddr >= PS2_RAM_SIZE)
        return;
    if (static_cast<uint64_t>(srcPhysAddr) + static_cast<uint64_t>(sizeBytes) > static_cast<uint64_t>(PS2_RAM_SIZE))
        sizeBytes = PS2_RAM_SIZE - srcPhysAddr;
    if (sizeBytes < 16)
        return;
    m_seenGifCopy = true;
    m_gifCopyCount.fetch_add(1, std::memory_order_relaxed);
    submitGifPacket(GifPathId::Path3, m_rdram + srcPhysAddr, sizeBytes);
}

void PS2Memory::processGIFPacket(const uint8_t *data, uint32_t sizeBytes)
{
    if (m_gifArbiter)
        submitGifPacket(GifPathId::Path3, data, sizeBytes);
    else if (m_gifPacketCallback && data && sizeBytes >= 16)
        m_gifPacketCallback(data, sizeBytes);
}

int PS2Memory::pollDmaRegisters()
{
    return 0;
}

uint32_t PS2Memory::readIORegister(uint32_t address)
{
    if (m_eeMmioRead)
    {
        const auto stored = m_ioRegisters.find(address);
        const auto value = m_eeMmioRead(address, stored == m_ioRegisters.end() ? 0u : stored->second);
        if (value)
            return *value;
    }

    if (address == timer0Count || address == timer0Mode || address == timer0Compare)
    {
        std::lock_guard lock(m_timer0Mutex);
        updateTimer0(hostBusTick());
        if (address == timer0Count)
            return m_timer0Count;
        if (address == timer0Mode)
            return m_timer0Mode;
        return m_timer0Compare;
    }

    if (isGsPrivReg(address))
    {
        if (uint64_t *reg = gsRegPtr(gs_regs, address))
        {
            const uint32_t off = address & 7u;
            return static_cast<uint32_t>((*reg >> (off * 8u)) & 0xFFFFFFFFull);
        }
        return 0u;
    }

    if (address >= 0x10002000 && address <= 0x10002030)
    {
        uint32_t val = 0;
        switch (address)
        {
        case 0x10002000:
            val = m_ioRegisters[address];
            break;
        case ipuControl:
            val = (m_ioRegisters[address] & ~0xFu) |
                static_cast<uint32_t>(m_ipuInput.size() / 16);
            if (m_ipuPending)
                val |= ipuBusy;
            break;
        case ipuBitPointer:
            val = (m_ipuBitOffset & 0x7Fu) |
                (static_cast<uint32_t>(m_ipuInput.size() / 16) << 8);
            break;
        case ipuTop:
            val = m_ioRegisters[address];
            break;
        default:
            val = 0;
            break;
        }
        return val;
    }
    if (address >= 0x10000000 && address < 0x10010000)
    {
        if (address >= 0x10000000 && address < 0x10000100)
        {
            if ((address & 0xF) == 0x00)
            {
                return 0;
            }
        }

        if (address >= 0x10008000 && address < 0x1000F000)
        {
            if ((address & 0xFF) == 0x00)
            {
                if (address == ipuInputChcr || address == ipuOutputChcr)
                    return m_ioRegisters[address];

                uint32_t channelStatus = m_ioRegisters[address] & ~0x100u;
                m_ioRegisters[address] = channelStatus;
                return channelStatus;
            }
        }

        if (address >= 0x10000200 && address < 0x10000300)
        {
            return 0;
        }

        if (address >= 0x1000F200 && address <= 0x1000F260)
        {
            if (address == 0x1000F230)
            {
                return 0x60000;
            }
            if (address == 0x1000F240)
            {
                return 0xF0000002;
            }
            return 0;
        }
    }

    auto it = m_ioRegisters.find(address);
    if (it != m_ioRegisters.end())
    {
        return it->second;
    }

    return 0;
}

void PS2Memory::registerCodeRegion(uint32_t start, uint32_t end)
{
    if (end <= start)
    {
        std::cerr << "Ignoring invalid code region: start=0x" << std::hex << start
                  << " end=0x" << end << std::dec << std::endl;
        return;
    }

    if ((end - start) > PS2_RAM_SIZE)
    {
        std::cerr << "Ignoring oversized code region: start=0x" << std::hex << start
                  << " end=0x" << end << std::dec << std::endl;
        return;
    }

    for (const auto &existing : m_codeRegions)
    {
        if (existing.start == start && existing.end == end)
        {
            return;
        }
    }

    CodeRegion region;
    region.start = start;
    region.end = end;

    size_t sizeInWords = (end - start + 3u) / 4u;
    region.modified.resize(sizeInWords, false);

    m_codeRegions.push_back(region);
    RUNTIME_LOG("Registered code region: " << std::hex << start << " - " << end << std::dec);
}

bool PS2Memory::isAddressInRegion(uint32_t address, const CodeRegion &region)
{
    return (address >= region.start && address < region.end);
}

bool PS2Memory::isCodeAddress(uint32_t address) const
{
    for (const auto &region : m_codeRegions)
    {
        if (address >= region.start && address < region.end)
        {
            return true;
        }
    }
    return false;
}

void PS2Memory::markModified(uint32_t address, uint32_t size)
{
    if (size == 0)
    {
        return;
    }

    const uint64_t writeEnd = static_cast<uint64_t>(address) + static_cast<uint64_t>(size);
    for (auto &region : m_codeRegions)
    {
        const uint64_t regionStart = region.start;
        const uint64_t regionEnd = region.end;
        if (writeEnd <= regionStart || static_cast<uint64_t>(address) >= regionEnd)
        {
            continue;
        }

        uint32_t overlapStart = static_cast<uint32_t>(std::max<uint64_t>(address, regionStart));
        uint32_t overlapEnd = static_cast<uint32_t>(std::min<uint64_t>(writeEnd, regionEnd));

        for (uint32_t addr = overlapStart; addr < overlapEnd; addr += 4)
        {
            size_t bitIndex = (addr - region.start) / 4;
            if (bitIndex < region.modified.size())
            {
                region.modified[bitIndex] = true;
                RUNTIME_LOG("Marked code at " << std::hex << addr << std::dec << " as modified");
            }
        }
    }
}

bool PS2Memory::isCodeModified(uint32_t address, uint32_t size)
{
    if (size == 0)
    {
        return false;
    }

    const uint64_t writeEnd = static_cast<uint64_t>(address) + static_cast<uint64_t>(size);
    for (const auto &region : m_codeRegions)
    {
        const uint64_t regionStart = region.start;
        const uint64_t regionEnd = region.end;
        if (writeEnd <= regionStart || static_cast<uint64_t>(address) >= regionEnd)
        {
            continue;
        }

        uint32_t overlapStart = static_cast<uint32_t>(std::max<uint64_t>(address, regionStart));
        uint32_t overlapEnd = static_cast<uint32_t>(std::min<uint64_t>(writeEnd, regionEnd));

        for (uint32_t addr = overlapStart; addr < overlapEnd; addr += 4)
        {
            size_t bitIndex = (addr - region.start) / 4;
            if (bitIndex < region.modified.size() && region.modified[bitIndex])
            {
                return true; // Found modified code
            }
        }
    }

    return false; // No modifications found
}

void PS2Memory::clearModifiedFlag(uint32_t address, uint32_t size)
{
    if (size == 0)
    {
        return;
    }

    const uint64_t writeEnd = static_cast<uint64_t>(address) + static_cast<uint64_t>(size);
    for (auto &region : m_codeRegions)
    {
        const uint64_t regionStart = region.start;
        const uint64_t regionEnd = region.end;
        if (writeEnd <= regionStart || static_cast<uint64_t>(address) >= regionEnd)
        {
            continue;
        }

        uint32_t overlapStart = static_cast<uint32_t>(std::max<uint64_t>(address, regionStart));
        uint32_t overlapEnd = static_cast<uint32_t>(std::min<uint64_t>(writeEnd, regionEnd));

        for (uint32_t addr = overlapStart; addr < overlapEnd; addr += 4)
        {
            size_t bitIndex = (addr - region.start) / 4;
            if (bitIndex < region.modified.size())
            {
                region.modified[bitIndex] = false;
            }
        }
    }
}
