#pragma once
// A SPIR-V module's specialization constants given other values (render/forward.h ShaderSwitches): SDL_GPU has no
// VkSpecializationInfo, so the module's own defaults are rewritten before its shader is made, and the driver compiles
// it with them, as constants (the code they rule out left out).

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace openac::render {

// The module `code` (`size` bytes) with each 32-bit integer specialization constant whose SpecId is listed given that
// value (a boolean one: true for a value other than 0). Ids it does not hold are passed over. Empty when `code` is not
// SPIR-V.
std::vector<uint32_t> specialize_spirv(const unsigned char* code, size_t size, const std::vector<std::pair<uint32_t, int32_t>>& values);

// The value of the constant with that SpecId in a module (for checks); false when it has none.
bool spirv_spec_value(const std::vector<uint32_t>& words, uint32_t id, int32_t& value);

} // namespace openac::render
