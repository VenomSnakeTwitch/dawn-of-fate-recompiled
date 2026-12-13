#include "Common.h"
#include "SIF.h"
#include "FileIO.h"
#include "CD.h"
#include "Audio.h"
#include "Pad.h"
#include "MemoryCard.h"
#include <span>
#include "../Syscalls/RPC.h"
#include "../Syscalls/Sync.h"
#include "../Syscalls/Thread.h"

#include <chrono>
#include <fstream>
#include <thread>
#include <map>
#include <string_view>

namespace ps2_stubs
{
    void sceSifCmdIntrHdlr(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        TODO_NAMED("sceSifCmdIntrHdlr", rdram, ctx, runtime);
    }

    void sceSifLoadModule(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        ps2_syscalls::SifLoadModule(rdram, ctx, runtime);
    }

    void sceSifSendCmd(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        const uint32_t srcAddr = getRegU32(ctx, 7); // $a3
        const uint32_t dstAddr = readStackU32(rdram, ctx, 16);
        const uint32_t size = readStackU32(rdram, ctx, 20);
        if (size != 0u && srcAddr != 0u && dstAddr != 0u)
        {
            for (uint32_t i = 0; i < size; ++i)
            {
                const uint8_t *src = getConstMemPtr(rdram, srcAddr + i);
                uint8_t *dst = getMemPtr(rdram, dstAddr + i);
                if (!src || !dst)
                {
                    break;
                }
                *dst = *src;
            }
        }

        setReturnS32(ctx, 1);
    }

    namespace
    {
        struct Ps2SifDmaTransfer
        {
            uint32_t src = 0;
            uint32_t dest = 0;
            int32_t size = 0;
            int32_t attr = 0;
        };
        static_assert(sizeof(Ps2SifDmaTransfer) == 16u, "Unexpected SIF DMA descriptor size");

        std::mutex g_sifDmaTransferMutex;
        uint32_t g_nextSifDmaTransferId = 1u;
        std::mutex g_sifCmdStateMutex;
        std::mutex g_sifHeapMutex;
        std::unordered_map<uint32_t, uint32_t> g_sifRegs;
        std::unordered_map<uint32_t, uint32_t> g_sifSregs;
        std::unordered_map<uint32_t, uint32_t> g_sifCmdHandlers;
        std::map<uint32_t, uint32_t> g_sifHeapAllocations;
        uint32_t g_sifInitReplyAddress = 0u;
        bool g_iopBootPending = false;
        constexpr std::array<uint32_t, 10> hostRpcServices{
            0x80000001u, 0x80000592u, 0x80000593u, 0x80000003u, 0x80000006u, 0x80000100u, 0x80000101u, 0x80000400u, 0x80000597u, 0x80000604u};
        bool g_sio2Loaded = false;
        bool g_padmanLoaded = false;
        bool g_mcmanLoaded = false;
        bool g_mcservLoaded = false;
        bool g_libsdLoaded = false;
        bool g_aspLoaded = false;
        std::array<uint32_t, 9> g_aspTables{};
        constexpr uint32_t aspPcmHandleBase = 0x20000000u;
        constexpr size_t aspStreamPacketStart = 0x604;
        constexpr size_t aspStreamRecordBytes = 0x1C;
        struct PalAspPcmStream
        {
            uint32_t callback = 0;
            uint32_t userData = 0;
            bool startRequested = false;
        };
        std::array<PalAspPcmStream, 16> g_aspPcmStreams{};
        constexpr size_t kPadRpcPorts = 2;
        constexpr size_t kPadRpcSlots = 4;
        struct PadRpcSlot
        {
            uint32_t address = 0;
            uint8_t mode = 1;
            uint8_t lock = 0;
            std::array<uint8_t, 6> actuatorMap{0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
        };
        std::array<PadRpcSlot, kPadRpcPorts * kPadRpcSlots> g_padDmaAreas{};
        uint32_t g_padDmaFrame = 0;
        std::array<uint32_t, hostRpcServices.size()> g_hostRpcServers{};
        uint32_t g_sifCmdBuffer = 0u;
        uint32_t g_sifSysCmdBuffer = 0u;
        bool g_sifCmdInitialized = false;
        uint32_t g_sifGetRegLogCount = 0u;
        uint32_t g_sifSetRegLogCount = 0u;

        constexpr uint32_t kSifRegBootStatus = 0x4u;
        constexpr uint32_t kSifRegMainAddr = 0x80000000u;
        constexpr uint32_t kSifRegSubAddr = 0x80000001u;
        constexpr uint32_t kSifRegMsCom = 0x80000002u;
        constexpr uint32_t kSifBootEnd = 0x00040000u;
        constexpr uint32_t kSifBootReadyMask = 0x00020000u;

        void seedDefaultSifRegsLocked()
        {
            g_sifRegs.clear();
            g_sifSregs.clear();
            g_sifCmdHandlers.clear();
            g_sifInitReplyAddress = 0u;
            g_iopBootPending = false;
            g_hostRpcServers.fill(0);
            g_sio2Loaded = false;
            g_padmanLoaded = false;
            g_padDmaAreas.fill({});
            g_padDmaFrame = 0;
            g_mcmanLoaded = false;
            g_mcservLoaded = false;
            g_libsdLoaded = false;
            g_aspLoaded = false;
            g_aspTables.fill(0);
            g_aspPcmStreams.fill({});
            g_sifCmdBuffer = 0u;
            g_sifSysCmdBuffer = 0u;
            g_sifCmdInitialized = false;
            g_sifGetRegLogCount = 0u;
            g_sifSetRegLogCount = 0u;

            g_sifRegs[kSifRegBootStatus] = kSifBootReadyMask;
            g_sifRegs[kSifRegMainAddr] = 0u;
            g_sifRegs[kSifRegSubAddr] = 0u;
            g_sifRegs[kSifRegMsCom] = 0u;
        }

        bool shouldTraceSifReg(uint32_t reg)
        {
            switch (reg)
            {
            case 0x2u:
            case 0x4u:
            case 0x80000000u:
            case 0x80000001u:
            case 0x80000002u:
                return true;
            default:
                return false;
            }
        }

        struct SifStateInitializer
        {
            SifStateInitializer()
            {
                std::lock_guard<std::mutex> lock(g_sifCmdStateMutex);
                seedDefaultSifRegsLocked();
            }
        } g_sifStateInitializer;

        uint32_t allocateSifDmaTransferId()
        {
            std::lock_guard<std::mutex> lock(g_sifDmaTransferMutex);
            uint32_t id = g_nextSifDmaTransferId++;
            if (id == 0u)
            {
                id = g_nextSifDmaTransferId++;
            }
            return id;
        }

        uint32_t alignIopHeapSize(uint32_t size)
        {
            return (size + (kIopHeapAlign - 1u)) & ~(kIopHeapAlign - 1u);
        }

        uint32_t allocateSifHeapBlock(uint32_t requestSize)
        {
            const uint32_t alignedSize = alignIopHeapSize(requestSize);
            if (alignedSize == 0u)
            {
                return 0u;
            }

            std::lock_guard<std::mutex> lock(g_sifHeapMutex);
            uint32_t candidate = kIopHeapBase;
            for (const auto &[addr, size] : g_sifHeapAllocations)
            {
                if (candidate + alignedSize <= addr)
                {
                    break;
                }

                const uint32_t blockEnd = alignIopHeapSize(addr + size);
                if (blockEnd > candidate)
                {
                    candidate = blockEnd;
                }
            }

            if (candidate < kIopHeapBase || candidate + alignedSize > kIopHeapLimit)
            {
                return 0u;
            }

            g_sifHeapAllocations[candidate] = alignedSize;
            g_iopHeapNext = candidate + alignedSize;
            return candidate;
        }

        bool freeSifHeapBlock(uint32_t addr)
        {
            std::lock_guard<std::mutex> lock(g_sifHeapMutex);
            const auto it = g_sifHeapAllocations.find(addr);
            if (it == g_sifHeapAllocations.end())
            {
                return false;
            }

            g_sifHeapAllocations.erase(it);
            if (g_sifHeapAllocations.empty())
            {
                g_iopHeapNext = kIopHeapBase;
            }
            return true;
        }

        void releasePalAspTables()
        {
            g_aspPcmStreams.fill({});
            for (auto &address : g_aspTables)
            {
                if (address)
                    freeSifHeapBlock(address);
                address = 0;
            }
        }

        void resetSifHeapState()
        {
            std::lock_guard<std::mutex> lock(g_sifHeapMutex);
            g_sifHeapAllocations.clear();
            g_iopHeapNext = kIopHeapBase;
        }

        bool isCopyableGuestAddress(uint32_t addr)
        {
            if (addr >= PS2_SCRATCHPAD_BASE && addr < (PS2_SCRATCHPAD_BASE + PS2_SCRATCHPAD_SIZE))
            {
                return true;
            }

            if (addr < 0x20000000u)
            {
                return true;
            }

            if (addr >= 0x20000000u && addr < 0x40000000u)
            {
                return true;
            }

            if (addr >= 0x80000000u && addr < 0xC0000000u)
            {
                return true;
            }

            return false;
        }

        bool canCopyGuestByteRange(const uint8_t *rdram, uint32_t dstAddr, uint32_t srcAddr, uint32_t sizeBytes)
        {
            if (!rdram)
            {
                return false;
            }

            if (sizeBytes == 0u)
            {
                return true;
            }

            for (uint32_t i = 0u; i < sizeBytes; ++i)
            {
                const uint32_t srcByteAddr = srcAddr + i;
                const uint32_t dstByteAddr = dstAddr + i;

                if (!isCopyableGuestAddress(srcByteAddr) || !isCopyableGuestAddress(dstByteAddr))
                {
                    return false;
                }

                const uint8_t *src = getConstMemPtr(rdram, srcByteAddr);
                const uint8_t *dst = getConstMemPtr(rdram, dstByteAddr);
                if (!src || !dst)
                {
                    return false;
                }
            }

            return true;
        }


