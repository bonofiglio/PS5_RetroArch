/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Exercise the actual renderer's format and target choices without a GPU. */
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <vulkan/vulkan.h>

#define VIDEO_HDR_MAX_CONTRAST 10.0f

typedef struct
{
    float inverse_tonemap;
    float hdr10;
    float max_nits, paper_white_nits, contrast;
} vulkan_hdr_uniform_t;

struct video_shader
{
    unsigned passes;
};

typedef struct
{
    struct video_shader preset;
    VkFormat format;
    bool pq;
} vulkan_filter_chain_t;

static struct video_shader *vulkan_filter_chain_get_preset(vulkan_filter_chain_t *chain)
{
    return &chain->preset;
}

static VkFormat vulkan_filter_chain_get_pass_rt_format(vulkan_filter_chain_t *chain, unsigned pass)
{
    assert(pass < chain->preset.passes);
    return chain->format;
}

static bool vulkan_filter_chain_emits_hdr10(vulkan_filter_chain_t *chain)
{
    return chain->pq;
}

typedef struct
{
    unsigned flags, swapchain_width, swapchain_height;
    VkFormat swapchain_format;
} vulkan_context_t;

struct vk_image
{
    bool image;
};
struct driver
{
    bool (*set_resize)(void *, unsigned, unsigned);
};

typedef struct
{
    vulkan_context_t *context;
    struct vk_image main_buffer, readback_image;
    struct
    {
        bool hdr, hdr_to_sdr;
    } pipelines;
    int render_pass, readback_render_pass;
    const struct driver *ctx_driver;
    void *ctx_data;
} vk_t;

static unsigned attempts, fail_at, retries, resets;
static bool resize_ok;

static bool vulkan_init_render_target(struct vk_image *image, unsigned width, unsigned height,
                                      VkFormat format, int pass, vulkan_context_t *ctx)
{
    assert(width == 3840 && height == 2160 && pass == (int)attempts + 1);
    assert(format == (pass == 1 ? VK_FORMAT_A2B10G10R10_UNORM_PACK32 : VK_FORMAT_B8G8R8A8_UNORM));
    return image->image = ++attempts != fail_at;
}

static void vulkan_check_swapchain(vk_t *vk);
#include "render_under_test.h"

static bool resize(void *data, unsigned width, unsigned height)
{
    vulkan_context_t *ctx = data;
    assert(ctx->flags & VK_CTX_FLAG_PS5_HDR_FAILED);
    assert(ctx->flags & VK_CTX_FLAG_INVALID_SWAPCHAIN);
    assert(width == ctx->swapchain_width && height == ctx->swapchain_height);
    ++retries;
    if (resize_ok)
        ctx->flags &= ~VK_CTX_FLAG_HDR_ENABLE;
    return resize_ok;
}

static void vulkan_check_swapchain(vk_t *vk)
{
    assert(resize_ok && retries == 1);
    vk->main_buffer.image = vk->readback_image.image = false;
    vk->context->flags &= ~VK_CTX_FLAG_INVALID_SWAPCHAIN;
    ++resets;
}

static void check_targets(unsigned failure, bool have_pipelines, bool can_resize)
{
    vulkan_context_t ctx = {0, 3840, 2160, VK_FORMAT_A2B10G10R10_UNORM_PACK32};
    const struct driver driver = {resize};
    vk_t vk = {
        .context = &ctx,
        .ctx_driver = &driver,
        .ctx_data = &ctx,
        .pipelines = {have_pipelines, have_pipelines},
        .render_pass = 1,
        .readback_render_pass = 2,
    };
    attempts = retries = resets = 0;
    fail_at = failure;
    resize_ok = can_resize;
    assert(ps5_prepare_hdr(&vk) && !attempts); /* SDR */
    ctx.flags |= VK_CTX_FLAG_HDR_ENABLE;
    bool ready = ps5_prepare_hdr(&vk);
    if (failure || !have_pipelines)
    {
        assert(ready == can_resize && retries == 1 && resets == (unsigned)can_resize);
        assert(attempts == failure);
        if (ready)
        {
            assert(ps5_prepare_hdr(&vk) && retries == 1);
            assert(!vk.main_buffer.image && !vk.readback_image.image);
        }
    }
    else
    {
        assert(ready && attempts == 2 && !retries && !resets);
        assert(vk.main_buffer.image && vk.readback_image.image);
        assert(ps5_prepare_hdr(&vk) && attempts == 2);
    }
}

int main(void)
{
    vulkan_hdr_uniform_t params = {0};
    ps5_limit_hdr_controls(&params);
    assert(params.max_nits == 1000 && params.paper_white_nits == 200 && params.contrast > 0);
    params.max_nits = 100;
    ps5_limit_hdr_controls(&params);
    assert(params.paper_white_nits == 100);
    vulkan_filter_chain_t preset = {{2}, VK_FORMAT_A2B10G10R10_UNORM_PACK32, true};
    assert(!ps5_set_hdr_source(&params, &preset));
    assert(!params.inverse_tonemap && !params.hdr10);
    assert(ps5_set_hdr_source(&params, NULL));
    assert(params.inverse_tonemap && params.hdr10);
    preset.pq = false;
    assert(ps5_set_hdr_source(&params, &preset)); /* inherited 10-bit surface */
    assert(params.inverse_tonemap && params.hdr10);
    preset.format = VK_FORMAT_R16G16B16A16_SFLOAT;
    assert(ps5_set_hdr_source(&params, &preset));
    assert(!params.inverse_tonemap && params.hdr10);
    check_targets(0, true, true);
    check_targets(1, true, true);
    check_targets(2, true, true);
    check_targets(0, false, true);
    check_targets(1, true, false);
    puts("PS5 HDR shader switching, target dimensions and allocation fallback passed");
    return 0;
}
