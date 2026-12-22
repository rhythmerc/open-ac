// A SPIR-V module's specialization constants given other values (render/spirv_specialize.h), on the eyes' shader.
#include "test_framework.h"

#include "openac/render/spirv_specialize.h"
#include "openac/render/shaders/generated/forward_frag.h"

using namespace openac;

TEST(spirv_specialize_sets_the_eyes_switches) {
    const unsigned char* code = render::shaders::forward_frag_spv;
    const size_t size = sizeof(render::shaders::forward_frag_spv);
    // As compiled: every switch 2 (read from the uniforms).
    const std::vector<uint32_t> as_compiled = render::specialize_spirv(code, size, {});
    CHECK(as_compiled.size() * 4 == size);
    for (uint32_t id = 0; id < 5; ++id) {
        int32_t v = -1;
        CHECK(render::spirv_spec_value(as_compiled, id, v));
        CHECK(v == 2);
    }
    // Given values: those changed, the rest of the module the same word for word but for them.
    const std::vector<uint32_t> given = render::specialize_spirv(code, size, {{0, 1}, {3, 0}, {9, 5}});
    CHECK(given.size() == as_compiled.size());
    int32_t v = -1;
    CHECK(render::spirv_spec_value(given, 0, v));
    CHECK(v == 1);
    CHECK(render::spirv_spec_value(given, 3, v));
    CHECK(v == 0);
    CHECK(render::spirv_spec_value(given, 1, v));
    CHECK(v == 2);
    CHECK(!render::spirv_spec_value(given, 9, v));
    int differ = 0;
    for (size_t i = 0; i < given.size(); ++i) differ += given[i] != as_compiled[i];
    CHECK(differ == 2);
    // Not SPIR-V: nothing.
    const unsigned char junk[24] = {1, 2, 3};
    CHECK(render::specialize_spirv(junk, sizeof(junk), {}).empty());
}
