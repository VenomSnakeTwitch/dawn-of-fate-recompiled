#include "ps2_runtime.h"
#include "ps2_runtime_macros.h"
#include "Stubs/SIF.h"
#include "Stubs/Pad.h"
#include "Stubs/Audio.h"
#include "Stubs/CD.h"
#include "Syscalls/FileIO.h"
#include "Syscalls/Thread.h"

#undef NDEBUG
#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <thread>

namespace {
constexpr std::uint32_t reply_address = 0x10000;
constexpr std::uint32_t request_address = 0x10100;
constexpr std::uint32_t dma_address = 0x10200;
constexpr std::uint32_t client_address = 0x10300;
constexpr std::uint32_t args_address = 0x11000;
constexpr std::uint32_t result_address = 0x10540;
constexpr std::uint32_t completion_address = 0x10580;
constexpr std::uint32_t read_address = 0x10600;
constexpr std::uint32_t metadata_address = 0x10700;
}

int main(int argc, char** argv) {
    assert(argc == 2 || argc == 3);
    PS2Runtime runtime;
    assert(runtime.memory().initialize());
    auto paths = PS2Runtime::getIoPaths();
    paths.cdRoot = std::filesystem::absolute(argv[1]);
    if (argc == 3)
        paths.cdImage = std::filesystem::absolute(argv[2]);
    paths.mcRoot = std::filesystem::current_path() / "sif-test-saves";
    PS2Runtime::setIoPaths(paths);
    auto* ram = runtime.memory().getRDRAM();
    struct VisKitResource {
        const char* guestPath;
        const char* installedPath;
    };
    for (const auto& resource : {
             VisKitResource{"../rom/fonts/future_night.vk", "rom/models/future_night.vk"},
             VisKitResource{"../rom/fonts/alex.rgb", "rom/textures/alex.rgb"},
             VisKitResource{"../rom/fonts/euro_8.vkf", "rom/fonts/euro_8.vkf"}}) {
        const auto installed = paths.cdRoot / resource.installedPath;
        if (!std::filesystem::is_regular_file(installed))
            continue;
        std::array<char, 24> expected{};
        std::ifstream source(installed, std::ios::binary);
        assert(source.read(expected.data(), expected.size()));

        R5900Context file{};
        std::memcpy(ram + args_address, resource.guestPath, std::strlen(resource.guestPath) + 1);
        SET_GPR_U32(&file, 4, args_address);
        SET_GPR_U32(&file, 5, PS2_FIO_O_RDONLY);
        ps2_syscalls::fioOpen(ram, &file, &runtime);
        const auto fd = getRegU32(&file, 2);
        assert(fd != UINT32_MAX);
        SET_GPR_U32(&file, 4, fd);
        SET_GPR_U32(&file, 5, read_address);
        SET_GPR_U32(&file, 6, expected.size());
        ps2_syscalls::fioRead(ram, &file, &runtime);
        assert(getRegU32(&file, 2) == expected.size());
        assert(std::memcmp(ram + read_address, expected.data(), expected.size()) == 0);
        SET_GPR_U32(&file, 4, fd);
        ps2_syscalls::fioClose(ram, &file, &runtime);
        assert(getRegU32(&file, 2) == 0);

        const auto requested = (paths.cdRoot / resource.guestPath).lexically_normal();
        const auto requestedOnDisc = paths.cdRoot / (resource.guestPath + 3);
        if (!std::filesystem::is_regular_file(requested) &&
            !std::filesystem::is_regular_file(requestedOnDisc)) {
            SET_GPR_U32(&file, 4, args_address);
            SET_GPR_U32(&file, 5, PS2_FIO_O_WRONLY);
            ps2_syscalls::fioOpen(ram, &file, &runtime);
            assert(getRegU32(&file, 2) == UINT32_MAX);
        }
        std::cout << "PAL VisKit asset read checked for " << resource.guestPath << "\n";
    }
    const bool hasDiscSectors = !paths.cdImage.empty() ||
        std::filesystem::is_regular_file(paths.cdRoot / "dawn-disc.index");
    if (hasDiscSectors) {
        R5900Context cd{};
        constexpr char configPath[] = "cdrom0:\\SYSTEM.CNF;1";
        std::memcpy(ram + args_address, configPath, sizeof(configPath));
        SET_GPR_U32(&cd, 4, metadata_address);
        SET_GPR_U32(&cd, 5, args_address);
        ps2_stubs::sceCdSearchIsoFile(ram, &cd, &runtime);
        assert(getRegU32(&cd, 2) == 1);
        const auto lbn = runtime.memory().read32(metadata_address);
        const auto bytes = runtime.memory().read32(metadata_address + 4);
        assert(lbn == 1049762 && bytes == 54);

        // SYSTEM.CNF is followed immediately by the main ELF on the PAL disc.
        constexpr auto sectors_address = 0x12000;
        SET_GPR_U32(&cd, 4, lbn);
        SET_GPR_U32(&cd, 5, 2);
        SET_GPR_U32(&cd, 6, sectors_address);
        ps2_stubs::sceCdRead(ram, &cd, &runtime);
        assert(getRegU32(&cd, 2) == 1);
        assert(std::memcmp(ram + sectors_address, "BOOT2", 5) == 0);
        assert(std::memcmp(ram + sectors_address + 2048, "\x7f" "ELF", 4) == 0);
        if (paths.cdImage.empty())
            assert(std::all_of(ram + sectors_address + bytes, ram + sectors_address + 2048,
                               [](std::uint8_t byte) { return byte == 0; }));
    }
    ps2_stubs::resetSifState();
    ps2_stubs::initializePalAspSpu2();
    const auto spu = ps2_stubs::palAspSpu2State();
    assert(spu.configured && spu.spdifMode == 0x0880);
    for (const auto& core : spu.cores) {
        assert(core.keyOff == 0xFFFFFF && core.mixer == 0x0FCC);
        assert(core.dryLeft == 0xFFFFFF && core.dryRight == 0xFFFFFF);
        assert(core.wetLeft == 0xFFFFFF && core.wetRight == 0xFFFFFF);
        assert(core.effects && !core.effectLeft && !core.effectRight);
        assert(!core.noise && !core.pitchModulation);
        assert(core.masterLeft == 0x3FFF && core.masterRight == 0x3FFF);
        for (const auto& voice : core.voices)
            assert(voice.loopStart == 0x5000 && voice.nextAddress == 0x5000);
    }
    std::array<uint8_t, 32> bootBlocks{};
    assert(!ps2_stubs::readPalAspSpu2Ram(0x5000, bootBlocks));
    assert(ps2_stubs::uploadPalAspBootBlocks());
    assert(ps2_stubs::palAspSpu2State().completedTransfers == 2);
    assert(ps2_stubs::readPalAspSpu2Ram(0x5000, bootBlocks));
    assert(bootBlocks[0] == 0x0C && bootBlocks[1] == 0x07);
    assert(bootBlocks[16] == 0 && bootBlocks[17] == 1);
    assert(bootBlocks[18] == 0x77 && bootBlocks[19] == 0x77);
    assert(!ps2_stubs::readPalAspSpu2Ram(0x1FFFFF, bootBlocks));
    std::array<uint8_t, 2> transferBytes{0x31, 0x32};
    assert(!ps2_stubs::queuePalAspSpu2Transfer(0x1FFFFF, transferBytes));
    assert(ps2_stubs::queuePalAspSpu2Transfer(0x5020, transferBytes));
    transferBytes = {0x41, 0x42};
    assert(ps2_stubs::queuePalAspSpu2Transfer(0x5020, transferBytes));
    assert(!ps2_stubs::queuePalAspSpu2Transfer(0x5020, transferBytes));
    assert(!ps2_stubs::uploadPalAspBootBlocks());
    std::array<uint8_t, 2> transferResult{};
    assert(ps2_stubs::readPalAspSpu2Ram(0x5020, transferResult));
    assert(transferResult[0] == 0 && transferResult[1] == 0);
    assert(ps2_stubs::palAspSpu2State().completedTransfers == 2);
    assert(ps2_stubs::servicePalAspSpu2Transfer());
    assert(ps2_stubs::readPalAspSpu2Ram(0x5020, transferResult));
    assert(transferResult[0] == 0x31 && transferResult[1] == 0x32);
    assert(ps2_stubs::servicePalAspSpu2Transfer());
    assert(ps2_stubs::readPalAspSpu2Ram(0x5020, transferResult));
    assert(transferResult == transferBytes);
    assert(ps2_stubs::palAspSpu2State().completedTransfers == 4);
    assert(!ps2_stubs::servicePalAspSpu2Transfer());
    assert(ps2_stubs::queuePalAspSpu2Transfer(0x5020, transferBytes));

    ps2_stubs::resetAudioStubState();
    assert(!ps2_stubs::palAspSpu2State().configured);
    assert(!ps2_stubs::servicePalAspSpu2Transfer());
    assert(!ps2_stubs::readPalAspSpu2Ram(0x5000, bootBlocks));

    R5900Context ctx{};
    auto transfer = [&](std::uint32_t command_size, std::uint32_t argument_size = 0,
                        std::uint32_t iop_buffer = 0, bool succeeds = true) {
        std::array<std::uint32_t, 4> request{request_address, 0, command_size, 0x44};
        unsigned count = 1;
        if (argument_size) {
            const std::array<std::uint32_t, 4> data{args_address, iop_buffer, argument_size, 0};
            std::memcpy(ram + dma_address, data.data(), sizeof(data));
            ++count;
        }
        std::memcpy(ram + dma_address + (count - 1) * sizeof(request), request.data(), sizeof(request));
        SET_GPR_U32(&ctx, 4, dma_address);
        SET_GPR_U32(&ctx, 5, count);
        ps2_stubs::sceSifSetDma(ram, &ctx, &runtime);
        assert((getRegU32(&ctx, 2) != 0) == succeeds);
    };
    const std::array<std::uint32_t, 5> init{20, 0, 0x80000002u, 0, reply_address};
    std::memcpy(ram + request_address, init.data(), sizeof(init));
    transfer(20);

    std::array<std::uint32_t, 16> request{64, 0, 0x80000009u, 0, 6, request_address,
        2, client_address, 0x80000001u};
    std::memcpy(ram + request_address, request.data(), sizeof(request));
    transfer(64);
    std::array<std::uint32_t, 16> reply{};
    std::memcpy(reply.data(), ram + reply_address, sizeof(reply));
    assert(reply[2] == 0x80000008u && reply[6] == 2 && reply[7] == client_address &&
           reply[8] == 0x80000009u && reply[9] && reply[10]);
    const auto server = reply[9];
    const auto buffer = reply[10];

    auto call = [&](std::uint32_t procedure, std::uint32_t size) {
        request = {64, buffer, 0x8000000Au, 0, 6, request_address, 3,
            client_address, procedure, size, result_address, 4, 1, server};
        std::memcpy(ram + request_address, request.data(), sizeof(request));
        transfer(64, size, buffer);
        std::memcpy(reply.data(), ram + reply_address, sizeof(reply));
        assert(reply[2] == 0x80000008u && reply[6] == 3 && reply[8] == 0x8000000Au);
        return static_cast<std::int32_t>(runtime.memory().read32(result_address));
    };
    runtime.memory().write32(args_address, 0);
    assert(call(0xFF, 4) == 0x30333432);
    const char name[] = "cdrom0:\\SYSTEM.CNF;1";
    auto callPal = [&](std::uint32_t procedure, std::uint32_t size,
                       std::uint32_t word3, std::uint32_t word4, std::uint32_t word5) {
        const std::array<std::uint32_t, 6> palArgs{0, completion_address, 4, word3, word4, word5};
        std::memcpy(ram + args_address, palArgs.data(),
                    std::min<std::size_t>(size, procedure == 0 ? 20 : sizeof(palArgs)));
        assert(call(procedure, size) == 1);
        return static_cast<std::int32_t>(runtime.memory().read32(completion_address));
    };
    std::memcpy(ram + args_address + 0x14, name, sizeof(name));
    const auto fd = callPal(0, 0x418, 1, 0, 0);
    assert(fd >= 0);
    assert(callPal(2, 0x20, fd, read_address, 5) == 5);
    assert(std::memcmp(ram + read_address, "BOOT2", 5) == 0);
    assert(callPal(4, 0x1C, fd, 0, 0) == 0);
    assert(callPal(1, 0x14, fd, 0, 0) == 0);
    request = {64, 0, 0x80000009u, 0, 6, request_address, 4, client_address, 0x80000592u};
    std::memcpy(ram + request_address, request.data(), sizeof(request));
    transfer(64);
    std::memcpy(reply.data(), ram + reply_address, sizeof(reply));
    assert(reply[2] == 0x80000008u && reply[6] == 4 && reply[8] == 0x80000009u);
    assert(reply[9] && reply[9] != server && reply[10] && reply[10] != buffer);
    request = {64, reply[10], 0x8000000Au, 0, 6, request_address, 5,
        client_address, 0, 4, result_address, 16, 1, reply[9]};
    runtime.memory().write32(args_address, 0);
    std::memset(ram + result_address, 0xCC, 16);
    std::memcpy(ram + request_address, request.data(), sizeof(request));
    transfer(64, 4, reply[10]);
    std::memcpy(reply.data(), ram + reply_address, sizeof(reply));
    assert(reply[2] == 0x80000008u && reply[6] == 5 && reply[8] == 0x8000000Au);
    const std::array<std::uint32_t, 4> expected{1, 0, 0, 0};
    assert(std::memcmp(ram + result_address, expected.data(), sizeof(expected)) == 0);
    const char bootImage[] = "rom0:UDNL cdrom0:\\IOPRP243.IMG;1";
    const std::array<std::uint32_t, 6> reset{104, 0, 0x80000003u, 0, sizeof(bootImage) - 1, 0};
    std::memset(ram + request_address, 0, 104);
    std::memcpy(ram + request_address, reset.data(), sizeof(reset));
    std::memcpy(ram + request_address + sizeof(reset), bootImage, sizeof(bootImage) - 1);
    ps2_stubs::sceSifStopDma(ram, &ctx, &runtime);
    transfer(104);
    SET_GPR_U32(&ctx, 4, 4);
    SET_GPR_U32(&ctx, 5, 0x20000);
    ps2_stubs::sceSifSetReg(ram, &ctx, &runtime);
    ps2_stubs::sceSifGetReg(ram, &ctx, &runtime);
    assert((getRegU32(&ctx, 2) & 0x60000) == 0x60000);
    std::memcpy(ram + request_address, init.data(), sizeof(init));
    transfer(20);

    request = {64, 0, 0x80000009u, 0, 6, request_address, 6, client_address, 0x80000003u};
    std::memcpy(ram + request_address, request.data(), sizeof(request));
    transfer(64);
    std::memcpy(reply.data(), ram + reply_address, sizeof(reply));
    assert(reply[2] == 0x80000008u && reply[6] == 6 && reply[8] == 0x80000009u);
    const auto heapServer = reply[9];
    const auto heapBuffer = reply[10];
    assert(heapServer && heapBuffer);
    const auto callHeap = [&](uint32_t procedure, uint32_t argument) {
        runtime.memory().write32(args_address, argument);
        request = {64, heapBuffer, 0x8000000Au, 0, 6, request_address, 7,
            client_address, procedure, 4, result_address, 4, 1, heapServer};
        std::memcpy(ram + request_address, request.data(), sizeof(request));
        transfer(64, 4, heapBuffer);
        return runtime.memory().read32(result_address);
    };
    const auto block = callHeap(1, 128);
    assert(block && callHeap(2, block) == 0);
    assert(callHeap(2, block) == UINT32_MAX);
    request = {64, 0, 0x80000009u, 0, 6, request_address, 8, client_address, 0x80000006u};
    std::memcpy(ram + request_address, request.data(), sizeof(request));
    transfer(64);
    std::memcpy(reply.data(), ram + reply_address, sizeof(reply));
    assert(reply[2] == 0x80000008u && reply[6] == 8 && reply[8] == 0x80000009u);
    assert(reply[9] && reply[10]);
    const auto loadServer = reply[9];
    const auto loadBuffer = reply[10];
    request = {64, 0, 0x8000000Au, 0, 6, request_address, 9,
        client_address, 0xFF, 0, result_address, 4, 1, loadServer};
    std::memcpy(ram + request_address, request.data(), sizeof(request));
    transfer(64);
    assert(runtime.memory().read32(result_address) == 0x30333432u);
    const char modulePath[] = "cdrom0:\\SIO2MAN.IRX;1";
    constexpr uint32_t moduleRequestSize = 512;
    std::memset(ram + args_address, 0, moduleRequestSize);
    std::memcpy(ram + args_address + 8, modulePath, sizeof(modulePath));
    request = {64, loadBuffer, 0x8000000Au, 0, 6, request_address, 10,
        client_address, 0, moduleRequestSize, result_address, 8, 1, loadServer};
    std::memcpy(ram + request_address, request.data(), sizeof(request));
    transfer(64, moduleRequestSize, loadBuffer);
    std::memcpy(reply.data(), ram + reply_address, sizeof(reply));
    assert(reply[2] == 0x80000008u && reply[6] == 10 && reply[8] == 0x8000000Au);
    assert(runtime.memory().read32(result_address) == 0x100);
    assert(runtime.memory().read32(result_address + 4) == 0);
    ps2_stubs::setPadOverrideState(0xBFFF, 0x22, 0x33, 0x44, 0x55);
    const std::array<uint8_t, 9> poll{0x01, 0x42};
    const std::array<uint8_t, 9> expectedPoll{0xFF, 0x73, 0x5A, 0xFF, 0xBF, 0x44, 0x55, 0x22, 0x33};
    std::array<uint8_t, 9> pollResponse{};
    assert(ps2_stubs::sio2PollPad(&runtime, 0, poll, pollResponse) && pollResponse == expectedPoll);
    assert(!ps2_stubs::sio2PollPad(&runtime, 1, poll, pollResponse));
    ps2_stubs::clearPadOverrideState();
    const char padModulePath[] = "cdrom0:\\PADMAN.IRX;1";
    std::memset(ram + args_address + 8, 0, 252);
    std::memcpy(ram + args_address + 8, padModulePath, sizeof(padModulePath));
    transfer(64, moduleRequestSize, loadBuffer);
    assert(runtime.memory().read32(result_address) == 0x101);

    request = {64, 0, 0x80000009u, 0, 6, request_address, 11, client_address, 0x80000100u};
    std::memcpy(ram + request_address, request.data(), sizeof(request));
    transfer(64);
    std::memcpy(reply.data(), ram + reply_address, sizeof(reply));
    assert(reply[2] == 0x80000008u && reply[6] == 11 && reply[9] && reply[10]);
    const auto padServer = reply[9];
    const auto padBuffer = reply[10];
    const auto callPad = [&](uint32_t operation, uint32_t area = 0, uint32_t value = 0) {
        std::memset(ram + args_address, 0, 128);
        runtime.memory().write32(args_address, operation);
        runtime.memory().write32(args_address + 16, area);
        runtime.memory().write32(args_address + 12, value);
        request = {64, padBuffer, 0x8000000Au, 0, 6, request_address, 12,
            client_address, 1, 128, result_address, 128, 1, padServer};
        std::memcpy(ram + request_address, request.data(), sizeof(request));
        transfer(64, 128, padBuffer);
        return runtime.memory().read32(result_address + 12);
    };
    assert(callPad(0x10) == 1);
    assert(callPad(0x12) == 0x403);
    assert(callPad(0x0C) == 2);
    constexpr uint32_t padArea = 0x12000;
    ps2_stubs::setPadOverrideState(0xBFFF, 0x22, 0x33, 0x44, 0x55);
    assert(callPad(1, padArea) == 1);
    assert(runtime.memory().read32(padArea + 128 + 88) == 1);
    assert(ram[padArea + 128 + 3] == 0xBF && ram[padArea + 128 + 112] == 6);
    ps2_stubs::setPadOverrideState(0xFFFF, 0x80, 0x80, 0x80, 0x80);
    ps2_stubs::publishSifPadFrames(runtime);
    assert(runtime.memory().read32(padArea + 88) == 2 && ram[padArea + 3] == 0xFF);
    assert(callPad(0x06, 2, 0) == 1);
    assert(runtime.memory().read32(padArea + 128 + 88) == 3);
    assert(ram[padArea + 128 + 1] == 0x41 && ram[padArea + 128 + 110] == 2);
    assert(callPad(0x08, 0xFFFF, 0xFFFF0100) == 1);
    assert(runtime.memory().read32(padArea + 88) == 4);
    assert(ram[padArea + 40] == 0 && ram[padArea + 41] == 1 && ram[padArea + 45] == 0xFF);
    ps2_stubs::setPadOverrideState(0xFFF7, 0x80, 0x80, 0x80, 0x80);
    ps2_stubs::publishSifPadFrames(runtime);
    assert(runtime.memory().read32(padArea + 128 + 88) == 5);
    assert(ram[padArea + 128 + 2] == 0xF7 && ram[padArea + 128 + 3] == 0xFF);
    ps2_stubs::setPadOverrideState(0xFFFF, 0x80, 0x80, 0x80, 0x80);
    ps2_stubs::publishSifPadFrames(runtime);
    assert(runtime.memory().read32(padArea + 88) == 6);
    assert(ram[padArea + 2] == 0xFF && ram[padArea + 3] == 0xFF);
    assert(callPad(0x0E) == 1);
    ps2_stubs::publishSifPadFrames(runtime);
    assert(runtime.memory().read32(padArea + 128 + 88) == 5);
    ps2_stubs::clearPadOverrideState();
    const auto loadModule = [&](const char *name) {
        std::memset(ram + args_address, 0, moduleRequestSize);
        std::memcpy(ram + args_address + 8, name, std::strlen(name) + 1);
        request = {64, loadBuffer, 0x8000000Au, 0, 6, request_address, 13,
            client_address, 0, moduleRequestSize, result_address, 8, 1, loadServer};
        std::memcpy(ram + request_address, request.data(), sizeof(request));
        transfer(64, moduleRequestSize, loadBuffer);
        return runtime.memory().read32(result_address);
    };
    assert(loadModule("cdrom0:\\MCSERV.IRX;1") == UINT32_MAX);
    assert(loadModule("cdrom0:\\MCMAN.IRX;1") == 0x102);
    assert(std::filesystem::is_directory(paths.mcRoot));
    assert(loadModule("cdrom0:\\MCSERV.IRX;1") == 0x103);
    assert(loadModule("cdrom0:\\LIBASPS2.IRX;1") == UINT32_MAX);
    assert(loadModule("cdrom0:\\LIBSD.IRX;1") == 0x104);
    assert(loadModule("cdrom0:\\LIBSD.IRX;1") == 0x104);
    assert(loadModule("cdrom0:\\LIBASPS2.IRX;1") == 0x105);
    assert(loadModule("cdrom0:\\LIBASPS2.IRX;1") == 0x105);

    request = {64, 0, 0x80000009u, 0, 6, request_address, 17, client_address, 0x80000604u};
    std::memcpy(ram + request_address, request.data(), sizeof(request));
    transfer(64);
    std::memcpy(reply.data(), ram + reply_address, sizeof(reply));
    assert(reply[2] == 0x80000008u && reply[6] == 17 && reply[9] && reply[10]);
    const auto aspServer = reply[9];
    const auto aspBuffer = reply[10];
    std::memset(ram + args_address, 0, 0x138);
    request = {64, aspBuffer, 0x8000000Au, 0, 6, request_address, 18,
        client_address, 0x13800601u, 0x138, result_address, 4, 1, aspServer};
    std::memcpy(ram + request_address, request.data(), sizeof(request));
    transfer(64, 0x138, aspBuffer);
    assert(runtime.memory().read32(result_address) == 0x7000);

    // A PAL-format guest registration is enough to reach the table setup phase.
    constexpr uint32_t eeQueue = 0x12000;
    constexpr uint32_t eeServer = 0x12100;
    constexpr uint32_t eeBuffer = 0x004D4000;
    constexpr uint32_t eeAspCallback = 0x002B91A8;
    constexpr uint32_t eeQueueHead = 0x004DF3E8;
    constexpr uint32_t eeServerThreadId = 0x004716BC;
    constexpr uint32_t eeServerEntry = 0x002B9218;
    runtime.memory().write32(eeQueue + 8, eeServer);
    runtime.memory().write32(eeServer, 0x80000605);
    runtime.memory().write32(eeServer + 4, eeAspCallback);
    runtime.memory().write32(eeServer + 8, eeBuffer);
    runtime.registerFunction(eeAspCallback, [](uint8_t*, R5900Context*, PS2Runtime*) {
        assert(false && "ASP table setup must not invoke a reverse callback");
    });

    const auto startAsp = [&](uint32_t count) {
        runtime.memory().write32(args_address + 0x18, count);
        request = {64, aspBuffer, 0x8000000Au, 0, 6, request_address, 18,
            client_address, 0x13800601u, 0x138, result_address, 4, 1, aspServer};
        std::memcpy(ram + request_address, request.data(), sizeof(request));
        transfer(64, 0x138, aspBuffer);
        return runtime.memory().read32(result_address);
    };
    const auto stopAsp = [&] {
        request = {64, 0, 0x8000000Au, 0, 6, request_address, 19,
            client_address, 0x202, 0, 0, 0, 1, aspServer};
        std::memcpy(ram + request_address, request.data(), sizeof(request));
        transfer(64);
        std::memcpy(reply.data(), ram + reply_address, sizeof(reply));
        assert(reply[2] == 0x80000008u && reply[6] == 19);
        assert(!ps2_stubs::palAspSpu2State().configured);
    };

    // Delay guest registration past the old 50 ms host deadline. Then allow a
    // worker to exit before registering and verify that the bind fails promptly.
    runtime.registerFunction(eeServerEntry, [](uint8_t*, R5900Context* worker, PS2Runtime* peerRuntime) {
        {
            PS2Runtime::GuestExecutionReleaseScope release(peerRuntime);
            std::this_thread::sleep_for(std::chrono::milliseconds(80));
        }
        if (getRegU32(worker, 4))
            peerRuntime->memory().write32(eeQueueHead, eeQueue);
        worker->pc = 0;
    });
    const auto startWhileWorkerRuns = [&](bool registers) {
        constexpr uint32_t threadParamsAddress = 0x12500;
        const std::array<uint32_t, 7> params{0, eeServerEntry, 0x13000, 0x1000, 0, 1, 0};
        std::memcpy(ram + threadParamsAddress, params.data(), sizeof(params));
        R5900Context thread{};
        SET_GPR_U32(&thread, 4, threadParamsAddress);
        ps2_syscalls::CreateThread(ram, &thread, &runtime);
        const auto id = getRegU32(&thread, 2);
        assert(id > 0 && id <= 0xFF);
        runtime.memory().write32(eeServerThreadId, id);
        runtime.memory().write32(eeQueueHead, 0);
        SET_GPR_U32(&thread, 4, id);
        SET_GPR_U32(&thread, 5, registers);
        PS2Runtime::GuestExecutionScope execution(&runtime);
        ps2_syscalls::StartThread(ram, &thread, &runtime);
        assert(getRegU32(&thread, 2) == 0);
        const auto status = startAsp(0);
        runtime.memory().write32(eeServerThreadId, 0);
        return status;
    };
    assert(startWhileWorkerRuns(false) == 0x7000u);
    assert(startWhileWorkerRuns(true) == 0);
    stopAsp();

    runtime.memory().write32(eeServer + 8, 0x12200);
    assert(startAsp(0) == 0x7000u);
    runtime.memory().write32(eeServer + 8, eeBuffer);

    const auto aspHeap = callHeap(1, 12000);
    assert(aspHeap && callHeap(2, aspHeap) == 0);
    std::memset(ram + aspHeap, 0xA5, 12000);
    runtime.memory().write32(args_address + 0x14, 200);
    runtime.memory().write32(args_address + 0x1C, 5);
    std::memset(ram + args_address + 0xB8, 'a', 0x80);
    assert(startAsp(1000) == 0x302u);
    std::memset(ram + args_address + 0xB8, 0, 0x80);
    assert(startAsp(0x7FFFFFFFu) == 3);
    assert(runtime.memory().read32(aspHeap) == 0xA5A5A5A5u);
    assert(startAsp(1000) == 0);
    assert(ps2_stubs::palAspSpu2State().configured);
    assert(std::all_of(ram + aspHeap, ram + aspHeap + 12000, [](uint8_t byte) { return byte == 0; }));

    // Path-based media open completes DMA even when ASP cannot provide a handle.
    const auto openAspMedia = [&](uint32_t command, const char *path, uint32_t size,
                                  uint32_t resultBytes, bool succeeds) {
        std::memcpy(ram + args_address, path, size);
        runtime.memory().write32(result_address, 0xA5A5A5A5u);
        runtime.memory().write32(result_address + 4, 0xA5A5A5A5u);
        request = {64, aspBuffer, 0x8000000Au, 0, 6, request_address, 27,
            client_address, command, size, result_address, resultBytes, 1, aspServer};
        std::memcpy(ram + request_address, request.data(), sizeof(request));
        transfer(64, size, aspBuffer, succeeds);
        if (succeeds)
        {
            std::memcpy(reply.data(), ram + reply_address, sizeof(reply));
            assert(reply[2] == 0x80000008u && reply[6] == 27 && reply[8] == 0x8000000Au);
            assert(runtime.memory().read32(result_address + 4) == UINT32_MAX);
        }
        return runtime.memory().read32(result_address);
    };
    constexpr char mediaPath[] = "missing";
    assert(openAspMedia(0x00400A46u, mediaPath, sizeof(mediaPath), 8, true) == 0x300u);
    assert(openAspMedia(0x00400A78u, mediaPath, sizeof(mediaPath), 8, true) == 0x301u);
    assert(openAspMedia(0x00400A79u, mediaPath, sizeof(mediaPath), 8, true) == 0x301u);
    assert(openAspMedia(0x00400A79u, mediaPath, sizeof(mediaPath) - 1, 8, true) == 0x302u);

    std::ostringstream dmaError;
    auto *previousLog = std::cerr.rdbuf(dmaError.rdbuf());
    const auto rejectedStatus = openAspMedia(0x00400A79u, mediaPath, sizeof(mediaPath), 4, false);
    std::cerr.rdbuf(previousLog);
    assert(rejectedStatus == 0xA5A5A5A5u);
    assert(runtime.memory().read32(result_address + 4) == 0xA5A5A5A5u);
    assert(dmaError.str().find("command=0x400a79 ee_address=0x11000 ee_result=0x10540 "
                              "size=8 result_size=4 dma_status=0 reason=invalid-media-open-packet")
           != std::string::npos);

    // Exercise the runtime bridge with a synthetic EE dispatcher.
    runtime.registerFunction(eeAspCallback, [](uint8_t*, R5900Context* ctx, PS2Runtime* peerRuntime) {
        const auto command = getRegU32(ctx, 4);
        assert(command == 0x01400FEAu || command == 0x01800FEBu);
        assert(getRegU32(ctx, 5) == eeBuffer);
        assert(getRegU32(ctx, 6) == (command == 0x01400FEAu ? 20u : 24u));
        assert(peerRuntime->memory().read32(eeBuffer + 0x0C) == command);
        peerRuntime->memory().write32(eeBuffer, 1);
        setReturnS32(ctx, eeBuffer);
        ctx->pc = getRegU32(ctx, 31);
    });
    for (const auto command : {0x01400FEAu, 0x01800FEBu})
    {
        const size_t size = command == 0x01400FEAu ? 20 : 24;
        std::array<uint8_t, 24> input{};
        std::array<uint8_t, 12> output{};
        std::memcpy(input.data() + 0x0C, &command, sizeof(command));
        input[0x10] = 16;
        assert(!ps2_stubs::callPalAspEe(runtime, command, 0x01FFF000, {input.data(), size - 4}, output));
        assert(ps2_stubs::callPalAspEe(runtime, command, 0x01FFF000, {input.data(), size}, output));
        assert(output[0] == 1);
    }

    std::array<std::uint32_t, 497> pcmBatch{};
    request = {64, aspBuffer, 0x8000000Au, 0, 5, request_address, 29,
        client_address, 0x7C40012Fu, sizeof(pcmBatch), 0, 0, 0, aspServer};
    std::memcpy(ram + args_address, pcmBatch.data(), sizeof(pcmBatch));
    std::memcpy(ram + request_address, request.data(), sizeof(request));
    transfer(64, sizeof(pcmBatch), aspBuffer);
    assert(runtime.memory().read32(request_address + 0x10) == 0);

    std::array<std::uint32_t, 7> pcmCreate{eeAspCallback, 2, 2, 256, 1024, 48000, 0};
    const auto createPcm = [&] {
        request = {64, aspBuffer, 0x8000000Au, 0, 6, request_address, 24,
            client_address, 0x07000A7Du, sizeof(pcmCreate), result_address, 8, 1, aspServer};
        std::memcpy(ram + args_address, pcmCreate.data(), sizeof(pcmCreate));
        std::memcpy(ram + request_address, request.data(), sizeof(request));
        transfer(64, sizeof(pcmCreate), aspBuffer);
        return runtime.memory().read32(result_address);
    };
    assert(createPcm() == 0 && runtime.memory().read32(result_address + 4) == 0x20000000u);
    pcmCreate[5] = 44100;
    assert(createPcm() == 0x301u && runtime.memory().read32(result_address + 4) == UINT32_MAX);
    pcmCreate[5] = 48000;
    assert(createPcm() == 0 && runtime.memory().read32(result_address + 4) == 0x20000001u);

    pcmBatch[0x604 / 4 + 1] = 0x50000000u;
    pcmBatch[0x604 / 4 + 5] = 0x1101u;
    request = {64, aspBuffer, 0x8000000Au, 0, 5, request_address, 25,
        client_address, 0x7C40012Fu, sizeof(pcmBatch), 0, 0, 0, aspServer};
    std::memcpy(ram + args_address, pcmBatch.data(), sizeof(pcmBatch));
    std::memcpy(ram + request_address, request.data(), sizeof(request));
    transfer(64, sizeof(pcmBatch), aspBuffer);
    assert(runtime.memory().read32(request_address + 0x10) == 0);

    constexpr uint32_t stateAddress = 0x14000;
    constexpr uint32_t stateSize = 0x50C;
    const auto queryAspState = [&](uint32_t activeStreams) {
        std::memset(ram + stateAddress - 1, 0xA5, stateSize + 2);
        request = {64, 0, 0x8000000Au, 0, 6, request_address, 28,
            client_address, 0x00050F2Eu, 0, stateAddress, stateSize, 1, aspServer};
        std::memcpy(ram + request_address, request.data(), sizeof(request));
        transfer(64);
        std::memcpy(reply.data(), ram + reply_address, sizeof(reply));
        assert(reply[2] == 0x80000008u && reply[6] == 28);
        assert(runtime.memory().read32(stateAddress + 8) == activeStreams);
        assert(runtime.memory().read32(stateAddress + stateSize - 4) == 0);
        assert(ram[stateAddress - 1] == 0xA5 && ram[stateAddress + stateSize] == 0xA5);
    };
    queryAspState(1);

    runtime.memory().write32(args_address, 0x20000000u);
    request = {64, aspBuffer, 0x8000000Au, 0, 5, request_address, 26,
        client_address, 0x00400082u, 4, 0, 0, 0, aspServer};
    std::memcpy(ram + request_address, request.data(), sizeof(request));
    transfer(64, 4, aspBuffer);
    assert(runtime.memory().read32(request_address + 0x10) == 0);
    queryAspState(0);
    assert(createPcm() == 0 && runtime.memory().read32(result_address + 4) == 0x20000000u);
    runtime.memory().write32(args_address, 2);
    request = {64, aspBuffer, 0x8000000Au, 0, 6, request_address, 22,
        client_address, 0x0040072Cu, 4, result_address, 4, 1, aspServer};
    std::memcpy(ram + request_address, request.data(), sizeof(request));
    transfer(64, 4, aspBuffer);
    assert(runtime.memory().read32(result_address) == 0);
    assert(ps2_stubs::palAspSpu2State().outputMode == 2);
    runtime.memory().write32(args_address, 4);
    std::memcpy(ram + request_address, request.data(), sizeof(request));
    transfer(64, 4, aspBuffer);
    assert(runtime.memory().read32(result_address) == 1);
    assert(ps2_stubs::palAspSpu2State().outputMode == 2);
    request = {64, aspBuffer, 0x8000000Au, 0, 5, request_address, 23,
        client_address, 0x00400173u, 4, 0, 0, 0, aspServer};
    std::memcpy(ram + request_address, request.data(), sizeof(request));
    transfer(64, 4, aspBuffer);
    assert(runtime.memory().read32(request_address + 0x10) == 0);
    const auto occupiedHeap = callHeap(1, 12000);
    assert(occupiedHeap != aspHeap && callHeap(2, occupiedHeap) == 0);

    stopAsp();
    const auto recycledHeap = callHeap(1, 12000);
    assert(recycledHeap == aspHeap && callHeap(2, recycledHeap) == 0);
    runtime.memory().write32(args_address, 0x10000000u);
    request = {64, aspBuffer, 0x8000000Au, 0, 6, request_address, 20,
        client_address, 0x00400082u, 4, 0, 0, 1, aspServer};
    std::memcpy(ram + request_address, request.data(), sizeof(request));
    transfer(64, 4, aspBuffer);
    std::memcpy(reply.data(), ram + reply_address, sizeof(reply));
    assert(reply[2] == 0x80000008u && reply[6] == 20);
    request[6] = 21;
    request[8] = 0x00400685u;
    request[10] = result_address;
    request[11] = 4;
    runtime.memory().write32(result_address, UINT32_MAX);
    std::memcpy(ram + request_address, request.data(), sizeof(request));
    transfer(64, 4, aspBuffer);
    assert(runtime.memory().read32(result_address) == 0);

    request = {64, 0, 0x80000009u, 0, 6, request_address, 14, client_address, 0x80000400u};
    std::memcpy(ram + request_address, request.data(), sizeof(request));
    transfer(64);
    std::memcpy(reply.data(), ram + reply_address, sizeof(reply));
    assert(reply[2] == 0x80000008u && reply[6] == 14 && reply[9] && reply[10]);
    request = {64, 0, 0x8000000Au, 0, 6, request_address, 15,
        client_address, 0xFE, 0, result_address, 12, 1, reply[9]};
    std::memcpy(ram + request_address, request.data(), sizeof(request));
    transfer(64);
    assert(runtime.memory().read32(result_address) == 0);
    assert(runtime.memory().read32(result_address + 4) == 0x20F);
    assert(runtime.memory().read32(result_address + 8) == 0x220);
    constexpr std::uint32_t mcInfoAddress = 0x14000;
    const std::array<std::uint32_t, 12> mcInfoRequest{0, 0, 0, 1, 1, 1, 0, mcInfoAddress};
    std::memcpy(ram + args_address, mcInfoRequest.data(), sizeof(mcInfoRequest));
    std::memset(ram + mcInfoAddress, 0xA5, 192);
    request[6] = 22;
    request[8] = 0x01;
    request[9] = sizeof(mcInfoRequest);
    request[11] = 4;
    std::memcpy(ram + request_address, request.data(), sizeof(request));
    transfer(64, sizeof(mcInfoRequest), reply[10]);
    assert(runtime.memory().read32(result_address) == 0);
    assert(runtime.memory().read32(mcInfoAddress) == 2);
    assert(runtime.memory().read32(mcInfoAddress + 4) == 0x2000);
    assert(runtime.memory().read32(mcInfoAddress + 144) == 1);
    assert(runtime.memory().read32(mcInfoAddress + 188) == 0);
    const std::array<std::uint32_t, 261> mcChdirRequest{0, 0, 0, 0, mcInfoAddress, '/'};
    std::memcpy(ram + args_address, mcChdirRequest.data(), sizeof(mcChdirRequest));
    std::memset(ram + mcInfoAddress, 0xA5, 1024);
    request[6] = 23;
    request[8] = 0x0C;
    request[9] = sizeof(mcChdirRequest);
    std::memcpy(ram + request_address, request.data(), sizeof(request));
    transfer(64, sizeof(mcChdirRequest), reply[10]);
    assert(runtime.memory().read32(result_address) == 0);
    assert(runtime.memory().read32(mcInfoAddress) == '/');
    assert(runtime.memory().read32(mcInfoAddress + 1020) == 0);
    // Check native persistence through the libmc bridge independently of PAL menu timing.
    const auto saveDir = "/dof-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    const auto saveName = saveDir + "/slot.dat";
    const auto mcRpc = [&](std::uint32_t operation, const auto& argument) {
        std::memcpy(ram + args_address, argument.data(), sizeof(argument));
        ++request[6];
        request[8] = operation;
        request[9] = sizeof(argument);
        std::memcpy(ram + request_address, request.data(), sizeof(request));
        transfer(64, sizeof(argument), reply[10]);
        return static_cast<std::int32_t>(runtime.memory().read32(result_address));
    };
    const auto mcPathRpc = [&](std::uint32_t operation, const std::string& path, std::uint32_t flags = 0) {
        std::array<std::uint32_t, 261> payload{0, 0, flags};
        std::memcpy(payload.data() + 5, path.c_str(), path.size() + 1);
        return mcRpc(operation, payload);
    };
    const auto openSave = [&](std::uint32_t flags) { return mcPathRpc(0x02, saveName, flags); };
    const auto closeSave = [&](std::int32_t fd) {
        return mcRpc(0x03, std::array<std::int32_t, 12>{fd});
    };
    assert(mcPathRpc(0x02, saveDir, 0x40) == 0);
    assert(openSave(PS2_FIO_O_RDONLY) == -4);
    const auto saveFd = openSave(PS2_FIO_O_WRONLY | PS2_FIO_O_CREAT);
    assert(saveFd >= 0);
    constexpr std::array<std::uint8_t, 4> saveBytes{0xa5, 0x00, 0x71, 0xff};
    ram[read_address] = saveBytes[3];
    const std::array<std::uint32_t, 12> writePacket{static_cast<std::uint32_t>(saveFd),
        0, 0, 1, 0, 3, read_address, 0, 0x007100a5};
    assert(mcRpc(0x06, writePacket) == saveBytes.size());
    const std::array<std::int32_t, 12> flushPacket{saveFd};
    assert(mcRpc(0x0A, flushPacket) == 0);
    assert(closeSave(saveFd) == 0);
    assert(mcRpc(0x0A, flushPacket) == -4);
    const auto loadFd = openSave(PS2_FIO_O_RDONLY);
    assert(loadFd >= 0);
    std::memset(ram + read_address, 0xcc, saveBytes.size() + 3);
    std::memset(ram + mcInfoAddress, 0xa5, 144);
    const std::array<std::uint32_t, 12> readPacket{static_cast<std::uint32_t>(loadFd),
        0, 0, 5, 0, 0, read_address + 1, mcInfoAddress};
    assert(mcRpc(0x05, readPacket) == saveBytes.size());
    assert(std::memcmp(ram + read_address + 1, saveBytes.data(), saveBytes.size()) == 0);
    assert(ram[read_address] == 0xcc && ram[read_address + 5] == 0xcc);
    assert(runtime.memory().read64(mcInfoAddress) == 0);
    assert(mcRpc(0x05, readPacket) == 0);
    assert(closeSave(loadFd) == 0);
    assert(closeSave(loadFd) == -4);
    // MCSERV returns 64-byte entries to EE RAM and paginates without repeating entries.
    constexpr auto tableAddress = mcInfoAddress;
    const auto listSave = [&](uint32_t mode, const std::string &pattern) {
        std::array<std::uint32_t, 261> payload{0, 0, mode, 1, tableAddress};
        std::memcpy(payload.data() + 5, pattern.c_str(), pattern.size() + 1);
        return mcRpc(0x0D, payload);
    };
    std::memset(ram + tableAddress, 0xA5, 65);
    const auto listed = listSave(0, saveDir + "/*.dat");
    assert(listed == 1);
    assert(runtime.memory().read32(tableAddress + 16) == saveBytes.size());
    assert(std::memcmp(ram + tableAddress + 32, "slot.dat", 9) == 0);
    assert(ram[tableAddress + 64] == 0xA5);
    const auto nextPage = listSave(1, "");
    assert(nextPage == 0);
    const auto firstEntry = listSave(0, saveDir + "/*");
    assert(firstEntry == 1 && std::memcmp(ram + tableAddress + 32, ".", 2) == 0);
    const auto secondEntry = listSave(1, "");
    assert(secondEntry == 1 && std::memcmp(ram + tableAddress + 32, "..", 3) == 0);
    const auto thirdEntry = listSave(1, "");
    assert(thirdEntry == 1 && std::memcmp(ram + tableAddress + 32, "slot.dat", 9) == 0);
    const auto endOfList = listSave(1, "");
    assert(endOfList == 0);
    const auto noMatch = listSave(0, saveDir + "/*.missing");
    assert(noMatch == 0);
    assert(mcPathRpc(0x0F, saveDir) == -6);
    assert(mcPathRpc(0x0F, saveName) == 0);
    assert(mcPathRpc(0x0F, saveDir) == 0);
    assert(openSave(PS2_FIO_O_RDONLY) == -4);
    std::cout << "Native save backend: create, close, reopen, read, directory listing and delete passed.\n";
    SET_GPR_U32(&ctx, 2, 1); // ResetEE's number remains in the result register.
    SET_GPR_U32(&ctx, 3, 0x7C);
    SET_GPR_U32(&ctx, 4, 4);
    runtime.handleSyscall(ram, &ctx, 0);
    assert(getRegU32(&ctx, 2) == UINT32_MAX);
    if (hasDiscSectors) {
        request = {64, 0, 0x80000009u, 0, 6, request_address, 16, client_address, 0x80000597u};
        std::memcpy(ram + request_address, request.data(), sizeof(request));
        transfer(64);
        std::memcpy(reply.data(), ram + reply_address, sizeof(reply));
        assert(reply[2] == 0x80000008u && reply[6] == 16 && reply[9] && reply[10]);
        const auto searchServer = reply[9];
        const auto searchBuffer = reply[10];
        const auto searchDisc = [&](const char* path) {
            std::memset(ram + args_address, 0, 0x128);
            std::memcpy(ram + args_address + 0x24, path, std::strlen(path) + 1);
            runtime.memory().write32(args_address + 0x124, args_address);
            request = {64, searchBuffer, 0x8000000Au, 0, 6, request_address, 17,
                client_address, 0, 0x128, result_address, 4, 1, searchServer};
            std::memcpy(ram + request_address, request.data(), sizeof(request));
            transfer(64, 0x128, searchBuffer);
            return runtime.memory().read32(result_address);
        };
        assert(searchDisc("\\LIBSD.IRX;1") == 1);
        assert(runtime.memory().read32(args_address) == 1787108);
        assert(runtime.memory().read32(args_address + 4) == 25317);
        assert(searchDisc("\\MOVIES\\TITLE_D.PSS;1") == 1);
        assert(searchDisc("\\NO-SUCH-FILE.IRX;1") == 0);
        std::cout << "PAL sector reads and disc file search passed using "
                  << (paths.cdImage.empty() ? "installed files" : "an ISO image") << ".\n";
    }
    std::cout << "FILEIO, CD/DVD initialization, IOP reset, IOP heap, LOADFILE, PADMAN and MCSERV startup RPC checks passed.\n";
}

