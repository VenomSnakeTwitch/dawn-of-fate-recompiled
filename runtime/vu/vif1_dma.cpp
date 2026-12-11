#include "vif1_dma.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <iostream>

namespace dawn::vu {
namespace {

std::optional<std::span<const std::byte>> dma_region(std::span<const std::byte> ram,
                                                        std::uint32_t address,
                                                        std::size_t words) {
    const auto offset = address;
    if ((address & 15u) || offset > ram.size() || words > (ram.size() - offset) / 4) {
        return std::nullopt;
    }
    return ram.subspan(offset, words * 4);
}

}

Vif1DmaChain::Vif1DmaChain(Vif1& vif, std::uint32_t first_tag, bool transfer_tag_words)
    : vif_(vif), next_tag_(first_tag), current_tag_(first_tag), transfer_tag_words_(transfer_tag_words) {}

DmaResult Vif1DmaChain::pump(std::span<const std::byte> ee_ram, std::size_t tag_budget) {
    if (waiting_for_vu_) {
        if (!vif_.executor().halted()) {
            return {DmaStatus::vu_running, current_tag_, std::nullopt};
        }
        waiting_for_vu_ = false;
    }
    while (true) {
        if (!pending_.empty()) {
            const auto outcome = vif_.consume(pending_);
            static const bool traceFault = std::getenv("DAWN_TRACE_VIF_DMA") != nullptr;
            if (traceFault && outcome.status != VifStatus::complete && outcome.status != VifStatus::need_words &&
                outcome.status != VifStatus::program_started && outcome.status != VifStatus::vu_busy) {
                static thread_local unsigned reports = 0;
                if (reports++ < 4) {
                    std::cerr << "[vif1:dma-fault] tag=0x" << std::hex << current_tag_
                              << " next=0x" << next_tag_ << " raw";
                    if (const auto rawTag = dma_region(ee_ram, current_tag_, 4)) {
                        std::array<std::uint32_t, 4> words{};
                        std::memcpy(words.data(), rawTag->data(), rawTag->size());
                        for (const auto word : words) std::cerr << " 0x" << word;
                    }
                    std::cerr << " consumed=" << std::dec << outcome.consumed_words
                              << " total=" << pending_.size() << " prefix" << std::hex;
                    for (const auto word : std::span(pending_).first(std::min<std::size_t>(pending_.size(), 20)))
                        std::cerr << " 0x" << word;
                    const auto begin = outcome.consumed_words > 8 ? outcome.consumed_words - 8 : 0;
                    const auto end = std::min(pending_.size(), outcome.consumed_words + 8);
                    std::cerr << " window";
                    for (const auto word : std::span(pending_).subspan(begin, end - begin))
                        std::cerr << " 0x" << word;
                    std::cerr << std::dec << '\n';
                }
            }
            pending_.erase(pending_.begin(), pending_.begin() + outcome.consumed_words);
            if (outcome.status == VifStatus::program_started || outcome.status == VifStatus::vu_busy) {
                waiting_for_vu_ = true;
                return {DmaStatus::vu_running, current_tag_, outcome};
            }
            if (outcome.status == VifStatus::need_words && end_) {
                return {DmaStatus::truncated_vif_command, current_tag_, outcome};
            }
            if (outcome.status != VifStatus::need_words && outcome.status != VifStatus::complete) {
                return {DmaStatus::vif_blocked, current_tag_, outcome};
            }
        }
        if (end_) {
            return {DmaStatus::complete, current_tag_, std::nullopt};
        }
        if (!tag_budget) {
            return {DmaStatus::tag_budget, next_tag_, std::nullopt};
        }
        --tag_budget;

        const auto address = next_tag_;
        const auto tag = dma_region(ee_ram, address, 4);
        if (!tag) {
            return {DmaStatus::invalid_tag, address, std::nullopt};
        }
        std::array<std::uint32_t, 4> tag_words;
        std::memcpy(tag_words.data(), tag->data(), tag->size());
        const auto tag_word = tag_words[0];
        const auto target = tag_words[1];
        const auto kind = (tag_word >> 28) & 7u;
        const auto qwc = tag_word & 0xFFFFu;
        const auto inline_address = address + 16;
        const auto after_inline = inline_address + qwc * 16;
        const bool reference = kind == 0 || kind == 3 || kind == 4;
        // TODO: Model tag interrupts, scratchpad DMA and REFS stall control.
        if (kind == 4 || (tag_word & 0x80000000u) ||
            ((reference || kind == 2 || kind == 5) && (target & 0x80000000u))) {
            return {DmaStatus::unsupported_tag, address, std::nullopt};
        }
        const auto payload = dma_region(ee_ram, reference ? target : inline_address, 4u * qwc);
        if (!payload) {
            return {DmaStatus::invalid_payload, address, std::nullopt};
        }
        switch (kind) {
        case 0: // REFE
        case 7: // END
            end_ = true;
            break;
        case 1: // CNT
            next_tag_ = after_inline;
            break;
        case 2: // NEXT
            next_tag_ = target;
            break;
        case 3: // REF
            next_tag_ = inline_address;
            break;
        case 5: // CALL
            if (depth_ == return_addresses_.size()) {
                return {DmaStatus::stack_overflow, address, std::nullopt};
            }
            return_addresses_[depth_++] = after_inline;
            next_tag_ = target;
            break;
        case 6: // RET
            if (depth_) {
                next_tag_ = return_addresses_[--depth_];
            } else {
                end_ = true;
            }
            break;
        }
        current_tag_ = address;
        if (transfer_tag_words_) {
            pending_.insert(pending_.end(), tag_words.begin() + 2, tag_words.end());
        }
        if (!payload->empty()) {
            const auto first_word = pending_.size();
            pending_.resize(first_word + qwc * 4);
            std::memcpy(pending_.data() + first_word, payload->data(), payload->size());
        }
    }
}

}

