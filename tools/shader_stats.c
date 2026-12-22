// The Vulkan driver's own statistics of an eyes' pipeline, on a headset (tools/shader-stats.py builds, pushes and runs
// it): forward.frag's pipeline made as the eyes make it (multiview, two views, RGBA16F and D32 targets, the samples
// given), its executables' statistics printed (VK_KHR_pipeline_executable_properties): registers, instructions,
// texture reads, as the Quest 3's Adreno driver counts them.
//   shader_stats <vert.spv> <frag.spv> [samples] [ir]
// With `ir`, each executable's internal representations follow its statistics (the driver's assembly, where it gives it:
// Mesa's Turnip on drm-shim, a fake Adreno, shows the registers each instruction uses; docs/PLAN.md "The eyes'
// registers, by Mesa's compiler").
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>

#define CK(x)                                                                                                          \
    do {                                                                                                               \
        VkResult r_ = (x);                                                                                             \
        if (r_ != VK_SUCCESS) {                                                                                        \
            fprintf(stderr, "%s: %d\n", #x, r_);                                                                       \
            exit(1);                                                                                                   \
        }                                                                                                              \
    } while (0)

static void* slurp(const char* path, size_t* n) {
    FILE* f = fopen(path, "rb");
    if (!f) {
        perror(path);
        exit(1);
    }
    fseek(f, 0, SEEK_END);
    *n = (size_t)ftell(f);
    fseek(f, 0, SEEK_SET);
    void* d = malloc(*n);
    if (fread(d, 1, *n, f) != *n) exit(1);
    fclose(f);
    return d;
}

int main(int argc, char** argv) {
    if (argc < 3) {
        fprintf(stderr, "usage: shader_stats vert.spv frag.spv [samples]\n");
        return 1;
    }
    const int samples = argc > 3 ? atoi(argv[3]) : 2;
    VkApplicationInfo ai = {VK_STRUCTURE_TYPE_APPLICATION_INFO, 0, "shader_stats", 1, "none", 1, VK_API_VERSION_1_1};
    VkInstanceCreateInfo ici = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, 0, 0, &ai};
    VkInstance inst;
    CK(vkCreateInstance(&ici, 0, &inst));
    uint32_t np = 1;
    VkPhysicalDevice pd;
    vkEnumeratePhysicalDevices(inst, &np, &pd);
    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(pd, &props);
    fprintf(stderr, "device: %s, driver %u\n", props.deviceName, props.driverVersion);
    uint32_t ne = 0;
    vkEnumerateDeviceExtensionProperties(pd, 0, &ne, 0);
    VkExtensionProperties* ext = calloc(ne, sizeof *ext);
    vkEnumerateDeviceExtensionProperties(pd, 0, &ne, ext);
    int has = 0;
    for (uint32_t i = 0; i < ne; ++i)
        if (!strcmp(ext[i].extensionName, VK_KHR_PIPELINE_EXECUTABLE_PROPERTIES_EXTENSION_NAME)) has = 1;
    if (!has) {
        fprintf(stderr, "no VK_KHR_pipeline_executable_properties\n");
        return 2;
    }
    float prio = 1;
    VkDeviceQueueCreateInfo qi = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, 0, 0, 0, 1, &prio};
    const char* exts[] = {VK_KHR_PIPELINE_EXECUTABLE_PROPERTIES_EXTENSION_NAME};
    VkPhysicalDevicePipelineExecutablePropertiesFeaturesKHR pef = {
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PIPELINE_EXECUTABLE_PROPERTIES_FEATURES_KHR, 0, VK_TRUE};
    VkPhysicalDeviceMultiviewFeatures mvf = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTIVIEW_FEATURES, &pef, VK_TRUE};
    VkPhysicalDeviceFeatures feats = {0};
    VkDeviceCreateInfo dci = {VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &mvf, 0, 1, &qi, 0, 0, 1, exts, &feats};
    VkDevice dev;
    CK(vkCreateDevice(pd, &dci, 0, &dev));

    // The descriptor sets as SDL_GPU lays them out: the vertex shader's sampler set 0, its uniforms set 1; the fragment
    // shader's 16 samplers, its storage image (the wet lamps') and 2 storage buffers set 2, its uniform buffers (up to 4)
    // set 3.
    VkDescriptorSetLayoutBinding b0[1], b1[1], b2[19], b3[4];
    b0[0] = (VkDescriptorSetLayoutBinding){0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_VERTEX_BIT, 0};
    b1[0] = (VkDescriptorSetLayoutBinding){0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT, 0};
    for (int i = 0; i < 19; ++i)
        b2[i] = (VkDescriptorSetLayoutBinding){(uint32_t)i, i < 16 ? VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER
                                                            : i == 16 ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                                               1, VK_SHADER_STAGE_FRAGMENT_BIT, 0};
    for (int i = 0; i < 4; ++i)
        b3[i] = (VkDescriptorSetLayoutBinding){(uint32_t)i, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, 0};
    VkDescriptorSetLayout sl[4];
    VkDescriptorSetLayoutCreateInfo lci = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    lci.bindingCount = 1, lci.pBindings = b0;
    CK(vkCreateDescriptorSetLayout(dev, &lci, 0, &sl[0]));
    lci.bindingCount = 1, lci.pBindings = b1;
    CK(vkCreateDescriptorSetLayout(dev, &lci, 0, &sl[1]));
    lci.bindingCount = 19, lci.pBindings = b2;
    CK(vkCreateDescriptorSetLayout(dev, &lci, 0, &sl[2]));
    lci.bindingCount = 4, lci.pBindings = b3;
    CK(vkCreateDescriptorSetLayout(dev, &lci, 0, &sl[3]));
    VkPipelineLayoutCreateInfo plci = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, 0, 0, 4, sl};
    VkPipelineLayout pl;
    CK(vkCreatePipelineLayout(dev, &plci, 0, &pl));

    VkAttachmentDescription att[2] = {
        {0, VK_FORMAT_R16G16B16A16_SFLOAT, (VkSampleCountFlagBits)samples, VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_STORE,
         VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_DONT_CARE, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL},
        {0, VK_FORMAT_D32_SFLOAT, (VkSampleCountFlagBits)samples, VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_DONT_CARE,
         VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_DONT_CARE, VK_IMAGE_LAYOUT_UNDEFINED,
         VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL}};
    VkAttachmentReference cr = {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL}, dr = {1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
    VkSubpassDescription sp = {0, VK_PIPELINE_BIND_POINT_GRAPHICS, 0, 0, 1, &cr, 0, &dr};
    uint32_t mask = 3, corr = 3;
    VkRenderPassMultiviewCreateInfo rmv = {VK_STRUCTURE_TYPE_RENDER_PASS_MULTIVIEW_CREATE_INFO, 0, 1, &mask, 0, 0, 1, &corr};
    VkRenderPassCreateInfo rpci = {VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, &rmv, 0, 2, att, 1, &sp};
    VkRenderPass rp;
    CK(vkCreateRenderPass(dev, &rpci, 0, &rp));

    size_t vn, fn;
    void* vc = slurp(argv[1], &vn);
    void* fc = slurp(argv[2], &fn);
    VkShaderModuleCreateInfo smci = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, 0, 0, vn, vc};
    VkShaderModule vm, fm;
    CK(vkCreateShaderModule(dev, &smci, 0, &vm));
    smci.codeSize = fn, smci.pCode = fc;
    CK(vkCreateShaderModule(dev, &smci, 0, &fm));
    VkPipelineShaderStageCreateInfo st[2] = {{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, 0, 0, VK_SHADER_STAGE_VERTEX_BIT, vm, "main"},
                                             {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, 0, 0, VK_SHADER_STAGE_FRAGMENT_BIT, fm, "main"}};
    // (gt3r::scene::Vertex's attributes: where they lie does not change the shaders' statistics.)
    VkVertexInputBindingDescription vb = {0, 48, VK_VERTEX_INPUT_RATE_VERTEX};
    VkVertexInputAttributeDescription va[4] = {{0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0}, {1, 0, VK_FORMAT_R32G32B32_SFLOAT, 12},
                                               {2, 0, VK_FORMAT_R32G32_SFLOAT, 24}, {3, 0, VK_FORMAT_R8G8B8A8_UNORM, 32}};
    VkPipelineVertexInputStateCreateInfo vi = {VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO, 0, 0, 1, &vb, 4, va};
    VkPipelineInputAssemblyStateCreateInfo ia = {VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, 0, 0,
                                                 VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
    VkPipelineViewportStateCreateInfo vp = {VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, 0, 0, 1, 0, 1, 0};
    VkPipelineRasterizationStateCreateInfo rs = {VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.polygonMode = VK_POLYGON_MODE_FILL, rs.cullMode = VK_CULL_MODE_BACK_BIT, rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rs.lineWidth = 1;
    VkPipelineMultisampleStateCreateInfo ms = {VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, 0, 0, (VkSampleCountFlagBits)samples};
    VkPipelineDepthStencilStateCreateInfo ds = {VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO, 0, 0, VK_TRUE, VK_TRUE,
                                                VK_COMPARE_OP_GREATER_OR_EQUAL};
    VkPipelineColorBlendAttachmentState cb = {0};
    cb.colorWriteMask = 15;
    VkPipelineColorBlendStateCreateInfo cbs = {VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, 0, 0, 0, 0, 1, &cb};
    VkDynamicState dyn[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dys = {VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, 0, 0, 2, dyn};
    VkGraphicsPipelineCreateInfo gci = {VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, 0, VK_PIPELINE_CREATE_CAPTURE_STATISTICS_BIT_KHR,
                                        2, st, &vi, &ia, 0, &vp, &rs, &ms, &ds, &cbs, &dys, pl, rp, 0};
    VkPipeline pipe;
    const int ir = argc > 4 && !strcmp(argv[4], "ir");
    if (ir) gci.flags |= VK_PIPELINE_CREATE_CAPTURE_INTERNAL_REPRESENTATIONS_BIT_KHR;
    CK(vkCreateGraphicsPipelines(dev, 0, 1, &gci, 0, &pipe));

    PFN_vkGetPipelineExecutablePropertiesKHR get_props =
        (PFN_vkGetPipelineExecutablePropertiesKHR)vkGetDeviceProcAddr(dev, "vkGetPipelineExecutablePropertiesKHR");
    PFN_vkGetPipelineExecutableStatisticsKHR get_stats =
        (PFN_vkGetPipelineExecutableStatisticsKHR)vkGetDeviceProcAddr(dev, "vkGetPipelineExecutableStatisticsKHR");
    PFN_vkGetPipelineExecutableInternalRepresentationsKHR get_ir = (PFN_vkGetPipelineExecutableInternalRepresentationsKHR)
        vkGetDeviceProcAddr(dev, "vkGetPipelineExecutableInternalRepresentationsKHR");
    VkPipelineInfoKHR pinfo = {VK_STRUCTURE_TYPE_PIPELINE_INFO_KHR, 0, pipe};
    uint32_t nx = 0;
    CK(get_props(dev, &pinfo, &nx, 0));
    VkPipelineExecutablePropertiesKHR* px = calloc(nx, sizeof *px);
    for (uint32_t i = 0; i < nx; ++i) px[i].sType = VK_STRUCTURE_TYPE_PIPELINE_EXECUTABLE_PROPERTIES_KHR;
    CK(get_props(dev, &pinfo, &nx, px));
    for (uint32_t i = 0; i < nx; ++i) {
        // (The Quest 3's driver names the fragment shader's executable "Mesh Shader": it is the second.)
        printf("== %u: %s (%s), subgroup %u\n", i, px[i].name, px[i].description, px[i].subgroupSize);
        VkPipelineExecutableInfoKHR ei = {VK_STRUCTURE_TYPE_PIPELINE_EXECUTABLE_INFO_KHR, 0, pipe, i};
        uint32_t ns = 0;
        CK(get_stats(dev, &ei, &ns, 0));
        VkPipelineExecutableStatisticKHR* s = calloc(ns, sizeof *s);
        for (uint32_t k = 0; k < ns; ++k) s[k].sType = VK_STRUCTURE_TYPE_PIPELINE_EXECUTABLE_STATISTIC_KHR;
        CK(get_stats(dev, &ei, &ns, s));
        for (uint32_t k = 0; k < ns; ++k) {
            printf("  %s: ", s[k].name);
            switch (s[k].format) {
            case VK_PIPELINE_EXECUTABLE_STATISTIC_FORMAT_BOOL32_KHR: printf("%s", s[k].value.b32 ? "true" : "false"); break;
            case VK_PIPELINE_EXECUTABLE_STATISTIC_FORMAT_INT64_KHR: printf("%lld", (long long)s[k].value.i64); break;
            case VK_PIPELINE_EXECUTABLE_STATISTIC_FORMAT_UINT64_KHR: printf("%llu", (unsigned long long)s[k].value.u64); break;
            case VK_PIPELINE_EXECUTABLE_STATISTIC_FORMAT_FLOAT64_KHR: printf("%g", s[k].value.f64); break;
            default: break;
            }
            printf("\n");
        }
        free(s);
        if (!ir || !get_ir) continue;
        uint32_t nr = 0;
        if (get_ir(dev, &ei, &nr, 0) != VK_SUCCESS) continue;
        VkPipelineExecutableInternalRepresentationKHR* r = calloc(nr, sizeof *r);
        for (uint32_t k = 0; k < nr; ++k) r[k].sType = VK_STRUCTURE_TYPE_PIPELINE_EXECUTABLE_INTERNAL_REPRESENTATION_KHR;
        get_ir(dev, &ei, &nr, r); // (the sizes)
        for (uint32_t k = 0; k < nr; ++k) r[k].pData = calloc(1, r[k].dataSize + 1);
        get_ir(dev, &ei, &nr, r);
        for (uint32_t k = 0; k < nr; ++k) {
            printf("  -- %s (%s)\n%s\n", r[k].name, r[k].description, r[k].isText ? (const char*)r[k].pData : "(binary)");
            free(r[k].pData);
        }
        free(r);
    }
    return 0;
}