        bool handleSifInitPacket(uint8_t *rdram, PS2Runtime *runtime, const Ps2SifDmaTransfer& transfer)
        {
            constexpr uint32_t initCommand = 0x80000002u;
            constexpr uint32_t setSregCommand = 0x80000001u;
            if (!runtime || (transfer.attr & 0x40u) == 0 || (transfer.size != 16 && transfer.size != 20))
                return false;

            const auto *source = getConstMemPtr(rdram, transfer.src);
            if (!source)
                return false;
            std::array<uint32_t, 5> request{};
            std::memcpy(request.data(), source, static_cast<size_t>(transfer.size));
            if (request[0] != static_cast<uint32_t>(transfer.size) || request[2] != initCommand)
                return false;

            if (request[3] == 0 && transfer.size == 20)
            {
                const auto physical = request[4] & 0x1FFFFFFFu;
                const auto size = runtime->memory().rdramSize();
                if (physical == 0 || (physical & 15u) || physical > size || size - physical < 32)
                    return false;
                std::lock_guard<std::mutex> lock(g_sifCmdStateMutex);
                g_sifInitReplyAddress = physical;
                return true;
            }
            if (request[3] != 1 || transfer.size != 16)
                return false;

            uint32_t replyAddress;
            {
                std::lock_guard<std::mutex> lock(g_sifCmdStateMutex);
                replyAddress = g_sifInitReplyAddress;
            }
            if (!replyAddress)
                return false;
            // Deliver the IOP's SET_SREG reply via the guest's registered SIF0 handler.
            const std::array<uint32_t, 8> reply{24u, 0u, setSregCommand, 0u, 0u, 1u, 0u, 0u};
            std::memcpy(rdram + replyAddress, reply.data(), sizeof(reply));
            std::cerr << "[sif:init] posted SET_SREG reply at EE 0x" << std::hex << replyAddress << std::dec << "\n";
            return true;
        }


        uint8_t *rpcEeRange(uint8_t *rdram, PS2Runtime &runtime, uint32_t address, uint32_t size)
        {
            const auto physical = address & 0x1FFFFFFFu;
            const auto ramSize = runtime.memory().rdramSize();
            if (!physical || physical > ramSize || size > ramSize - physical)
                return nullptr;
            return rdram + physical;
        }

        void publishPadFramesLocked(uint8_t *rdram, PS2Runtime &runtime)
        {
            if (std::none_of(g_padDmaAreas.begin(), g_padDmaAreas.end(), [](const auto &slot) { return slot.address != 0; }))
                return;
            const auto frame = ++g_padDmaFrame;
            for (size_t index = 0; index < g_padDmaAreas.size(); ++index)
            {
                const auto &slot = g_padDmaAreas[index];
                if (!slot.address)
                    continue;
                auto *area = rpcEeRange(rdram, runtime, slot.address, 256);
                if (!area)
                    continue;
                const std::array<uint8_t, 9> poll{0x01, 0x42};
                std::array<uint8_t, 9> serial{};
                std::array<uint8_t, 128> packet{};
                if (index % kPadRpcSlots == 0 && sio2PollPad(&runtime, index / kPadRpcSlots, poll, serial))
                {
                    packet[1] = slot.mode ? serial[1] : 0x41;
                    std::copy(serial.begin() + 3, serial.end(), packet.begin() + 2);
                    packet[96] = slot.mode ? 8 : 4; // length
                    std::copy(slot.actuatorMap.begin(), slot.actuatorMap.end(), packet.begin() + 40);
                    packet[80] = 4;
                    packet[82] = 7;
                    packet[100] = 2; // modeConfig
                    packet[101] = packet[1]; // modeCurId
                    packet[102] = 3; // model
                    packet[103] = 1; // buttonDataReady
                    packet[104] = 2; // number of modes
                    packet[105] = slot.mode;
                    packet[106] = 2; // number of actuators
                    packet[109] = slot.mode;
                    packet[110] = slot.lock;
                    packet[112] = 6; // stable
                }
                std::memcpy(packet.data() + 88, &frame, sizeof(frame));
                std::memcpy(area + (frame & 1u) * packet.size(), packet.data(), packet.size());
            }
        }

        std::optional<bool> handleIopResetPacket(uint8_t *rdram, PS2Runtime *runtime,
                                                 const Ps2SifDmaTransfer &transfer)
        {
            constexpr uint32_t packetSize = 104;
            constexpr uint32_t resetCommand = 0x80000003u;
            if (!runtime || transfer.size != packetSize || !(transfer.attr & 0x40u))
                return std::nullopt;
            const auto *packet = rpcEeRange(rdram, *runtime, transfer.src, packetSize);
            if (!packet)
                return std::nullopt;
            std::array<uint32_t, 6> header{};
            std::memcpy(header.data(), packet, sizeof(header));
            if (header[2] != resetCommand)
                return std::nullopt;
            if ((header[0] & 0xFFu) != packetSize || header[4] > packetSize - sizeof(header))
                return false;

            const std::string_view argument(reinterpret_cast<const char *>(packet + sizeof(header)), header[4]);
            if (argument != "rom0:UDNL cdrom0:\\IOPRP243.IMG;1" || header[5] != 0)
            {
                std::cerr << "[sif:iop-reset] unsupported request: " << argument << '\n';
                return false;
            }

            // This IOP HLE supports the disc's IOPRP243 image. Validate the ROM directory
            // before resetting the native services represented by FILEIO, CDVDFSV and SIFCMD.
            const auto path = PS2Runtime::getIoPaths().cdRoot / "IOPRP243.IMG";
            std::ifstream image(path, std::ios::binary | std::ios::ate);
            const auto length = image.tellg();
            std::array<uint8_t, 0x130> directory{};
            if (length < static_cast<std::streamoff>(directory.size()) ||
                !image.seekg(0) ||
                !image.read(reinterpret_cast<char *>(directory.data()), directory.size()) ||
                std::memcmp(directory.data(), "RESET", 6) ||
                std::memcmp(directory.data() + 16, "ROMDIR", 7))
                return false;
            size_t end = 0;
            bool sif = false, fileIo = false, cdvd = false, bootSync = false;
            for (size_t i = 0; i < directory.size() && directory[i]; i += 16)
            {
                const auto *entry = directory.data() + i;
                uint32_t size;
                std::memcpy(&size, entry + 12, sizeof(size));
                if (end > static_cast<uint64_t>(length) ||
                    size > static_cast<uint64_t>(length) - end)
                    return false;
                end += (static_cast<uint64_t>(size) + 15) & ~uint64_t{15};
                sif |= size && std::memcmp(entry, "SIFCMD", 7) == 0;
                fileIo |= size && std::memcmp(entry, "FILEIO", 7) == 0;
                cdvd |= size && std::memcmp(entry, "CDVDFSV", 8) == 0;
                bootSync |= size && std::memcmp(entry, "EESYNC", 7) == 0;
            }
            if (!sif || !fileIo || !cdvd || !bootSync)
                return false;

            {
                std::lock_guard<std::mutex> lock(g_sifCmdStateMutex);
                g_sifInitReplyAddress = 0;
                g_sifSregs.clear();
                g_hostRpcServers.fill(0);
                g_sio2Loaded = false;
                g_padmanLoaded = false;
                g_padDmaAreas.fill({});
                g_padDmaFrame = 0;
                g_mcmanLoaded = false;
                g_mcservLoaded = false;
                g_libsdLoaded = false;
                g_aspLoaded = false;
                g_aspTables.fill(0);
                g_aspPcmStreams.fill({});
                resetSifHeapState();
                g_sifRegs[kSifRegBootStatus] = 0;
                g_iopBootPending = true;
            }
            setSio2Started(false);
            resetAudioStubState();
            R5900Context cd{};
            SET_GPR_U32(&cd, 4, 2);
            sceCdInit(rdram, &cd, runtime);
            std::cerr << "[sif:iop-reset] initialized native services for " << argument << '\n';
            return true;
        }

        uint32_t findPalEeRpcServer(uint8_t *rdram, PS2Runtime &runtime, uint32_t service)
        {
            // The PAL game's SifSetRpcQueue links queues at RPC state + 0x28.
            constexpr uint32_t queueHeadAddress = 0x004DF3E8u;
            const auto readWord = [&](uint32_t address)
            {
                uint32_t word = 0;
                if (const auto *bytes = rpcEeRange(rdram, runtime, address, sizeof(word)))
                    std::memcpy(&word, bytes, sizeof(word));
                return word;
            };
            auto queue = readWord(queueHeadAddress);
            for (unsigned q = 0; queue && q < 32; ++q)
            {
                if (!rpcEeRange(rdram, runtime, queue, 0x18))
                    break;
                auto server = readWord(queue + 8);
                for (unsigned entry = 0; server && entry < 32; ++entry)
                {
                    if (!rpcEeRange(rdram, runtime, server, 0x3C))
                        break;
                    if (readWord(server) == service)
                        return server;
                    server = readWord(server + 0x38);
                }
                queue = readWord(queue + 0x14);
            }
            return 0;
        }

        constexpr uint32_t palAspEeService = 0x80000605u;
        constexpr uint32_t palAspEeServerEntry = 0x002B9218u;
        constexpr uint32_t palAspLoadBank = 0x00400A46u;
        constexpr uint32_t palAspOpenSample = 0x00400A78u;
        constexpr uint32_t palAspOpenStream = 0x00400A79u;
        constexpr uint32_t palAspQueryState = 0x00050F2Eu;
        constexpr uint32_t palAspQueryStateSize = 0x50Cu;
        constexpr uint32_t palAspEeCallback = 0x002B91A8u;

        uint8_t *palAspEeBuffer(uint8_t *rdram, PS2Runtime &runtime, uint32_t server)
        {
            const auto *record = rpcEeRange(rdram, runtime, server, 12);
            if (!record || !runtime.hasFunction(palAspEeCallback))
                return nullptr;
            uint32_t callback, address;
            std::memcpy(&callback, record + 4, sizeof(callback));
            std::memcpy(&address, record + 8, sizeof(address));
            // The PAL handlers access the packet at this fixed EE address.
            constexpr uint32_t palAspEePacket = 0x004D4000u;
            if (callback != palAspEeCallback || address != palAspEePacket)
                return nullptr;
            return rpcEeRange(rdram, runtime, address, 24);
        }

