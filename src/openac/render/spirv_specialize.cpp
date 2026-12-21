#include "openac/render/spirv_specialize.h"

#include <cstring>
#include <unordered_map>

namespace openac::render {

namespace {

constexpr uint32_t kMagic = 0x07230203;
constexpr uint32_t kOpDecorate = 71, kDecorationSpecId = 1;
constexpr uint32_t kOpSpecConstantTrue = 48, kOpSpecConstantFalse = 49, kOpSpecConstant = 50;
constexpr size_t kHeader = 5;

// Each SpecId's result id.
std::unordered_map<uint32_t, uint32_t> spec_ids(const std::vector<uint32_t>& w) {
    std::unordered_map<uint32_t, uint32_t> by_result;
    for (size_t i = kHeader; i < w.size();) {
        const uint32_t count = w[i] >> 16, op = w[i] & 0xffff;
        if (count == 0 || i + count > w.size()) break;
        if (op == kOpDecorate && count >= 4 && w[i + 2] == kDecorationSpecId) by_result[w[i + 1]] = w[i + 3];
        i += count;
    }
    return by_result;
}

} // namespace

std::vector<uint32_t> specialize_spirv(const unsigned char* code, size_t size, const std::vector<std::pair<uint32_t, int32_t>>& values) {
    if (size < kHeader * 4 || size % 4) return {};
    std::vector<uint32_t> w(size / 4);
    std::memcpy(w.data(), code, size);
    if (w[0] != kMagic) return {};
    const std::unordered_map<uint32_t, uint32_t> ids = spec_ids(w);
    for (size_t i = kHeader; i < w.size();) {
        const uint32_t count = w[i] >> 16, op = w[i] & 0xffff;
        if (count == 0 || i + count > w.size()) break;
        if ((op == kOpSpecConstant && count == 4) || ((op == kOpSpecConstantTrue || op == kOpSpecConstantFalse) && count == 3)) {
            if (const auto id = ids.find(w[i + 2]); id != ids.end())
                for (const auto& [spec, value] : values)
                    if (spec == id->second) {
                        if (op == kOpSpecConstant) w[i + 3] = uint32_t(value);
                        else w[i] = (count << 16) | (value ? kOpSpecConstantTrue : kOpSpecConstantFalse);
                    }
        }
        i += count;
    }
    return w;
}

bool spirv_spec_value(const std::vector<uint32_t>& w, uint32_t spec, int32_t& value) {
    if (w.size() < kHeader || w[0] != kMagic) return false;
    const std::unordered_map<uint32_t, uint32_t> ids = spec_ids(w);
    for (size_t i = kHeader; i < w.size();) {
        const uint32_t count = w[i] >> 16, op = w[i] & 0xffff;
        if (count == 0 || i + count > w.size()) break;
        if ((op == kOpSpecConstant && count == 4) || ((op == kOpSpecConstantTrue || op == kOpSpecConstantFalse) && count == 3)) {
            if (const auto id = ids.find(w[i + 2]); id != ids.end() && id->second == spec) {
                value = op == kOpSpecConstant ? int32_t(w[i + 3]) : op == kOpSpecConstantTrue ? 1 : 0;
                return true;
            }
        }
        i += count;
    }
    return false;
}

} // namespace openac::render
