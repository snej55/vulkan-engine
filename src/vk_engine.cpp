// Created by Jens Kromdijk 12/09/2026

#include "vk_engine.h"
#include "util.h"
#include "constants.h"
#include "vk_image.h"
#include "vk_pipelines.h"

#include <vector>
#include <map>
#include <set>
#include <chrono>
#include <thread>

#include <SDL3/SDL_vulkan.h>

void VkEngine::init()
{
    initWindow();
    initVulkan();
}

void VkEngine::run()
{
    fmt::println("Running!");
    SDL_Event e;
    bool quit{false};
    bool minimized{false};

    while (!quit)
    {
        while (SDL_PollEvent(&e) != 0)
        {
            if (e.type == SDL_EVENT_QUIT)
            {
                quit = true;
            }
            else if (e.type == SDL_EVENT_WINDOW_MINIMIZED)
            {
                minimized = true;
            }
            else if (e.type == SDL_EVENT_WINDOW_RESIZED)
            {
                minimized = false;
            }
        }

        if (minimized)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            continue;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(16));
        draw();
    }

    vkDeviceWaitIdle(m_device);
}

void VkEngine::free()
{
    // vkDeviceWaitIdle(m_device);
#ifdef _DEBUG
    if (m_debugMessenger != VK_NULL_HANDLE)
    {
        vkDestroyDebugUtilsMessengerEXT(m_instance, m_debugMessenger, nullptr);
    }
#endif
    /*
        // clean up sync structures (as well as command pool ofc)
        for (std::size_t i{0}; i < FRAME_OVERLAP; ++i)
        {
            vkDestroyCommandPool(m_device, m_frames[i].m_commandCMAKE_CURRENT_SOURCE_DIRPool, nullptr);

            vkDestroyFence(m_device, m_frames[i].m_renderFence, nullptr);
            vkDestroySemaphore(m_device, m_frames[i].m_swapchainSemaphore, nullptr);
            m_frames[i].m_deletionQueue.flush();
        }
        m_deletionQueue.flush();

        vmaDestroyAllocator(m_allocator);

        freeSwapchain();

        vkDestroyDevice(m_device, nullptr);
        vkDestroySurfaceKHR(m_instance, m_surface, nullptr);
        */

    vkDestroyCommandPool(m_device, m_commandPool, nullptr);
    vkDestroyFence(m_device, m_drawFence, nullptr);
    vkDestroySemaphore(m_device, m_presentCompleteSemaphore, nullptr);
    vkDestroySemaphore(m_device, m_renderFinishedSemaphore, nullptr);

    vkDestroyPipeline(m_device, m_graphicsPipeline, nullptr);
    vkDestroyPipelineLayout(m_device, m_pipelineLayout, nullptr);
    freeSwapchain();

    vkDestroyDevice(m_device, nullptr);
    vkDestroySurfaceKHR(m_instance, m_surface, nullptr);
    vkDestroyInstance(m_instance, nullptr);

    SDL_DestroyWindow(m_window);

    fmt::println("Cleaned up!");
}

void VkEngine::draw()
{
    // submit the recorded command buffer
    // present the swap chain image
    // wait for previous frame to finish
    VK_CHECK(vkWaitForFences(m_device, 1, &m_drawFence, VK_TRUE, UINT64_MAX));
    VK_CHECK(vkResetFences(m_device, 1, &m_drawFence));

    // acquire image from the swap chain
    uint32_t swapchainImageIndex;
    VK_CHECK(vkAcquireNextImageKHR(
        m_device, m_swapchain, UINT64_MAX, m_presentCompleteSemaphore, nullptr, &swapchainImageIndex));

    // record a command buffer
    recordCommandBuffer(swapchainImageIndex);
    VK_CHECK(vkQueueWaitIdle(m_graphicsQueue));

    VkCommandBufferSubmitInfo cmdInfo{};
    commandBufferSubmitInfo(&cmdInfo, m_commandBuffer);

    VkSemaphoreSubmitInfo waitInfo{};
    semaphoreSubmitInfo(&waitInfo, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, m_presentCompleteSemaphore);

    VkSemaphoreSubmitInfo signalInfo{};
    semaphoreSubmitInfo(&signalInfo, VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT, m_renderFinishedSemaphore);

    VkSubmitInfo2 submitInfo2{};
    submitInfo(&submitInfo2, &cmdInfo, &signalInfo, &waitInfo);

    // submit the command buffer
    VkPipelineStageFlags waitDestinationMask(VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT);
    /*    VkSubmitInfo2 submitInfo2{
        .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2_KHR,
            .pNext = nullptr,
            .flags = 0,
            .waitSemaphoreInfoCount = 1,
            .pWaitSemaphoreInfos = &waitInfo,
            .commandBufferInfoCount = 1,
            .pCommandBufferInfos = &cmdInfo,
            .signalSemaphoreInfoCount = 1,
            .pSignalSemaphoreInfos = &signalInfo};*/

    VK_CHECK(vkQueueSubmit2(m_graphicsQueue, 1, &submitInfo2, m_drawFence));

    VkPresentInfoKHR presentInfo{.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR, .pNext = nullptr};
    presentInfo.pSwapchains = &m_swapchain;
    presentInfo.swapchainCount = 1;
    presentInfo.pWaitSemaphores = &m_renderFinishedSemaphore;
    presentInfo.waitSemaphoreCount = 1;
    presentInfo.pImageIndices = &swapchainImageIndex;

    VK_CHECK(vkQueuePresentKHR(m_graphicsQueue, &presentInfo));
}

