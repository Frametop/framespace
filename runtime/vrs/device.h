// Short-lived offscreen test device. Resources live for the whole replay.
#pragma once
#include <vulkan/vulkan_core.h>
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

namespace vrs {
inline void Check(VkResult r, const char *call) {
    if (r != VK_SUCCESS) throw std::runtime_error(std::string(call) + " returned " + std::to_string(r));
}
#define VK_CHECK(call) Check((call), #call)

constexpr auto rgba = VK_FORMAT_R8G8B8A8_UNORM;
constexpr auto depth = VK_FORMAT_D16_UNORM;
constexpr auto samples = VK_SAMPLE_COUNT_2_BIT;
constexpr auto dma = VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT;
constexpr auto rateLayout = VK_IMAGE_LAYOUT_FRAGMENT_SHADING_RATE_ATTACHMENT_OPTIMAL_KHR;
struct Image {
    VkImage image{};
    VkImageView view{};
    VkImageAspectFlags aspect{};
};
struct Buffer {
    VkBuffer buffer{};
    void *data{};
};
struct Device {
    VkInstance instance{};
    VkPhysicalDevice gpu{};
    VkDevice device{};
    VkQueue queue{};
    VkCommandBuffer cmd{};
    VkQueryPool queries{};
    VkFence done{};
    double period = 0;
    std::vector<std::function<void()>> cleanup;
    std::vector<VkDeviceMemory> allocations;
    void Open();
    ~Device();
    VkDeviceMemory Allocate(VkMemoryRequirements req, VkMemoryPropertyFlags flags, VkImage output = {});
    Buffer Host(VkDeviceSize bytes, VkBufferUsageFlags usage);
    Image Make(VkExtent2D size, VkFormat format, VkSampleCountFlagBits aa, VkImageUsageFlags usage, bool share = false);
    void Begin();
    double End();
};
} // namespace vrs
