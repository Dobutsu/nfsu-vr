/* OpenXR presentation: one full-screen triangle per eye straight into the
 * acquired swapchain image (quest_xr_copy's draw callback).
 *
 * Before this the eyes went through vkCmdBlitImage (BGRA UNORM -> RGBA UNORM
 * scratch) and vkCmdCopyImage (scratch -> RGBA sRGB swapchain). On Adreno the
 * blit allocated kernel memory every frame: ~8 ms of the render thread and
 * ~4 ms GPU at 1680x1760 (docs/quest-performance.md, 2026-11-29).
 *
 * The guest's bytes are already display-encoded. With a mutable-format
 * swapchain the target view is UNORM and the copy is bit-exact (nearest
 * sampling when the sizes match). Otherwise the view is sRGB and the shader
 * decodes, so the hardware's encode gives the same bytes back.
 * Own render pass and pipelines (not pass_object): the attachment format is
 * the swapchain's, and it works with and without dynamic rendering.
 * NFSU2_VR_XR_DRAW=0 returns to blit + copy. */

typedef struct {
    VkFormat format;
    int decode;
    VkRenderPass pass;
    VkPipeline pipe;
} XrPresentPipe;

typedef struct {
    VkSurf *left, *right;
    uint32_t layers;
} XrPresentSource;

static struct {
    int state;                         /* 0 not tried, 1 ready, -1 failed */
    VkDescriptorSetLayout set;
    VkPipelineLayout layout;
    VkSampler nearest, linear;
    XrPresentPipe pipes[4];
    unsigned npipes;
    struct { VkImageView view; VkRenderPass pass; VkFramebuffer fb; } fbs[48];
    unsigned nfbs;
} s_xr_present;