void VkEngine::initWindow()
{
    CHECK(SDL_Init(SDL_INIT_VIDEO));
    SDL_WindowFlags windowFlags{SDL_WINDOW_VULKAN};

    m_window = SDL_CreateWindow("Vulkan Window", 640, 480, windowFlags);
    CHECK((m_window != nullptr));
}

void VkEngine::initVulkan()
{
    fmt::println("Initializing");
    volkInitialize();

    createInstance();
    createSurface();
    selectPhysicalDevice();
    createLogicalDevice();

    createSwapchain();
    createImageViews();

    createGraphicsPipeline();

    createCommandPool();
    createCommandBuffer();

    createSyncObjects();
}

void VkEngine::createInstance()
{
    // get validation layers and extensions
    std::vector<std::string> validationLayers{};
#ifdef _DEBUG
    for (std::size_t i{0}; i < CST::validationLayers.size(); ++i)
    {
        validationLayers.emplace_back(CST::validationLayers[i]);
    }
#endif

    uint32_t sdlExtensionCount{0};
    char const* const* sdlExtensions{SDL_Vulkan_GetInstanceExtensions(&sdlExtensionCount)};

    std::vector<std::string> requiredExtensions(static_cast<std::size_t>(sdlExtensionCount));
    for (std::size_t i{0}; i < static_cast<std::size_t>(sdlExtensionCount); ++i)
    {
        requiredExtensions[i] = std::string(sdlExtensions[i]);
    }

#ifdef _DEBUG
    requiredExtensions.emplace_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
#endif

    requiredExtensions.emplace_back(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME);

    m_enabledInstanceLayers = Util::filterExtensions(enumerateInstanceLayers(), validationLayers);
    m_enabledInstanceExtensions = Util::filterExtensions(enumerateInstanceExtensions(), requiredExtensions);

#ifdef _DEBUG
    fmt::print("Enabled layers: \n");
    for (const std::string& layer : m_enabledInstanceLayers)
    {
        fmt::print("\t{}\n", layer);
    }

    fmt::print("Enabled extensions: \n");
    for (const std::string& extension : m_enabledInstanceExtensions)
    {
        fmt::println("\t{}", extension);
    }
#endif

    std::vector<const char*> instanceLayers(m_enabledInstanceLayers.size());
    std::transform(
        m_enabledInstanceLayers.begin(),
        m_enabledInstanceLayers.end(),
        instanceLayers.begin(),
        std::mem_fn(&std::string::c_str));

    std::vector<const char*> instanceExtensions(m_enabledInstanceExtensions.size());
    std::transform(
        m_enabledInstanceExtensions.begin(),
        m_enabledInstanceExtensions.end(),
        instanceExtensions.begin(),
        std::mem_fn(&std::string::c_str));

    // m_enabledInstanceLayers = Util::filterExtensions(e)
    const VkApplicationInfo appInfo{
        .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
        .pApplicationName = "Vulkan Window",
        .applicationVersion = VK_MAKE_VERSION(1, 0, 0),
        .apiVersion = VK_API_VERSION_1_3};

    VkInstanceCreateInfo instanceCI{
        .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
        .pApplicationInfo = &appInfo,
        .enabledLayerCount = static_cast<uint32_t>(instanceLayers.size()),
        .ppEnabledLayerNames = instanceLayers.data(),
        .enabledExtensionCount = static_cast<uint32_t>(instanceExtensions.size()),
        .ppEnabledExtensionNames = instanceExtensions.data()};

    VkDebugUtilsMessengerCreateInfoEXT debugCI{};
#ifdef _DEBUG
    setupDebugMessenger(debugCI);
    instanceCI.pNext = &debugCI;
#else
    instanceCI.pNext = nullptr;
#endif

    instanceCI.flags |= VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;

    VK_CHECK(vkCreateInstance(&instanceCI, nullptr, &m_instance));

    volkLoadInstance(m_instance);

#ifdef _DEBUG
    VK_CHECK(vkCreateDebugUtilsMessengerEXT(m_instance, &debugCI, nullptr, &m_debugMessenger));
#endif
}