        uint32_t preparePalAspTables(uint8_t *rdram, PS2Runtime &runtime, const uint8_t *packet)
        {
            const auto readCount = [&](uint32_t offset)
            {
                int32_t count;
                std::memcpy(&count, packet + offset, sizeof(count));
                return static_cast<int64_t>(count);
            };
            // The original checks the 128-byte stream directory field in routine 0x6A90.
            if (!std::memchr(packet + 0xB8, 0, 0x80))
                return 0x302u;
            const auto streamCount = std::max(readCount(0x18), readCount(0x1C));
            const auto transfers = readCount(0x14);
            // Entry sizes from PAL routines 0x5460, 0x44B0, 0x12E0, 0x6B1C and 0x81D0.
            const std::array<int64_t, g_aspTables.size()> sizes{
                (streamCount < 0 ? -streamCount : streamCount) * 12,
                (streamCount + 10) * 16,
                transfers * 112,
                streamCount * 120,
                readCount(0x20) * 124,
                readCount(0x24) * 124,
                transfers > 0 ? (transfers + 2) * 8 : 0,
                transfers > 0 ? (transfers + 2) * 4 : 0,
                readCount(0x08) * 28,
            };
            constexpr uint32_t allocationFailed = 3;
            uint32_t total = 0;
            for (const auto size : sizes)
            {
                if (size < 0 || size > kIopHeapLimit - kIopHeapBase - total)
                    return allocationFailed;
                total += static_cast<uint32_t>(size);
            }

            for (size_t i = 0; i < sizes.size(); ++i)
            {
                const auto size = static_cast<uint32_t>(sizes[i]);
                if (!size)
                    continue;
                g_aspTables[i] = allocateSifHeapBlock(size);
                auto *table = rpcEeRange(rdram, runtime, g_aspTables[i], size);
                if (!table)
                {
                    releasePalAspTables();
                    return allocationFailed;
                }
                std::memset(table, 0, size);
            }
            if (std::getenv("DAWN_TRACE_ASP_WAIT"))
                std::cerr << "[sif:libasps2] reserved " << total << " bytes of ASP tables\n";
            return 0;
        }