static int xr_present_ready(void)
{
    if (s_xr_present.state) return s_xr_present.state > 0;
    s_xr_present.state = -1;
    if (!p_push_desc) return 0;
    VkDescriptorSetLayoutBinding binding = {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
                                            VK_SHADER_STAGE_FRAGMENT_BIT, NULL};
    VkDescriptorSetLayoutCreateInfo dci = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    dci.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT_KHR;
    dci.bindingCount = 1; dci.pBindings = &binding;
    VkPushConstantRange push = {VK_SHADER_STAGE_FRAGMENT_BIT, 0, 16};
    VkPipelineLayoutCreateInfo lci = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    VkSamplerCreateInfo sci = {VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    if (vkCreateDescriptorSetLayout(s_dev, &dci, NULL, &s_xr_present.set) != VK_SUCCESS) return 0;
    lci.setLayoutCount = 1; lci.pSetLayouts = &s_xr_present.set;
    lci.pushConstantRangeCount = 1; lci.pPushConstantRanges = &push;
    if (vkCreatePipelineLayout(s_dev, &lci, NULL, &s_xr_present.layout) != VK_SUCCESS) return 0;
    sci.addressModeU = sci.addressModeV = sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sci.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sci.magFilter = sci.minFilter = VK_FILTER_NEAREST;
    if (vkCreateSampler(s_dev, &sci, NULL, &s_xr_present.nearest) != VK_SUCCESS) return 0;
    sci.magFilter = sci.minFilter = VK_FILTER_LINEAR;
    if (vkCreateSampler(s_dev, &sci, NULL, &s_xr_present.linear) != VK_SUCCESS) return 0;
    s_xr_present.state = 1;
    return 1;
}

static VkRenderPass xr_present_pass(VkFormat format)
{
    VkAttachmentDescription at = {0};
    VkAttachmentReference ref = {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription sub = {0};
    VkSubpassDependency dep[2];
    VkRenderPassCreateInfo ci = {VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    VkRenderPass pass = VK_NULL_HANDLE;
    at.format = format;
    at.samples = VK_SAMPLE_COUNT_1_BIT;
    at.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;       /* every pixel is written */
    at.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    at.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    at.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    at.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    at.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;   /* what OpenXR expects at release */
    sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    sub.colorAttachmentCount = 1; sub.pColorAttachments = &ref;
    memset(dep, 0, sizeof dep);
    /* The guest surfaces were written by any earlier pass of this frame. */
    dep[0].srcSubpass = VK_SUBPASS_EXTERNAL; dep[0].dstSubpass = 0;
    dep[0].srcStageMask = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    dep[0].dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dep[0].srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
    dep[0].dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    /* Next frame's guest passes overwrite the surfaces this pass reads. */
    dep[1].srcSubpass = 0; dep[1].dstSubpass = VK_SUBPASS_EXTERNAL;
    dep[1].srcStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dep[1].dstStageMask = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    dep[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    dep[1].dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
    ci.attachmentCount = 1; ci.pAttachments = &at;
    ci.subpassCount = 1; ci.pSubpasses = &sub;
    ci.dependencyCount = 2; ci.pDependencies = dep;
    if (vkCreateRenderPass(s_dev, &ci, NULL, &pass) != VK_SUCCESS) return VK_NULL_HANDLE;
    return pass;
}

static XrPresentPipe *xr_present_pipe(VkFormat format, int decode)
{
    for (unsigned i = 0; i < s_xr_present.npipes; ++i)
        if (s_xr_present.pipes[i].format == format && s_xr_present.pipes[i].decode == decode)
            return s_xr_present.pipes[i].pipe ? &s_xr_present.pipes[i] : NULL;
    if (s_xr_present.npipes == sizeof s_xr_present.pipes / sizeof s_xr_present.pipes[0]) return NULL;
    XrPresentPipe *p = &s_xr_present.pipes[s_xr_present.npipes++];
    memset(p, 0, sizeof *p);
    p->format = format; p->decode = decode;     /* a failure is remembered as pipe == NULL */

    static const char vertex[] =
        "#version 450\n"
        "layout(location=0) out vec2 uv;"
        "void main(){vec2 p=vec2(float((gl_VertexIndex<<1)&2),float(gl_VertexIndex&2));"
        "uv=p;gl_Position=vec4(p*2.0-1.0,0.0,1.0);}";
    char fragment[1024];
    snprintf(fragment, sizeof fragment,
        "#version 450\n"
        "layout(set=0,binding=0) uniform %s src;"
        "layout(push_constant) uniform P{vec4 layer;} p;"
        "layout(location=0) in vec2 uv; layout(location=0) out vec4 color;"
        "void main(){vec4 c=texture(src,%s);"
        "%s"
        "color=c;}",
        s_multiview ? "sampler2DArray" : "sampler2D",
        s_multiview ? "vec3(uv,p.layer.x)" : "uv",
        decode ? "c.rgb=mix(c.rgb/12.92,pow((c.rgb+0.055)/1.055,vec3(2.4)),step(vec3(0.04045),c.rgb));" : "");
    VkShaderModule vs = compile(GLSLANG_STAGE_VERTEX, vertex), fs = compile(GLSLANG_STAGE_FRAGMENT, fragment);
    p->pass = xr_present_pass(format);
    if (!vs || !fs || !p->pass) {
        if (vs) vkDestroyShaderModule(s_dev, vs, NULL);
        if (fs) vkDestroyShaderModule(s_dev, fs, NULL);
        LOGE("XR present: pipeline for format %d unavailable; blit path\n", (int)format);
        return NULL;
    }
    VkPipelineShaderStageCreateInfo stages[2] = {
        {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = vs, .pName = "main"},
        {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = fs, .pName = "main"}};
    VkPipelineVertexInputStateCreateInfo vi = {VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo ia = {VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo viewport = {VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    viewport.viewportCount = viewport.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo raster = {VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    raster.polygonMode = VK_POLYGON_MODE_FILL; raster.cullMode = VK_CULL_MODE_NONE; raster.lineWidth = 1;
    VkPipelineMultisampleStateCreateInfo ms = {VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo ds = {VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    VkPipelineColorBlendAttachmentState attachment = {0};
    attachment.colorWriteMask = 15;
    VkPipelineColorBlendStateCreateInfo blend = {VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    blend.attachmentCount = 1; blend.pAttachments = &attachment;
    const VkDynamicState states[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamic = {VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dynamic.dynamicStateCount = 2; dynamic.pDynamicStates = states;
    VkGraphicsPipelineCreateInfo ci = {VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    ci.stageCount = 2; ci.pStages = stages; ci.layout = s_xr_present.layout;
    ci.renderPass = p->pass; ci.subpass = 0;
    ci.pVertexInputState = &vi; ci.pInputAssemblyState = &ia; ci.pViewportState = &viewport;
    ci.pRasterizationState = &raster; ci.pMultisampleState = &ms; ci.pDepthStencilState = &ds;
    ci.pColorBlendState = &blend; ci.pDynamicState = &dynamic;
    if (vkCreateGraphicsPipelines(s_dev, s_pcache, 1, &ci, NULL, &p->pipe) != VK_SUCCESS) p->pipe = VK_NULL_HANDLE;
    vkDestroyShaderModule(s_dev, vs, NULL); vkDestroyShaderModule(s_dev, fs, NULL);
    LOGE("XR present: full-screen draw into format %d (%s)%s\n", (int)format,
         decode ? "sRGB view, shader decode" : "UNORM view, bit-exact", p->pipe ? "" : " FAILED, blit path");
    return p->pipe ? p : NULL;
}

/* Swapchain images live as long as the session: one framebuffer per view. */
static VkFramebuffer xr_present_fb(VkRenderPass pass, const QuestXrTarget *t)
{
    for (unsigned i = 0; i < s_xr_present.nfbs; ++i)
        if (s_xr_present.fbs[i].view == t->view && s_xr_present.fbs[i].pass == pass)
            return s_xr_present.fbs[i].fb;
    if (s_xr_present.nfbs == sizeof s_xr_present.fbs / sizeof s_xr_present.fbs[0]) return VK_NULL_HANDLE;
    VkFramebufferCreateInfo ci = {VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    VkFramebuffer fb = VK_NULL_HANDLE;
    ci.renderPass = pass; ci.attachmentCount = 1; ci.pAttachments = &t->view;
    ci.width = t->width; ci.height = t->height; ci.layers = 1;
    if (vkCreateFramebuffer(s_dev, &ci, NULL, &fb) != VK_SUCCESS) return VK_NULL_HANDLE;
    s_xr_present.fbs[s_xr_present.nfbs].view = t->view;
    s_xr_present.fbs[s_xr_present.nfbs].pass = pass;
    s_xr_present.fbs[s_xr_present.nfbs].fb = fb;
    ++s_xr_present.nfbs;
    return fb;
}

static int xr_present_draw(VkCommandBuffer cb, const QuestXrTarget *t, uint32_t eye, void *user)
{
    const XrPresentSource *src = (const XrPresentSource *)user;
    VkSurf *s = eye && src->right ? src->right : src->left;
    if (!s || !s->view || !xr_present_ready()) return 0;
    XrPresentPipe *p = xr_present_pipe(t->format, t->decode_srgb);
    if (!p) return 0;
    VkFramebuffer fb = xr_present_fb(p->pass, t);
    if (!fb) return 0;
    end_rendering();
    VkRenderPassBeginInfo bi = {VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    bi.renderPass = p->pass; bi.framebuffer = fb;
    bi.renderArea.extent = (VkExtent2D){t->width, t->height};
    vkCmdBeginRenderPass(cb, &bi, VK_SUBPASS_CONTENTS_INLINE);
    VkViewport vp = {0, 0, (float)t->width, (float)t->height, 0.0f, 1.0f};
    VkRect2D sc = {{0, 0}, {t->width, t->height}};
    vkCmdSetViewport(cb, 0, 1, &vp);
    vkCmdSetScissor(cb, 0, 1, &sc);
    vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, p->pipe);
    VkDescriptorImageInfo image = {s->pw == t->width && s->ph == t->height ? s_xr_present.nearest : s_xr_present.linear,
                                   s->view, VK_IMAGE_LAYOUT_GENERAL};
    VkWriteDescriptorSet write = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    write.dstBinding = 0; write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER; write.pImageInfo = &image;
    p_push_desc(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, s_xr_present.layout, 0, 1, &write);
    float layer[4] = {src->layers == 2 ? (float)eye : 0.0f, 0, 0, 0};
    vkCmdPushConstants(cb, s_xr_present.layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof layer, layer);
    vkCmdDraw(cb, 3, 1, 0, 0);
    vkCmdEndRenderPass(cb);
    s_dyn_valid = 0; s_bound_pipe = VK_NULL_HANDLE;
    ++s_render_generation;
    return 1;
}