[[nodiscard]] std::vector<std::string> VkEngine::enumerateInstanceLayers()
{
    uint32_t instanceLayerCount{0};
    VK_CHECK(vkEnumerateInstanceLayerProperties(&instanceLayerCount, nullptr));
    std::vector<VkLayerProperties> layers(instanceLayerCount);
    VK_CHECK(vkEnumerateInstanceLayerProperties(&instanceLayerCount, layers.data()));

    std::vector<std::string> availableLayers;
    std::transform(
        layers.begin(),
        layers.end(),
        std::back_inserter(availableLayers),
        [](const VkLayerProperties& properties) { return properties.layerName; });

#ifdef _DEBUG
    fmt::println("Found {} available layer(s):", instanceLayerCount);
    for (const std::string& layer : availableLayers)
    {
        fmt::println("\t{}", layer);
    }
#endif
    return availableLayers;
}

[[nodiscard]] std::vector<std::string> VkEngine::enumerateInstanceExtensions()
{
    uint32_t instanceExtensionCount{0};
    VK_CHECK(vkEnumerateInstanceExtensionProperties(nullptr, &instanceExtensionCount, nullptr));
    std::vector<VkExtensionProperties> extensions(instanceExtensionCount);
    VK_CHECK(vkEnumerateInstanceExtensionProperties(nullptr, &instanceExtensionCount, extensions.data()));

    std::vector<std::string> availableExtensions;
    std::transform(
        extensions.begin(),
        extensions.end(),
        std::back_inserter(availableExtensions),
        [](const VkExtensionProperties& properties) { return properties.extensionName; });

#ifdef _DEBUG
    fmt::println("Found {} available extension(s):", instanceExtensionCount);
    for (const std::string& extension : availableExtensions)
    {
        fmt::println("\t{}", extension);
    }
#endif
    return availableExtensions;
}

void VkEngine::selectPhysicalDevice()
{
    uint32_t physicalDeviceCount{0};
    VK_CHECK(vkEnumeratePhysicalDevices(m_instance, &physicalDeviceCount, nullptr));
    CHECK((physicalDeviceCount != 0));
    std::vector<VkPhysicalDevice> physicalDevices(physicalDeviceCount);
    VK_CHECK(vkEnumeratePhysicalDevices(m_instance, &physicalDeviceCount, physicalDevices.data()));

    std::multimap<int, VkPhysicalDevice> options{};
    for (const VkPhysicalDevice& device : physicalDevices)
    {
        VkPhysicalDeviceProperties deviceProperties;
        vkGetPhysicalDeviceProperties(device, &deviceProperties);
        VkPhysicalDeviceFeatures deviceFeatures;
        vkGetPhysicalDeviceFeatures(device, &deviceFeatures);
        int score{0};

        switch (deviceProperties.deviceType)
        {
        case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU:
            score += 1000;
            break;
        case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU:
            score += 900;
            break;
        case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU:
            score += 800;
            break;
        case VK_PHYSICAL_DEVICE_TYPE_CPU:
            score += 700;
            break;
        default:
            break;
        }

        score += static_cast<int>(deviceProperties.limits.maxImageDimension2D);
        if (!deviceSuitable(device))
            continue;

        options.insert(std::make_pair(score, device));
        // fmt::println("\t{}", deviceProperties.deviceName);
    }

    CHECK((!options.empty() && options.rbegin()->first > 0))
    m_physicalDevice = options.rbegin()->second;

    CHECK((m_physicalDevice != VK_NULL_HANDLE));

#ifdef _DEBUG
    VkPhysicalDeviceProperties deviceProperties;
    vkGetPhysicalDeviceProperties(m_physicalDevice, &deviceProperties);
    fmt::println("Selected physical device: ");
    fmt::println("\t{}", deviceProperties.deviceName);
#endif
}

[[nodiscard]] bool VkEngine::deviceSuitable(VkPhysicalDevice device) const
{
    VkPhysicalDeviceProperties deviceProperties;
    vkGetPhysicalDeviceProperties(device, &deviceProperties);
    VkPhysicalDeviceFeatures deviceFeatures;
    vkGetPhysicalDeviceFeatures(device, &deviceFeatures);

    if (!deviceFeatures.geometryShader) // application requires geometry shaders support
        return false;

    if (!(deviceProperties.apiVersion >= VK_API_VERSION_1_3)) // we need at least 1.3
        return false;

    if (!checkDeviceExtensionsSupport(device))
        return false;

    QueueFamilyIndices indices{findQueueFamilies(device)};
    if (!indices.complete())
        return false;

    return true;
}

