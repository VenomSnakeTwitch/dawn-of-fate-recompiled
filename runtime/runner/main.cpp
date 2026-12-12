#include "ee_vif1.h"
#include "ps2_host_backend.h"
#include "ps2_runtime.h"
#include "ps2_syscalls.h"
#include "ps2_runtime_macros.h"
#include <atomic>
#include "register_functions.h"
#include "Stubs/SIF.h"
#include "Stubs/Pad.h"
#include "Stubs/Audio.h"

#include <charconv>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string_view>
#include <vector>

namespace {

// Four hex digits represent the active-low DualShock buttons. Missing or
// malformed input releases the buttons, including during an incomplete write.
std::uint16_t readProbePadFile(const std::filesystem::path& path) {
    char digits[4]{};
    std::ifstream input(path, std::ios::binary);
    if (!input.read(digits, sizeof(digits)) || input.peek() != std::char_traits<char>::eof())
        return 0xFFFFu;
    std::uint16_t mask = 0xFFFFu;
    const auto parsed = std::from_chars(digits, digits + sizeof(digits), mask, 16);
    return parsed.ec == std::errc{} && parsed.ptr == digits + sizeof(digits) ? mask : 0xFFFFu;
}

bool exportProbeFrame(GS& gs, const std::filesystem::path& destination) {
    std::vector<std::uint8_t> rgba;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t displayFbp = 0;
    std::uint32_t sourceFbp = 0;
    bool usedPreferredSource = false;
    gs.latchHostPresentationFrame();
    if (!gs.copyLatchedHostPresentationFrame(rgba, width, height, &displayFbp, &sourceFbp,
                                              &usedPreferredSource) ||
        width == 0 || height == 0 || rgba.size() != std::size_t(width) * height * 4) {
        return false;
    }

    std::vector<std::uint8_t> rgb;
    rgb.reserve((rgba.size() / 4) * 3);
    for (std::size_t offset = 0; offset < rgba.size(); offset += 4) {
        rgb.insert(rgb.end(), rgba.begin() + offset, rgba.begin() + offset + 3);
    }
    std::ofstream out(destination, std::ios::binary);
    out << "P6\n" << width << ' ' << height << "\n255\n";
    out.write(reinterpret_cast<const char*>(rgb.data()), rgb.size());
    out.close();
    if (!out) {
        return false;
    }

    std::cout << "[probe:frame] " << width << 'x' << height
              << " display_fbp=0x" << std::hex << displayFbp << " source_fbp=0x" << sourceFbp
              << std::dec << " preferred_source=" << usedPreferredSource << '\n';
    return true;
}

class RuntimeGif final : public dawn::vu::GifPath1 {
public:
    explicit RuntimeGif(PS2Memory& memory) : memory_(memory) {}
    bool submit(std::span<const dawn::vu::DataQuad> chain) override {
        memory_.submitGifPacket(GifPathId::Path1,
            reinterpret_cast<const std::uint8_t*>(chain.data()),
            static_cast<std::uint32_t>(chain.size_bytes()));
        return true;
    }
private:
    PS2Memory& memory_;
};

}

