//
// Created by Jens Kromdijk on 28/11/2026.
//

#include "vk_pipelines.h"
#include "util.h"

bool VkUtil::loadShaderModule(const char* filePath, VkDevice device, VkShaderModule* outShaderModule)
{
    fmt::println("Loaded shader module from {}", filePath);
    bool fileStatus{false};
    std::vector<char> code{Util::readFile(filePath, &fileStatus)};

    if (!fileStatus)
        return false;

    VkShaderModuleCreateInfo createInfo{.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    createInfo.pNext = nullptr;
    createInfo.codeSize = code.size() * sizeof(char);
    createInfo.pCode = reinterpret_cast<const uint32_t*>(code.data());

    VkShaderModule shaderModule;
    if (vkCreateShaderModule(device, &createInfo, nullptr, &shaderModule) != VK_SUCCESS)
    {
        return false;
    }
    *outShaderModule = shaderModule;

    return true;
}