        // Native services reply through the guest SIF0 handler.
        std::optional<bool> handleHostRpc(uint8_t *rdram, PS2Runtime *runtime,
                                           std::span<const Ps2SifDmaTransfer> transfers)
        {
            constexpr uint32_t rpcEnd = 0x80000008u;
            constexpr uint32_t rpcBind = 0x80000009u;
            constexpr uint32_t rpcCall = 0x8000000Au;
            constexpr uint32_t bufferOffset = 0x100u;
            constexpr uint32_t bufferSize = 0x800u;
            if (!runtime || transfers.empty())
                return std::nullopt;
            const auto &last = transfers.back();
            if (last.size != 64 || !(last.attr & 0x40u))
                return std::nullopt;
            const auto *packet = rpcEeRange(rdram, *runtime, last.src, 64u);
            if (!packet)
                return std::nullopt;
            std::array<uint32_t, 16> request{};
            std::memcpy(request.data(), packet, sizeof(request));
            const auto command = request[2];
            if (command == rpcCall && (request[8] == 0x00400082u || request[8] == 0x00400685u) &&
                std::getenv("DAWN_TRACE_ASP_WAIT"))
            {
                std::cerr << "[sif:asp-packet] operation=0x" << std::hex << request[8]
                          << " server=0x" << request[13] << " client=0x" << request[7]
                          << std::dec << " mode=" << request[12] << '\n';
            }
            if ((request[0] & 0xFFu) != 64u ||
                (command != rpcBind && command != rpcCall))
                return std::nullopt;

            enum Service : size_t { FileIo, CdInit, CdScmd, IopHeap, LoadFile, PadMain, PadAux, McServ, CdSearch, Asp };
            size_t service;
            uint32_t replyAddress, server;
            {
                std::lock_guard<std::mutex> lock(g_sifCmdStateMutex);
                const auto &keys = command == rpcBind ? hostRpcServices : g_hostRpcServers;
                const auto key = request[command == rpcBind ? 8 : 13];
                if (!key)
                    return std::nullopt;
                const auto match = std::find(keys.begin(), keys.end(), key);
                if (match == keys.end())
                    return std::nullopt;
                service = static_cast<size_t>(match - keys.begin());
                if ((service == PadMain || service == PadAux) && !g_padmanLoaded)
                    return std::nullopt;
                if ((service == McServ && !g_mcservLoaded) || (service == Asp && !g_aspLoaded))
                    return std::nullopt;
                replyAddress = g_sifInitReplyAddress;
                server = g_hostRpcServers[service];
            }
            auto *replyBuffer = rpcEeRange(rdram, *runtime, replyAddress, 64u);
            if (!replyBuffer || !rpcEeRange(rdram, *runtime, request[7], 40u))
                return false;

            if (command == rpcBind && !server)
            {
                std::lock_guard<std::mutex> lock(g_sifCmdStateMutex);
                auto &serviceServer = g_hostRpcServers[service];
                if (!serviceServer)
                    serviceServer = allocateSifHeapBlock(bufferOffset + (service == FileIo || service == LoadFile || service >= PadMain ? bufferSize : 16u));
                server = serviceServer;
                if (!server)
                    return false;
            }
            const auto serverBuffer = server + bufferOffset;
            if (command == rpcCall)
            {
                const auto sendSize = request[9];
                const auto receiveSize = request[11];
                if (service == Asp && std::getenv("DAWN_TRACE_ASP_WAIT"))
                {
                    std::cerr << "[sif:libasps2] operation=0x" << std::hex << request[8] << std::dec
                              << " send=" << sendSize << " receive=" << receiveSize
                              << " mode=" << request[12] << " transfers=" << transfers.size() << '\n';
                }

                const bool aspShutdown = service == Asp && request[8] == 0x202u;
                const bool aspClearEffect = service == Asp && request[8] == 0x00400173u;
                const bool aspOutputMode = service == Asp && request[8] == 0x0040072Cu;
                const bool aspStopStream = service == Asp && request[8] == 0x00400082u;
                const bool aspStreamStatus = service == Asp && request[8] == 0x00400685u;
                if (service == CdInit && receiveSize != 0 && receiveSize != 16)
                    return false;
                const bool aspCreatePcm = service == Asp && request[8] == 0x07000A7Du;
                const bool aspMediaOpen = service == Asp &&
                    (request[8] == palAspLoadBank || request[8] == palAspOpenSample || request[8] == palAspOpenStream);
                const bool aspStreamBatch = service == Asp && request[8] == 0x7C40012Fu;
                const bool aspQueryState = service == Asp && request[8] == palAspQueryState;
                const bool aspNoReplyPayload = aspShutdown || aspStopStream || aspClearEffect || aspStreamBatch;

                const uint8_t *arguments = nullptr;
                uint32_t argumentAddress = 0;
                for (const auto &transfer : transfers.first(transfers.size() - 1))
                {
                    if (transfer.dest == serverBuffer && transfer.size > 0 &&
                        static_cast<uint32_t>(transfer.size) >= sendSize && sendSize <= bufferSize)
                    {
                        arguments = rpcEeRange(rdram, *runtime, transfer.src, sendSize);
                        argumentAddress = transfer.src;
                        break;
                    }
                }
                if (service == Asp && arguments && std::getenv("DAWN_TRACE_ASP_WAIT"))
                {
                    if (request[8] == 0x07000A7Du && sendSize == 28)
                    {
                        std::array<uint32_t, 7> stream{};
                        std::memcpy(stream.data(), arguments, sizeof(stream));
                        std::cerr << "[sif:asp-pcm-create] callback=0x" << std::hex << stream[0]
                                  << std::dec << " format=" << stream[1] << " channels=" << stream[2]
                                  << " frames=" << stream[3] << " bytes=" << stream[4]
                                  << " rate=" << stream[5] << " userdata=" << stream[6] << '\n';
                    }
                    else if (request[8] == 0x7C40012Fu && sendSize == 1988)
                    {
                        // LIBASPS2 applies its packed stream controls after the voice records.
                        constexpr size_t streamStart = 0x604;
                        constexpr size_t streamStride = 0x1C;
                        for (size_t offset = streamStart; offset + streamStride <= sendSize; offset += streamStride)
                        {
                            std::array<uint32_t, 7> stream{};
                            std::memcpy(stream.data(), arguments + offset, sizeof(stream));
                            if (stream[5] & 0x1010u)
                                std::cerr << "[sif:asp-pcm-control] slot=" << (offset - streamStart) / streamStride
                                          << " flags=0x" << std::hex << stream[5]
                                          << " value=0x" << stream[1] << std::dec << '\n';
                        }
                    }
                }
                const auto rejectAspDma = [&](const char *reason)
                {
                    std::cerr << "[sif:asp-dma] command=0x" << std::hex << request[8]
                              << " ee_address=0x" << argumentAddress
                              << " ee_result=0x" << request[10]
                              << std::dec << " size=" << sendSize << " result_size=" << receiveSize
                              << " dma_status=0 reason=" << reason << '\n';
                    return false;
                };
                if (aspNoReplyPayload && receiveSize != 0)
                    return rejectAspDma("unexpected-result");
                if (service != CdInit && !aspNoReplyPayload && receiveSize < 4)
                    return service == Asp ? rejectAspDma("short-result") : false;
                auto *result = aspQueryState && receiveSize == palAspQueryStateSize ?
                    rpcEeRange(rdram, *runtime, request[10], receiveSize)
                    : (aspCreatePcm || aspMediaOpen) && receiveSize == 8 ? rpcEeRange(rdram, *runtime, request[10], 8)
                    : receiveSize ? rpcEeRange(rdram, *runtime, request[10], service == CdInit ? 16 : service == McServ && receiveSize == 12 ? 12 : service >= PadMain && receiveSize == 128 ? 128 : service == LoadFile && receiveSize == 8 ? 8 : 4) : nullptr;
                if (receiveSize && !result)
                    return service == Asp ? rejectAspDma("invalid-result-address") : false;

                if (service == CdInit)
                {
                    if (request[8] != 0 || !arguments || sendSize != 4)
                        return false;
                    uint32_t mode;
                    std::memcpy(&mode, arguments, sizeof(mode));
                    R5900Context io{};
                    SET_GPR_U32(&io, 4, mode);
                    sceCdInit(rdram, &io, runtime);
                    const std::array<uint32_t, 4> response{getRegU32(&io, 2), 0, 0, 0};
                    if (result)
                        std::memcpy(result, response.data(), sizeof(response));
                    std::cerr << "[sif:cdinit] mode=" << mode << " result=" << response[0] << '\n';
                }
                else if (service == LoadFile)
                {
                    if (request[8] == 0xFF && sendSize == 0 && receiveSize == 4)
                    {
                        // LOADFILE's version word at .data+0xC in the PAL disc's IOPRP243.
                        constexpr uint32_t version = 0x30333432u;
                        std::memcpy(result, &version, sizeof(version));
                        std::cerr << "[sif:loadfile] version=2430\n";
                    }
                    else
                    {
                        if (receiveSize != 8)
                            return false;
                        std::array<int32_t, 2> response{-1, 0};
                        std::string_view path;
                        if (arguments && request[8] == 0 && sendSize == 512)
                        {
                            const auto *name = reinterpret_cast<const char *>(arguments + 8);
                            if (const auto *end = static_cast<const char *>(std::memchr(name, 0, 252)))
                                path = std::string_view(name, end - name);
                        }
                        struct NativeModule
                        {
                            std::string_view path;
                            const char *filename;
                            std::string_view identity;
                            int32_t id;
                            bool *loaded;
                            const bool *dependency;
                        };
                        const NativeModule modules[] = {
                            {"cdrom0:\\SIO2MAN.IRX;1", "SIO2MAN.IRX", {"\x05\x02" "sio2man\0", 10}, 0x100, &g_sio2Loaded, nullptr},
                            {"cdrom0:\\PADMAN.IRX;1", "PADMAN.IRX", {"\x03\x04" "padman\0", 9}, 0x101, &g_padmanLoaded, &g_sio2Loaded},
                            {"cdrom0:\\MCMAN.IRX;1", "MCMAN.IRX", {"\x20\x02" "mcman\0", 8}, 0x102, &g_mcmanLoaded, &g_sio2Loaded},
                            {"cdrom0:\\MCSERV.IRX;1", "MCSERV.IRX", {"\x0F\x02" "mcserv\0", 9}, 0x103, &g_mcservLoaded, &g_mcmanLoaded},
                            {"cdrom0:\\LIBSD.IRX;1", "LIBSD.IRX", {"\x04\x01" "Sound_Device_Library\0", 23}, 0x104, &g_libsdLoaded, nullptr},
                            {"cdrom0:\\LIBASPS2.IRX;1", "LIBASPS2.IRX", {"\x00\x02" "Mpas_IOP_Driver\0", 18}, 0x105, &g_aspLoaded, &g_libsdLoaded},
                        };
                        for (const auto &native : modules)
                        {
                            if (path != native.path)
                                continue;
                            std::ifstream module(PS2Runtime::getIoPaths().cdRoot / native.filename, std::ios::binary);
                            std::array<char, 0xA3> header{};
                            if (module.read(header.data(), header.size()) &&
                                std::memcmp(header.data(), "\x7f" "ELF\x01\x01\x01", 7) == 0 &&
                                std::memcmp(header.data() + 16, "\x80\xff\x08\x00", 4) == 0 &&
                                std::memcmp(header.data() + 0x8c, native.identity.data(), native.identity.size()) == 0)
                            {
                                std::lock_guard<std::mutex> lock(g_sifCmdStateMutex);
                                if (!native.dependency || *native.dependency)
                                {
                                    if (!*native.loaded)
                                    {
                                        R5900Context io{};
                                        switch (native.id)
                                        {
                                        case 0x100: setSio2Started(true); break;
                                        case 0x101: scePadInit(rdram, &io, runtime); break;
                                        case 0x102: sceMcInit(rdram, &io, runtime); break;
                                        case 0x104: sceSdRemoteInit(rdram, &io, runtime); break;
                                        }
                                        *native.loaded = true;
                                    }
                                    response = {native.id, 0};
                                }
                            }
                            break;
                        }
                        static std::atomic<unsigned> samples{0};
                        if (samples.fetch_add(1, std::memory_order_relaxed) < 12)
                            std::cerr << "[sif:loadfile] procedure=" << request[8]
                                      << " path=" << path << " result=" << response[0] << '\n';
                        std::memcpy(result, response.data(), sizeof(response));
                    }
                }
                else if (service == McServ)
                {
                    if (receiveSize != 4 && receiveSize != 12)
                        return false;
                    // Extended libmc initializes with a status word and two module versions.
                    const auto operation = request[8];
                    std::array<int32_t, 3> response = operation == 0xFE && receiveSize == 12
                        ? std::array<int32_t, 3>{0, 0x20F, 0x220}
                        : std::array<int32_t, 3>{-1, 0, 0};
                    if (operation == 0x01 && receiveSize == 4 && arguments && sendSize == 48)
                    {
                        std::array<uint32_t, 12> descriptor{};
                        std::memcpy(descriptor.data(), arguments, sizeof(descriptor));
                        std::array<int32_t, 48> infoPacket{};
                        auto *destination = rpcEeRange(rdram, *runtime, descriptor[7], sizeof(infoPacket));
                        if (!destination)
                            return false;

                        const auto info = queryMemoryCardInfo(static_cast<int32_t>(descriptor[1]),
                                                              static_cast<int32_t>(descriptor[2]));
                        infoPacket[0] = descriptor[5] ? info.type : 0;
                        infoPacket[1] = descriptor[4] ? info.freeClusters : 0;
                        infoPacket[36] = descriptor[3] ? info.formatted : 0;
                        std::memcpy(destination, infoPacket.data(), sizeof(infoPacket));
                        response[0] = info.result;
                    }
                    else if ((operation == 0x02 || operation == 0x0C || operation == 0x0D || operation == 0x0F) && receiveSize == 4 && arguments && sendSize == 1044)
                    {
                        std::array<uint32_t, 5> descriptor{};
                        std::memcpy(descriptor.data(), arguments, sizeof(descriptor));
                        constexpr size_t pathCapacity = 1024;
                        const auto *path = reinterpret_cast<const char *>(arguments + sizeof(descriptor));
                        const auto *pathEnd = std::find(path, path + pathCapacity, '\0');
                        if (pathEnd == path + pathCapacity)
                            return false;

                        const auto port = static_cast<int32_t>(descriptor[0]);
                        const auto slot = static_cast<int32_t>(descriptor[1]);
                        const std::string name(path, pathEnd);
                        if (operation == 0x02)
                        {
                            constexpr uint32_t createDirectoryMode = 0x40;
                            const auto flags = descriptor[2];
                            response[0] = flags == createDirectoryMode
                                ? createMemoryCardDirectory(port, slot, name)
                                : openMemoryCardFile(port, slot, name, flags);
                        }
                        else if (operation == 0x0D)
                        {
                            const auto maxEntries = descriptor[3];
                            if (maxEntries > UINT32_MAX / kMemoryCardDirectoryEntryBytes)
                                return false;
                            const auto bytes = maxEntries * kMemoryCardDirectoryEntryBytes;
                            auto *table = bytes && descriptor[4]
                                ? rpcEeRange(rdram, *runtime, descriptor[4], bytes) : nullptr;
                            if (bytes && !table)
                                return false;
                            response[0] = listMemoryCardDirectory(port, slot, name, descriptor[2],
                                table ? std::span<uint8_t>(table, bytes) : std::span<uint8_t>{});
                        }
                        else if (operation == 0x0F)
                        {
                            response[0] = deleteMemoryCardEntry(port, slot, name);
                        }
                        else
                        {
                            auto *destination = descriptor[4]
                                ? rpcEeRange(rdram, *runtime, descriptor[4], pathCapacity) : nullptr;
                            if (descriptor[4] && !destination)
                                return false;
                            std::string currentDir;
                            response[0] = changeMemoryCardDirectory(port, slot, name, currentDir);
                            if (destination)
                            {
                                std::memset(destination, 0, pathCapacity);
                                std::memcpy(destination, currentDir.data(), std::min(currentDir.size(), pathCapacity - 1));
                            }
                        }
                    }
                    else if ((operation == 0x03 || operation == 0x0A) && receiveSize == 4 && arguments && sendSize == 48)
                    {
                        int32_t fd = 0;
                        std::memcpy(&fd, arguments, sizeof(fd));
                        response[0] = operation == 0x03 ? closeMemoryCardFile(fd) : flushMemoryCardFile(fd);
                    }
                    else if (operation == 0x05 && receiveSize == 4 && arguments && sendSize == 48)
                    {
                        std::array<uint32_t, 8> descriptor{};
                        std::memcpy(descriptor.data(), arguments, sizeof(descriptor));
                        const auto size = static_cast<int32_t>(descriptor[3]);
                        if (size < 0)
                            return false;
                        auto *destination = size ? rpcEeRange(rdram, *runtime, descriptor[6], size) : nullptr;
                        auto *alignment = rpcEeRange(rdram, *runtime, descriptor[7], 2 * sizeof(uint32_t));
                        if ((size && !destination) || !alignment)
                            return false;
                        response[0] = readMemoryCardFile(static_cast<int32_t>(descriptor[0]),
                            destination ? std::span(destination, static_cast<size_t>(size)) : std::span<uint8_t>{});
                        // Synchronous host reads include the unaligned ends. Clear both
                        // lengths so the guest completion callback has no bytes to copy.
                        std::memset(alignment, 0, 2 * sizeof(uint32_t));
                    }
                    else if (operation == 0x06 && receiveSize == 4 && arguments && sendSize == 48)
                    {
                        std::array<uint32_t, 8> descriptor{};
                        std::memcpy(descriptor.data(), arguments, sizeof(descriptor));
                        const auto bodySize = static_cast<int32_t>(descriptor[3]);
                        const auto prefixSize = descriptor[5];
                        constexpr uint32_t maxInlineBytes = 16;
                        if (bodySize < 0 || prefixSize > maxInlineBytes ||
                            bodySize > INT32_MAX - static_cast<int32_t>(prefixSize))
                            return false;
                        const auto *body = bodySize != 0 ? rpcEeRange(rdram, *runtime, descriptor[6], bodySize) : nullptr;
                        if (bodySize != 0 && !body)
                            return false;
                        response[0] = writeMemoryCardFile(static_cast<int32_t>(descriptor[0]),
                            std::span(arguments + sizeof(descriptor), prefixSize),
                            body ? std::span(body, static_cast<size_t>(bodySize)) : std::span<const uint8_t>{});
                    }
                    std::memcpy(result, response.data(), receiveSize);
                    static const bool traceMcServ = std::getenv("DAWN_TRACE_MCSERV") != nullptr;
                    static std::atomic<unsigned> samples{0};
                    static std::array<std::atomic<unsigned>, 256> operationSamples{};
                    if (samples.fetch_add(1, std::memory_order_relaxed) < 16 ||
                        (traceMcServ && operation < operationSamples.size() &&
                         operationSamples[operation].fetch_add(1, std::memory_order_relaxed) < 8))
                        std::cerr << "[sif:mcserv] operation=0x" << std::hex << operation
                                  << std::dec << " send=" << sendSize << " receive=" << receiveSize
                                  << " result=" << response[0] << '\n';
                    // TODO: Forward save-file commands to the native filesystem backend.
                }
                else if (service == PadMain || service == PadAux)
                {
                    if (service != PadMain || request[8] != 1 || sendSize != 128 ||
                        receiveSize != 128 || !arguments)
                        return false;
                    std::array<uint32_t, 32> response{};
                    std::memcpy(response.data(), arguments, sizeof(response));
                    R5900Context pad{};
                    const auto operation = response[0];
                    switch (operation)
                    {
                    case 0x01: // Open and seed the caller's two status frames.
                    {
                        const auto port = response[1];
                        const auto address = response[4];
                        const auto slot = response[2];
                        if (port >= kPadRpcPorts || slot >= kPadRpcSlots || !address || (address & 63u))
                            break;
                        auto *area = rpcEeRange(rdram, *runtime, address, 256);
                        if (!area)
                            break;
                        std::lock_guard<std::mutex> lock(g_sifCmdStateMutex);
                        std::memset(area, 0, 256);
                        g_padDmaAreas[port * kPadRpcSlots + slot] = PadRpcSlot{address};
                        publishPadFramesLocked(rdram, *runtime);
                        response[5] = 0; // No IOP buffer address is exposed by the native backend.
                        SET_GPR_U32(&pad, 2, 1);
                        break;
                    }
                    case 0x06: // Set main mode.
                    case 0x08: // Set actuator alignment.
                    {
                        if (response[1] != 0 || response[2] != 0)
                            break;
                        std::lock_guard<std::mutex> lock(g_sifCmdStateMutex);
                        auto &slot = g_padDmaAreas[0];
                        if (!slot.address)
                            break;
                        if (operation == 0x06)
                        {
                            if (response[3] > 1 || response[4] > 3)
                                break;
                            slot.mode = static_cast<uint8_t>(response[3]);
                            slot.lock = static_cast<uint8_t>(response[4]);
                        }
                        else
                        {
                            std::memcpy(slot.actuatorMap.data(), arguments + 12, slot.actuatorMap.size());
                        }
                        publishPadFramesLocked(rdram, *runtime);
                        SET_GPR_U32(&pad, 2, 1);
                        break;
                    }
                    case 0x0E:
                        if (response[1] < kPadRpcPorts && response[2] < kPadRpcSlots)
                        {
                            std::lock_guard<std::mutex> lock(g_sifCmdStateMutex);
                            g_padDmaAreas[response[1] * kPadRpcSlots + response[2]] = {};
                            SET_GPR_U32(&pad, 2, 1);
                        }
                        break;
                    case 0x10: // Initialize and clear the optional pair of slot status buffers.
                        if (response[4])
                        {
                            auto *slots = rpcEeRange(rdram, *runtime, response[4], 256);
                            if (!slots)
                                return false;
                            std::memset(slots, 0, 256);
                        }
                        {
                            std::lock_guard<std::mutex> lock(g_sifCmdStateMutex);
                            g_padDmaAreas.fill({});
                            g_padDmaFrame = 0;
                        }
                        scePadInit(rdram, &pad, runtime);
                        break;
                    case 0x12:
                        SET_GPR_U32(&pad, 2, 0x403);
                        break;
                    case 0x0C:
                        scePadGetPortMax(rdram, &pad, runtime);
                        break;
                    case 0x0D:
                        SET_GPR_U32(&pad, 4, response[1]);
                        scePadGetSlotMax(rdram, &pad, runtime);
                        break;
                    case 0x0F:
                        {
                            std::lock_guard<std::mutex> lock(g_sifCmdStateMutex);
                            g_padDmaAreas.fill({});
                        }
                        scePadEnd(rdram, &pad, runtime);
                        break;
                    default:
                        // TODO: Route remaining controller commands, including motor output.
                        break;
                    }
                    response[3] = getRegU32(&pad, 2);
                    std::memcpy(result, response.data(), sizeof(response));
                    static std::atomic<unsigned> samples{0};
                    if (samples.fetch_add(1, std::memory_order_relaxed) < 16)
                        std::cerr << "[sif:padman] operation=0x" << std::hex << operation
                                  << " result=0x" << response[3] << " port=0x" << response[1]
                                  << " slot=0x" << response[2] << " arg4=0x" << response[4] << std::dec << '\n';
                }
                else if (service == IopHeap)
                {
                    if (receiveSize != 4 || sendSize != 4 || !arguments)
                        return false;
                    uint32_t argument;
                    std::memcpy(&argument, arguments, sizeof(argument));
                    uint32_t value;
                    if (request[8] == 1)
                        value = argument <= kIopHeapLimit - kIopHeapBase ? allocateSifHeapBlock(argument) : 0;
                    else if (request[8] == 2)
                        value = freeSifHeapBlock(argument) ? 0u : UINT32_MAX;
                    else
                        return false;
                    std::memcpy(result, &value, sizeof(value));
                    static std::atomic<unsigned> samples{0};
                    if (samples.fetch_add(1, std::memory_order_relaxed) < 12)
                        std::cerr << "[sif:iop-heap] procedure=" << request[8] << " result=0x"
                                  << std::hex << value << std::dec << '\n';
                }
                else if (service == Asp)
                {
                    if (aspShutdown)
                    {
                        if (sendSize != 0)
                            return rejectAspDma("invalid-shutdown-packet");
                        std::lock_guard<std::mutex> lock(g_sifCmdStateMutex);
                        releasePalAspTables();
                        resetPalAspSpu2();
                        std::cerr << "[sif:libasps2] completed shutdown"
                                  << " mode=" << request[12] << " packet=0x" << std::hex << request[5]
                                  << " client=0x" << request[7] << std::dec << '\n';
                    }
                    else if (aspMediaOpen)
                    {
                        if (!arguments || sendSize == 0 || receiveSize != 8)
                            return rejectAspDma("invalid-media-open-packet");

                        // PAL 0x70D0, 0x8844 and 0x8D00 return status plus a handle.
                        // File-backed ASP media has no native decoder/loader yet.
                        const auto pathLimit = request[8] == palAspLoadBank ? 128u : 127u;
                        const bool terminated = std::memchr(arguments, 0, std::min(sendSize, pathLimit)) != nullptr;
                        const uint32_t status = !terminated ? 0x302u
                            : request[8] == palAspLoadBank ? 0x300u : 0x301u;
                        const std::array<uint32_t, 2> response{status, UINT32_MAX};
                        std::memcpy(result, response.data(), sizeof(response));
                        if (std::getenv("DAWN_TRACE_ASP_WAIT"))
                            std::cerr << "[sif:asp-media] command=0x" << std::hex << request[8]
                                      << " ee_address=0x" << argumentAddress << " ee_result=0x" << request[10]
                                      << " rpc_status=0x" << status << std::dec << " size=" << sendSize
                                      << " result_size=" << receiveSize << '\n';
                    }
                    else if (aspCreatePcm)
                    {
                        if (!arguments || sendSize != 28 || receiveSize != 8)
                            return rejectAspDma("invalid-pcm-create-packet");

                        std::array<uint32_t, 7> stream{};
                        std::memcpy(stream.data(), arguments, sizeof(stream));
                        std::array<uint32_t, 2> response{0x301u, UINT32_MAX};
                        // The PAL intro uses PCM16 stereo, 256 sampleframes per block at 48 kHz.
                        if (stream[1] == 2 && stream[2] == 2 && stream[3] == 256 &&
                            stream[4] == 1024 && stream[5] == 48000 && runtime->hasFunction(stream[0]))
                        {
                            std::lock_guard<std::mutex> lock(g_sifCmdStateMutex);
                            const auto slot = std::find_if(g_aspPcmStreams.begin(), g_aspPcmStreams.end(),
                                [](const auto &entry) { return entry.callback == 0; });
                            if (slot != g_aspPcmStreams.end())
                            {
                                *slot = {stream[0], stream[6], false};
                                response = {0, aspPcmHandleBase + static_cast<uint32_t>(slot - g_aspPcmStreams.begin())};
                            }
                            else
                                response[0] = 0x303u;
                        }
                        std::memcpy(result, response.data(), sizeof(response));
                    }
                    else if (aspQueryState)
                    {
                        if (sendSize != 0 || receiveSize != palAspQueryStateSize)
                            return rejectAspDma("invalid-state-query-packet");

                        // PAL 0x1AAC returns two SPU2 ENDX words, a stream-active
                        // mask, then voice and stream records. Native PCM tracks
                        // stream activity; voice ENDX events and positions are unmodeled.
                        std::array<uint32_t, palAspQueryStateSize / sizeof(uint32_t)> response{};
                        {
                            std::lock_guard<std::mutex> lock(g_sifCmdStateMutex);
                            for (size_t slot = 0; slot < g_aspPcmStreams.size(); ++slot)
                            {
                                if (g_aspPcmStreams[slot].startRequested)
                                    response[2] |= 1u << slot;
                            }
                        }
                        std::memcpy(result, response.data(), sizeof(response));
                    }
                    else if (aspStreamBatch)
                    {
                        if (!arguments || sendSize != aspStreamPacketStart +
                                g_aspPcmStreams.size() * aspStreamRecordBytes)
                            return rejectAspDma("invalid-stream-batch-packet");
                        // The guest sends regular voice/stream updates, including
                        // frames with no control for a native PCM stream.
                        std::lock_guard<std::mutex> lock(g_sifCmdStateMutex);
                        for (size_t slot = 0; slot < g_aspPcmStreams.size(); ++slot)
                        {
                            auto &stream = g_aspPcmStreams[slot];
                            if (!stream.callback)
                                continue;
                            std::array<uint32_t, 7> record{};
                            std::memcpy(record.data(), arguments + aspStreamPacketStart +
                                slot * aspStreamRecordBytes, sizeof(record));
                            if ((record[5] & 0x1000u) && (record[1] & 0x10000000u))
                            {
                                // PCM is pulled from the active stream by the host audio consumer.
                                stream.startRequested = true;
                            }
                        }
                    }
                    else if (aspClearEffect || aspOutputMode)
                    {
                        if (!arguments || sendSize != 4 || (aspOutputMode && receiveSize != 4))
                            return rejectAspDma("invalid-output-packet");
                        if (aspClearEffect)
                        {
                            clearPalAspEffect();
                        }
                        else
                        {
                            uint32_t mode;
                            std::memcpy(&mode, arguments, sizeof(mode));
                            const auto status = setPalAspOutputMode(mode);
                            std::memcpy(result, &status, sizeof(status));
                        }
                    }
                    else if (aspStopStream || aspStreamStatus)
                    {
                        if (!arguments || sendSize != 4 || (aspStreamStatus && receiveSize != 4))
                            return rejectAspDma("invalid-stream-packet");
                        uint32_t handle;
                        std::memcpy(&handle, arguments, sizeof(handle));
                        const auto slot = handle - aspPcmHandleBase;
                        if (aspStopStream && slot < g_aspPcmStreams.size())
                        {
                            std::lock_guard<std::mutex> lock(g_sifCmdStateMutex);
                            g_aspPcmStreams[slot] = {};
                        }
                        // TODO: Expose the original playback status with a verified guest consumer.
                        constexpr uint32_t inactiveStream = 0;
                        if (aspStreamStatus)
                            std::memcpy(result, &inactiveStream, sizeof(inactiveStream));
                    }
                    else
                    {
                        if (request[8] != 0x13800601u)
                            return rejectAspDma("unhandled-command");
                        if (!arguments || sendSize != 0x138 || receiveSize != 4)
                            return rejectAspDma("invalid-start-packet");
                        PS2Runtime::GuestExecutionScope guestExecution(runtime);
                        auto peer = findPalEeRpcServer(rdram, *runtime, palAspEeService);
                        // The PAL init stores the server thread ID before StartThread.
                        // Let the guest scheduler run its registration before rejecting the start.
                        constexpr uint32_t palAspServerThreadId = 0x004716BCu;
                        const auto *threadWord = rpcEeRange(rdram, *runtime, palAspServerThreadId, 4);
                        int32_t serverThread = 0;
                        if (threadWord)
                            std::memcpy(&serverThread, threadWord, sizeof(serverThread));
                        const auto bindStart = std::chrono::steady_clock::now();
                        // The PAL server publishes before entering its RPC sleep loop.
                        // Give that runnable thread the EE independently of host scheduling latency.
                        while (!peer && !runtime->isStopRequested() &&
                               ps2_syscalls::isGuestThreadRunnable(serverThread, palAspEeServerEntry))
                        {
                            {
                                PS2Runtime::GuestExecutionReleaseScope release(runtime);
                                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                            }
                            peer = findPalEeRpcServer(rdram, *runtime, palAspEeService);
                        }
                        const bool bound = palAspEeBuffer(rdram, *runtime, peer) != nullptr;
                        if (std::getenv("DAWN_TRACE_ASP_WAIT"))
                            std::cerr << "[sif:asp-bind] thread=" << serverThread
                                      << " wait_us=" << std::chrono::duration_cast<std::chrono::microseconds>(
                                             std::chrono::steady_clock::now() - bindStart).count()
                                      << " queue=0x" << std::hex << runtime->memory().read32(0x004DF3E8u)
                                      << " peer=0x" << peer << std::dec << '\n';
                        uint32_t status = 0x7000u;
                        if (bound)
                        {
                            std::lock_guard<std::mutex> lock(g_sifCmdStateMutex);
                            releasePalAspTables();
                            initializePalAspSpu2();
                            uint32_t transferCount;
                            std::memcpy(&transferCount, arguments + 0x14, sizeof(transferCount));
                            const bool transfersReady = !transferCount || uploadPalAspBootBlocks();
                            if (std::getenv("DAWN_TRACE_ASP_WAIT"))
                            {
                                const auto spu = palAspSpu2State();
                                std::cerr << "[sif:libasps2] SPU2 control state configured, mixer=0x"
                                          << std::hex << spu.cores[0].mixer
                                          << " spdif=0x" << spu.spdifMode << std::dec
                                          << " sound RAM transfers=" << spu.completedTransfers << '\n';
                            }
                            status = transfersReady ? preparePalAspTables(rdram, *runtime, arguments) : 3u;
                            if (status != 0)
                                resetPalAspSpu2();
                        }
                        std::memcpy(result, &status, sizeof(status));
                        static std::atomic<unsigned> samples{0};
                        if (samples.fetch_add(1, std::memory_order_relaxed) < 8)
                            std::cerr << "[sif:libasps2] start packet received, EE peer=0x" << std::hex
                                      << peer << " result=0x" << status << std::dec << '\n';
                    }
                }
                else if (service == CdSearch)
                {
                    if (request[8] != 0 || !arguments || sendSize != 0x128 || receiveSize != 4)
                        return false;
                    const auto *name = reinterpret_cast<const char *>(arguments + 0x24);
                    const auto *end = static_cast<const char *>(std::memchr(name, 0, 256));
                    uint32_t destination;
                    std::memcpy(&destination, arguments + 0x124, sizeof(destination));
                    uint32_t found = 0;
                    if (end && end != name && rpcEeRange(rdram, *runtime, destination, 32))
                    {
                        R5900Context io{};
                        SET_GPR_U32(&io, 4, destination);
                        SET_GPR_U32(&io, 5, argumentAddress + 0x24);
                        sceCdSearchIsoFile(rdram, &io, runtime);
                        found = getRegU32(&io, 2);
                        static std::atomic<unsigned> samples{0};
                        if (samples.fetch_add(1, std::memory_order_relaxed) < 24)
                            std::cerr << "[sif:cdsearch] " << std::string_view(name, end - name)
                                      << " found=" << found << '\n';
                    }
                    std::memcpy(result, &found, sizeof(found));
                }
                else if (service == CdScmd)
                {
                    static std::atomic<unsigned> samples{0};
                    if (samples.fetch_add(1, std::memory_order_relaxed) < 16)
                        std::cerr << "[sif:cdscmd] procedure=" << request[8] << " send=" << sendSize
                                  << " receive=" << receiveSize << '\n';
                    if (receiveSize != 4)
                        return false;
                    R5900Context io{};
                    if (request[8] == 3 && sendSize == 0)
                    {
                        sceCdGetDiskType(rdram, &io, runtime);
                    }
                    else if (request[8] == 0x22 && sendSize == 4 && arguments)
                    {
                        uint32_t media;
                        std::memcpy(&media, arguments, sizeof(media));
                        if (media == 1 || media == 2)
                        {
                            SET_GPR_U32(&io, 4, media);
                            sceCdMmode(rdram, &io, runtime);
                        }
                    }
                    else
                    {
                        return false;
                    }
                    const auto value = getRegU32(&io, 2);
                    std::memcpy(result, &value, sizeof(value));
                }
                else
                {
                    std::array<uint32_t, 8> args{};
                    if (arguments)
                        std::memcpy(args.data(), arguments, std::min<size_t>(sendSize, sizeof(args)));
                    R5900Context io{};
                    setReturnS32(&io, -1);
                    const auto procedure = request[8];
                    const bool palCall = (procedure == 0 && sendSize == 0x418) ||
                        (procedure == 1 && sendSize == 0x14) || (procedure == 2 && sendSize == 0x20) ||
                        (procedure == 4 && sendSize == 0x1C);
                    auto *completion = palCall && args[2] == 4 ? rpcEeRange(rdram, *runtime, args[1], 4) : nullptr;
                    if (arguments && (!palCall || completion))
                    {
                        if (procedure == 0xFF && sendSize == 4)
                        {
                            // Version word returned by FILEIO in the PAL disc's IOPRP243 image.
                            setReturnU32(&io, 0x30333432u);
                        }
                        else if (procedure == 0)
                        {
                            const uint32_t pathOffset = palCall ? 0x14 : 4;
                            const auto flags = args[palCall ? 3 : 0];
                            if ((flags & ~0x9u) == 0 && sendSize > pathOffset &&
                                std::memchr(arguments + pathOffset, 0, sendSize - pathOffset))
                            {
                                SET_GPR_U32(&io, 4, argumentAddress + pathOffset);
                                SET_GPR_U32(&io, 5, 1);
                                sceOpen(rdram, &io, runtime);
                            }
                        }
                        else if (procedure == 1 && sendSize >= 4)
                        {
                            SET_GPR_U32(&io, 4, args[palCall ? 3 : 0]);
                            sceClose(rdram, &io, runtime);
                        }
                        else if (procedure == 2 && sendSize >= 16)
                        {
                            const auto fdIndex = palCall ? 3 : 0;
                            const auto address = args[fdIndex + 1];
                            const auto size = args[fdIndex + 2];
                            auto *metadata = palCall ? nullptr : rpcEeRange(rdram, *runtime, args[3], 8);
                            if ((palCall || metadata) && rpcEeRange(rdram, *runtime, address, size))
                            {
                                // Direct host reads need no IOP alignment fragments.
                                if (metadata)
                                    std::memset(metadata, 0, 8);
                                SET_GPR_U32(&io, 4, args[fdIndex]);
                                SET_GPR_U32(&io, 5, address);
                                SET_GPR_U32(&io, 6, size);
                                sceRead(rdram, &io, runtime);
                            }
                        }
                        else if (procedure == 4 && sendSize >= 12)
                        {
                            const auto fdIndex = palCall ? 3 : 0;
                            SET_GPR_U32(&io, 4, args[fdIndex]);
                            SET_GPR_U32(&io, 5, args[fdIndex + 1]);
                            SET_GPR_U32(&io, 6, args[fdIndex + 2]);
                            sceLseek(rdram, &io, runtime);
                        }
                    }
                    const auto value = getRegU32(&io, 2);
                    // IOP command 0x80000011 copies the final result and signals the PAL client's
                    // per-operation semaphore. Apply those same effects for synchronous host I/O.
                    const uint32_t acknowledged = completion ? 1u : palCall ? 0u : value;
                    if (completion)
                    {
                        std::memcpy(completion, &value, sizeof(value));
                        R5900Context interrupt{};
                        SET_GPR_U32(&interrupt, 4, args[0]);
                        ps2_syscalls::iSignalSema(rdram, &interrupt, runtime);
                    }
                    std::memcpy(result, &acknowledged, sizeof(acknowledged));
                    static unsigned fileIoCalls = 0;
                    if (fileIoCalls++ < 16)
                        std::cerr << "[sif:fileio] procedure=" << procedure << " size=" << sendSize << " result=0x"
                                  << std::hex << value << std::dec << "\n";
                }
            }
            else
            {
                constexpr std::array<const char *, 10> labels{"[sif:fileio]", "[sif:cdinit]", "[sif:cdscmd]", "[sif:iop-heap]", "[sif:loadfile]", "[sif:padman]", "[sif:padman]", "[sif:mcserv]", "[sif:cdsearch]", "[sif:libasps2]"};
                std::cerr << labels[service] << " bound EE client 0x" << std::hex << request[7] << std::dec << "\n";
            }

            if (service == Asp && command == rpcCall && request[12] == 0)
            {
                // In no-return mode the PAL EE polls the original RPC packet's flags.
                auto *original = rpcEeRange(rdram, *runtime, request[5], 0x14);
                if (!original)
                    return false;
                constexpr uint32_t done = 0;
                std::memcpy(original + 0x10, &done, sizeof(done));
                return true;
            }

            std::array<uint32_t, 16> reply{64u, 0u, rpcEnd, 0u, request[4], request[5],
                request[6], request[7], command, server, serverBuffer, 0u};
            std::memcpy(replyBuffer, reply.data(), sizeof(reply));
            return true;
        }

