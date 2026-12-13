#include "device.h"
#include <cstdio>
#include <unistd.h>

namespace vrs {
void Device::Open() {
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.apiVersion = VK_API_VERSION_1_3;
    VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ci.pApplicationInfo = &app;
    VK_CHECK(vkCreateInstance(&ci, nullptr, &instance));
    uint32_t count = 0;
    VK_CHECK(vkEnumeratePhysicalDevices(instance, &count, nullptr));
    if (!count) throw std::runtime_error("No Vulkan device");
    std::vector<VkPhysicalDevice> devices(count);
    VK_CHECK(vkEnumeratePhysicalDevices(instance, &count, devices.data()));
    gpu = devices.front();
    VkPhysicalDeviceFragmentShadingRatePropertiesKHR props{
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADING_RATE_PROPERTIES_KHR};
    VkPhysicalDeviceProperties2 info{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &props};
    vkGetPhysicalDeviceProperties2(gpu, &info);
    std::printf("lab: %s\n", info.properties.deviceName);
    period = info.properties.limits.timestampPeriod / 1e6;
    const auto lo = props.minFragmentShadingRateAttachmentTexelSize, hi = props.maxFragmentShadingRateAttachmentTexelSize;
    if (lo.width > 8 || lo.height > 8 || hi.width < 8 || hi.height < 8) throw std::runtime_error("No 8x8 rate map");
    auto rates = reinterpret_cast<PFN_vkGetPhysicalDeviceFragmentShadingRatesKHR>(
        vkGetInstanceProcAddr(instance, "vkGetPhysicalDeviceFragmentShadingRatesKHR"));
    if (!rates) throw std::runtime_error("No shading rate query");
    VK_CHECK(rates(gpu, &count, nullptr));
    std::vector<VkPhysicalDeviceFragmentShadingRateKHR> sizes(count,
                                                              {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADING_RATE_KHR});
    VK_CHECK(rates(gpu, &count, sizes.data()));
    for (unsigned n : {1u, 2u}) {
        bool found = false;
        for (auto r : sizes)
            if (r.fragmentSize.width == n && r.fragmentSize.height == n && (r.sampleCounts & samples)) found = true;
        if (!found) throw std::runtime_error("Required rates unavailable with 2x MSAA");
    }
    vkGetPhysicalDeviceQueueFamilyProperties(gpu, &count, nullptr);
    std::vector<VkQueueFamilyProperties> queues(count);
    vkGetPhysicalDeviceQueueFamilyProperties(gpu, &count, queues.data());
    uint32_t family = 0;
    while (family < count && (!(queues[family].queueFlags & VK_QUEUE_GRAPHICS_BIT) || !queues[family].timestampValidBits))
        ++family;
    if (family == count) throw std::runtime_error("No timed graphics queue");
    const float priority = 0.5f;
    VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qi.queueFamilyIndex = family;
    qi.queueCount = 1;
    qi.pQueuePriorities = &priority;
    VkPhysicalDeviceDynamicRenderingFeatures dynamic{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES};
    dynamic.dynamicRendering = VK_TRUE;
    VkPhysicalDeviceFragmentShadingRateFeaturesKHR features{
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADING_RATE_FEATURES_KHR, &dynamic};
    features.attachmentFragmentShadingRate = VK_TRUE;
    const char *extensions[] = {"VK_KHR_fragment_shading_rate", "VK_KHR_external_memory_fd", "VK_EXT_external_memory_dma_buf",
                                "VK_EXT_image_drm_format_modifier"};
    VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &features};
    di.queueCreateInfoCount = 1;
    di.pQueueCreateInfos = &qi;
    di.enabledExtensionCount = std::size(extensions);
    di.ppEnabledExtensionNames = extensions;
    VK_CHECK(vkCreateDevice(gpu, &di, nullptr, &device));
    vkGetDeviceQueue(device, family, 0, &queue);
    VkCommandPool pool;
    VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pi.queueFamilyIndex = family;
    pi.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    VK_CHECK(vkCreateCommandPool(device, &pi, nullptr, &pool));
    cleanup.emplace_back([=] { vkDestroyCommandPool(device, pool, nullptr); });
    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ai.commandPool = pool;
    ai.commandBufferCount = 1;
    VK_CHECK(vkAllocateCommandBuffers(device, &ai, &cmd));
    VkQueryPoolCreateInfo ts{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
    ts.queryType = VK_QUERY_TYPE_TIMESTAMP;
    ts.queryCount = 2;
    VK_CHECK(vkCreateQueryPool(device, &ts, nullptr, &queries));
    VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    VK_CHECK(vkCreateFence(device, &fi, nullptr, &done));
}

Device::~Device() {
    if (device) {
        vkDeviceWaitIdle(device);
        for (auto i = cleanup.rbegin(); i != cleanup.rend(); ++i)
            (*i)();
        for (auto m : allocations)
            vkFreeMemory(device, m, nullptr);
        vkDestroyQueryPool(device, queries, nullptr);
        vkDestroyFence(device, done, nullptr);
        vkDestroyDevice(device, nullptr);
    }
    if (instance) vkDestroyInstance(instance, nullptr);
}

VkDeviceMemory Device::Allocate(VkMemoryRequirements req, VkMemoryPropertyFlags flags, VkImage output) {
    VkPhysicalDeviceMemoryProperties props;
    vkGetPhysicalDeviceMemoryProperties(gpu, &props);
    uint32_t i = 0;
    while (i < props.memoryTypeCount &&
           (!(req.memoryTypeBits & (1u << i)) || (props.memoryTypes[i].propertyFlags & flags) != flags))
        ++i;
    if (i >= props.memoryTypeCount) throw std::runtime_error("No compatible memory");
    VkMemoryDedicatedAllocateInfo dedicated{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO};
    dedicated.image = output;
    VkExportMemoryAllocateInfo share{VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO, &dedicated, dma};
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, output ? &share : nullptr, req.size, i};
    VkDeviceMemory m;
    VK_CHECK(vkAllocateMemory(device, &ai, nullptr, &m));
    allocations.push_back(m);
    return m;
}

