#pragma once
#include "device.h"
#include "scene.h"
namespace vrs {
struct Pipeline {
    VkPipelineLayout layout{};
    VkPipeline handle{};
    void Make(Device &d);
};
} // namespace vrs
