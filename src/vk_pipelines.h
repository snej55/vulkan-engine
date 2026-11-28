// Created by Jens Kromdijk 28/11/2026

#ifndef VK_PIPELINES_H
#define VK_PIPELINES_H

#include <volk/volk.h>

namespace VkUtil
{
    [[nodiscard]] bool loadShaderModule(const char* filePath, VkDevice device, VkShaderModule* outShaderModule);
}

#endif