Buffer Device::Host(VkDeviceSize bytes, VkBufferUsageFlags usage) {
    Buffer b;
    VkBufferCreateInfo ci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    ci.size = bytes;
    ci.usage = usage;
    VK_CHECK(vkCreateBuffer(device, &ci, nullptr, &b.buffer));
    cleanup.emplace_back([=] { vkDestroyBuffer(device, b.buffer, nullptr); });
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(device, b.buffer, &req);
    auto memory = Allocate(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    VK_CHECK(vkBindBufferMemory(device, b.buffer, memory, 0));
    VK_CHECK(vkMapMemory(device, memory, 0, bytes, 0, &b.data));
    return b;
}

Image Device::Make(VkExtent2D size, VkFormat format, VkSampleCountFlagBits aa, VkImageUsageFlags usage, bool share) {
    Image out{};
    const uint64_t linear = 0;
    VkImageDrmFormatModifierListCreateInfoEXT modifiers{VK_STRUCTURE_TYPE_IMAGE_DRM_FORMAT_MODIFIER_LIST_CREATE_INFO_EXT,
                                                        nullptr, 1, &linear};
    VkExternalMemoryImageCreateInfo external{VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO, &modifiers, dma};
    VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, share ? &external : nullptr};
    ci.imageType = VK_IMAGE_TYPE_2D;
    ci.format = format;
    ci.extent = {size.width, size.height, 1};
    ci.mipLevels = ci.arrayLayers = 1;
    ci.samples = aa;
    ci.usage = usage;
    if (share) ci.tiling = VK_IMAGE_TILING_DRM_FORMAT_MODIFIER_EXT;
    VK_CHECK(vkCreateImage(device, &ci, nullptr, &out.image));
    cleanup.emplace_back([=] { vkDestroyImage(device, out.image, nullptr); });
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(device, out.image, &req);
    auto memory = Allocate(req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, share ? out.image : VK_NULL_HANDLE);
    VK_CHECK(vkBindImageMemory(device, out.image, memory, 0));
    if (share) {
        auto get = reinterpret_cast<PFN_vkGetMemoryFdKHR>(vkGetDeviceProcAddr(device, "vkGetMemoryFdKHR"));
        if (!get) throw std::runtime_error("No DMA-BUF export");
        VkMemoryGetFdInfoKHR fdInfo{VK_STRUCTURE_TYPE_MEMORY_GET_FD_INFO_KHR, nullptr, memory, dma};
        int fd = -1;
        VK_CHECK(get(device, &fdInfo, &fd));
        if (fd < 0) throw std::runtime_error("Bad DMA-BUF");
        close(fd);
        std::puts("lab: linear DMA-BUF export passed");
    }
    VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image = out.image;
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vi.format = format;
    out.aspect = format == depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
    vi.subresourceRange = {out.aspect, 0, 1, 0, 1};
    VK_CHECK(vkCreateImageView(device, &vi, nullptr, &out.view));
    cleanup.emplace_back([=] { vkDestroyImageView(device, out.view, nullptr); });
    return out;
}
void Device::Begin() {
    VK_CHECK(vkResetCommandBuffer(cmd, 0));
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    VK_CHECK(vkBeginCommandBuffer(cmd, &begin));
    vkCmdResetQueryPool(cmd, queries, 0, 2);
    vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, queries, 0);
}
double Device::End() {
    vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, queries, 1);
    VK_CHECK(vkEndCommandBuffer(cmd));
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cmd;
    VK_CHECK(vkResetFences(device, 1, &done));
    VK_CHECK(vkQueueSubmit(queue, 1, &si, done));
    VK_CHECK(vkWaitForFences(device, 1, &done, VK_TRUE, 2000000000));
    uint64_t ticks[2]{};
    VK_CHECK(vkGetQueryPoolResults(device, queries, 0, 2, sizeof ticks, ticks, 8,
                                   VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT));
    return (ticks[1] - ticks[0]) * period;
}
} // namespace vrs
