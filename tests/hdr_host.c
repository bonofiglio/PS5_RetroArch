/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Compile VideoOut's format, registration and enumeration functions
 * with a simulated display. No Vulkan loader or display hardware is needed. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <vulkan/vk_icd.h>
#include "ps5_hdr.h"

#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define ALIGN_POT(n, a) (((n) + (a) - 1) & ~((a) - 1))
#define mtx_lock(m) ((void)0)
#define mtx_unlock(m) ((void)0)
typedef int mtx_t, cnd_t, thrd_t;
struct vk_instance
{
    struct
    {
        bool EXT_swapchain_colorspace;
    } enabled_extensions;
};
struct vk_physical_device
{
    struct vk_instance *instance;
};
struct wsi_device
{
    struct vk_physical_device *pdevice;
};
#define VK_FROM_HANDLE(type, name, handle) struct type *name = (handle)

static uint64_t capabilities, last_pixel_format;
static int query_error, registration_error;
static unsigned registration_count, swapchains;
static bool reject_hdr, reject_sdr;
static int sceVideoOutGetDeviceCapabilityInfo_(int32_t handle, uint64_t *info, size_t bytes)
{
    assert(handle == 11 && bytes == 8);
    *info = capabilities;
    return query_error;
}

static int sceVideoOutSetFlipRate(int handle, int rate)
{
    return 0;
}

static void sceVideoOutSetBufferAttribute2(void *attribute, uint64_t format, uint32_t tiling,
                                           uint32_t width, uint32_t height, uint64_t r1,
                                           uint32_t r2, uint64_t r3)
{
    assert(width && height && !tiling && !r1 && !r2 && !r3);
    last_pixel_format = format;
}

struct ps5_video_out_buffer;
static int sceVideoOutRegisterBuffers2(int handle, int index, int first,
                                       struct ps5_video_out_buffer *buffers, int count,
                                       void *attribute, int reserved, void *option)
{
    assert(handle == 11 && count == 5 && index < 3 && first == count * index);
    ++registration_count;
    return registration_error;
}
static bool videoout_open_locked(void)
{
    return true;
}
static void videoout_settle_modes(void)
{
}

#include "wsi_under_test.h"

/* Drive the port's real create/resize functions through the WSI above.
 * Model only the parts outside negotiation (fences, images and settings). */
typedef struct
{
    struct
    {
        bool video_vsync, video_adaptive_vsync, video_hdr_enable;
    } bools;
    struct
    {
        unsigned video_max_swapchain_images;
    } uints;
} settings_t;
static settings_t preferences = {.uints.video_max_swapchain_images = 3};
static bool menu_hdr;
typedef struct
{
    struct
    {
        struct wsi_device *gpu;
        VkDevice device;
        unsigned flags, swapchain_width, swapchain_height, num_swapchain_images;
        int8_t swap_interval;
        VkPresentModeKHR present_modes[16];
        VkImage swapchain_images[VIDEOOUT_BUFFERS];
        VkFormat swapchain_format;
        VkColorSpaceKHR swapchain_colour_space;
    } context;
    struct
    {
        VkSwapchainKHR swapchain;
    } mailbox;
    VkSurfaceKHR vk_surface;
    VkSwapchainKHR swapchain;
    unsigned flags;
} gfx_ctx_vulkan_data_t;

typedef struct
{
    gfx_ctx_vulkan_data_t vk;
    unsigned width, height;
    int8_t swap_interval;
} khr_display_ctx_data_t;

static void get_caps(VkIcdSurfaceBase *surface, VkSurfaceCapabilitiesKHR *caps)
{
    VkExtent2D size = videoout_surface_size(surface)->extent;
    *caps = (VkSurfaceCapabilitiesKHR){
        .currentExtent = size,
        .minImageExtent = size,
        .maxImageExtent = size,
        .maxImageCount = VIDEOOUT_BUFFERS,
        .supportedUsageFlags = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
        .supportedCompositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
        .supportedTransforms = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR,
    };
}

static void get_modes(uint32_t *count, VkPresentModeKHR *dest)
{
    *count = 1;
    if (dest)
        *dest = VK_PRESENT_MODE_FIFO_KHR;
}