        bool copyGuestByteRange(uint8_t *rdram, uint32_t dstAddr, uint32_t srcAddr, uint32_t sizeBytes)
        {
            if (!canCopyGuestByteRange(rdram, dstAddr, srcAddr, sizeBytes))
            {
                return false;
            }

            if (sizeBytes == 0u)
            {
                return true;
            }

            const uint64_t srcBegin = srcAddr;
            const uint64_t srcEnd = srcBegin + static_cast<uint64_t>(sizeBytes);
            const uint64_t dstBegin = dstAddr;
            const bool copyBackward = (dstBegin > srcBegin) && (dstBegin < srcEnd);

            if (copyBackward)
            {
                for (uint32_t i = sizeBytes; i > 0u; --i)
                {
                    const uint32_t index = i - 1u;
                    const uint8_t *src = getConstMemPtr(rdram, srcAddr + index);
                    uint8_t *dst = getMemPtr(rdram, dstAddr + index);
                    if (!src || !dst)
                    {
                        return false;
                    }
                    *dst = *src;
                }
                return true;
            }

            for (uint32_t i = 0; i < sizeBytes; ++i)
            {
                const uint8_t *src = getConstMemPtr(rdram, srcAddr + i);
                uint8_t *dst = getMemPtr(rdram, dstAddr + i);
                if (!src || !dst)
                {
                    return false;
                }
                *dst = *src;
            }
            return true;
        }
    }

