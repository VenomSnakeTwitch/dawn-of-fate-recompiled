#include "ps2_runtime.h"
#include "ps2_runtime_macros.h"
#include "register_functions.h"
#include "Stubs/SIF.h"
#include "Syscalls/Interrupt.h"

#undef NDEBUG
#include <array>
#include <cassert>
#include <cstring>
#include <iostream>

namespace {
constexpr std::uint32_t ee_rpc_state = 0x004DF3C0;
constexpr std::uint32_t ee_set_rpc_queue = 0x003DA110;
constexpr std::uint32_t ee_register_rpc = 0x003DA1A8;
constexpr std::uint32_t ee_handle_bind = 0x003D9C60;
constexpr std::uint32_t ee_send_command = 0x003D9488;
constexpr std::uint32_t test_queue = 0x01E00400;
constexpr std::uint32_t test_server = 0x01E00500;
constexpr std::uint32_t test_bind = 0x01E00600;
constexpr std::uint32_t captured_bind_reply = 0x01E00700;
constexpr std::uint32_t ee_audio_start = 0x00118710;
constexpr std::uint32_t ee_configure_audio = 0x002B8198;
constexpr std::uint32_t ee_check_modules = 0x002B8150;
constexpr std::uint32_t ee_send_start_rpc = 0x002B9328;
constexpr std::uint32_t captured_packet = 0x01E00200;
constexpr std::uint32_t callback = 0x002B91A8;
constexpr std::uint32_t server_thread = 0x002B9218;
constexpr std::uint32_t packet_address = 0x004D4000;
constexpr std::uint32_t test_handler = 0x01E00000;
constexpr std::uint32_t return_address = 0x01E00100;

// Isolate the game's packet construction from the disc and the IOP.
void modules_available(std::uint8_t*, R5900Context* ctx, PS2Runtime*) {
    setReturnS32(ctx, 0);
    ctx->pc = getRegU32(ctx, 31);
}

void capture_start_packet(std::uint8_t* ram, R5900Context* ctx, PS2Runtime*) {
    std::memcpy(ram + captured_packet, ram + getRegU32(ctx, 4), 0x138);
    ctx->pc = return_address;
}

void capture_bind_reply(std::uint8_t* ram, R5900Context* ctx, PS2Runtime*) {
    assert(getRegU32(ctx, 4) == 0x80000008);
    assert(getRegU32(ctx, 6) == 64);
    const auto packet = getRegU32(ctx, 5) & 0x1FFFFFFFu;
    assert(packet <= 0x02000000 - 64);
    std::memcpy(ram + captured_bind_reply, ram + packet, 64);
    ctx->pc = getRegU32(ctx, 31);
}

void check_handler(std::uint8_t*, R5900Context* ctx, PS2Runtime*) {
    assert(getRegU32(ctx, 4) == 0x004D4100);
    assert(getRegU32(ctx, 5) == 3);
    assert(getRegU32(ctx, 6) == 4);
    assert(getRegU32(ctx, 7) == 5);
    setReturnS32(ctx, 7);
    ctx->pc = getRegU32(ctx, 31);
}
}

