#include "shadow_map.hpp"

#include "graphics.hpp"

#include <algorithm>
#include <initializer_list>
#include <stdexcept>
#include <utility>

namespace graphics
{
    namespace
    {
        constexpr VkImageUsageFlags usage =
            VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        constexpr VkImageSubresourceRange depth_range{VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
        constexpr VkPipelineStageFlags depth_stages =
            VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
        constexpr VkImageLayout attachment_layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        constexpr VkImageLayout sampling_layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    } // namespace

    VkFormat ShadowMap::selectFormat(VkPhysicalDevice device)
    {
        constexpr VkFormatFeatureFlags2 required = VK_FORMAT_FEATURE_2_DEPTH_STENCIL_ATTACHMENT_BIT |
                                                   VK_FORMAT_FEATURE_2_SAMPLED_IMAGE_BIT |
                                                   VK_FORMAT_FEATURE_2_SAMPLED_IMAGE_DEPTH_COMPARISON_BIT;

        for (const auto format : {VK_FORMAT_D32_SFLOAT, VK_FORMAT_D16_UNORM})
        {
            VkFormatProperties3 features{.sType = VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_3};
            VkFormatProperties2 properties{.sType = VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_2, .pNext = &features};
            vkGetPhysicalDeviceFormatProperties2(device, format, &properties);

            if ((features.optimalTilingFeatures & required) != required)
            {
                continue;
            }

            VkImageFormatProperties image_properties{};
            if (vkGetPhysicalDeviceImageFormatProperties(device,
                                                         format,
                                                         VK_IMAGE_TYPE_2D,
                                                         VK_IMAGE_TILING_OPTIMAL,
                                                         usage,
                                                         0,
                                                         &image_properties) == VK_SUCCESS &&
                image_properties.maxExtent.width >= resolution && image_properties.maxExtent.height >= resolution)
            {
                return format;
            }
        }

        throw std::runtime_error("No depth format supports 4096x4096 shadow attachments and comparison sampling");
    }

    ShadowMap::~ShadowMap()
    {
        destroy();
    }

    void ShadowMap::create(VkFormat format, std::uint32_t size, bool layered)
    {
        device_ = internal::context.device;
        allocator_ = internal::context.allocator;
        format_ = format;
        size_ = size;
        layered_ = layered;

        VkImageFormatProperties limits{};
        check(vkGetPhysicalDeviceImageFormatProperties(internal::context.physical_device, format_,
                                                       VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_OPTIMAL,
                                                       usage, 0, &limits),
              "Query shadow image limits");
        const VkDeviceSize bytes_per_layer = VkDeviceSize(size_) * size_ * (format_ == VK_FORMAT_D16_UNORM ? 2 : 4);
        max_layers_ = layered_ ? static_cast<std::uint32_t>(
                                    std::min<VkDeviceSize>(limits.maxArrayLayers,
                                                           limits.maxResourceSize / bytes_per_layer))
                               : 1;
        if (!max_layers_ || size_ > limits.maxExtent.width || size_ > limits.maxExtent.height)
        {
            throw std::runtime_error("Shadow map exceeds the device image limits");
        }
        createImage(1);

        VkFormatProperties properties{};
        vkGetPhysicalDeviceFormatProperties(internal::context.physical_device, format_, &properties);
        const VkFilter filter = (properties.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT)
                                    ? VK_FILTER_LINEAR
                                    : VK_FILTER_NEAREST;
        const VkSamplerCreateInfo sampler = {
            .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
            .magFilter = filter,
            .minFilter = filter,
            .mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST,
            .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER,
            .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER,
            .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
            .compareEnable = VK_TRUE,
            .compareOp = VK_COMPARE_OP_LESS,
            .borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE,
        };
        check(vkCreateSampler(device_, &sampler, nullptr, &sampler_), "Create comparison shadow sampler");
    }

    void ShadowMap::createImage(std::uint32_t layers)
    {
        const VkImageCreateInfo image = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
            .imageType = VK_IMAGE_TYPE_2D,
            .format = format_,
            .extent = {size_, size_, 1},
            .mipLevels = 1,
            .arrayLayers = layers,
            .samples = VK_SAMPLE_COUNT_1_BIT,
            .tiling = VK_IMAGE_TILING_OPTIMAL,
            .usage = usage,
            .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
            .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        };
        const VmaAllocationCreateInfo memory{.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE};
        check(vmaCreateImage(allocator_, &image, &memory, &image_, &allocation_, nullptr), "Create shadow image");