    bool callPalAspEe(PS2Runtime &runtime, uint32_t command, uint32_t stackTop,
                     std::span<const uint8_t> request, std::span<uint8_t> reply)
    {
        constexpr uint32_t readCommand = 0x01400FEAu;
        constexpr uint32_t callbackCommand = 0x01800FEBu;
        if ((command != readCommand && command != callbackCommand) ||
            request.size() != (command == readCommand ? 20u : 24u) || reply.size() != 12)
            return false;

        if (command == readCommand)
        {
            // The PAL reader divides its staging capacity by this word.
            uint32_t elementSize;
            std::memcpy(&elementSize, request.data() + 0x10, sizeof(elementSize));
            if (elementSize == 0 || elementSize > 0x4000u)
                return false;
        }

        PS2Runtime::GuestExecutionScope guestExecution(&runtime);
        auto *rdram = runtime.memory().getRDRAM();
        if (!rdram || stackTop < 512 || (stackTop & 15u) ||
            !rpcEeRange(rdram, runtime, stackTop - 512, 512))
            return false;
        const auto server = findPalEeRpcServer(rdram, runtime, palAspEeService);
        auto *buffer = palAspEeBuffer(rdram, runtime, server);
        if (!buffer)
            return false;

        const auto bufferAddress = static_cast<uint32_t>(buffer - rdram);
        std::memcpy(buffer, request.data(), request.size());
        R5900Context ctx{};
        ctx.pc = palAspEeCallback;
        SET_GPR_U32(&ctx, 4, command);
        SET_GPR_U32(&ctx, 5, bufferAddress);
        SET_GPR_U32(&ctx, 6, static_cast<uint32_t>(request.size()));
        SET_GPR_U32(&ctx, 29, stackTop);
        while (ctx.pc != 0 && !runtime.isStopRequested())
        {
            if (!runtime.hasFunction(ctx.pc))
                return false;
            runtime.lookupFunction(ctx.pc)(rdram, &ctx, &runtime);
        }
        if (ctx.pc != 0 || getRegU32(&ctx, 2) != bufferAddress)
            return false;

        std::memcpy(reply.data(), buffer, reply.size());
        return true;
    }