[[nodiscard]] bool VkEngine::checkDeviceExtensionsSupport(VkPhysicalDevice device) const
{
    uint32_t extensionCount;
    VK_CHECK(vkEnumerateDeviceExtensionProperties(device, nullptr, &extensionCount, nullptr));

    std::vector<VkExtensionProperties> availableExtensions(extensionCount);
    VK_CHECK(vkEnumerateDeviceExtensionProperties(device, nullptr, &extensionCount, availableExtensions.data()));

    std::set<std::string> requiredExtensions(CST::deviceExtensions.begin(), CST::deviceExtensions.end());

    for (const VkExtensionProperties& extension : availableExtensions)
    {
        requiredExtensions.erase(extension.extensionName);
    }

    return requiredExtensions.empty();
}

[[nodiscard]] QueueFamilyIndices VkEngine::findQueueFamilies(VkPhysicalDevice device) const
{
    QueueFamilyIndices indices;

    uint32_t queueFamilyCount{0};
    vkGetPhysicalDeviceQueueFamilyProperties(device, &queueFamilyCount, nullptr);
    std::vector<VkQueueFamilyProperties> queueFamilies(queueFamilyCount);
    vkGetPhysicalDeviceQueueFamilyProperties(device, &queueFamilyCount, queueFamilies.data());

    int i{0};
    for (const VkQueueFamilyProperties& queueFamily : queueFamilies)
    {
        if (queueFamily.queueFlags & VK_QUEUE_GRAPHICS_BIT)
        {
            indices.graphicsFamily = i;
        }

        // NOTE: Gives seg fault if surface hasn't been created yet
        VkBool32 presentSupport{false};
        vkGetPhysicalDeviceSurfaceSupportKHR(device, i, m_surface, &presentSupport);
        if (presentSupport)
        {
            indices.presentFamily = i;
        }

        if (indices.complete())
        {
            break;
        }
        ++i;
    }

    return indices;
}

void VkEngine::createLogicalDevice()
{
    QueueFamilyIndices indices{findQueueFamilies(m_physicalDevice)};
    m_queueFamilyIndices = indices;

    std::vector<VkDeviceQueueCreateInfo> queueCreateInfos{};
    std::set<uint32_t> uniqueQueueFamilies{indices.graphicsFamily.value(), indices.presentFamily.value()};

    float queuePriority{1.0f};
    for (uint32_t queueFamily : uniqueQueueFamilies)
    {
        VkDeviceQueueCreateInfo queueCI{
            .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
            .queueFamilyIndex = queueFamily,
            .queueCount = 1,
            .pQueuePriorities = &queuePriority};
        queueCreateInfos.push_back(queueCI);
    }

    VkPhysicalDeviceExtendedDynamicStateFeaturesEXT dynamicStateFeatures{
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_FEATURES_EXT,
        .extendedDynamicState = VK_TRUE};
    VkPhysicalDeviceVulkan13Features features13{
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES,
        .pNext = &dynamicStateFeatures,
        .dynamicRendering = VK_TRUE};

    VkPhysicalDeviceVulkan11Features features11{
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES,
        .pNext = &features13,
        .shaderDrawParameters = VK_TRUE};

    VkPhysicalDeviceFeatures deviceFeatures{};
    VkDeviceCreateInfo createInfo{
        .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .pNext = &features11,
        .queueCreateInfoCount = static_cast<uint32_t>(queueCreateInfos.size()),
        .pQueueCreateInfos = queueCreateInfos.data(),
        .pEnabledFeatures = &deviceFeatures};

    createInfo.enabledExtensionCount = static_cast<uint32_t>(CST::deviceExtensions.size());
    createInfo.ppEnabledExtensionNames = CST::deviceExtensions.data();

#ifdef _DEBUG
    std::vector<const char*> instanceLayers(m_enabledInstanceLayers.size());
    std::transform(
        m_enabledInstanceLayers.begin(),
        m_enabledInstanceLayers.end(),
        instanceLayers.begin(),
        std::mem_fn(&std::string::c_str));
    createInfo.enabledLayerCount = static_cast<uint32_t>(instanceLayers.size());
    createInfo.ppEnabledLayerNames = instanceLayers.data();
#else
    createInfo.enabledLayerCount = 0;
#endif

    VK_CHECK(vkCreateDevice(m_physicalDevice, &createInfo, nullptr, &m_device));
    volkLoadDevice(m_device);

    vkGetDeviceQueue(m_device, indices.graphicsFamily.value(), 0, &m_graphicsQueue);
    vkGetDeviceQueue(m_device, indices.presentFamily.value(), 0, &m_presentQueue);
}

