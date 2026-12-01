#pragma once

#include "graphics_internal.hpp"

#include <vector>

namespace graphics
{
    class ShadowMap
    {
    public:
        static constexpr std::uint32_t resolution = 4096;
        static constexpr std::uint32_t spotlight_resolution = 1024;

        ShadowMap() = default;
        ~ShadowMap();
        ShadowMap(const ShadowMap&) = delete;
        ShadowMap& operator=(const ShadowMap&) = delete;

        static VkFormat selectFormat(VkPhysicalDevice device);
        void create(VkFormat format, std::uint32_t size, bool layered = false);
        bool resizeLayers(std::uint32_t layers);
        void destroy() noexcept;
        [[nodiscard]] VkSampler sampler() const noexcept { return sampler_; }
        [[nodiscard]] VkDescriptorImageInfo descriptor() const noexcept;
        [[nodiscard]] std::uint32_t size() const noexcept { return size_; }
        [[nodiscard]] std::uint32_t maxLayers() const noexcept { return max_layers_; }
        void beginFrame(VkCommandBuffer command);
        void beginLayer(VkCommandBuffer command, std::uint32_t layer) const;
        void endFrame(VkCommandBuffer command);
        void initializeForSampling(VkCommandBuffer command);

    private:
        void createImage(std::uint32_t layers);
        void transition(VkCommandBuffer command,
                        VkImageLayout old_layout, VkImageLayout new_layout,
                        VkPipelineStageFlags source_stage, VkPipelineStageFlags destination_stage,
                        VkAccessFlags source_access, VkAccessFlags destination_access) const;

        VkDevice device_ = VK_NULL_HANDLE;
        VmaAllocator allocator_ = nullptr;
        VkFormat format_ = VK_FORMAT_UNDEFINED;
        std::uint32_t size_ = 0;
        std::uint32_t max_layers_ = 0;
        bool layered_ = false;
        VkImage image_ = VK_NULL_HANDLE;
        VmaAllocation allocation_ = nullptr;
        VkImageView view_ = VK_NULL_HANDLE;
        std::vector<VkImageView> layer_views_;
        VkSampler sampler_ = VK_NULL_HANDLE;
        bool initialized_ = false;
    };
} // namespace graphics
