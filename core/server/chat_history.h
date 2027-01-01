/* Optional text-only capability. The original ITokenizer contract stays unchanged. */
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace rad::server {
struct IHistoryTokenizer {
    virtual ~IHistoryTokenizer() = default;
    // Same as encode_no_special_spans(..., false, spans). Set history_tokens to
    // zero unless the history on its own has exactly these initial token IDs.
    virtual std::vector<int32_t> encode_chat(
        const std::string& text, const std::vector<std::pair<size_t, size_t>>& spans,
        size_t history_bytes, size_t& history_tokens) const = 0;
};
}