    bool pullPalAspPcmBlock(PS2Runtime &runtime, uint32_t stackTop, uint32_t dmaDestination,
                           std::span<uint8_t, 1024> output)
    {
        {
            std::lock_guard<std::mutex> lock(g_sifCmdStateMutex);
            if (std::none_of(g_aspPcmStreams.begin(), g_aspPcmStreams.end(),
                            [](const auto &entry) { return entry.startRequested; }))
                return false;
        }
        PS2Runtime::GuestExecutionScope guestExecution(&runtime);
        auto *rdram = runtime.memory().getRDRAM();
        const auto *pcm = rpcEeRange(rdram, runtime, dmaDestination, static_cast<uint32_t>(output.size()));
        if (!pcm || !dmaDestination || (dmaDestination & 15u))
            return false;

        PalAspPcmStream stream;
        {
            std::lock_guard<std::mutex> lock(g_sifCmdStateMutex);
            const auto slot = std::find_if(g_aspPcmStreams.begin(), g_aspPcmStreams.end(),
                [](const auto &entry) { return entry.callback && entry.startRequested; });
            if (slot == g_aspPcmStreams.end())
                return false;
            stream = *slot;
        }
        const std::array<uint32_t, 6> request{stream.callback, dmaDestination, 1, 0,
                                               stream.userData, static_cast<uint32_t>(output.size())};
        std::array<uint8_t, 12> reply{};
        const auto *bytes = reinterpret_cast<const uint8_t *>(request.data());
        if (!callPalAspEe(runtime, 0x01800FEBu, stackTop, {bytes, sizeof(request)}, reply))
            return false;
        uint32_t blocks;
        std::memcpy(&blocks, reply.data(), sizeof(blocks));
        if (blocks != 1)
            return false;
        std::memcpy(output.data(), pcm, output.size());
        return true;
    }

    void publishSifPadFrames(PS2Runtime &runtime)
    {
        std::lock_guard<std::mutex> lock(g_sifCmdStateMutex);
        publishPadFramesLocked(runtime.memory().getRDRAM(), runtime);
    }

    void resetSifState()
    {
        std::lock_guard<std::mutex> lock(g_sifCmdStateMutex);
        seedDefaultSifRegsLocked();
        setSio2Started(false);
        resetPalAspSpu2();
        resetSifHeapState();
    }

    void sceSifAddCmdHandler(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        const uint32_t cid = getRegU32(ctx, 4);
        const uint32_t handler = getRegU32(ctx, 5);
        std::lock_guard<std::mutex> lock(g_sifCmdStateMutex);
        g_sifCmdHandlers[cid] = handler;
        setReturnS32(ctx, 0);
    }

    void sceSifAllocIopHeap(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;

        const uint32_t reqSize = getRegU32(ctx, 4);
        setReturnU32(ctx, allocateSifHeapBlock(reqSize));
    }

    void sceSifAllocSysMemory(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;

        const uint32_t size = getRegU32(ctx, 5);
        setReturnU32(ctx, allocateSifHeapBlock(size));
    }

    void sceSifBindRpc(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        ps2_syscalls::SifBindRpc(rdram, ctx, runtime);
    }

    void sceSifCheckStatRpc(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        ps2_syscalls::SifCheckStatRpc(rdram, ctx, runtime);
    }

    void sceSifDmaStat(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        (void)getRegU32(ctx, 4); // trid

        // Transfers are applied immediately by sceSifSetDma in this runtime.
        setReturnS32(ctx, -1);
    }

    void sceSifExecRequest(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        setReturnS32(ctx, 0);
    }

    void sceSifExitCmd(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        std::lock_guard<std::mutex> lock(g_sifCmdStateMutex);
        seedDefaultSifRegsLocked();
        setReturnS32(ctx, 0);
    }

    void sceSifExitRpc(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        setReturnS32(ctx, 0);
    }

    void sceSifFreeIopHeap(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;

        const uint32_t addr = getRegU32(ctx, 4);
        setReturnS32(ctx, freeSifHeapBlock(addr) ? 0 : -1);
    }

    void sceSifFreeSysMemory(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;

        const uint32_t addr = getRegU32(ctx, 4);
        setReturnS32(ctx, freeSifHeapBlock(addr) ? 0 : -1);
    }

    void sceSifGetDataTable(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        std::lock_guard<std::mutex> lock(g_sifCmdStateMutex);
        setReturnU32(ctx, g_sifCmdBuffer);
    }

    void sceSifGetIopAddr(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        setReturnU32(ctx, getRegU32(ctx, 4));
    }

    void sceSifGetNextRequest(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        setReturnS32(ctx, 0);
    }

    void sceSifGetOtherData(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)runtime;

        const uint32_t rdAddr = getRegU32(ctx, 4);
        const uint32_t srcAddr = getRegU32(ctx, 5);
        const uint32_t dstAddr = getRegU32(ctx, 6);
        const int32_t sizeSigned = static_cast<int32_t>(getRegU32(ctx, 7));

        if (sizeSigned <= 0)
        {
            setReturnS32(ctx, 0);
            return;
        }

        const uint32_t size = static_cast<uint32_t>(sizeSigned);
        if (size > PS2_RAM_SIZE)
        {
            static uint32_t warnCount = 0;
            if (warnCount < 32u)
            {
                std::cerr << "sceSifGetOtherData rejected oversized transfer size=0x"
                          << std::hex << size << std::dec << std::endl;
                ++warnCount;
            }
            setReturnS32(ctx, -1);
            return;
        }

        ps2_syscalls::prepareSoundDriverStatusTransfer(rdram, srcAddr, size);

        if (!copyGuestByteRange(rdram, dstAddr, srcAddr, size))
        {
            static uint32_t warnCount = 0;
            if (warnCount < 32u)
            {
                std::cerr << "sceSifGetOtherData copy failed src=0x" << std::hex << srcAddr
                          << " dst=0x" << dstAddr
                          << " size=0x" << size
                          << std::dec << std::endl;
                ++warnCount;
            }
            setReturnS32(ctx, -1);
            return;
        }

        // SifRpcReceiveData_t keeps src/dest/size at offsets 0x10/0x14/0x18.
        if (uint8_t *rd = getMemPtr(rdram, rdAddr))
        {
            std::memcpy(rd + 0x10u, &srcAddr, sizeof(srcAddr));
            std::memcpy(rd + 0x14u, &dstAddr, sizeof(dstAddr));
            std::memcpy(rd + 0x18u, &size, sizeof(size));
        }

        ps2_syscalls::finalizeSoundDriverStatusTransfer(rdram, srcAddr, dstAddr, size);

        setReturnS32(ctx, 0);
    }

