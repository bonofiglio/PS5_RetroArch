/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef PS5_RETROARCH_HDR_H
#define PS5_RETROARCH_HDR_H

/* Include after RetroArch's Vulkan headers. The console accepts red in the
 * least significant bits only. Never send PQ values to an SDR surface. */
#include <stdbool.h>
#include <stdio.h>

static inline bool ps5_hdr10_pair(VkSurfaceFormatKHR format)
{
    return format.format == VK_FORMAT_A2B10G10R10_UNORM_PACK32 &&
           format.colorSpace == VK_COLOR_SPACE_HDR10_ST2084_EXT;
}

/* An HDMI change or a refused VideoOut buffer registration can invalidate
 * an earlier enumeration. Retry once with an advertised SDR pair. The caller
 * has already retired the previous swapchain. Publish only successful state. */
static inline VkResult ps5_create_swapchain(PFN_vkCreateSwapchainKHR create, VkDevice device,
                                            VkSwapchainCreateInfoKHR *info,
                                            const VkSurfaceFormatKHR *formats, uint32_t count,
                                            VkSurfaceFormatKHR *selected, VkSwapchainKHR *swapchain)
{
    VkResult result = create(device, info, NULL, swapchain);
    if (result != VK_SUCCESS && ps5_hdr10_pair(*selected))
    {
        fprintf(stderr, "video ps5: HDR10 swapchain failed (%d), trying SDR\n", (int)result);
        for (uint32_t i = 0; i < count; ++i)
        {
            if (formats[i].format != VK_FORMAT_B8G8R8A8_UNORM ||
                formats[i].colorSpace != VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
                continue;
            info->imageFormat = formats[i].format;
            info->imageColorSpace = formats[i].colorSpace;
            result = create(device, info, NULL, swapchain);
            if (result == VK_SUCCESS)
                *selected = formats[i];
            break;
        }
    }
    if (result != VK_SUCCESS)
        *swapchain = VK_NULL_HANDLE;
    return result;
}

#endif
