// One dynamic-rendering pass, two viewports, one non-layered rate map.
// The calibration card and readback are outside the timed runs.
#include "pipeline.h"
#include <cstdio>
#include <cstring>

namespace vrs {
namespace {
struct Replay {
    Device d;
    Pipeline pipeline;
    const Scene &scene;
    VkExtent2D size, grid;
    Buffer vertices, indices, upload, read;
    Image color, z, output, rates;

    explicit Replay(const Scene &s) : scene(s), size{2u * s.width, unsigned(s.height)}, grid{2u * s.map.w, unsigned(s.map.h)} {
        d.Open();
        pipeline.Make(d);
        auto copy = [&](const auto &v, VkBufferUsageFlags flags) {
            const auto bytes = v.size() * sizeof(v[0]);
            auto b = d.Host(bytes, flags);
            std::memcpy(b.data, v.data(), bytes);
            return b;
        };
        vertices = copy(s.vertices, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
        indices = copy(s.indices, VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
        upload = d.Host(s.map.bytes.size(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
        read = d.Host(size.width * size.height * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
        rates = d.Make(grid, VK_FORMAT_R8_UINT, VK_SAMPLE_COUNT_1_BIT,
                       VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_FRAGMENT_SHADING_RATE_ATTACHMENT_BIT_KHR);
        color = d.Make(size, rgba, samples, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT);
        z = d.Make(size, depth, samples, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT);
        output = d.Make(size, rgba, VK_SAMPLE_COUNT_1_BIT,
                        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, true);
    }

    void Transition(Image image, VkImageLayout before, VkImageLayout after, VkPipelineStageFlags dst, VkAccessFlags access) {
        VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        b.oldLayout = before;
        b.newLayout = after;
        b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.image = image.image;
        b.subresourceRange = {image.aspect, 0, 1, 0, 1};
        b.srcAccessMask = before == VK_IMAGE_LAYOUT_UNDEFINED ? 0 : VK_ACCESS_MEMORY_WRITE_BIT;
        b.dstAccessMask = access;
        vkCmdPipelineBarrier(d.cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, dst, 0, 0, nullptr, 0, nullptr, 1, &b);
    }
    void Draw(int eye, const Item &item, uint32_t first, uint32_t count) {
        const VkViewport viewport{float(eye * scene.width), 0, float(scene.width), float(scene.height), 0, 1};
        const VkRect2D scissor{{eye * scene.width, 0}, {unsigned(scene.width), unsigned(scene.height)}};
        vkCmdSetViewport(d.cmd, 0, 1, &viewport);
        vkCmdSetScissor(d.cmd, 0, 1, &scissor);
        vkCmdSetDepthWriteEnable(d.cmd, item.color[3] >= 1 || item.color[3] < 0);
        vkCmdPushConstants(d.cmd, pipeline.layout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof item, &item);
        vkCmdDrawIndexed(d.cmd, count, 1, first, 0, 0);
    }
    double Frame(const Map &map, bool card, bool inspect) {
        std::memcpy(upload.data, map.bytes.data(), map.bytes.size());
        d.Begin();
        const auto cmd = d.cmd;
        Transition(rates, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT,
                   VK_ACCESS_TRANSFER_WRITE_BIT);
        VkBufferImageCopy copy{};
        copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.imageExtent = {grid.width, grid.height, 1};
        vkCmdCopyBufferToImage(cmd, upload.buffer, rates.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
        Transition(rates, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, rateLayout,
                   VK_PIPELINE_STAGE_FRAGMENT_SHADING_RATE_ATTACHMENT_BIT_KHR,
                   VK_ACCESS_FRAGMENT_SHADING_RATE_ATTACHMENT_READ_BIT_KHR);
        for (auto image : {color, output})
            Transition(image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                       VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                       VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);
        Transition(z, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                   VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
                   VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT);
        VkRenderingAttachmentInfo c{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        c.imageView = color.view;
        c.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        c.resolveMode = VK_RESOLVE_MODE_AVERAGE_BIT;
        c.resolveImageView = output.view;
        c.resolveImageLayout = c.imageLayout;
        c.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        c.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        VkRenderingAttachmentInfo dep{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        dep.imageView = z.view;
        dep.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        dep.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        dep.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        dep.clearValue.depthStencil.depth = 1;
        VkRenderingFragmentShadingRateAttachmentInfoKHR attachment{
            VK_STRUCTURE_TYPE_RENDERING_FRAGMENT_SHADING_RATE_ATTACHMENT_INFO_KHR, nullptr, rates.view, rateLayout, {8, 8}};
        VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO, &attachment};
        ri.renderArea.extent = size;
        ri.layerCount = 1;
        ri.colorAttachmentCount = 1;
        ri.pColorAttachments = &c;
        ri.pDepthAttachment = &dep;
        vkCmdBeginRendering(cmd, &ri);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline.handle);
        VkDeviceSize offset = 0;
        vkCmdBindVertexBuffers(cmd, 0, 1, &vertices.buffer, &offset);
        vkCmdBindIndexBuffer(cmd, indices.buffer, 0, VK_INDEX_TYPE_UINT32);
        if (card) {
            for (int e : {0, 1})
                Draw(e, Item{{}, {0, float(e), 0, -1}}, 0, 6);
            // Left eye: opaque foreground blocks a later translucent quad.
            // Right eye: translucent red over a transparent clear.
            Item front{{}, {0, 1, -1, 1}}, back{{}, {.5f, 0, -1, .5f}};
            front.matrix.m[14] = -.75f;
            back.matrix.m[14] = -.5f;
            front.matrix.m[0] = back.matrix.m[0] = .5f;
            front.matrix.m[5] = back.matrix.m[5] = .1f;
            front.matrix.m[13] = back.matrix.m[13] = -.75f;
            Draw(0, front, 0, 6);
            Draw(0, back, 0, 6);
            // The right eye card is opaque. Leave this band clear for alpha.
            VkClearAttachment clear{VK_IMAGE_ASPECT_COLOR_BIT, 0, {}};
            VkClearRect rect{{{scene.width, 0}, {unsigned(scene.width), unsigned(scene.height / 4)}}, 0, 1};
            vkCmdClearAttachments(cmd, 1, &clear, 1, &rect);
            Draw(1, back, 0, 6);
        } else
            for (const auto &p : scene.parts)
                Draw(p.eye, p.item, p.first, p.count);
        vkCmdEndRendering(cmd);
        if (inspect) {
            Transition(output, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                       VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT);
            copy.imageExtent = {size.width, size.height, 1};
            vkCmdCopyImageToBuffer(cmd, output.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, read.buffer, 1, &copy);
        }
        return d.End();
    }

    void Calibrate() {
        const int w = scene.width, h = scene.height;
        if (w < 1280 || h < 768) throw std::runtime_error("Calibration needs a wide view");
        for (int flip : {0, 1, 0}) {
            Map m(w, h);
            for (int e : {0, 1})
                m.Protect(e, ((e ^ flip) ? 3 : 1) * w / 4 - 256, h / 2 - 256, 512, 512);
            Frame(m, true, true);
            const auto *pixels = static_cast<uint8_t *>(read.data);
            const auto *left = pixels + 4 * ((h / 8) * 2 * w + w / 2), *right = left + 4 * w;
            if (left[0] || left[1] != 255 || left[3] != 255 || right[1] || std::abs(right[0] - 128) > 1 ||
                std::abs(right[3] - 128) > 1 || right[2 * w - 1])
                throw std::runtime_error("Depth, clear or premultiplied alpha failed");
            for (int e : {0, 1}) {
                auto pixel = [&](int x) { return pixels + 4 * ((h / 2) * 2 * w + e * w + x); };
                for (int x : {0, w - 1})
                    if (pixel(x)[1] != 255 * e || pixel(x)[3] != 255) throw std::runtime_error("Stereo bleed");
                for (int side : {0, 1}) {
                    const int mid = (side ? 3 : 1) * w / 4;
                    int edges = 0;
                    for (int x = mid - 64; x < mid + 64; ++x)
                        edges += std::abs(pixel(x)[0] - pixel(x + 1)[0]) > 245;
                    if (side == (e ^ flip) ? edges != 128 : edges > 64)
                        throw std::runtime_error("Rate map failed stripe check, edge count " + std::to_string(edges));
                }
            }
        }
        std::puts("lab: moving 1x1 cores, 2x2 periphery, depth, alpha, seam and reuse passed");
    }
    void Test() {
        Calibrate();
        Map uniform(scene.width, scene.height);
        std::fill(uniform.bytes.begin(), uniform.bytes.end(), 0);
        Map focus = scene.map;
        for (int e : {0, 1})
            focus.Protect(e, scene.width / 2 - 256 + (e ? 32 : -32), scene.height / 2 - 256, 512, 512);
        Frame(uniform, false, true);
        auto *pixels = static_cast<uint8_t *>(read.data);
        std::vector<uint8_t> reference(pixels, pixels + size.width * size.height * 4);
        Frame(focus, false, true);
        unsigned covered = 0, mismatch = 0, visible[2]{};
        for (unsigned y = 0; y < size.height; ++y)
            for (unsigned x = 0; x < size.width; ++x) {
                const auto i = 4 * (y * size.width + x);
                visible[x >= size.width / 2] += pixels[i + 3] > 0;
                if (focus.bytes[(y / 8) * grid.width + x / 8] || !reference[i + 3]) continue;
                ++covered;
                for (int k = 0; k < 4; ++k)
                    if (std::abs(pixels[i + k] - reference[i + k]) > 2) {
                        ++mismatch;
                        break;
                    }
            }
        std::printf("lab: visible pixels %u/%u, protected %u, differing by >2 levels %u\n", visible[0], visible[1], covered,
                    mismatch);
        if (!visible[0] || !visible[1] || !covered || mismatch > covered / 1000)
            throw std::runtime_error("Protected content mismatch");
        std::vector<double> times[2];
        for (int i = 0; i < 240; ++i) {
            const int arm = (i ^ (i >> 1)) & 1;
            const double ms = Frame(arm ? focus : uniform, false, false);
            if (!(ms > 0 && ms < 1000)) throw std::runtime_error("Invalid GPU timestamp");
            if (i >= 40) times[arm].push_back(ms);
        }
        for (int arm : {0, 1}) {
            auto &t = times[arm];
            std::sort(t.begin(), t.end());
            std::printf("lab: Vulkan %s GPU p50/95/99 %.3f/%.3f/%.3f ms (%zu)\n", arm ? "foveated" : "uniform", t[49], t[94],
                        t[98], t.size());
        }
    }
};
} // namespace
bool Run(const std::vector<world::Draw> &draws, const meshgpu::Eye *eyes) {
    try {
        Scene s(draws, eyes);
        Replay(s).Test();
        return true;
    } catch (const std::exception &e) {
        std::fprintf(stderr, "lab: %s\n", e.what());
        return false;
    }
}
} // namespace vrs