void VkEngine::createSurface() { CHECK(SDL_Vulkan_CreateSurface(m_window, m_instance, nullptr, &m_surface)); }

void VkEngine::createSwapchain()
{
    SwapchainSupportDetails details{checkSwapchainSupport(m_physicalDevice)};
    VkSurfaceFormatKHR surfaceFormat{selectSwapchainSurfaceFormat(details.formats)};
    VkPresentModeKHR presentMode{selectSwapchainPresentMode(details.presentModes)};
    VkExtent2D extent{selectSwapExtent(details.capabilities)};

    uint32_t imageCount = chooseSwapMinImageCount(details.capabilities);

    VkSwapchainCreateInfoKHR createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    createInfo.surface = m_surface;
    // image details
    createInfo.minImageCount = imageCount;
    createInfo.imageFormat = surfaceFormat.format;
    createInfo.imageColorSpace = surfaceFormat.colorSpace;
    createInfo.imageExtent = extent;
    createInfo.imageArrayLayers = 1; // amount of layers each image has
    createInfo.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;

    QueueFamilyIndices indices{findQueueFamilies(m_physicalDevice)};
    // must survive longer so not in condition scope
    uint32_t queueFamilyIndices[]{indices.graphicsFamily.value(), indices.presentFamily.value()};

    if (indices.graphicsFamily != indices.presentFamily)
    {
        createInfo.imageSharingMode = VK_SHARING_MODE_CONCURRENT;
        createInfo.queueFamilyIndexCount = 2;
        createInfo.pQueueFamilyIndices = queueFamilyIndices;
    }
    else
    {
        createInfo.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
        createInfo.queueFamilyIndexCount = 0;
        createInfo.pQueueFamilyIndices = nullptr;
    }

    createInfo.preTransform = details.capabilities.currentTransform;
    createInfo.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    createInfo.presentMode = presentMode;
    createInfo.clipped = VK_TRUE;
    createInfo.oldSwapchain = VK_NULL_HANDLE;

    VK_CHECK(vkCreateSwapchainKHR(m_device, &createInfo, nullptr, &m_swapchain));

    fmt::println("Created swap chain: {} * {}", extent.width, extent.height);

    VK_CHECK(vkGetSwapchainImagesKHR(m_device, m_swapchain, &imageCount, nullptr));
    m_swapchainImages.resize(imageCount);
    std::vector<VkImage> tempSwapchainImages(imageCount);
    VK_CHECK(vkGetSwapchainImagesKHR(m_device, m_swapchain, &imageCount, tempSwapchainImages.data()));
    std::transform(
        tempSwapchainImages.begin(),
        tempSwapchainImages.end(),
        m_swapchainImages.begin(),
        [](VkImage image)
        { return SwapchainImage{.m_image = image, .m_view = VK_NULL_HANDLE, .m_semaphore = VK_NULL_HANDLE}; });

    m_swapchainImageFormat = surfaceFormat.format;
    m_swapchainExtent = extent;
}

void VkEngine::freeSwapchain()
{
    for (SwapchainImage& image : m_swapchainImages)
    {
        vkDestroyImageView(m_device, image.m_view, nullptr);
        vkDestroySemaphore(m_device, image.m_semaphore, nullptr);
    }
    vkDestroySwapchainKHR(m_device, m_swapchain, nullptr);
    // m_swapchain = VK_NULL_HANDLE;
    // m_swapchainImages.clear();
}

void VkEngine::createImageViews()
{
    bool viewsExist{false};
    for (const SwapchainImage& image : m_swapchainImages)
    {
        viewsExist = viewsExist | !(image.m_view == VK_NULL_HANDLE);
    }
    CHECK(!(viewsExist));

    VkImageViewCreateInfo imageCI{};
    imageCI.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    imageCI.image = VK_NULL_HANDLE;
    imageCI.viewType = VK_IMAGE_VIEW_TYPE_2D;
    imageCI.format = m_swapchainImageFormat;

    imageCI.components.r = VK_COMPONENT_SWIZZLE_IDENTITY;
    imageCI.components.g = VK_COMPONENT_SWIZZLE_IDENTITY;
    imageCI.components.b = VK_COMPONENT_SWIZZLE_IDENTITY;
    imageCI.components.a = VK_COMPONENT_SWIZZLE_IDENTITY;

    imageCI.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    imageCI.subresourceRange.baseMipLevel = 0;
    imageCI.subresourceRange.levelCount = 1;
    imageCI.subresourceRange.baseArrayLayer = 0;
    imageCI.subresourceRange.layerCount = 1;

    for (std::size_t i{0}; i < m_swapchainImages.size(); ++i)
    {
        imageCI.image = m_swapchainImages[i].m_image;

        VK_CHECK(vkCreateImageView(m_device, &imageCI, nullptr, &m_swapchainImages[i].m_view));
    }

#ifdef _DEBUG
    fmt::println("Created {} image views", m_swapchainImages.size());
#endif
}