        VkImageViewCreateInfo view = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
            .image = image_,
            .viewType = layered_ ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D,
            .format = format_,
            .subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, layers},
        };
        check(vkCreateImageView(device_, &view, nullptr, &view_), "Create shadow image view");

        if (layered_)
        {
            layer_views_.resize(layers, VK_NULL_HANDLE);
            view.viewType = VK_IMAGE_VIEW_TYPE_2D;
            view.subresourceRange = depth_range;
            for (std::uint32_t i = 0; i < layers; ++i)
            {
                view.subresourceRange.baseArrayLayer = i;
                check(vkCreateImageView(device_, &view, nullptr, &layer_views_[i]), "Create shadow layer view");
            }
        }
    }

    bool ShadowMap::resizeLayers(std::uint32_t layers)
    {
        if (!layered_ || !layers || layers > max_layers_)
        {
            throw std::runtime_error("Spotlight count exceeds the shadow image layer limit");
        }
        const auto capacity = static_cast<std::uint32_t>(layer_views_.size());
        if (layers <= capacity && (layers != 1 || capacity == 1))
        {
            return false;
        }

        // Replace the allocation only after all new layer views exist. The comparison sampler stays immutable.
        ShadowMap replacement;
        replacement.device_ = device_;
        replacement.allocator_ = allocator_;
        replacement.format_ = format_;
        replacement.size_ = size_;
        replacement.layered_ = true;
        replacement.createImage(layers > capacity ? std::min(max_layers_, std::max(layers, 2 * capacity)) : 1);
        std::swap(image_, replacement.image_);
        std::swap(allocation_, replacement.allocation_);
        std::swap(view_, replacement.view_);
        layer_views_.swap(replacement.layer_views_);
        initialized_ = false;
        return true;
    }

    void ShadowMap::destroy() noexcept
    {
        if (!device_)
        {
            return;
        }

        vkDestroySampler(device_, sampler_, nullptr);
        for (auto view : layer_views_)
        {
            vkDestroyImageView(device_, view, nullptr);
        }
        layer_views_.clear();
        vkDestroyImageView(device_, view_, nullptr);
        if (image_)
        {
            vmaDestroyImage(allocator_, image_, allocation_);
        }

        sampler_ = VK_NULL_HANDLE;
        view_ = VK_NULL_HANDLE;
        image_ = VK_NULL_HANDLE;
        allocation_ = nullptr;
        device_ = VK_NULL_HANDLE;
        allocator_ = nullptr;
        initialized_ = false;
    }

    VkDescriptorImageInfo ShadowMap::descriptor() const noexcept
    {
        return {VK_NULL_HANDLE, view_, sampling_layout};
    }

    void ShadowMap::transition(VkCommandBuffer command,
                               VkImageLayout old_layout, VkImageLayout new_layout,
                               VkPipelineStageFlags source_stage, VkPipelineStageFlags destination_stage,
                               VkAccessFlags source_access, VkAccessFlags destination_access) const
    {
        const auto layers = layered_ ? static_cast<std::uint32_t>(layer_views_.size()) : 1u;
        const VkImageMemoryBarrier barrier = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .srcAccessMask = source_access,
            .dstAccessMask = destination_access,
            .oldLayout = old_layout,
            .newLayout = new_layout,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = image_,
            .subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, layers},
        };
        vkCmdPipelineBarrier(command, source_stage, destination_stage, 0, 0, nullptr, 0, nullptr, 1, &barrier);
    }

    void ShadowMap::beginFrame(VkCommandBuffer command)
    {
        transition(command, initialized_ ? sampling_layout : VK_IMAGE_LAYOUT_UNDEFINED, attachment_layout,
                   initialized_ ? VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT : VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                   depth_stages, initialized_ ? VkAccessFlags(VK_ACCESS_SHADER_READ_BIT) : 0,
                   VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT);
    }

    void ShadowMap::beginLayer(VkCommandBuffer command, std::uint32_t layer) const
    {
        const VkRenderingAttachmentInfo depth = {
            .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
            .imageView = layered_ ? layer_views_.at(layer) : view_,
            .imageLayout = attachment_layout,
            .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
            .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
            .clearValue = {.depthStencil = {1.0f, 0}},
        };
        const VkRenderingInfo rendering = {
            .sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
            .renderArea = {.extent = {size_, size_}},
            .layerCount = 1,
            .pDepthAttachment = &depth,
        };
        vkCmdBeginRendering(command, &rendering);
    }

    void ShadowMap::endFrame(VkCommandBuffer command)
    {
        transition(command, attachment_layout, sampling_layout, depth_stages,
                   VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                   VK_ACCESS_SHADER_READ_BIT);
        initialized_ = true;
    }

    void ShadowMap::initializeForSampling(VkCommandBuffer command)
    {
        if (!initialized_)
        {
            // Even when shadows are disabled, the bound image view must have the declared layout.
            transition(command, VK_IMAGE_LAYOUT_UNDEFINED, sampling_layout, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                       VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, VK_ACCESS_SHADER_READ_BIT);
            initialized_ = true;
        }
    }
} // namespace graphics