    void sceSifGetReg(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        const uint32_t reg = getRegU32(ctx, 4);
        uint32_t value = 0u;
        bool shouldLog = false;
        {
            std::lock_guard<std::mutex> lock(g_sifCmdStateMutex);
            if (reg == kSifRegBootStatus && g_iopBootPending)
            {
                g_sifRegs[reg] = kSifBootReadyMask | kSifBootEnd;
                g_iopBootPending = false;
            }
            auto it = g_sifRegs.find(reg);
            if (it != g_sifRegs.end())
            {
                value = it->second;
            }
            shouldLog = shouldTraceSifReg(reg) && g_sifGetRegLogCount < 128u;
            if (shouldLog)
            {
                ++g_sifGetRegLogCount;
            }
        }
        if (shouldLog)
        {
            auto flags = std::cerr.flags();
            std::cerr << "[sceSifGetReg] reg=0x" << std::hex << reg
                      << " value=0x" << value
                      << " pc=0x" << (ctx ? ctx->pc : 0u)
                      << " ra=0x" << (ctx ? getRegU32(ctx, 31) : 0u)
                      << std::dec << std::endl;
            std::cerr.flags(flags);
        }
        setReturnU32(ctx, value);
    }

    void sceSifGetSreg(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        const uint32_t reg = getRegU32(ctx, 4);
        uint32_t value = 0u;
        {
            std::lock_guard<std::mutex> lock(g_sifCmdStateMutex);
            auto it = g_sifSregs.find(reg);
            if (it != g_sifSregs.end())
            {
                value = it->second;
            }
        }
        setReturnU32(ctx, value);
    }

    void sceSifInitCmd(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        std::lock_guard<std::mutex> lock(g_sifCmdStateMutex);
        g_sifCmdInitialized = true;
        setReturnS32(ctx, 0);
    }

    void sceSifInitIopHeap(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        std::lock_guard<std::mutex> lock(g_sifCmdStateMutex);
        g_aspTables.fill(0);
        g_aspPcmStreams.fill({});
        resetPalAspSpu2();
        resetSifHeapState();
        setReturnS32(ctx, 0);
    }

    void sceSifInitRpc(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        ps2_syscalls::SifInitRpc(rdram, ctx, runtime);
    }

    void sceSifIsAliveIop(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        setReturnS32(ctx, 1);
    }

    void sceSifLoadElf(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        ps2_syscalls::sceSifLoadElf(rdram, ctx, runtime);
    }

    void sceSifLoadElfPart(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        ps2_syscalls::sceSifLoadElfPart(rdram, ctx, runtime);
    }

    void sceSifLoadFileReset(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        setReturnS32(ctx, 0);
    }

    void sceSifLoadIopHeap(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        setReturnS32(ctx, 0);
    }

    void sceSifLoadModuleBuffer(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        ps2_syscalls::sceSifLoadModuleBuffer(rdram, ctx, runtime);
    }

    void sceSifRebootIop(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        setReturnS32(ctx, 1);
    }

    void sceSifRegisterRpc(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        ps2_syscalls::SifRegisterRpc(rdram, ctx, runtime);
    }

    void sceSifRemoveCmdHandler(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        const uint32_t cid = getRegU32(ctx, 4);
        std::lock_guard<std::mutex> lock(g_sifCmdStateMutex);
        g_sifCmdHandlers.erase(cid);
        setReturnS32(ctx, 0);
    }

    void sceSifRemoveRpc(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        ps2_syscalls::SifRemoveRpc(rdram, ctx, runtime);
    }

    void sceSifRemoveRpcQueue(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        ps2_syscalls::SifRemoveRpcQueue(rdram, ctx, runtime);
    }

    void sceSifResetIop(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        setReturnS32(ctx, 1);
    }

    void sceSifRpcLoop(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        setReturnS32(ctx, 0);
    }

    void sceSifSetCmdBuffer(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        const uint32_t newBuffer = getRegU32(ctx, 4);
        uint32_t prev = 0u;
        {
            std::lock_guard<std::mutex> lock(g_sifCmdStateMutex);
            prev = g_sifCmdBuffer;
            g_sifCmdBuffer = newBuffer;
        }
        setReturnU32(ctx, prev);
    }

    void isceSifSetDChain(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        sceSifSetDChain(rdram, ctx, runtime);
    }

    void isceSifSetDma(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        sceSifSetDma(rdram, ctx, runtime);
    }

    void sceSifSetDChain(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        setReturnS32(ctx, 0);
    }

    void sceSifSetDma(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)runtime;

        const uint32_t dmatAddr = getRegU32(ctx, 4);
        const uint32_t count = getRegU32(ctx, 5);
        if (!dmatAddr || count == 0u || count > 32u)
        {
            setReturnS32(ctx, 0);
            return;
        }

        std::array<Ps2SifDmaTransfer, 32u> pending{};
        uint32_t pendingCount = 0u;
        bool ok = true;
        for (uint32_t i = 0; i < count; ++i)
        {
            const uint32_t entryAddr = dmatAddr + (i * static_cast<uint32_t>(sizeof(Ps2SifDmaTransfer)));
            const uint8_t *entry = getConstMemPtr(rdram, entryAddr);
            if (!entry)
            {
                ok = false;
                break;
            }

            Ps2SifDmaTransfer xfer{};
            std::memcpy(&xfer, entry, sizeof(xfer));
            if (xfer.size <= 0)
            {
                continue;
            }

            const uint32_t sizeBytes = static_cast<uint32_t>(xfer.size);
            if (sizeBytes > PS2_RAM_SIZE)
            {
                ok = false;
                break;
            }
            if (!canCopyGuestByteRange(rdram, xfer.dest, xfer.src, sizeBytes))
            {
                ok = false;
                break;
            }

            pending[pendingCount++] = xfer;
        }

        const auto hostRpc = ok ? handleHostRpc(rdram, runtime, std::span(pending.data(), pendingCount))
                                : std::nullopt;
        if (hostRpc)
        {
            ok = *hostRpc;
        }
        else if (ok)
        {
            for (uint32_t i = 0; i < pendingCount; ++i)
            {
                const Ps2SifDmaTransfer &xfer = pending[i];
                if (xfer.size >= 36 && (xfer.attr & 0x40u))
                {
                    std::array<uint32_t, 9> fields{};
                    const auto *packet = getConstMemPtr(rdram, xfer.src);
                    if (packet)
                    {
                        std::memcpy(fields.data(), packet, sizeof(fields));
                        if (fields[2] == 0x80000009u && (fields[0] & 0xFFu) == static_cast<uint32_t>(xfer.size))
                        {
                            static unsigned traceCount = 0;
                            if (traceCount++ < 16)
                                std::cerr << "[sif:bind] service=0x" << std::hex << fields[8]
                                          << " client=0x" << fields[7] << " request=0x" << fields[6]
                                          << std::dec << "\n";
                        }
                    }
                }
                if (const auto reset = handleIopResetPacket(rdram, runtime, xfer))
                {
                    ok = *reset;
                    if (!ok)
                        break;
                    continue;
                }
                if (handleSifInitPacket(rdram, runtime, xfer))
                    continue;
                if (!copyGuestByteRange(rdram, xfer.dest, xfer.src, static_cast<uint32_t>(xfer.size)))
                {
                    ok = false;
                    break;
                }

                ps2_syscalls::noteDtxSifDmaTransfer(
                    rdram,
                    xfer.src,
                    xfer.dest,
                    static_cast<uint32_t>(xfer.size));
            }
        }

        if (!ok)
        {
            static uint32_t warnCount = 0;
            if (warnCount < 32u)
            {
                std::cerr << "sceSifSetDma failed dmat=0x" << std::hex << dmatAddr
                          << " count=0x" << count
                          << std::dec << std::endl;
                ++warnCount;
            }
            setReturnS32(ctx, 0);
            return;
        }

        ps2_syscalls::dispatchDmacHandlersForCause(rdram, runtime, 5u);

        setReturnS32(ctx, static_cast<int32_t>(allocateSifDmaTransferId()));
    }

    void sceSifSetIopAddr(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        setReturnU32(ctx, getRegU32(ctx, 5));
    }

    void sceSifSetReg(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        const uint32_t reg = getRegU32(ctx, 4);
        const uint32_t value = getRegU32(ctx, 5);
        uint32_t prev = 0u;
        bool shouldLog = false;
        {
            std::lock_guard<std::mutex> lock(g_sifCmdStateMutex);
            auto it = g_sifRegs.find(reg);
            if (it != g_sifRegs.end())
            {
                prev = it->second;
            }
            g_sifRegs[reg] = reg == kSifRegBootStatus ? prev & ~value : value;
            shouldLog = shouldTraceSifReg(reg) && g_sifSetRegLogCount < 128u;
            if (shouldLog)
            {
                ++g_sifSetRegLogCount;
            }
        }
        if (shouldLog)
        {
            auto flags = std::cerr.flags();
            std::cerr << "[sceSifSetReg] reg=0x" << std::hex << reg
                      << " prev=0x" << prev
                      << " value=0x" << value
                      << " pc=0x" << (ctx ? ctx->pc : 0u)
                      << " ra=0x" << (ctx ? getRegU32(ctx, 31) : 0u)
                      << std::dec << std::endl;
            std::cerr.flags(flags);
        }
        setReturnU32(ctx, prev);
    }

    void sceSifSetRpcQueue(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        ps2_syscalls::SifSetRpcQueue(rdram, ctx, runtime);
    }

    void sceSifSetSreg(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        const uint32_t reg = getRegU32(ctx, 4);
        const uint32_t value = getRegU32(ctx, 5);
        uint32_t prev = 0u;
        {
            std::lock_guard<std::mutex> lock(g_sifCmdStateMutex);
            auto it = g_sifSregs.find(reg);
            if (it != g_sifSregs.end())
            {
                prev = it->second;
            }
            g_sifSregs[reg] = value;
        }
        setReturnU32(ctx, prev);
    }

    void sceSifSetSysCmdBuffer(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        const uint32_t newBuffer = getRegU32(ctx, 4);
        uint32_t prev = 0u;
        {
            std::lock_guard<std::mutex> lock(g_sifCmdStateMutex);
            prev = g_sifSysCmdBuffer;
            g_sifSysCmdBuffer = newBuffer;
        }
        setReturnU32(ctx, prev);
    }

    void sceSifStopDma(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        std::lock_guard<std::mutex> lock(g_sifCmdStateMutex);
        g_sifInitReplyAddress = 0;
        setReturnS32(ctx, 0);
    }

    void sceSifSyncIop(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        setReturnS32(ctx, 1);
    }

    void sceSifWriteBackDCache(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        setReturnS32(ctx, 0);
    }
}
