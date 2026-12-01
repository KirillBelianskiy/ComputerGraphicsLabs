#pragma once

#include "graphics.hpp"
#include "scene.hpp"
#include "shadow_map.hpp"

namespace application
{
    class CubeRenderer
    {
    public:
        void initialize();
        void shutdown() noexcept;
        void render(const graphics::internal::FrameData& frame, const Scene& scene);
        [[nodiscard]] std::uint32_t maxSpotlights() const noexcept { return spotlight_shadow_.maxLayers(); }

    private:
        void createMaterials();
        void createDescriptors();
        void createPipeline();
        void bindShadowMap(std::uint32_t binding, const graphics::ShadowMap& map);
        SceneUniformData updateBuffers(const Scene& scene, float aspect);
        // Called only after prepare() has waited for the previous frame's fence.
        bool ensureCapacity(graphics::Buffer& buffer,
                            VkDeviceSize& capacity,
                            VkDeviceSize required,
                            VkBufferUsageFlags usage,
                            graphics::MemoryUsage memory = graphics::MemoryUsage::host);
        void bindBuffer(VkDescriptorSet set,
                        std::uint32_t binding,
                        VkDescriptorType type,
                        const graphics::Buffer& buffer,
                        VkDeviceSize range);

        struct DrawState
        {
            std::uint32_t material_id = 0;
            EffectPushConstants effect{};
        };

        graphics::UploadContext upload_;

        std::vector<graphics::Texture> textures_;
        std::array<std::array<std::size_t, 3>, materials.size()> material_textures_{};
        std::array<VkDescriptorSet, materials.size()> material_sets_{};
        std::vector<DrawState> draw_states_;
        graphics::Buffer guide_staging_buffer_;

        VkDeviceSize guide_staging_capacity_ = 0;
        VkDeviceSize guide_bytes_ = 0;
        graphics::Buffer vertex_buffer_;
        graphics::Buffer index_buffer_;
        graphics::Buffer scene_buffer_;
        graphics::Buffer model_buffer_;
        graphics::Buffer point_buffer_;
        graphics::Buffer spot_buffer_;
        graphics::Buffer guide_buffer_;
        graphics::Buffer shadow_matrix_buffer_;

        VkDeviceSize model_capacity_ = 0;
        VkDeviceSize point_capacity_ = 0;
        VkDeviceSize spot_capacity_ = 0;
        VkDeviceSize guide_capacity_ = 0;
        VkDeviceSize model_stride_ = 0;
        VkDeviceSize shadow_matrix_stride_ = 0;
        VkDeviceSize shadow_matrix_capacity_ = 0;
        std::uint32_t model_count_ = 0;
        std::uint32_t shadow_caster_count_ = 0;
        std::uint32_t guide_vertex_count_ = 0;
        VkDescriptorSet scene_set_ = VK_NULL_HANDLE;
        VkDescriptorSet shadow_set_ = VK_NULL_HANDLE;
        VkDescriptorSetLayout scene_layout_ = VK_NULL_HANDLE;
        VkDescriptorSetLayout model_layout_ = VK_NULL_HANDLE;
        VkDescriptorPool descriptor_pool_ = VK_NULL_HANDLE;
        VkPipelineLayout pipeline_layout_ = VK_NULL_HANDLE;
        VkPipeline pipeline_ = VK_NULL_HANDLE;
        VkPipeline line_pipeline_ = VK_NULL_HANDLE;
        graphics::ShadowMap directional_shadow_;
        graphics::ShadowMap spotlight_shadow_;
        VkFormat shadow_format_ = VK_FORMAT_UNDEFINED;
        VkPipeline shadow_pipeline_ = VK_NULL_HANDLE;
    };

} // namespace application