void VkEngine::createGraphicsPipeline()
{
    fmt::println("Creating graphics pipeline...");
    VkShaderModule shaderModule;
    if (!VkUtil::loadShaderModule("data/shaders/shader.slang.spv", m_device, &shaderModule))
    {
        CHECK(!(false));
    }

    VkPipelineShaderStageCreateInfo vertShaderStageInfo{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
        .stage = VK_SHADER_STAGE_VERTEX_BIT,
        .module = shaderModule,
        .pName = "vertMain"};
    VkPipelineShaderStageCreateInfo fragShaderStageInfo{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
        .stage = VK_SHADER_STAGE_FRAGMENT_BIT,
        .module = shaderModule,
        .pName = "fragMain"};

    VkPipelineShaderStageCreateInfo shaderStages[] = {vertShaderStageInfo, fragShaderStageInfo};

    std::vector<VkDynamicState> dynamicStates{
        VkDynamicState::VK_DYNAMIC_STATE_VIEWPORT, VkDynamicState::VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamicState{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
        .dynamicStateCount = static_cast<uint32_t>(dynamicStates.size()),
        .pDynamicStates = dynamicStates.data()};
    VkPipelineVertexInputStateCreateInfo vertexInputInfo{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
    };
    VkPipelineInputAssemblyStateCreateInfo inputAssemblyInfo{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
        .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};

    VkPipelineViewportStateCreateInfo viewportState{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, .viewportCount = 1, .scissorCount = 1};

    VkPipelineRasterizationStateCreateInfo rasterizer{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
        .depthClampEnable = VK_FALSE,
        .rasterizerDiscardEnable = VK_FALSE,
        .polygonMode = VK_POLYGON_MODE_FILL,
        .cullMode = VK_CULL_MODE_BACK_BIT,
        .frontFace = VK_FRONT_FACE_CLOCKWISE,
        .depthBiasEnable = VK_FALSE,
        .lineWidth = 1.0f};

    // disable multisampling for now
    VkPipelineMultisampleStateCreateInfo multisampling{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
        .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT,
        .sampleShadingEnable = VK_FALSE};

    VkPipelineColorBlendAttachmentState colorBlendAttachment{
        .blendEnable = VK_FALSE,
        .colorWriteMask =
            VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT};

    VkPipelineColorBlendStateCreateInfo colorBlending{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
        .logicOpEnable = VK_FALSE,
        .logicOp = VK_LOGIC_OP_COPY,
        .attachmentCount = 1,
        .pAttachments = &colorBlendAttachment};

    VkPipelineLayoutCreateInfo pipelineLayoutInfo{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 0, .pushConstantRangeCount = 0};
    VK_CHECK(vkCreatePipelineLayout(m_device, &pipelineLayoutInfo, nullptr, &m_pipelineLayout));

    VkPipelineRenderingCreateInfo pipelineRenderingCreateInfo{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO,
        .pNext = nullptr,
        .colorAttachmentCount = 1,
        .pColorAttachmentFormats = &m_swapchainImageFormat};

    VkGraphicsPipelineCreateInfo pipelineCreateInfo{
        .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
        .pNext = &pipelineRenderingCreateInfo,
        .stageCount = 2,
        .pStages = shaderStages,
        .pVertexInputState = &vertexInputInfo,
        .pInputAssemblyState = &inputAssemblyInfo,
        .pViewportState = &viewportState,
        .pRasterizationState = &rasterizer,
        .pMultisampleState = &multisampling,
        .pColorBlendState = &colorBlending,
        .pDynamicState = &dynamicState,
        .layout = m_pipelineLayout,
        .renderPass = nullptr};

    VK_CHECK(vkCreateGraphicsPipelines(m_device, nullptr, 1, &pipelineCreateInfo, nullptr, &m_graphicsPipeline));
    vkDestroyShaderModule(m_device, shaderModule, nullptr);
}

void VkEngine::createCommandPool()
{
    VkCommandPoolCreateInfo poolInfo{
        .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
        .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,
        .queueFamilyIndex = m_queueFamilyIndices.graphicsFamily.value()};
    VK_CHECK(vkCreateCommandPool(m_device, &poolInfo, nullptr, &m_commandPool));

#ifdef _DEBUG
    fmt::println("Created command pool!");
#endif
}

void VkEngine::createCommandBuffer()
{
    VkCommandBufferAllocateInfo allocInfo{
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .pNext = nullptr,
        .commandPool = m_commandPool,
        .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
        .commandBufferCount = 1};
    VK_CHECK(vkAllocateCommandBuffers(m_device, &allocInfo, &m_commandBuffer));

#ifdef _DEBUG
    fmt::println("Created command buffer!");
#endif
}

void VkEngine::createSyncObjects()
{
    VkSemaphoreCreateInfo semaphoreCI{.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    VK_CHECK(vkCreateSemaphore(m_device, &semaphoreCI, nullptr, &m_presentCompleteSemaphore));
    VK_CHECK(vkCreateSemaphore(m_device, &semaphoreCI, nullptr, &m_renderFinishedSemaphore));

    VkFenceCreateInfo fenceCI{.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, .flags = VK_FENCE_CREATE_SIGNALED_BIT};
    VK_CHECK(vkCreateFence(m_device, &fenceCI, nullptr, &m_drawFence));

#ifdef _DEBUG
    fmt::println("Created sync structures!");
#endif
}

void VkEngine::semaphoreSubmitInfo(VkSemaphoreSubmitInfo* info, VkPipelineStageFlags2 stageMask, VkSemaphore semaphore)
{
    info->sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
    info->pNext = nullptr;
    info->semaphore = semaphore;
    info->stageMask = stageMask;
    info->deviceIndex = 0;
    info->value = 1;
}

void VkEngine::commandBufferSubmitInfo(VkCommandBufferSubmitInfo* info, VkCommandBuffer cmd)
{
    info->sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO;
    info->pNext = nullptr;
    info->commandBuffer = cmd;
    info->deviceMask = 0;
}

void VkEngine::submitInfo(
    VkSubmitInfo2* info,
    VkCommandBufferSubmitInfo* cmd,
    VkSemaphoreSubmitInfo* signalSemaphoreInfo,
    VkSemaphoreSubmitInfo* waitSemaphoreInfo)
{
    info->sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2;
    info->pNext = nullptr;

    info->waitSemaphoreInfoCount = waitSemaphoreInfo == nullptr ? 0 : 1;
    info->pWaitSemaphoreInfos = waitSemaphoreInfo;

    info->signalSemaphoreInfoCount = signalSemaphoreInfo == nullptr ? 0 : 1;
    info->pSignalSemaphoreInfos = signalSemaphoreInfo;

    info->commandBufferInfoCount = 1;
    info->pCommandBufferInfos = cmd;
}

void VkEngine::commandBufferBeginInfo(VkCommandBufferBeginInfo* cmdBufferCI, VkCommandBufferUsageFlags flags)
{
    cmdBufferCI->sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    cmdBufferCI->pNext = nullptr;

    cmdBufferCI->pInheritanceInfo = nullptr;
    cmdBufferCI->flags = flags;
}

void VkEngine::recordCommandBuffer(uint32_t imageIndex)
{
    VK_CHECK(vkResetCommandBuffer(m_commandBuffer, 0));
    VkCommandBufferBeginInfo cmdBeginInfo{};
    commandBufferBeginInfo(&cmdBeginInfo, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT);
    VK_CHECK(vkBeginCommandBuffer(m_commandBuffer, &cmdBeginInfo));
    VkUtil::transitionImageLayout(
        m_commandBuffer,
        m_swapchainImages[imageIndex].m_image,
        VK_IMAGE_LAYOUT_UNDEFINED,
        VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        {},
        VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
        VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
        VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT);

    VkClearColorValue clearColor{{0.0f, 0.0f, 0.0f, 1.0f}};
    VkRenderingAttachmentInfo attachmentInfo{
        .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
        .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
        .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        .clearValue = clearColor};

    VkRenderingInfo renderingInfo{
        .sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
        .renderArea = {.offset = {0, 0}, .extent = m_swapchainExtent},
        .colorAttachmentCount = 1,
        .pColorAttachments = &attachmentInfo};

    vkCmdBeginRendering(m_commandBuffer, &renderingInfo);

    vkCmdBindPipeline(m_commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, m_graphicsPipeline);

    VkViewport viewPort{
        0.0f,
        0.0f,
        static_cast<float>(m_swapchainExtent.width),
        static_cast<float>(m_swapchainExtent.height),
        0.0f,
        1.0f};
    vkCmdSetViewport(m_commandBuffer, 0, 1, &viewPort);
    VkRect2D scissor{.offset = {0, 0}, .extent = m_swapchainExtent};
    vkCmdSetScissor(m_commandBuffer, 0, 1, &scissor);

    vkCmdDraw(m_commandBuffer, 3, 1, 0, 0);

    vkCmdEndRendering(m_commandBuffer);

    VkUtil::transitionImageLayout(
        m_commandBuffer,
        m_swapchainImages[imageIndex].m_image,
        VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
        VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
        {},
        VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
        VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT);

    VK_CHECK(vkEndCommandBuffer(m_commandBuffer));
}

[[nodiscard]] uint32_t VkEngine::chooseSwapMinImageCount(const VkSurfaceCapabilitiesKHR& capabilities) const
{
    uint32_t imageCount{std::max(capabilities.minImageCount, 3u)};
    if (capabilities.maxImageCount > 0 && imageCount > capabilities.maxImageCount)
    {
        imageCount = capabilities.maxImageCount;
    }
    return imageCount;
}

[[nodiscard]] SwapchainSupportDetails VkEngine::checkSwapchainSupport(VkPhysicalDevice device) const
{
    SwapchainSupportDetails details{};
    VK_CHECK(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(device, m_surface, &details.capabilities));

    uint32_t formatCount;
    VK_CHECK(vkGetPhysicalDeviceSurfaceFormatsKHR(device, m_surface, &formatCount, nullptr));

    if (formatCount != 0)
    {
        details.formats.resize(formatCount);
        VK_CHECK(vkGetPhysicalDeviceSurfaceFormatsKHR(device, m_surface, &formatCount, details.formats.data()));
    }

    uint32_t presentModeCount;
    VK_CHECK(vkGetPhysicalDeviceSurfacePresentModesKHR(device, m_surface, &presentModeCount, nullptr));

    if (presentModeCount != 0)
    {
        details.presentModes.resize(presentModeCount);
        vkGetPhysicalDeviceSurfacePresentModesKHR(device, m_surface, &presentModeCount, details.presentModes.data());
    }

    return details;
}

[[nodiscard]] VkSurfaceFormatKHR
VkEngine::selectSwapchainSurfaceFormat(const std::vector<VkSurfaceFormatKHR>& formats) const
{
    for (const VkSurfaceFormatKHR& format : formats)
    {
        if (format.format == VK_FORMAT_R8G8B8A8_SRGB && format.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
        {
            return format;
        }
    }

    return formats[0];
}

[[nodiscard]] VkPresentModeKHR
VkEngine::selectSwapchainPresentMode(const std::vector<VkPresentModeKHR>& presentModes) const
{
    for (const auto& pm : presentModes)
    {
        if (pm == VK_PRESENT_MODE_MAILBOX_KHR)
        {
            return pm;
        }
    }
    return VK_PRESENT_MODE_FIFO_KHR;
}

[[nodiscard]] VkExtent2D VkEngine::selectSwapExtent(const VkSurfaceCapabilitiesKHR& capabilities) const
{
    if (capabilities.currentExtent.width != std::numeric_limits<uint32_t>::max())
    {
        return capabilities.currentExtent;
    }
    int width, height;
    SDL_GetWindowSize(m_window, &width, &height);

    VkExtent2D extent{static_cast<uint32_t>(width), static_cast<uint32_t>(height)};

    extent.width = std::clamp(extent.width, capabilities.minImageExtent.width, capabilities.maxImageExtent.width);
    extent.height = std::clamp(extent.height, capabilities.minImageExtent.height, capabilities.maxImageExtent.height);

    return extent;
}

VKAPI_ATTR VkBool32 VKAPI_CALL VkEngine::debugCallback(
    VkDebugUtilsMessageSeverityFlagBitsEXT messageSeverity,
    VkDebugUtilsMessageTypeFlagsEXT messageType,
    const VkDebugUtilsMessengerCallbackDataEXT* pCallbackData,
    void* pUserData)
{
    std::string colorCode{BEGIN_LOG};
    if (messageSeverity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT)
    {
        colorCode = BEGIN_ERROR;
    }
    else if (messageSeverity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT)
    {
        colorCode = BEGIN_WARNING;
    }

    fmt::println(stderr, "{}Validation layer: {}{}", colorCode, pCallbackData->pMessage, END_LOG);
    return VK_FALSE;
}

void VkEngine::setupDebugMessenger(VkDebugUtilsMessengerCreateInfoEXT& createInfo)
{
    createInfo.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
    createInfo.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_VERBOSE_BIT_EXT |
        VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
    createInfo.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
        VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
    createInfo.pfnUserCallback = debugCallback;
    createInfo.pUserData = nullptr;
}
