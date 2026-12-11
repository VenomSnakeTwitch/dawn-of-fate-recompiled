#pragma once
#include "vu_micro_executor.h"
#include <functional>

namespace dawn::vu {

enum class VifStatus { complete, need_words, program_started, unsupported, unknown_microcode, invalid_address, vu_busy };
struct VifResult {
    VifStatus status;
    std::size_t consumed_words;
    std::uint32_t command;
};

class Vif1 {
public:
    explicit Vif1(GifPath1* gif = nullptr, std::function<void(bool)> mask_path3 = {},
                  std::function<void()> flush_gif = {},
                  std::function<void(std::span<const std::uint32_t>, bool)> direct_gif = {});
    Vif1(const Vif1&) = delete;
    Vif1& operator=(const Vif1&) = delete;
    [[nodiscard]] VifResult consume(std::span<const std::uint32_t> words);
    [[nodiscard]] MicroExecutor& executor() { return executor_; }

private:
    MicroMemory memory_{Unit::vu1};
    MicroExecutor executor_;
    std::function<void(bool)> mask_path3_;
    std::function<void()> flush_gif_;
    std::function<void(std::span<const std::uint32_t>, bool)> direct_gif_;
    std::uint16_t base_{};
    std::uint16_t offset_{};
    std::uint16_t tops_{};
    std::uint16_t itops_{};
    std::uint16_t cycle_ = 0x0101;
    std::uint8_t mode_{};
    bool second_buffer_{};
    bool vu_started_{};
};

}

