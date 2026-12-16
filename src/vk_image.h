//
// Created by jenskromdjk on 16/12/2026.
//

#ifndef VULKAN_ENGINE_VK_IMAGE_H
#define VULKAN_ENGINE_VK_IMAGE_H

#include <vulkan/vulkan.h>

namespace VkUtil
{
    void transitionImageLayout(
        VkCommandBuffer cmd,
        VkImage image,
        VkImageLayout currentLayout,
        VkImageLayout newLayout,
        VkAccessFlags2 srcAccessMask,
        VkAccessFlags2 destAccessMask,
        VkPipelineStageFlags2 srcStageMask,
        VkPipelineStageFlags2 destStageMask);
}

#endif // VULKAN_ENGINE_VK_IMAGE_H