static VkResult VKAPI_CALL create(VkDevice device, const VkSwapchainCreateInfoKHR *info,
                                  const VkAllocationCallbacks *alloc, VkSwapchainKHR *out)
{
    ++swapchains;
    const uint64_t pixel_format = videoout_pixel_format(info->imageFormat, info->imageColorSpace);
    assert(pixel_format && !info->oldSwapchain && info->minImageCount == 3);
    assert(info->imageExtent.width == 3840 && info->imageExtent.height == 2160);
    if (reject_sdr && info->imageColorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
        return VK_ERROR_INITIALIZATION_FAILED;
    if (reject_hdr && info->imageColorSpace == VK_COLOR_SPACE_HDR10_ST2084_EXT)
        capabilities &= ~VIDEOOUT_CAPABILITY_BT2020_PQ; /* HDMI changed after enumeration */
    const struct wsi_videoout_set *set;
    VkResult result = videoout_register_locked(&videoout_sizes[0], pixel_format, &set);
    if (result == VK_SUCCESS)
        *out = (VkSwapchainKHR)(uintptr_t)set;
    return result;
}

#define VULKAN_HDR_SWAPCHAIN
#define RARCH_ERR(...) ((void)0)
#define RARCH_LOG(...) ((void)0)
#define RARCH_DBG(...) ((void)0)
#define config_get_ptr() (&preferences)
#define video_driver_unset_hdr_support() (menu_hdr = false)
#define video_driver_set_hdr_support() (menu_hdr = true)
#define video_driver_supports_hdr() menu_hdr
#define vkDeviceWaitIdle(...) ((void)0)
#define vulkan_acquire_clear_fences(...) ((void)0)
#define vulkan_create_wait_fences(...) ((void)0)
#define vulkan_emulated_mailbox_init(...) abort()
#define vulkan_emulated_mailbox_deinit(...) ((void)0)
#define vulkan_emulated_mailbox_acquire_next_image_blocking(...) VK_ERROR_DEVICE_LOST
#define vkGetPhysicalDeviceSurfaceCapabilitiesKHR(g, s, c) get_caps((VkIcdSurfaceBase *)s, c)
#define vkGetPhysicalDeviceSurfacePresentModesKHR(g, s, c, m) get_modes(c, m)
#define vkGetPhysicalDeviceSurfaceFormatsKHR(g, s, c, f)                                           \
    videoout_surface_get_formats((VkIcdSurfaceBase *)s, g, c, f)
#define vkCreateSwapchainKHR create
#define vkDestroySwapchainKHR(...) ((void)0)
#define vkGetSwapchainImagesKHR(d, s, c, i) (*(c) = 3)
#define vulkan_acquire_next_image(v) ((v)->context.flags |= VK_CTX_FLAG_HAS_ACQUIRED_SWAPCHAIN)
#include "swapchain_under_test.h"

static void resize(khr_display_ctx_data_t *khr, bool requested, unsigned attempts, int expect)
{
    preferences.bools.video_hdr_enable = requested;
    swapchains = 0;
    gfx_ctx_vulkan_data_t *vk = &khr->vk;
    vk->context.flags |= VK_CTX_FLAG_INVALID_SWAPCHAIN;
    bool ok = gfx_ctx_khr_display_set_resize(khr, 3840, 2160);
    assert(ok == (expect >= 0) && swapchains == attempts);
    assert(!!vk->swapchain == ok);
    assert(!!(vk->context.flags & VK_CTX_FLAG_HAS_ACQUIRED_SWAPCHAIN) == ok);
    if (ok)
    {
        vk->context.flags &= ~VK_CTX_FLAG_INVALID_SWAPCHAIN;
        assert(!!(vk->context.flags & VK_CTX_FLAG_HDR_ENABLE) == expect);
        assert(vk->context.swapchain_format ==
               (expect ? VK_FORMAT_A2B10G10R10_UNORM_PACK32 : VK_FORMAT_B8G8R8A8_UNORM));
        assert(vk->context.swapchain_colour_space ==
               (expect ? VK_COLOR_SPACE_HDR10_ST2084_EXT : VK_COLOR_SPACE_SRGB_NONLINEAR_KHR));
    }
}

static void check_frontend(VkIcdSurfaceBase *surface, struct wsi_device *wsi)
{
    khr_display_ctx_data_t khr = {.vk = {.vk_surface = (VkSurfaceKHR)surface, .context.gpu = wsi},
                                  .swap_interval = 1};
    resize(&khr, true, 1, 0); /* no instance extension */
    assert(!menu_hdr);
    khr.vk.context.flags |= VK_CTX_FLAG_HDR_SUPPORT;
    resize(&khr, false, 1, 0); /* menu available, disabled by user */
    assert(menu_hdr);
    resize(&khr, true, 1, 1);
    resize(&khr, false, 1, 0);
    resize(&khr, true, 1, 1);
    capabilities = 0x101;
    resize(&khr, true, 1, 0); /* display changed between core loads */
    assert(!menu_hdr);
    capabilities = 0x181;
    resize(&khr, true, 1, 1);
    reject_hdr = true;
    resize(&khr, true, 2, 0); /* display changed during creation */
    assert(!menu_hdr && (khr.vk.context.flags & VK_CTX_FLAG_PS5_HDR_FAILED));
    capabilities = 0x181;
    resize(&khr, true, 1, 0); /* no repeated attempts */
    assert(videoout_output.set_count == 2);
    khr.vk.context.flags &= ~VK_CTX_FLAG_PS5_HDR_FAILED;
    reject_sdr = true;
    resize(&khr, true, 2, -1);
    resize(&khr, false, 1, -1);
}

int main(int argc, char **argv)
{
    assert(argc == 3);
    struct wsi_videoout_output *out = &videoout_output;
    VkIcdSurfaceDisplay display = {.displayMode = videoout_mode_handle(&videoout_size_modes[0][0])};
    VkIcdSurfaceBase *surface = &display.base;
    struct vk_instance instance = {{true}};
    struct vk_physical_device physical = {&instance};
    struct wsi_device wsi = {&physical};
    VkSurfaceFormatKHR formats[3] = {0};
    uint32_t count = 0;
    out->handle = 11;
    capabilities = 0x181;
    setenv("PS5_VIDEOOUT_PARAM_JSON", argv[2], 1);
    assert(!videoout_title_declares("\"attribute\"", VIDEOOUT_ATTRIBUTE_HDR10));
    assert(videoout_format_count(surface, &wsi) == 2);
    setenv("PS5_VIDEOOUT_PARAM_JSON", argv[1], 1);
    assert(videoout_title_declares("\"attribute3\"", VIDEOOUT_ATTRIBUTE3_HIGH_FRAME_RATE));
    out->hdr_declared = videoout_title_declares("\"attribute\"", VIDEOOUT_ATTRIBUTE_HDR10);
    assert(out->hdr_declared);
    instance.enabled_extensions.EXT_swapchain_colorspace = false;
    assert(videoout_format_count(surface, &wsi) == 2);
    instance.enabled_extensions.EXT_swapchain_colorspace = true;
    query_error = -1;
    assert(videoout_format_count(surface, &wsi) == 2);
    query_error = 0;
    capabilities = 0x101;
    assert(videoout_format_count(surface, &wsi) == 2);
    capabilities = 0x181;
    assert(videoout_surface_get_formats(surface, &wsi, &count, NULL) == VK_SUCCESS && count == 3);
    count = 2;
    assert(videoout_surface_get_formats(surface, &wsi, &count, formats) == VK_INCOMPLETE &&
           count == 2);
    count = 3;
    assert(videoout_surface_get_formats(surface, &wsi, &count, formats) == VK_SUCCESS &&
           count == 3);
    assert(formats[0].format == VK_FORMAT_B8G8R8A8_UNORM &&
           formats[1].format == VK_FORMAT_B8G8R8A8_SRGB);
    assert(formats[0].colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR);
    assert(ps5_hdr10_pair(formats[2]));
    VkSurfaceFormat2KHR formats2[3] = {0};
    for (unsigned i = 0; i < count; ++i)
    {
        formats2[i].sType = VK_STRUCTURE_TYPE_SURFACE_FORMAT_2_KHR;
        formats2[i].pNext = &count;
    }
    assert(videoout_surface_get_formats2(surface, &wsi, NULL, &count, formats2) == VK_SUCCESS &&
           count == 3);
    for (unsigned i = 0; i < count; ++i)
    {
        assert(formats2[i].surfaceFormat.format == formats[i].format);
        assert(formats2[i].surfaceFormat.colorSpace == formats[i].colorSpace);
        assert(formats2[i].pNext == &count);
    }
    uint64_t sdr = videoout_pixel_format(formats[0].format, formats[0].colorSpace);
    uint64_t pq = videoout_pixel_format(formats[2].format, formats[2].colorSpace);
    assert(pq == UINT64_C(0x8100070422000000) && sdr == UINT64_C(0x8000000000000000));
    assert(!videoout_pixel_format(formats[2].format, formats[0].colorSpace));
    assert(!videoout_pixel_format(formats[0].format, formats[2].colorSpace));
    assert(!videoout_pixel_format(VK_FORMAT_A2R10G10B10_UNORM_PACK32, formats[2].colorSpace));

    const struct wsi_videoout_set *a, *b, *reuse;
    const struct wsi_videoout_size *size = videoout_surface_size(surface);
    assert(videoout_register_locked(size, sdr, &a) == VK_SUCCESS && last_pixel_format == sdr);
    assert(videoout_register_locked(size, pq, &b) == VK_SUCCESS && last_pixel_format == pq);
    assert(a != b && registration_count == 2);
    assert(videoout_register_locked(size, pq, &reuse) == VK_SUCCESS && reuse == b);
    assert(videoout_register_locked(size, sdr, &reuse) == VK_SUCCESS && reuse == a);
    capabilities = 0x101;
    assert(videoout_register_locked(size, pq, &reuse) != VK_SUCCESS && registration_count == 2);
    capabilities = 0x181;
    assert(!videoout_hdr_supported_locked(&videoout_sizes[1])); /* leave SDR space */
    assert(videoout_register_locked(&videoout_sizes[1], sdr, &reuse) == VK_SUCCESS);
    assert(videoout_register_locked(&videoout_sizes[2], sdr, &reuse) ==
           VK_ERROR_OUT_OF_DEVICE_MEMORY);
    assert(videoout_register_locked(size, pq, &reuse) == VK_SUCCESS && reuse == b);
    assert(registration_count == 3);
    for (unsigned i = 0; i < out->set_count; ++i)
        munmap(out->sets[i].buffers, VIDEOOUT_BUFFERS * out->sets[i].size->buffer_bytes);
    /* Starting directly in HDR must also leave an SDR fallback after a
     * resolution change. Never report a mode that would use set four. */
    out->set_count = 0;
    struct wsi_videoout_mode *modes[VIDEOOUT_SIZES * 2];
    assert(videoout_modes(modes) == 3);
    assert(videoout_register_locked(size, pq, &a) == VK_SUCCESS);
    assert(!videoout_hdr_supported_locked(&videoout_sizes[1]));
    assert(videoout_register_locked(&videoout_sizes[1], sdr, &b) == VK_SUCCESS);
    assert(videoout_modes(modes) == 2);
    assert(modes[0]->size == size && modes[1]->size == &videoout_sizes[1]);
    assert(videoout_register_locked(&videoout_sizes[2], sdr, &reuse) ==
           VK_ERROR_OUT_OF_DEVICE_MEMORY);
    assert(videoout_register_locked(size, sdr, &reuse) == VK_SUCCESS && reuse != a);
    assert(videoout_register_locked(size, pq, &reuse) == VK_SUCCESS && reuse == a);
    assert(out->set_count == 3);
    out->high_mode_offered = true;
    assert(videoout_modes(modes) == 4);
    for (unsigned i = 0; i < out->set_count; ++i)
        munmap(out->sets[i].buffers, VIDEOOUT_BUFFERS * out->sets[i].size->buffer_bytes);
    out->set_count = 0;
    registration_count = 0;
    registration_error = -1;
    assert(videoout_register_locked(size, pq, &reuse) != VK_SUCCESS);
    assert(videoout_format_count(surface, &wsi) == 2);
    assert(videoout_register_locked(size, pq, &reuse) != VK_SUCCESS && registration_count == 1);
    registration_error = 0;
    assert(videoout_register_locked(size, sdr, &reuse) == VK_SUCCESS);
    out->hdr_registration_failed = false;
    check_frontend(surface, &wsi);
    for (unsigned i = 0; i < out->set_count; ++i)
        munmap(out->sets[i].buffers, VIDEOOUT_BUFFERS * out->sets[i].size->buffer_bytes);
    puts("PS5 HDR support, display changes, toggle, swapchain and SDR fallback passed");
    return 0;
}