int main(int argc, char** argv) {
    const std::string_view mode = argc >= 2 ? std::string_view(argv[1]) : std::string_view{};
    const bool probe = mode == "--probe" || mode.starts_with("--probe=");
    unsigned limit = 2;
    if (mode.starts_with("--probe=")) {
        const auto number = mode.substr(8);
        const auto parsed = std::from_chars(number.data(), number.data() + number.size(), limit);
        if (parsed.ec != std::errc{} || parsed.ptr != number.data() + number.size() || limit < 2) {
            std::cerr << "Invalid probe dispatch limit\n";
            return 2;
        }
    }
    const int first = probe ? 2 : 1;
    if (argc < first + 1 || argc > first + 2 || !std::filesystem::is_regular_file(argv[first]) ||
        (argc == first + 2 && !std::filesystem::is_regular_file(argv[first + 1]))) {
        std::cerr << "Usage: DawnOfFate.exe [--probe[=dispatches]] <extracted/SLES_509.22> [original.iso]\n";
        return 2;
    }
    const auto elf = std::filesystem::absolute(argv[first]);
    PS2Runtime runtime;
    if (!runtime.initialize("Terminator - Dawn of Fate", probe)) {
        return 1;
    }
    RuntimeGif gif(runtime.memory());
    dawn::vu::EeVif1 vif(runtime.memory(), &gif);
    registerAllFunctions(runtime);
    if (probe && std::getenv("DAWN_TRACE_PAL_RESOURCE_LOOP") && runtime.hasFunction(0x0035BE08u)) {
        static const auto readResourceWord = runtime.lookupFunction(0x0035BE08u);
        runtime.registerFunction(0x0035BE08u, [](std::uint8_t* ram, R5900Context* ctx, PS2Runtime* rt) {
            const auto caller = getRegU32(ctx, 31);
            const auto stream = getRegU32(ctx, 4);
            const auto stack = getRegU32(ctx, 29);
            const bool countRead = caller == 0x00351CA4u && stack >= 0x20u && stack <= PS2_RAM_SIZE;
            const auto previous = countRead ? rt->memory().read32(stack - 0x20u) : 0u;
            readResourceWord(ram, ctx, rt);
            if (caller != 0x00351CA4u || ctx->pc != caller)
                return;
            const auto count = getRegU32(ctx, 2);
            static thread_local unsigned sampleCount = 0;
            static thread_local unsigned largeSampleCount = 0;
            auto& samples = count > 0x10000u ? largeSampleCount : sampleCount;
            if (samples++ < 8) {
                std::cerr << "[probe:resource-count] count=" << count
                          << " stream=0x" << std::hex << stream
                          << " sp=0x" << getRegU32(ctx, 29);
                if (countRead)
                    std::cerr << " previous_slot=0x" << previous;
                std::cerr << std::dec << '\n';
            }
        });
    }
    if (probe && std::getenv("DAWN_TRACE_PAL_RESOURCE_LOOP") && runtime.hasFunction(0x00351CB0u)) {
        static const auto resumeResourceLoop = runtime.lookupFunction(0x00351CB0u);
        runtime.registerFunction(0x00351CB0u, [](std::uint8_t* ram, R5900Context* ctx, PS2Runtime* rt) {
            const auto remaining = getRegU32(ctx, 16);
            static thread_local unsigned normalSamples = 0;
            static thread_local unsigned largeSamples = 0;
            auto& samples = remaining > 0x10000u ? largeSamples : normalSamples;
            if (samples++ < 8) {
                std::cerr << "[probe:resource-loop] remaining=" << remaining
                          << " object=0x" << std::hex << getRegU32(ctx, 19)
                          << " sp=0x" << getRegU32(ctx, 29) << std::dec << '\n';
            }
            resumeResourceLoop(ram, ctx, rt);
        });
    }
    if (probe && std::getenv("DAWN_TRACE_PAL_MC_INFO") && runtime.hasFunction(0x003CCF50u)) {
        static const auto getInfo = runtime.lookupFunction(0x003CCF50u);
        runtime.registerFunction(0x003CCF50u, [](std::uint8_t* ram, R5900Context* ctx, PS2Runtime* rt) {
            const auto packet = getRegU32(ctx, 4);
            const auto returnPc = getRegU32(ctx, 31);
            getInfo(ram, ctx, rt);
            static std::atomic<unsigned> samples{0};
            if (samples.fetch_add(1, std::memory_order_relaxed) >= 24)
                return;
            auto& memory = rt->memory();
            std::cerr << "[probe:mc-info] packet=0x" << std::hex << packet
                      << " returned=" << (ctx->pc == returnPc);
            for (const auto offset : {0u, 4u, 8u}) {
                const auto output = memory.read32(0x004DAFE8u + offset);
                std::cerr << " out=0x" << output;
                if (output && (output & PS2_RAM_MASK) <= PS2_RAM_SIZE - 4)
                    std::cerr << ":0x" << memory.read32(output);
            }
            std::cerr << std::dec << '\n';
        });
    }
    if (probe && std::getenv("DAWN_TRACE_PAL_PAD_READ") && runtime.hasFunction(0x003D3C78u)) {
        // PAL PADMAN selects the newer 128-byte DMA frame here.
        static const auto selectFrame = runtime.lookupFunction(0x003D3C78u);
        const auto traceFrame = [](std::uint8_t* ram, R5900Context* ctx, PS2Runtime* rt) {
            const auto returnPc = getRegU32(ctx, 31);
            selectFrame(ram, ctx, rt);
            const auto packet = getRegU32(ctx, 2) & PS2_RAM_MASK;
            if (ctx->pc != returnPc || (packet != 0x004DA4C0u && packet != 0x004DA540u))
                return;
            const unsigned mask = ram[packet + 2] | (unsigned{ram[packet + 3]} << 8);
            static unsigned lastMask = 0xFFFFu;
            if (mask != lastMask) {
                lastMask = mask;
                std::cerr << "[probe:pad-sampled] mask=0x" << std::hex << mask
                          << " caller=0x" << returnPc << " packet=0x" << packet << std::dec << '\n';
            }
        };
        runtime.registerFunction(0x003D3C78u, traceFrame);
        runtime.registerFunction(0x003D3CB4u, traceFrame);
    }
    if (probe && std::getenv("DAWN_TRACE_IPU_RESUME")) {
        constexpr std::uint32_t refillAddress = 0x003C3848;
        static const auto originalRefill = runtime.lookupFunction(refillAddress);
        if (originalRefill) {
            runtime.registerFunction(refillAddress, [](std::uint8_t* ram, R5900Context* ctx, PS2Runtime* rt) {
                static std::atomic<unsigned> samples{0};
                const auto movie = getRegU32(ctx, 6);
                if (samples.fetch_add(1, std::memory_order_relaxed) < 512 &&
                    movie != 0 && movie <= PS2_RAM_SIZE - 0x1C8u) {
                    auto& memory = rt->memory();
                    const auto ring = memory.read32(movie + 4);
                    if (ring != 0 && ring <= PS2_RAM_SIZE - 12) {
                        std::cerr << "[ipu:guest-refill] ring_used=" << memory.read32(ring)
                                  << " ring_position=" << memory.read32(ring + 4)
                                  << " ring_capacity=" << memory.read32(ring + 8)
                                  << " source_remaining=" << memory.read32(movie + 0x1B8u)
                                  << " semaphore=" << memory.read32(movie + 0x1C4u);
                        for (const auto offset : {0u, 8u}) {
                            const auto buffer = memory.read32(movie + offset);
                            if (buffer != 0 && buffer <= PS2_RAM_SIZE - 12) {
                                std::cerr << " ring+" << offset << "_used=" << memory.read32(buffer)
                                          << " ring+" << offset << "_capacity=" << memory.read32(buffer + 8);
                            }
                        }
                        std::cerr << " audio_flags=" << memory.read32(movie + 0x174u) << '/'
                                  << memory.read32(movie + 0x178u) << '/'
                                  << memory.read32(movie + 0x17Cu) << '\n';
                    }
                }
                originalRefill(ram, ctx, rt);
            });
        }
    }
    const bool traceBootStack = probe && std::getenv("DAWN_TRACE_BOOT_STACK");
    if (traceBootStack)
        g_ps2PathWatchAddr = 0x01FFFE00u;
    if (const char* watch = probe ? std::getenv("DAWN_PROBE_WATCH_ADDRESS") : nullptr) {
        std::string_view address(watch);
        if (address.starts_with("0x") || address.starts_with("0X"))
            address.remove_prefix(2);
        std::uint32_t physical = 0;
        const auto result = std::from_chars(address.data(), address.data() + address.size(), physical, 16);
        if (result.ec != std::errc{} || result.ptr != address.data() + address.size() ||
            physical > PS2_RAM_SIZE - PS2_PATH_WATCH_BYTES || traceBootStack) {
            std::cerr << "DAWN_PROBE_WATCH_ADDRESS needs a hexadecimal EE RAM address and cannot be combined with DAWN_TRACE_BOOT_STACK\n";
            return 2;
        }
        g_ps2PathWatchAddr = physical;
    }
    if (probe && std::getenv("DAWN_TRACE_MC_CHDIR")) {
        constexpr std::uint32_t callback = 0x003CD2F8;
        static const auto originalChDir = runtime.lookupFunction(callback);
        if (runtime.hasFunction(callback)) {
            runtime.registerFunction(callback, [](std::uint8_t* ram, R5900Context* ctx, PS2Runtime* rt) {
                const auto destination = getRegU32(ctx, 4);
                const auto sp = getRegU32(ctx, 29);
                const auto ra = getRegU32(ctx, 31);
                constexpr std::uint32_t pathBuffer = 0x004DB580;
                std::size_t pathLength = 0;
                while (pathLength < 1024 && ram[pathBuffer + pathLength] != 0)
                    ++pathLength;
                originalChDir(ram, ctx, rt);
                std::cerr << "[probe:mc-chdir] destination=0x" << std::hex << destination
                          << " sp=0x" << sp << " expected_pc=0x" << ra
                          << " pc=0x" << ctx->pc << std::dec << " path_bytes=" << pathLength << std::endl;
            });
        }
    }
    if (!runtime.loadELF(elf.string())) {
        return 1;
    }
    auto paths = PS2Runtime::getIoPaths();
    if (argc == first + 2) {
        paths.cdImage = std::filesystem::absolute(argv[first + 1]);
    }
    if (const auto* local = _wgetenv(L"LOCALAPPDATA"); local && *local) {
        paths.mcRoot = std::filesystem::path(local) / "DawnOfFate" / "Saves";
    }
    if (const auto* romver = _wgetenv(L"DAWN_ROMVER"); romver && *romver) {
        paths.romVersionFile = std::filesystem::absolute(romver);
        std::error_code error;
        if (std::filesystem::file_size(paths.romVersionFile, error) != 16 || error) {
            std::cerr << "DAWN_ROMVER must point to an extracted 16-byte ROMVER file\n";
            return 2;
        }
    }
    PS2Runtime::setIoPaths(paths);
    unsigned dispatches = 0;
    bool reported = false;
    bool saw_gs = false;
    bool saw_vif = false;
    bool saw_vu_start = false;
    bool saw_path2 = false;
    constexpr std::uint32_t aspClient = 0x004CBFC0;
    constexpr std::uint32_t aspWaitPc = 0x002B8DD0;
    const bool traceAspWait = probe && std::getenv("DAWN_TRACE_ASP_WAIT");
    std::uint32_t lastAspPacket = 0;
    std::uint32_t lastAspFlags = 0;
    bool aspWaitSeen = false;
    bool timerWaitSeen = false;
    unsigned startAt = 0;
    if (const char* start = probe ? std::getenv("DAWN_PROBE_START_AT") : nullptr) {
        const std::string_view value(start);
        const auto parsed = std::from_chars(value.data(), value.data() + value.size(), startAt);
        if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() ||
            startAt == 0 || startAt >= limit) {
            std::cerr << "Invalid Start-button probe threshold\n";
            return 2;
        }
    }
    unsigned probePadMask = 0xFFF7u;
    if (const char* mask = probe ? std::getenv("DAWN_PROBE_PAD_MASK") : nullptr) {
        const std::string_view value(mask);
        const auto parsed = std::from_chars(value.data(), value.data() + value.size(), probePadMask, 16);
        if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() ||
            probePadMask >= 0xFFFFu || !startAt) {
            std::cerr << "DAWN_PROBE_PAD_MASK needs an active-low 16-bit hexadecimal mask and DAWN_PROBE_START_AT\n";
            return 2;
        }
    }
    struct ProbePadStep {
        unsigned dispatch;
        unsigned mask;
    };
    std::vector<ProbePadStep> padSteps;
    if (startAt)
        padSteps.push_back({startAt, probePadMask});
    const char* schedule = probe ? std::getenv("DAWN_PROBE_PAD_STEPS") : nullptr;
    if (schedule) {
        std::string_view remaining(schedule);
        auto parse = [](std::string_view value, unsigned& result, int base) {
            const auto parsed = std::from_chars(value.data(), value.data() + value.size(), result, base);
            return parsed.ec == std::errc{} && parsed.ptr == value.data() + value.size();
        };
        if (startAt || remaining.empty()) {
            std::cerr << "DAWN_PROBE_PAD_STEPS needs dispatch:mask pairs and replaces DAWN_PROBE_START_AT\n";
            return 2;
        }
        while (true) {
            const auto comma = remaining.find(',');
            const auto pair = remaining.substr(0, comma);
            const auto colon = pair.find(':');
            ProbePadStep step{};
            if (colon == pair.npos || !parse(pair.substr(0, colon), step.dispatch, 10) ||
                !parse(pair.substr(colon + 1), step.mask, 16) || step.dispatch == 0 ||
                step.dispatch >= limit || step.mask >= 0xFFFFu ||
                (!padSteps.empty() && step.dispatch <= padSteps.back().dispatch)) {
                std::cerr << "Invalid probe pad schedule. Use increasing dispatches and active-low hexadecimal masks.\n";
                return 2;
            }
            padSteps.push_back(step);
            if (comma == remaining.npos)
                break;
            remaining.remove_prefix(comma + 1);
        }
    }
    const auto* padFileValue = probe ? _wgetenv(L"DAWN_PROBE_PAD_FILE") : nullptr;
    const std::filesystem::path probePadFile = padFileValue ? padFileValue : L"";
    std::uint16_t lastFileMask = 0xFFFFu;
    const auto* probeFrame = probe ? _wgetenv(L"DAWN_PROBE_FRAME") : nullptr;
    unsigned probeFrameStride = 0;
    if (const char* stride = probe ? std::getenv("DAWN_PROBE_FRAME_STRIDE") : nullptr) {
        const std::string_view value(stride);
        const auto parsed = std::from_chars(value.data(), value.data() + value.size(), probeFrameStride);
        if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() ||
            !probeFrameStride || !probeFrame || !*probeFrame) {
            std::cerr << "DAWN_PROBE_FRAME_STRIDE needs a positive dispatch interval and DAWN_PROBE_FRAME\n";
            return 2;
        }
    }
    unsigned holdDispatches = 0;
    if (const char* hold = probe ? std::getenv("DAWN_PROBE_PAD_HOLD_DISPATCHES") : nullptr) {
        const std::string_view value(hold);
        const auto parsed = std::from_chars(value.data(), value.data() + value.size(), holdDispatches);
        if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() || padSteps.empty() ||
            !holdDispatches || holdDispatches >= limit - padSteps.back().dispatch) {
            std::cerr << "DAWN_PROBE_PAD_HOLD_DISPATCHES needs a positive duration within the probe limit\n";
            return 2;
        }
    }
    std::size_t nextPadStep = 0;
    unsigned padPressedAt = 0;
    unsigned startFramesLeft = 0;
    unsigned vblankFramesLeft = 0;
    std::uint64_t lastCaptureTick = 0;
    bool captureFailed = false;
    if (const char* count = probe ? std::getenv("DAWN_PROBE_VBLANK_FRAMES") : nullptr) {
        const std::string_view value(count);
        const auto parsed = std::from_chars(value.data(), value.data() + value.size(), vblankFramesLeft);
        if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() ||
            vblankFramesLeft == 0 || padSteps.empty() || !probeFrame || !*probeFrame) {
            std::cerr << "DAWN_PROBE_VBLANK_FRAMES needs a positive count, a pad input and DAWN_PROBE_FRAME\n";
            return 2;
        }
    }
    auto nextPadFrame = std::chrono::steady_clock::now();
    runtime.setDispatchHook([&](std::uint32_t pc) {
        if (probe && !timerWaitSeen && pc == 0x003B3118) {
            timerWaitSeen = true;
            std::cerr << "[bootstrap:timer0] mode=0x" << std::hex
                      << runtime.memory().readIORegister(0x10000010)
                      << " count=0x" << runtime.memory().readIORegister(0x10000000)
                      << " compare=0x" << runtime.memory().readIORegister(0x10000020)
                      << std::dec << '\n';
        }

        if (traceAspWait && pc == aspWaitPc) {
            const auto packet = runtime.memory().read32(aspClient) & 0x1FFFFFFFu;
            const auto flags = packet && packet <= 0x02000000 - 64
                ? runtime.memory().read32(packet + 0x10) : 0u;
            if (!aspWaitSeen || packet != lastAspPacket || flags != lastAspFlags) {
                aspWaitSeen = true;
                lastAspPacket = packet;
                lastAspFlags = flags;
                const auto op = packet && packet <= 0x02000000 - 64
                    ? runtime.memory().read32(packet + 0x20) : 0u;
                std::cerr << "[bootstrap:asp-wait] packet=0x" << std::hex << packet
                          << " flags=0x" << flags << " operation=0x" << op << std::dec << '\n';
            }
        }
        const auto now = std::chrono::steady_clock::now();
        if (now >= nextPadFrame) {
            if (!startFramesLeft && nextPadStep < padSteps.size() && dispatches >= padSteps[nextPadStep].dispatch) {
                const auto step = padSteps[nextPadStep++];
                if (probeFrame && *probeFrame) {
                    auto beforeInput = std::filesystem::path(probeFrame);
                    beforeInput.replace_extension(schedule ? ".before-input-" + std::to_string(step.dispatch) + ".ppm"
                                                           : ".before-start.ppm");
                    if (!exportProbeFrame(runtime.gs(), beforeInput)) {
                        std::cerr << "Could not export the GS frame before the pad input\n";
                        captureFailed = true;
                    }
                }
                probePadMask = step.mask;
                ps2_stubs::setPadOverrideState(static_cast<std::uint16_t>(probePadMask), 128, 128, 128, 128);
                padPressedAt = dispatches;
                startFramesLeft = 8;
                lastCaptureTick = ps2_syscalls::GetCurrentVSyncTick();
                std::cout << "[probe:pad] mask=0x" << std::hex << probePadMask << std::dec
                          << " pressed at dispatch " << dispatches << std::endl;
            }
            if (!startFramesLeft && nextPadStep == padSteps.size() && !probePadFile.empty()) {
                const auto mask = readProbePadFile(probePadFile);
                if (mask != lastFileMask) {
                    lastFileMask = mask;
                    if (mask == 0xFFFFu)
                        ps2_stubs::clearPadOverrideState();
                    else
                        ps2_stubs::setPadOverrideState(mask, 128, 128, 128, 128);
                    std::cout << "[probe:pad-file] mask=0x" << std::hex << mask << std::dec
                              << " dispatch=" << dispatches << std::endl;
                }
            }
            ps2_stubs::publishSifPadFrames(runtime);
            if (startFramesLeft && (startFramesLeft > 1 || dispatches - padPressedAt >= holdDispatches) &&
                --startFramesLeft == 0) {
                ps2_stubs::clearPadOverrideState();
                std::cout << "[probe:pad] mask=0x" << std::hex << probePadMask << std::dec
                          << " released at dispatch " << dispatches << std::endl;
            }
            ps2_stubs::servicePalAspSpu2Transfer();
            nextPadFrame = now + std::chrono::microseconds(16667);
        }
        const auto progress = vif.advance(8, 256);
        if (!saw_vu_start && progress.channel.dma && progress.channel.dma->vif &&
            progress.channel.dma->vif->status == dawn::vu::VifStatus::program_started) {
            saw_vu_start = true;
            const auto command = progress.channel.dma->vif->command;
            std::cout << "[bootstrap] first VU1 program launched by EE PC 0x" << std::hex << pc
                      << " VIF=0x" << command << " VU=0x" << ((command & 0xFFFFu) * 8u)
                      << std::dec << std::endl;
        }
        const auto dmaStatus = progress.channel.dma ? progress.channel.dma->status : dawn::vu::DmaStatus::complete;
        const bool dmaFault = dmaStatus != dawn::vu::DmaStatus::complete &&
            dmaStatus != dawn::vu::DmaStatus::vu_running && dmaStatus != dawn::vu::DmaStatus::tag_budget;
        if (!reported && (progress.channel.status == dawn::vu::ChannelStatus::unsupported_mode || dmaFault ||
            (progress.vu && progress.vu->status != dawn::vu::StepStatus::advanced &&
             progress.vu->status != dawn::vu::StepStatus::halted))) {
            std::cerr << "[bootstrap] VIF1/VU stopped at EE PC 0x" << std::hex << pc
                      << " CHCR=0x" << runtime.memory().readIORegister(dawn::vu::d1_chcr)
                      << " MADR=0x" << runtime.memory().readIORegister(dawn::vu::d1_madr)
                      << " QWC=0x" << runtime.memory().readIORegister(dawn::vu::d1_qwc)
                      << " TADR=0x" << runtime.memory().readIORegister(dawn::vu::d1_tadr)
                      << std::dec << " channel=" << static_cast<int>(progress.channel.status);
            if (progress.channel.dma) {
                const auto& dma = *progress.channel.dma;
                std::cerr << " DMA=" << static_cast<int>(dma.status)
                          << " tag=0x" << std::hex << dma.tag_address << std::dec;
                if (dma.vif)
                    std::cerr << " VIF=" << static_cast<int>(dma.vif->status)
                              << " command=0x" << std::hex << dma.vif->command << std::dec;
            }
            if (progress.vu)
                std::cerr << " VU=" << static_cast<int>(progress.vu->status)
                          << " address=0x" << std::hex << progress.vu->address << std::dec;
            std::cerr << '\n';
            reported = true;
        }
        if (!saw_path2 && vif.path2_packets()) {
            saw_path2 = true;
            std::cout << "[bootstrap] first VIF1 GIF path 2 packet submitted by EE PC 0x"
                      << std::hex << pc << std::dec << std::endl;
        }
        if (!saw_gs && runtime.memory().gsWriteCount()) {
            saw_gs = true;
            std::cout << "[bootstrap] first GS write observed by EE PC 0x" << std::hex << pc << std::dec << std::endl;
        }
        if (!saw_vif && (runtime.memory().vifWriteCount() || progress.channel.status == dawn::vu::ChannelStatus::active ||
                         progress.channel.status == dawn::vu::ChannelStatus::complete)) {
            saw_vif = true;
            std::cout << "[bootstrap] first VIF1 activity observed by EE PC 0x" << std::hex << pc << std::dec << std::endl;
        }
        if (dispatches++ == 0) {
            std::cout << "[bootstrap] first EE dispatch 0x" << std::hex << pc << std::dec << std::endl;
        }
        if (probe && (dispatches <= 8 || dispatches % 4096 == 0)) {
            std::cout << "[bootstrap] dispatch " << dispatches << " PC 0x" << std::hex << pc << std::dec << std::endl;
        }
        if (traceBootStack && dispatches == 61440)
            g_ps2PathWatchLogCount.store(0, std::memory_order_relaxed);
        if (probe && pc == 0x003C9E58 && dispatches % 4096 == 0) {
            auto& memory = runtime.memory();
            std::cerr << "[probe:ipu-wait] cmd=0x" << std::hex << memory.read64(0x10002000)
                      << " ctrl=0x" << memory.read32(0x10002010)
                      << " bp=0x" << memory.read32(0x10002020)
                      << " chcr=0x" << memory.read32(0x1000B400)
                      << " madr=0x" << memory.read32(0x1000B410)
                      << " qwc=0x" << memory.read32(0x1000B420)
                      << " dstat=0x" << memory.read32(0x1000E010)
                      << " d_enable=0x" << memory.read32(0x1000F520) << std::dec << '\n';
        }
        if (probeFrameStride && dispatches < limit && dispatches % probeFrameStride == 0) {
            auto destination = std::filesystem::path(probeFrame);
            destination.replace_extension(".dispatch-" + std::to_string(dispatches) + ".ppm");
            std::cout << "[probe:checkpoint] dispatch=" << dispatches
                      << " pc=0x" << std::hex << pc << std::dec << '\n';
            if (!exportProbeFrame(runtime.gs(), destination)) {
                std::cerr << "Could not export the GS frame at dispatch " << dispatches << '\n';
                captureFailed = true;
            }
        }
        if (nextPadStep && vblankFramesLeft) {
            const auto tick = ps2_syscalls::GetCurrentVSyncTick();
            if (tick != lastCaptureTick) {
                lastCaptureTick = tick;
                auto destination = std::filesystem::path(probeFrame);
                destination.replace_extension(".vblank-" + std::to_string(tick) + ".ppm");
                std::cout << "[probe:vblank] tick=" << tick << " dispatch=" << dispatches
                          << " pc=0x" << std::hex << pc << std::dec << '\n';
                if (!exportProbeFrame(runtime.gs(), destination)) {
                    std::cerr << "Could not export the GS frame at VBlank " << tick << '\n';
                    captureFailed = true;
                }
                --vblankFramesLeft;
            }
        }
        if (probe && dispatches >= limit) {
            runtime.requestStop();
        }
    });
    // Limit host presentation independently of the guest VBlank worker.
    if (!probe) {
        SetTargetFPS(30);
    }
    runtime.run();
    runtime.setDispatchHook({});
    if (startFramesLeft)
        ps2_stubs::clearPadOverrideState();
    if (probe) {
        const auto& gs = runtime.memory().gs();
        std::cout << "[bootstrap] GS register writes: " << runtime.memory().gsWriteCount()
                  << std::hex << " PMODE=0x" << gs.pmode << " SMODE2=0x" << gs.smode2
                  << " DISPFB1=0x" << gs.dispfb1 << " DISPLAY1=0x" << gs.display1
                  << " DISPFB2=0x" << gs.dispfb2 << " DISPLAY2=0x" << gs.display2
                  << std::dec << std::endl;
        std::cout << "[bootstrap] EE dispatch boundary calls: " << dispatches << std::endl;
        if (probeFrame && *probeFrame &&
            !exportProbeFrame(runtime.gs(), probeFrame)) {
            std::cerr << "Could not export the GS probe frame\n";
            return 1;
        }
        if (vblankFramesLeft) {
            std::cerr << "Probe ended with " << vblankFramesLeft << " VBlank captures remaining\n";
        }
        return dispatches < limit || captureFailed || vblankFramesLeft || nextPadStep < padSteps.size() ? 1 : 0;
    }
    return 0;
}

