#pragma once
#include <QVulkanWindow>
#include <QImage>
#include <optional>
#include <memory>
#include <deque>
#include <vector>

#include <QVulkanFunctions>
#include <vulkan/vulkan.h>

namespace runtime_vk {

class VkWarpWindow;

// Minimal DMABUF NV12 frame description for import.
// Typical NV12 comes as 2 planes:
// plane 0 (Y): 8-bit luma
// plane 1 (UV): interleaved chroma (R8G8)
struct Nv12DmabufFrame {
  int width = 0;
  int height = 0;

  // FDs can be same or different for each plane.
  // Offsets/strides are in bytes.
  int fd_plane0 = -1;
  int fd_plane1 = -1;
  uint32_t offset_plane0 = 0;
  uint32_t offset_plane1 = 0;
  uint32_t stride_plane0 = 0;
  uint32_t stride_plane1 = 0;

  // Phase 7: optional DRM modifier for non-linear dmabufs.
  bool has_drm_modifier = false;
  uint64_t drm_modifier = 0;
};

class VkWarpRenderer : public QVulkanWindowRenderer {
public:
  explicit VkWarpRenderer(VkWarpWindow* w);
  ~VkWarpRenderer() override;

  void initResources() override;
  void initSwapChainResources() override;
  void releaseSwapChainResources() override;
  void releaseResources() override;
  void startNextFrame() override;

  // Call from another thread (with external sync) to provide the next frame.
  void setNv12DmabufFrame(const Nv12DmabufFrame& f);

private:
  VkWarpWindow* m_window = nullptr;
  VkDevice m_dev = VK_NULL_HANDLE;
  VkPhysicalDevice m_phys = VK_NULL_HANDLE;
  VkQueue m_gfxQueue = VK_NULL_HANDLE;
  uint32_t m_gfxQueueFamily = 0;
  QVulkanDeviceFunctions* m_devFns = nullptr;
  QVulkanFunctions* m_instFns = nullptr;

  // Optional function pointers (VK 1.1 / extensions not exposed via QVulkanDeviceFunctions in Qt5)
  PFN_vkCreateSamplerYcbcrConversion m_fpCreateSamplerYcbcrConversion = nullptr;
  PFN_vkDestroySamplerYcbcrConversion m_fpDestroySamplerYcbcrConversion = nullptr;
  PFN_vkGetImageMemoryRequirements2 m_fpGetImageMemoryRequirements2 = nullptr;
  PFN_vkBindImageMemory2 m_fpBindImageMemory2 = nullptr;

  VkPipelineLayout m_plLayout = VK_NULL_HANDLE;
  VkPipeline m_pipeline = VK_NULL_HANDLE;
  VkDescriptorSetLayout m_dsLayout = VK_NULL_HANDLE;
  VkDescriptorPool m_dsPool = VK_NULL_HANDLE;
  VkDescriptorSet m_ds = VK_NULL_HANDLE;

  VkSamplerYcbcrConversion m_ycbcrConv = VK_NULL_HANDLE;
  VkSampler m_videoSampler = VK_NULL_HANDLE;
  VkSampler m_maskSampler = VK_NULL_HANDLE;

  VkBuffer m_vbo = VK_NULL_HANDLE;
  VkDeviceMemory m_vboMem = VK_NULL_HANDLE;
  VkBuffer m_ibo = VK_NULL_HANDLE;
  VkDeviceMemory m_iboMem = VK_NULL_HANDLE;
  uint32_t m_indexCount = 0;

  // Imported NV12 image (dmabuf)
  VkImage m_nv12Image = VK_NULL_HANDLE;
  VkDeviceMemory m_nv12Mem0 = VK_NULL_HANDLE;
  VkDeviceMemory m_nv12Mem1 = VK_NULL_HANDLE;
  VkImageView m_nv12View = VK_NULL_HANDLE;

  // Blend mask (CPU upload for now) - production should import too or load from disk.
  VkImage m_maskImage = VK_NULL_HANDLE;
  VkDeviceMemory m_maskMem = VK_NULL_HANDLE;
  VkImageView m_maskView = VK_NULL_HANDLE;

  // Frame staging
  std::optional<Nv12DmabufFrame> m_pendingFrame;
  uint64_t m_lastPts = 0;
  bool m_strictSync = true; // wait-idle before replacing external images
  std::shared_ptr<void> m_holdFrame; // holds cir::video::DmabufFrame without including headers

  // helper fns
  std::vector<uint32_t> loadSpv(const QString& path);
  void createPipeline();
  void createMeshBuffers();
  void createMaskResources();
  void createDummyNv12();

  void destroyNv12Resources();
  void importNv12Dmabuf(const Nv12DmabufFrame& f);

  // Vulkan helpers
  uint32_t findMemoryType(uint32_t typeBits, VkMemoryPropertyFlags props) const;
  VkShaderModule createShaderModule(const std::vector<uint32_t>& spv);
};

} // namespace runtime_vk