int main(int argc, char** argv) {
    assert(argc == 2);
    PS2Runtime runtime;
    assert(runtime.memory().initialize());
    registerAllFunctions(runtime);
    runtime.registerFunction(test_handler, check_handler);
    assert(runtime.lookupFunction(server_thread));

    assert(runtime.loadELF(argv[1]));
    auto* ram = runtime.memory().getRDRAM();

    // A set bit 31 in completed IPU data is distinct from the busy flag at bit 63.
    constexpr std::uint32_t ee_read_ipu_command = 0x003C9DF8;
    constexpr std::uint32_t ee_request_ipu_input = 0x003C5CD0;
    const auto request_ipu_input = runtime.lookupFunction(ee_request_ipu_input);
    const auto read_ipu_command = runtime.lookupFunction(ee_read_ipu_command);
    assert(request_ipu_input && read_ipu_command);
    runtime.registerFunction(ee_request_ipu_input, [](std::uint8_t*, R5900Context*, PS2Runtime*) {
        assert(false && "completed IPU command requested more input");
    });
    runtime.memory().write128(0x10007010, _mm_set_epi64x(0, 0xE00128B3u));
    runtime.memory().write32(0x10002000, 0x40000000);
    R5900Context ipu{};
    ipu.pc = ee_read_ipu_command;
    SET_GPR_U32(&ipu, 29, 0x01FFF000);
    SET_GPR_U32(&ipu, 31, return_address);
    read_ipu_command(ram, &ipu, &runtime);
    assert(ipu.pc == return_address && GPR_U64((&ipu), 2) == 0xB32801E0u);
    runtime.memory().write32(0x10002010, 0x40000000);
    runtime.registerFunction(ee_request_ipu_input, request_ipu_input);
    runtime.registerFunction(ee_check_modules, modules_available);
    runtime.registerFunction(ee_send_start_rpc, capture_start_packet);
    const auto start = runtime.lookupFunction(ee_audio_start);
    assert(start && runtime.lookupFunction(ee_configure_audio));
    R5900Context audio{};
    audio.pc = ee_audio_start;
    SET_GPR_U32(&audio, 29, 0x01FFF000);
    SET_GPR_U32(&audio, 31, return_address);
    start(ram, &audio, &runtime);
    assert(audio.pc == return_address);
    std::array<std::uint32_t, 0x138 / 4> packet{};
    std::memcpy(packet.data(), ram + captured_packet, sizeof(packet));
    assert(packet[0x00 / 4] == 60);
    assert(packet[0x04 / 4] == 1);
    assert(packet[0x08 / 4] == 48);
    assert(packet[0x0C / 4] == 2);
    assert(packet[0x10 / 4] == 16);
    assert(packet[0x14 / 4] == 200);
    assert(packet[0x18 / 4] == 1000);
    assert(packet[0x1C / 4] == 5);
    assert(packet[0x30 / 4] == 1);
    assert(packet[0x34 / 4] == 48000);
    constexpr char audioDirectory[] = "../data/audio";
    constexpr char streamDirectory[] = "../data/audio/ps2";
    assert(std::memcmp(reinterpret_cast<const char*>(packet.data()) + 0x38,
                       audioDirectory, sizeof(audioDirectory)) == 0);
    assert(std::memcmp(reinterpret_cast<const char*>(packet.data()) + 0xB8,
                       streamDirectory, sizeof(streamDirectory)) == 0);

    const auto run = [&](std::uint32_t address, const std::array<std::uint32_t, 7>& args) {
        R5900Context ctx{};
        ctx.pc = address;
        SET_GPR_U32(&ctx, 29, 0x01FFF000);
        SET_GPR_U32(&ctx, 31, return_address);
        for (std::size_t i = 0; i < args.size(); ++i)
            SET_GPR_U32(&ctx, 4 + i, args[i]);
        const auto fn = runtime.lookupFunction(address);
        assert(fn);
        fn(ram, &ctx, &runtime);
        assert(ctx.pc == return_address);
        return getRegU32(&ctx, 2);
    };
    // The original vkFont constructor dispatches through the PAL vtable at +0x2C.
    constexpr std::uint32_t eeFontConstructor = 0x002EF528;
    constexpr std::uint32_t eeFontTypeGetter = 0x002F7040;
    constexpr std::uint32_t fontVtable = 0x004B13F8;
    constexpr std::uint32_t baseTypeGlobal = 0x00473B70;
    constexpr std::uint32_t fontTypeGlobal = 0x0047212C;
    constexpr std::uint32_t typeDescriptor = 0x01E00C00;
    constexpr std::uint32_t typeVtable = 0x01E00D00;
    constexpr std::uint32_t fontObject = 0x01E00E00;
    constexpr std::uint32_t recordTypeHandler = test_handler + 8;
    auto& fontMemory = runtime.memory();
    assert(fontMemory.read32(fontVtable + 0x2C) == eeFontTypeGetter);
    assert(runtime.hasFunction(eeFontTypeGetter));
    assert(runtime.hasFunction(fontMemory.read32(0x004B1334)));
    assert(runtime.hasFunction(fontMemory.read32(0x004B137C)));
    constexpr std::uint32_t textureFontVtable = 0x004B1308;
    assert(fontMemory.read32(textureFontVtable + 0x94) == 0x002F37F0);
    assert(fontMemory.read32(textureFontVtable + 0x9C) == 0x002F3A28);
    assert(fontMemory.read32(textureFontVtable + 0xA4) == 0x002F57F0);
    assert(fontMemory.read32(textureFontVtable + 0x3C) == 0x00351880);
    assert(runtime.hasFunction(0x002F37F0) && runtime.hasFunction(0x002F3A28));
    assert(runtime.hasFunction(0x002F57F0) && runtime.hasFunction(0x00351880));
    const auto oldBaseType = fontMemory.read32(baseTypeGlobal);
    const auto oldFontType = fontMemory.read32(fontTypeGlobal);
    fontMemory.write32(baseTypeGlobal, typeDescriptor);
    fontMemory.write32(fontTypeGlobal, typeDescriptor);
    fontMemory.write32(typeDescriptor + 0x5C, typeVtable);
    fontMemory.write32(typeVtable + 0x24, recordTypeHandler);
    runtime.registerFunction(recordTypeHandler, [](std::uint8_t*, R5900Context* ctx, PS2Runtime* rt) {
        assert(getRegU32(ctx, 4) == typeDescriptor);
        assert(getRegU32(ctx, 5) == fontObject);
        assert(getRegU32(ctx, 6) == 1);
        rt->memory().write32(typeDescriptor, rt->memory().read32(typeDescriptor) + 1);
        ctx->pc = getRegU32(ctx, 31);
    });
    assert(run(eeFontConstructor, {fontObject, UINT32_MAX}) == fontObject);
    assert(fontMemory.read32(fontObject + 8) == fontVtable);
    assert(fontMemory.read32(typeDescriptor) == 2);
    fontMemory.write32(baseTypeGlobal, oldBaseType);
    fontMemory.write32(fontTypeGlobal, oldFontType);

    // The PAL GetInfo callback copies the extended MCSERV packet into guest outputs.
    constexpr std::uint32_t eeMcInfoCallback = 0x003CCF50;
    constexpr std::uint32_t infoOutputPointers = 0x004DAFE8;
    constexpr std::uint32_t infoPacket = 0x01E01000;
    constexpr std::uint32_t infoOutputs = 0x01E01100;
    constexpr std::array<std::uint32_t, 3> infoOffsets{0, 4, 144};
    constexpr std::array<std::uint32_t, 3> infoValues{2, 0x2000, 1};
    std::array<std::uint32_t, 3> savedInfoPointers{};
    for (std::size_t i = 0; i < infoOffsets.size(); ++i) {
        const auto offset = static_cast<std::uint32_t>(i * 4);
        savedInfoPointers[i] = runtime.memory().read32(infoOutputPointers + offset);
        runtime.memory().write32(infoOutputPointers + offset, infoOutputs + offset);
        runtime.memory().write32(infoPacket + infoOffsets[i], infoValues[i]);
        runtime.memory().write32(infoOutputs + offset, 0xFFFFFFFF);
    }
    run(eeMcInfoCallback, {infoPacket});
    for (std::size_t i = 0; i < infoOffsets.size(); ++i) {
        const auto offset = static_cast<std::uint32_t>(i * 4);
        assert(runtime.memory().read32(infoOutputs + offset) == infoValues[i]);
        runtime.memory().write32(infoOutputPointers + offset, savedInfoPointers[i]);
    }

    // The PAL ChDir callback copies the IOP path through the uncached EE alias.
    constexpr std::uint32_t ee_mc_chdir_callback = 0x003CD2F8;
    constexpr std::uint32_t mc_iop_path = 0x004DB580;
    constexpr std::uint32_t mc_returned_path = 0x01E00900;
    constexpr char cardRoot[] = "/";
    std::memcpy(ram + mc_iop_path, cardRoot, sizeof(cardRoot));
    run(ee_mc_chdir_callback, {mc_returned_path});
    assert(std::memcmp(ram + mc_returned_path, cardRoot, sizeof(cardRoot)) == 0);

    run(ee_set_rpc_queue, {test_queue, 1});
    run(ee_register_rpc, {test_server, 0x80000605, callback, packet_address, 0, 0, test_queue});
    const auto call = [&](std::uint32_t command, const auto& packet, std::uint32_t result) {
        const auto* bytes = reinterpret_cast<const std::uint8_t*>(packet.data());
        std::array<std::uint8_t, 12> reply{};
        assert(ps2_stubs::callPalAspEe(runtime, command, 0x01FFF000, {bytes, sizeof(packet)}, reply));
        std::uint32_t replyWord;
        std::memcpy(&replyWord, reply.data(), sizeof(replyWord));
        assert(replyWord == result);
    };
    call(0x01400FEA, std::array<std::uint32_t, 5>{0, 0, 0, 0, 4}, 0);
    call(0x01800FEB, std::array<std::uint32_t, 6>{test_handler, 0, 3, 4, 5, 0}, 7);
    constexpr std::uint32_t handlerContinuation = test_handler + 4;
    runtime.registerFunction(handlerContinuation, check_handler);
    runtime.registerFunction(test_handler, [](std::uint8_t*, R5900Context* ctx, PS2Runtime*) {
        ctx->pc = handlerContinuation;
    });
    call(0x01800FEB, std::array<std::uint32_t, 6>{test_handler, 0, 3, 4, 5, 0}, 7);

    // Exercise the real EE callback's SIF DMA with a single aligned payload.
    constexpr std::uint32_t audioDestination = 0x01E00900;
    static constexpr std::array<std::uint32_t, 4> audioWords{0x00017FFF, 0x80000002, 0x1234FFFF, 0xF2340000};
    runtime.registerFunction(test_handler, [](std::uint8_t* ram, R5900Context* ctx, PS2Runtime*) {
        assert(getRegU32(ctx, 4) == 0x004D4100);
        assert(getRegU32(ctx, 5) == 1);
        std::memcpy(ram + getRegU32(ctx, 4), audioWords.data(), sizeof(audioWords));
        setReturnS32(ctx, 1);
        ctx->pc = getRegU32(ctx, 31);
    });
    call(0x01800FEB, std::array<std::uint32_t, 6>{test_handler, audioDestination, 1, 0, 0, 16}, 1);
    assert(std::memcmp(ram + audioDestination, audioWords.data(), sizeof(audioWords)) == 0);

    // Cross the reader's 16 KiB staging boundary and check both DMA destinations.
    constexpr std::uint32_t readCommand = 0x01400FEA;
    constexpr std::uint32_t readDestination = 0x01E08000;
    constexpr std::uint32_t stagingSize = 0x4000;
    constexpr std::uint32_t elementSize = 16;
    constexpr std::uint32_t elementsPerBatch = stagingSize / elementSize;
    constexpr std::uint32_t readerArgument = 0xA55A;
    runtime.registerFunction(test_handler, [](std::uint8_t* ram, R5900Context* ctx, PS2Runtime*) {
        const auto count = getRegU32(ctx, 5);
        assert(getRegU32(ctx, 4) == 0x004D4100);
        assert(getRegU32(ctx, 6) == readerArgument);
        assert(count == elementsPerBatch || count == 1);
        std::memset(ram + getRegU32(ctx, 4), count == elementsPerBatch ? 0x35 : 0x6C,
                    count * elementSize);
        setReturnS32(ctx, count);
        ctx->pc = getRegU32(ctx, 31);
    });
    std::memset(ram + readDestination - 1, 0xA5, stagingSize + elementSize + 2);
    call(readCommand, std::array<std::uint32_t, 5>{
        test_handler, readDestination, elementsPerBatch + 1, readerArgument, elementSize
    }, elementsPerBatch + 1);
    for (std::uint32_t i = 0; i < stagingSize + elementSize; ++i)
        assert(ram[readDestination + i] == (i < stagingSize ? 0x35 : 0x6C));
    assert(ram[readDestination - 1] == 0xA5);
    assert(ram[readDestination + stagingSize + elementSize] == 0xA5);

    for (const auto invalidSize : {0u, stagingSize + 1})
    {
        const std::array<std::uint32_t, 5> request{
            test_handler, readDestination, 1, readerArgument, invalidSize
        };
        std::array<std::uint8_t, 12> reply{};
        const auto* bytes = reinterpret_cast<const std::uint8_t*>(request.data());
        assert(!ps2_stubs::callPalAspEe(runtime, readCommand, 0x01FFF000, {bytes, sizeof(request)}, reply));
    }

    // Feed the original PAL PCM callback one stereo block straddling a ring wrap.
    constexpr std::uint32_t palPcmCallback = 0x001196B8;
    constexpr std::uint32_t movieGlobal = 0x0046C024;
    constexpr std::uint32_t movie = 0x01E02000;
    constexpr std::uint32_t ring = 0x01E02400;
    constexpr std::uint32_t ringData = 0x01E03000;
    constexpr std::uint32_t semaParams = 0x01E02500;
    constexpr std::uint32_t blockSize = 1024;
    auto& memory = runtime.memory();
    memory.write32(semaParams + 4, 1);
    memory.write32(semaParams + 8, 1);
    const auto newSemaphore = [&] {
        const auto id = run(0x003D6F20, {semaParams});
        assert(id != UINT32_MAX);
        return id;
    };
    const auto priorMovie = memory.read32(movieGlobal);
    memory.write32(movieGlobal, movie);
    memory.write32(movie + 8, ring);
    memory.write32(movie + 0x170, 1);
    memory.write32(movie + 0x1A0, 1);
    memory.write32(movie + 0x1CC, newSemaphore());
    memory.write32(ring, blockSize);
    memory.write32(ring + 4, 1536);
    memory.write32(ring + 8, 2048);
    memory.write32(ring + 0x18, ringData);
    memory.write32(ring + 0x20, newSemaphore());
    memory.write32(ring + 0x24, newSemaphore());
    std::memset(ram + ringData + 1536, 0x25, 512);
    std::memset(ram + ringData, 0x6A, 512);
    call(0x01800FEB, std::array<std::uint32_t, 6>{palPcmCallback, audioDestination, 1, 0, 0, blockSize}, 1);
    assert(memory.read32(ring) == 0 && memory.read32(ring + 4) == 512);
    for (unsigned i = 0; i < blockSize; ++i)
        assert(ram[audioDestination + i] == (i < 512 ? 0x25 : 0x6A));
    memory.write32(movieGlobal, priorMovie);

    runtime.registerFunction(ee_send_command, capture_bind_reply);
    const auto bind = [&](std::uint32_t service, std::uint32_t server, std::uint32_t buffer) {
        const std::array<std::uint32_t, 16> request{64, 0, 0x80000009, 0, 0, 1, 0, 0x1000, service};
        std::memcpy(ram + test_bind, request.data(), sizeof(request));
        run(ee_handle_bind, {test_bind, ee_rpc_state});
        std::array<std::uint32_t, 16> reply{};
        std::memcpy(reply.data(), ram + captured_bind_reply, sizeof(reply));
        assert(reply[8] == 0x80000009 && reply[9] == server && reply[10] == buffer);
    };
    bind(0x80000605, test_server, packet_address);
    bind(0x80000607, 0, 0);

    // The PAL CSC wait reads this counter from the argument to its DMA callback.
    constexpr std::uint32_t ee_add_dmac_handler = 0x003D6C40;
    constexpr std::uint32_t ee_ipu_output_handler = 0x003CBB78;
    constexpr std::uint32_t dma_callback_state = 0x01E00800;
    constexpr std::uint32_t ee_ipu_input_handler = 0x003CBEA0;
    static const auto originalOutputHandler = runtime.lookupFunction(ee_ipu_output_handler);
    runtime.registerFunction(ee_ipu_output_handler, [](std::uint8_t* ram, R5900Context* ctx, PS2Runtime* rt) {
        const auto stackTop = getRegU32(ctx, 29);
        assert(stackTop >= 0x01F04000u - 16u && stackTop < 0x01FC0000u);
        originalOutputHandler(ram, ctx, rt);
    });
    run(ee_add_dmac_handler, {3, ee_ipu_output_handler, 0, dma_callback_state});
    runtime.memory().write32(dma_callback_state, 4);
    runtime.memory().write32(dma_callback_state + 0x10, 5);
    ps2_syscalls::dispatchDmacHandlersForCause(ram, &runtime, 3);
    assert(runtime.memory().read32(dma_callback_state) == 5);
    std::cout << "PAL IPU DMA output callback updates the guest completion counter.\n";

    // A queued quadword must be submitted by the original input DMA callback.
    constexpr std::uint32_t input_state = dma_callback_state + 0x20;
    constexpr std::uint32_t input_data = dma_callback_state + 0x40;
    memory.write32(0x10002000, 0);
    memory.write32(input_data, 0x78563412);
    memory.write32(input_state, 1);
    memory.write32(input_state + 4, input_data);
    run(ee_add_dmac_handler, {4, ee_ipu_input_handler, 0, input_state});
    ps2_syscalls::dispatchDmacHandlersForCause(ram, &runtime, 4);
    assert(memory.read32(input_state) == 0);
    assert(memory.read32(0x1000B410) == input_data + 16);
    assert(memory.read32(0x1000B420) == 0);
    assert((memory.read32(0x1000E010) & (1u << 4)) != 0);
    memory.write32(0x10002000, 0x40000000);
    assert(memory.read64(0x10002000) == 0x12345678);
    std::cout << "PAL IPU DMA input callback delivers queued data to FDEC.\n";
    std::cout << "PAL LIBASPS2 start packet, reverse RPC commands and EE bind replies checked.\n";
}
