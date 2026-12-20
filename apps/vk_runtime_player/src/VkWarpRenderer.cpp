#include "VkWarpRenderer.hpp"
#include "VkWarpWindow.hpp"

#include <QFile>
#include <QDebug>

#include <cir/Mesh.hpp>

#include <cstring>
#include <cstdlib>
#include <unistd.h>
#include <stdexcept>

namespace runtime_vk {

static void vkCheck(VkResult r, const char* msg) {
  if (r != VK_SUCCESS) throw std::runtime_error(msg);
}

VkWarpRenderer::VkWarpRenderer(VkWarpWindow* w) : m_window(w) {}

VkWarpRenderer::~VkWarpRenderer() = default;

void VkWarpRenderer::setNv12DmabufFrame(const Nv12DmabufFrame& f) {
  m_pendingFrame = f;
}

std::vector<uint32_t> VkWarpRenderer::loadSpv(const QString& path) {
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly)) {
    throw std::runtime_error(("Failed to open SPIR-V: " + path).toStdString());
  }
  QByteArray bytes = f.readAll();
  if (bytes.size() % 4 != 0) throw std::runtime_error("SPIR-V size not multiple of 4");
  std::vector<uint32_t> out(bytes.size() / 4);
  std::memcpy(out.data(), bytes.constData(), bytes.size());
  return out;
}

VkShaderModule VkWarpRenderer::createShaderModule(const std::vector<uint32_t>& spv) {
  VkShaderModuleCreateInfo ci{};
  ci.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
  ci.codeSize = spv.size() * sizeof(uint32_t);
  ci.pCode = spv.data();
  VkShaderModule m = VK_NULL_HANDLE;
  vkCheck(m_devFns->vkCreateShaderModule(m_dev, &ci, nullptr, &m), "vkCreateShaderModule failed");
  return m;
}

uint32_t VkWarpRenderer::findMemoryType(uint32_t typeBits, VkMemoryPropertyFlags props) const {
  VkPhysicalDeviceMemoryProperties mp{};
  m_instFns->vkGetPhysicalDeviceMemoryProperties(m_phys, &mp);
  for (uint32_t i=0; i<mp.memoryTypeCount; ++i) {
    if ((typeBits & (1u<<i)) && ((mp.memoryTypes[i].propertyFlags & props) == props)) return i;
  }
  throw std::runtime_error("No suitable memory type");
}

void VkWarpRenderer::initResources() {
  try {
// Phase 7: strict sync mode ensures we never destroy/replace imported dmabuf images
// while the GPU might still be sampling from them. This is the safe mode.
// Set CALIBRATION_IR_VK_STRICT_SYNC=0 to disable (higher performance, but risky without explicit sync).
m_strictSync = true;
if (const char* env = std::getenv("CALIBRATION_IR_VK_STRICT_SYNC")) {
  if (std::strcmp(env, "0") == 0) m_strictSync = false;
}


  m_dev = m_window->device();
  m_phys = m_window->physicalDevice();
  m_gfxQueueFamily = m_window->graphicsQueueFamilyIndex();
  m_gfxQueue = m_window->graphicsQueue();
  m_instFns = m_window->vulkanInstance()->functions();
  m_devFns = m_window->vulkanInstance()->deviceFunctions(m_dev);

  auto getProc = [&](const char* name) -> PFN_vkVoidFunction {
    return m_instFns ? m_instFns->vkGetDeviceProcAddr(m_dev, name) : nullptr;
  };
  m_fpCreateSamplerYcbcrConversion = reinterpret_cast<PFN_vkCreateSamplerYcbcrConversion>(
    getProc("vkCreateSamplerYcbcrConversion"));
  if (!m_fpCreateSamplerYcbcrConversion) {
    m_fpCreateSamplerYcbcrConversion = reinterpret_cast<PFN_vkCreateSamplerYcbcrConversion>(
      getProc("vkCreateSamplerYcbcrConversionKHR"));
  }
  m_fpDestroySamplerYcbcrConversion = reinterpret_cast<PFN_vkDestroySamplerYcbcrConversion>(
    getProc("vkDestroySamplerYcbcrConversion"));
  if (!m_fpDestroySamplerYcbcrConversion) {
    m_fpDestroySamplerYcbcrConversion = reinterpret_cast<PFN_vkDestroySamplerYcbcrConversion>(
      getProc("vkDestroySamplerYcbcrConversionKHR"));
  }
  m_fpGetImageMemoryRequirements2 = reinterpret_cast<PFN_vkGetImageMemoryRequirements2>(
    getProc("vkGetImageMemoryRequirements2"));
  if (!m_fpGetImageMemoryRequirements2) {
    m_fpGetImageMemoryRequirements2 = reinterpret_cast<PFN_vkGetImageMemoryRequirements2>(
      getProc("vkGetImageMemoryRequirements2KHR"));
  }
  m_fpBindImageMemory2 = reinterpret_cast<PFN_vkBindImageMemory2>(
    getProc("vkBindImageMemory2"));
  if (!m_fpBindImageMemory2) {
    m_fpBindImageMemory2 = reinterpret_cast<PFN_vkBindImageMemory2>(
      getProc("vkBindImageMemory2KHR"));
  }

  createPipeline();
  createMeshBuffers();
  createMaskResources();
  } catch (const std::exception& e) {
    if (m_window) {
      m_window->logLine(cir::LogLevel::Error, std::string("Vulkan initResources failed: ") + e.what());
    }
    throw;
  }
}

void VkWarpRenderer::initSwapChainResources() {
  // nothing (we use default render pass / framebuffers from QVulkanWindow)
}

void VkWarpRenderer::releaseSwapChainResources() {
  // nothing
}

void VkWarpRenderer::releaseResources() {
  destroyNv12Resources();

  if (m_maskView) m_devFns->vkDestroyImageView(m_dev, m_maskView, nullptr);
  if (m_maskImage) m_devFns->vkDestroyImage(m_dev, m_maskImage, nullptr);
  if (m_maskMem) m_devFns->vkFreeMemory(m_dev, m_maskMem, nullptr);

  if (m_ibo) m_devFns->vkDestroyBuffer(m_dev, m_ibo, nullptr);
  if (m_iboMem) m_devFns->vkFreeMemory(m_dev, m_iboMem, nullptr);
  if (m_vbo) m_devFns->vkDestroyBuffer(m_dev, m_vbo, nullptr);
  if (m_vboMem) m_devFns->vkFreeMemory(m_dev, m_vboMem, nullptr);

  if (m_pipeline) m_devFns->vkDestroyPipeline(m_dev, m_pipeline, nullptr);
  if (m_plLayout) m_devFns->vkDestroyPipelineLayout(m_dev, m_plLayout, nullptr);
  if (m_dsPool) m_devFns->vkDestroyDescriptorPool(m_dev, m_dsPool, nullptr);
  if (m_dsLayout) m_devFns->vkDestroyDescriptorSetLayout(m_dev, m_dsLayout, nullptr);

  if (m_videoSampler) m_devFns->vkDestroySampler(m_dev, m_videoSampler, nullptr);
  if (m_maskSampler) m_devFns->vkDestroySampler(m_dev, m_maskSampler, nullptr);
  if (m_ycbcrConv && m_fpDestroySamplerYcbcrConversion) m_fpDestroySamplerYcbcrConversion(m_dev, m_ycbcrConv, nullptr);
}

void VkWarpRenderer::startNextFrame() {
  try {
  // If a new dmabuf frame is pending, import (recreates image+view).
  if (m_pendingFrame.has_value()) {
    if (m_strictSync) {
      // Ensure previous frame's GPU work finished before replacing external images.
      m_devFns->vkQueueWaitIdle(m_window->graphicsQueue());
    }
    importNv12Dmabuf(*m_pendingFrame);
    m_pendingFrame.reset();
  }

  // Pull latest dmabuf frame from GStreamer source (if any)
  if (m_window) {
    auto f = m_window->latestVideoFrame();
    if (f) {
      const uint64_t pts = f->pts_ns;
      if (pts == 0 || pts != m_lastPts) {
        // Duplicate fds for Vulkan import (vkAllocateMemory consumes fds)
        Nv12DmabufFrame nf;
        nf.width = f->width;
        nf.height = f->height;
        nf.offset_plane0 = f->plane0.offset;
        nf.offset_plane1 = f->plane1.offset;
        nf.stride_plane0 = f->plane0.stride;
        nf.stride_plane1 = f->plane1.stride;
        nf.has_drm_modifier = f->has_drm_modifier;
        nf.drm_modifier = f->drm_modifier;
        // Keep sample alive until we are done (see m_strictSync above)
        m_holdFrame = f;

        nf.fd_plane0 = ::dup(f->plane0.fd);
        nf.fd_plane1 = ::dup(f->plane1.fd);

        if (nf.fd_plane0 >= 0 && nf.fd_plane1 >= 0) {
          try {
            importNv12Dmabuf(nf);
            m_lastPts = pts;
          } catch (...) {
            if (nf.fd_plane0 >= 0) ::close(nf.fd_plane0);
            if (nf.fd_plane1 >= 0) ::close(nf.fd_plane1);
            throw;
          }
        } else {
          if (nf.fd_plane0 >= 0) ::close(nf.fd_plane0);
          if (nf.fd_plane1 >= 0) ::close(nf.fd_plane1);
        }
      }
    }
  }

  VkCommandBuffer cb = m_window->currentCommandBuffer();
  VkRenderPass rp = m_window->defaultRenderPass();
  VkFramebuffer fb = m_window->currentFramebuffer();

  const QSize sz = m_window->swapChainImageSize();

  VkClearValue clear;
  clear.color = {{0.0f, 0.0f, 0.0f, 1.0f}};

  VkRenderPassBeginInfo rpbi{};
  rpbi.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
  rpbi.renderPass = rp;
  rpbi.framebuffer = fb;
  rpbi.renderArea.extent.width = (uint32_t)sz.width();
  rpbi.renderArea.extent.height = (uint32_t)sz.height();
  rpbi.clearValueCount = 1;
  rpbi.pClearValues = &clear;

  m_devFns->vkCmdBeginRenderPass(cb, &rpbi, VK_SUBPASS_CONTENTS_INLINE);

  m_devFns->vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipeline);

  VkViewport vp{};
  vp.x = 0.0f;
  vp.y = 0.0f;
  vp.width = (float)sz.width();
  vp.height = (float)sz.height();
  vp.minDepth = 0.0f;
  vp.maxDepth = 1.0f;
  m_devFns->vkCmdSetViewport(cb, 0, 1, &vp);

  VkRect2D sc{};
  sc.extent.width = (uint32_t)sz.width();
  sc.extent.height = (uint32_t)sz.height();
  m_devFns->vkCmdSetScissor(cb, 0, 1, &sc);

  VkDeviceSize offsets[] = {0};
  m_devFns->vkCmdBindVertexBuffers(cb, 0, 1, &m_vbo, offsets);
  m_devFns->vkCmdBindIndexBuffer(cb, m_ibo, 0, VK_INDEX_TYPE_UINT32);

  m_devFns->vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, m_plLayout, 0, 1, &m_ds, 0, nullptr);

  // Push constant gamma (use channel0 gamma if available)
  float gamma = 1.0f;
  if (!m_window->project().channels.empty()) gamma = m_window->project().channels[0].blend.gamma;
  m_devFns->vkCmdPushConstants(cb, m_plLayout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(float), &gamma);

  m_devFns->vkCmdDrawIndexed(cb, m_indexCount, 1, 0, 0, 0);

  m_devFns->vkCmdEndRenderPass(cb);

  m_window->frameReady();
  m_window->requestUpdate();
  } catch (const std::exception& e) {
    if (m_window) {
      m_window->logLine(cir::LogLevel::Error, std::string("Vulkan startNextFrame failed: ") + e.what());
    }
    throw;
  }
}

void VkWarpRenderer::createPipeline() {
  // Descriptor set layout
  VkDescriptorSetLayoutBinding b0{};
  b0.binding = 0;
  b0.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
  b0.descriptorCount = 1;
  b0.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

  VkDescriptorSetLayoutBinding b1{};
  b1.binding = 1;
  b1.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
  b1.descriptorCount = 1;
  b1.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

  VkDescriptorSetLayoutCreateInfo dsl{};
  dsl.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
  VkDescriptorSetLayoutBinding bindings[] = { b0, b1 };
  dsl.bindingCount = 2;
  dsl.pBindings = bindings;
  vkCheck(m_devFns->vkCreateDescriptorSetLayout(m_dev, &dsl, nullptr, &m_dsLayout), "vkCreateDescriptorSetLayout failed");

  // Pipeline layout with push const
  VkPushConstantRange pcr{};
  pcr.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
  pcr.offset = 0;
  pcr.size = sizeof(float);

  VkPipelineLayoutCreateInfo pl{};
  pl.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
  pl.setLayoutCount = 1;
  pl.pSetLayouts = &m_dsLayout;
  pl.pushConstantRangeCount = 1;
  pl.pPushConstantRanges = &pcr;
  vkCheck(m_devFns->vkCreatePipelineLayout(m_dev, &pl, nullptr, &m_plLayout), "vkCreatePipelineLayout failed");

  // Shaders
  const QString dir = QString(VK_WARP_SHADERS_DIR);
  VkShaderModule vs = createShaderModule(loadSpv(dir + "/warp.vert.spv"));
  VkShaderModule fs = createShaderModule(loadSpv(dir + "/warp.frag.spv"));

  VkPipelineShaderStageCreateInfo stages[2]{};
  stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
  stages[0].module = vs;
  stages[0].pName = "main";
  stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
  stages[1].module = fs;
  stages[1].pName = "main";

  // Vertex input: vec2 pos + vec2 uv
  VkVertexInputBindingDescription vb{};
  vb.binding = 0;
  vb.stride = sizeof(float) * 4;
  vb.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

  VkVertexInputAttributeDescription va[2]{};
  va[0].location = 0; va[0].binding = 0; va[0].format = VK_FORMAT_R32G32_SFLOAT; va[0].offset = 0;
  va[1].location = 1; va[1].binding = 0; va[1].format = VK_FORMAT_R32G32_SFLOAT; va[1].offset = sizeof(float)*2;

  VkPipelineVertexInputStateCreateInfo vi{};
  vi.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
  vi.vertexBindingDescriptionCount = 1;
  vi.pVertexBindingDescriptions = &vb;
  vi.vertexAttributeDescriptionCount = 2;
  vi.pVertexAttributeDescriptions = va;

  VkPipelineInputAssemblyStateCreateInfo ia{};
  ia.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
  ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

  VkPipelineViewportStateCreateInfo vp{};
  vp.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
  vp.viewportCount = 1;
  vp.scissorCount = 1;

  VkPipelineRasterizationStateCreateInfo rs{};
  rs.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
  rs.polygonMode = VK_POLYGON_MODE_FILL;
  rs.cullMode = VK_CULL_MODE_NONE;
  rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
  rs.lineWidth = 1.0f;

  VkPipelineMultisampleStateCreateInfo ms{};
  ms.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
  ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

  VkPipelineColorBlendAttachmentState cba{};
  cba.colorWriteMask = 0xF;
  cba.blendEnable = VK_FALSE;

  VkPipelineColorBlendStateCreateInfo cb{};
  cb.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
  cb.attachmentCount = 1;
  cb.pAttachments = &cba;

  VkPipelineDepthStencilStateCreateInfo ds{};
  ds.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;

  VkDynamicState dynStates[] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
  VkPipelineDynamicStateCreateInfo dyn{};
  dyn.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
  dyn.dynamicStateCount = 2;
  dyn.pDynamicStates = dynStates;

  VkGraphicsPipelineCreateInfo gp{};
  gp.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
  gp.stageCount = 2;
  gp.pStages = stages;
  gp.pVertexInputState = &vi;
  gp.pInputAssemblyState = &ia;
  gp.pViewportState = &vp;
  gp.pRasterizationState = &rs;
  gp.pMultisampleState = &ms;
  gp.pDepthStencilState = &ds;
  gp.pColorBlendState = &cb;
  gp.pDynamicState = &dyn;
  gp.layout = m_plLayout;
  gp.renderPass = m_window->defaultRenderPass();
  gp.subpass = 0;

  vkCheck(m_devFns->vkCreateGraphicsPipelines(m_dev, VK_NULL_HANDLE, 1, &gp, nullptr, &m_pipeline), "vkCreateGraphicsPipelines failed");

  m_devFns->vkDestroyShaderModule(m_dev, vs, nullptr);
  m_devFns->vkDestroyShaderModule(m_dev, fs, nullptr);

  // Descriptor pool+set
  VkDescriptorPoolSize ps{};
  ps.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
  ps.descriptorCount = 2;

  VkDescriptorPoolCreateInfo dp{};
  dp.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
  dp.maxSets = 1;
  dp.poolSizeCount = 1;
  dp.pPoolSizes = &ps;
  vkCheck(m_devFns->vkCreateDescriptorPool(m_dev, &dp, nullptr, &m_dsPool), "vkCreateDescriptorPool failed");

  VkDescriptorSetAllocateInfo da{};
  da.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
  da.descriptorPool = m_dsPool;
  da.descriptorSetCount = 1;
  da.pSetLayouts = &m_dsLayout;
  vkCheck(m_devFns->vkAllocateDescriptorSets(m_dev, &da, &m_ds), "vkAllocateDescriptorSets failed");
}

void VkWarpRenderer::createMeshBuffers() {
  // Flatten mesh from project (channel 0)
  const auto& mesh = m_window->mesh();
  if (!mesh.Valid()) {
    // Create a fallback quad
    struct V { float x,y,u,v; };
    V verts[4] = { {-1,-1,0,1}, {1,-1,1,1}, {1,1,1,0}, {-1,1,0,0} };
    uint32_t idx[6] = {0,1,2, 0,2,3};
    m_indexCount = 6;

    // Create host-visible buffers (simple, not optimal)
    VkBufferCreateInfo bc{};
    bc.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bc.size = sizeof(verts);
    bc.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
    vkCheck(m_devFns->vkCreateBuffer(m_dev, &bc, nullptr, &m_vbo), "vkCreateBuffer vbo");

    VkMemoryRequirements mr{};
    m_devFns->vkGetBufferMemoryRequirements(m_dev, m_vbo, &mr);
    VkMemoryAllocateInfo ma{};
    ma.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    ma.allocationSize = mr.size;
    ma.memoryTypeIndex = findMemoryType(mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    vkCheck(m_devFns->vkAllocateMemory(m_dev, &ma, nullptr, &m_vboMem), "vkAllocateMemory vbo");
    m_devFns->vkBindBufferMemory(m_dev, m_vbo, m_vboMem, 0);

    void* p=nullptr;
    m_devFns->vkMapMemory(m_dev, m_vboMem, 0, bc.size, 0, &p);
    std::memcpy(p, verts, sizeof(verts));
    m_devFns->vkUnmapMemory(m_dev, m_vboMem);

    bc.size = sizeof(idx);
    bc.usage = VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
    vkCheck(m_devFns->vkCreateBuffer(m_dev, &bc, nullptr, &m_ibo), "vkCreateBuffer ibo");
    m_devFns->vkGetBufferMemoryRequirements(m_dev, m_ibo, &mr);
    ma.allocationSize = mr.size;
    ma.memoryTypeIndex = findMemoryType(mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    vkCheck(m_devFns->vkAllocateMemory(m_dev, &ma, nullptr, &m_iboMem), "vkAllocateMemory ibo");
    m_devFns->vkBindBufferMemory(m_dev, m_ibo, m_iboMem, 0);

    m_devFns->vkMapMemory(m_dev, m_iboMem, 0, bc.size, 0, &p);
    std::memcpy(p, idx, sizeof(idx));
    m_devFns->vkUnmapMemory(m_dev, m_iboMem);

    return;
  }

  // Real mesh
  struct V { float x,y,u,v; };
  std::vector<V> verts(mesh.vertices.size());
  for (size_t i=0;i<mesh.vertices.size();++i) {
    verts[i] = { mesh.vertices[i].pos_x, mesh.vertices[i].pos_y, mesh.vertices[i].u, mesh.vertices[i].v };
  }
  std::vector<uint32_t> idx = cir::BuildGridIndices(mesh.grid_w, mesh.grid_h);
  m_indexCount = (uint32_t)idx.size();

  VkBufferCreateInfo bc{};
  bc.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
  bc.size = verts.size() * sizeof(V);
  bc.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
  vkCheck(m_devFns->vkCreateBuffer(m_dev, &bc, nullptr, &m_vbo), "vkCreateBuffer vbo");
  VkMemoryRequirements mr{};
  m_devFns->vkGetBufferMemoryRequirements(m_dev, m_vbo, &mr);
  VkMemoryAllocateInfo ma{};
  ma.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
  ma.allocationSize = mr.size;
  ma.memoryTypeIndex = findMemoryType(mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
  vkCheck(m_devFns->vkAllocateMemory(m_dev, &ma, nullptr, &m_vboMem), "vkAllocateMemory vbo");
  m_devFns->vkBindBufferMemory(m_dev, m_vbo, m_vboMem, 0);
  void* p=nullptr;
  m_devFns->vkMapMemory(m_dev, m_vboMem, 0, bc.size, 0, &p);
  std::memcpy(p, verts.data(), bc.size);
  m_devFns->vkUnmapMemory(m_dev, m_vboMem);

  bc.size = idx.size() * sizeof(uint32_t);
  bc.usage = VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
  vkCheck(m_devFns->vkCreateBuffer(m_dev, &bc, nullptr, &m_ibo), "vkCreateBuffer ibo");
  m_devFns->vkGetBufferMemoryRequirements(m_dev, m_ibo, &mr);
  ma.allocationSize = mr.size;
  ma.memoryTypeIndex = findMemoryType(mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
  vkCheck(m_devFns->vkAllocateMemory(m_dev, &ma, nullptr, &m_iboMem), "vkAllocateMemory ibo");
  m_devFns->vkBindBufferMemory(m_dev, m_ibo, m_iboMem, 0);
  m_devFns->vkMapMemory(m_dev, m_iboMem, 0, bc.size, 0, &p);
  std::memcpy(p, idx.data(), bc.size);
  m_devFns->vkUnmapMemory(m_dev, m_iboMem);
}

void VkWarpRenderer::createMaskResources() {
  // For now, create a 1x1 white mask (so output is visible).
  VkImageCreateInfo ic{};
  ic.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
  ic.imageType = VK_IMAGE_TYPE_2D;
  ic.format = VK_FORMAT_R8_UNORM;
  ic.extent = { 1,1,1 };
  ic.mipLevels = 1;
  ic.arrayLayers = 1;
  ic.samples = VK_SAMPLE_COUNT_1_BIT;
  ic.tiling = VK_IMAGE_TILING_OPTIMAL;
  ic.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
  ic.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

  vkCheck(m_devFns->vkCreateImage(m_dev, &ic, nullptr, &m_maskImage), "vkCreateImage mask");
  VkMemoryRequirements mr{};
  m_devFns->vkGetImageMemoryRequirements(m_dev, m_maskImage, &mr);
  VkMemoryAllocateInfo ma{};
  ma.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
  ma.allocationSize = mr.size;
  ma.memoryTypeIndex = findMemoryType(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
  vkCheck(m_devFns->vkAllocateMemory(m_dev, &ma, nullptr, &m_maskMem), "vkAllocateMemory mask");
  m_devFns->vkBindImageMemory(m_dev, m_maskImage, m_maskMem, 0);

  VkImageViewCreateInfo iv{};
  iv.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
  iv.image = m_maskImage;
  iv.viewType = VK_IMAGE_VIEW_TYPE_2D;
  iv.format = VK_FORMAT_R8_UNORM;
  iv.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  iv.subresourceRange.levelCount = 1;
  iv.subresourceRange.layerCount = 1;
  vkCheck(m_devFns->vkCreateImageView(m_dev, &iv, nullptr, &m_maskView), "vkCreateImageView mask");

  VkSamplerCreateInfo sc{};
  sc.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
  sc.magFilter = VK_FILTER_LINEAR;
  sc.minFilter = VK_FILTER_LINEAR;
  sc.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
  sc.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  sc.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  sc.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  vkCheck(m_devFns->vkCreateSampler(m_dev, &sc, nullptr, &m_maskSampler), "vkCreateSampler mask");

  // Upload one white texel and transition to shader-read layout.
  VkBuffer stageBuf = VK_NULL_HANDLE;
  VkDeviceMemory stageMem = VK_NULL_HANDLE;
  VkCommandPool cmdPool = VK_NULL_HANDLE;
  VkCommandBuffer cmd = VK_NULL_HANDLE;
  try {
    VkBufferCreateInfo bc{};
    bc.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bc.size = 1;
    bc.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    vkCheck(m_devFns->vkCreateBuffer(m_dev, &bc, nullptr, &stageBuf), "vkCreateBuffer mask staging");

    VkMemoryRequirements bmr{};
    m_devFns->vkGetBufferMemoryRequirements(m_dev, stageBuf, &bmr);
    VkMemoryAllocateInfo bma{};
    bma.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    bma.allocationSize = bmr.size;
    bma.memoryTypeIndex = findMemoryType(
      bmr.memoryTypeBits,
      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    vkCheck(m_devFns->vkAllocateMemory(m_dev, &bma, nullptr, &stageMem), "vkAllocateMemory mask staging");
    vkCheck(m_devFns->vkBindBufferMemory(m_dev, stageBuf, stageMem, 0), "vkBindBufferMemory mask staging");

    void* mapped = nullptr;
    vkCheck(m_devFns->vkMapMemory(m_dev, stageMem, 0, 1, 0, &mapped), "vkMapMemory mask staging");
    reinterpret_cast<uint8_t*>(mapped)[0] = 255;
    m_devFns->vkUnmapMemory(m_dev, stageMem);

    VkCommandPoolCreateInfo pci{};
    pci.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    pci.queueFamilyIndex = m_gfxQueueFamily;
    pci.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
    vkCheck(m_devFns->vkCreateCommandPool(m_dev, &pci, nullptr, &cmdPool), "vkCreateCommandPool mask upload");

    VkCommandBufferAllocateInfo cai{};
    cai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    cai.commandPool = cmdPool;
    cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    cai.commandBufferCount = 1;
    vkCheck(m_devFns->vkAllocateCommandBuffers(m_dev, &cai, &cmd), "vkAllocateCommandBuffers mask upload");

    VkCommandBufferBeginInfo bi{};
    bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkCheck(m_devFns->vkBeginCommandBuffer(cmd, &bi), "vkBeginCommandBuffer mask upload");

    VkImageMemoryBarrier toDst{};
    toDst.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    toDst.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    toDst.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    toDst.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toDst.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toDst.image = m_maskImage;
    toDst.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    toDst.subresourceRange.baseMipLevel = 0;
    toDst.subresourceRange.levelCount = 1;
    toDst.subresourceRange.baseArrayLayer = 0;
    toDst.subresourceRange.layerCount = 1;
    toDst.srcAccessMask = 0;
    toDst.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    m_devFns->vkCmdPipelineBarrier(
      cmd,
      VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
      VK_PIPELINE_STAGE_TRANSFER_BIT,
      0,
      0, nullptr,
      0, nullptr,
      1, &toDst);

    VkBufferImageCopy copy{};
    copy.bufferOffset = 0;
    copy.bufferRowLength = 0;
    copy.bufferImageHeight = 0;
    copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    copy.imageSubresource.mipLevel = 0;
    copy.imageSubresource.baseArrayLayer = 0;
    copy.imageSubresource.layerCount = 1;
    copy.imageOffset = {0, 0, 0};
    copy.imageExtent = {1, 1, 1};
    m_devFns->vkCmdCopyBufferToImage(
      cmd,
      stageBuf,
      m_maskImage,
      VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
      1,
      &copy);

    VkImageMemoryBarrier toRead{};
    toRead.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    toRead.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    toRead.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    toRead.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toRead.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toRead.image = m_maskImage;
    toRead.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    toRead.subresourceRange.baseMipLevel = 0;
    toRead.subresourceRange.levelCount = 1;
    toRead.subresourceRange.baseArrayLayer = 0;
    toRead.subresourceRange.layerCount = 1;
    toRead.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    toRead.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    m_devFns->vkCmdPipelineBarrier(
      cmd,
      VK_PIPELINE_STAGE_TRANSFER_BIT,
      VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
      0,
      0, nullptr,
      0, nullptr,
      1, &toRead);

    vkCheck(m_devFns->vkEndCommandBuffer(cmd), "vkEndCommandBuffer mask upload");

    VkSubmitInfo si{};
    si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cmd;
    vkCheck(m_devFns->vkQueueSubmit(m_gfxQueue, 1, &si, VK_NULL_HANDLE), "vkQueueSubmit mask upload");
    vkCheck(m_devFns->vkQueueWaitIdle(m_gfxQueue), "vkQueueWaitIdle mask upload");
  } catch (...) {
    if (cmdPool && cmd) m_devFns->vkFreeCommandBuffers(m_dev, cmdPool, 1, &cmd);
    if (cmdPool) m_devFns->vkDestroyCommandPool(m_dev, cmdPool, nullptr);
    if (stageBuf) m_devFns->vkDestroyBuffer(m_dev, stageBuf, nullptr);
    if (stageMem) m_devFns->vkFreeMemory(m_dev, stageMem, nullptr);
    throw;
  }
  if (cmdPool && cmd) m_devFns->vkFreeCommandBuffers(m_dev, cmdPool, 1, &cmd);
  if (cmdPool) m_devFns->vkDestroyCommandPool(m_dev, cmdPool, nullptr);
  if (stageBuf) m_devFns->vkDestroyBuffer(m_dev, stageBuf, nullptr);
  if (stageMem) m_devFns->vkFreeMemory(m_dev, stageMem, nullptr);

  // Create a dummy NV12 image (so we can render even before first DMABUF frame)
  createDummyNv12();
}

void VkWarpRenderer::destroyNv12Resources() {
  if (m_nv12View) m_devFns->vkDestroyImageView(m_dev, m_nv12View, nullptr);
  if (m_nv12Image) m_devFns->vkDestroyImage(m_dev, m_nv12Image, nullptr);
  if (m_nv12Mem0) m_devFns->vkFreeMemory(m_dev, m_nv12Mem0, nullptr);
  if (m_nv12Mem1) m_devFns->vkFreeMemory(m_dev, m_nv12Mem1, nullptr);
  m_nv12View = VK_NULL_HANDLE;
  m_nv12Image = VK_NULL_HANDLE;
  m_nv12Mem0 = VK_NULL_HANDLE;
  m_nv12Mem1 = VK_NULL_HANDLE;
}

void VkWarpRenderer::createDummyNv12() {
  destroyNv12Resources();

  // Create ycbcr conversion + sampler (lazy)
  if (!m_ycbcrConv) {
    if (!m_fpCreateSamplerYcbcrConversion) {
      throw std::runtime_error("SamplerYcbcrConversion functions not available");
    }
    VkSamplerYcbcrConversionCreateInfo ci{};
    ci.sType = VK_STRUCTURE_TYPE_SAMPLER_YCBCR_CONVERSION_CREATE_INFO;
    ci.format = VK_FORMAT_G8_B8R8_2PLANE_420_UNORM; // NV12
    ci.ycbcrModel = VK_SAMPLER_YCBCR_MODEL_CONVERSION_YCBCR_709;
    ci.ycbcrRange = VK_SAMPLER_YCBCR_RANGE_ITU_FULL;
    ci.components = { VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY,
                      VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY };
    ci.xChromaOffset = VK_CHROMA_LOCATION_COSITED_EVEN;
    ci.yChromaOffset = VK_CHROMA_LOCATION_COSITED_EVEN;
    ci.chromaFilter = VK_FILTER_LINEAR;
    ci.forceExplicitReconstruction = VK_FALSE;
    vkCheck(m_fpCreateSamplerYcbcrConversion(m_dev, &ci, nullptr, &m_ycbcrConv), "vkCreateSamplerYcbcrConversion failed");

    VkSamplerYcbcrConversionInfo convInfo{};
    convInfo.sType = VK_STRUCTURE_TYPE_SAMPLER_YCBCR_CONVERSION_INFO;
    convInfo.conversion = m_ycbcrConv;

    VkSamplerCreateInfo sc{};
    sc.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    sc.pNext = &convInfo;
    sc.magFilter = VK_FILTER_LINEAR;
    sc.minFilter = VK_FILTER_LINEAR;
    sc.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sc.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sc.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sc.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sc.unnormalizedCoordinates = VK_FALSE;
    vkCheck(m_devFns->vkCreateSampler(m_dev, &sc, nullptr, &m_videoSampler), "vkCreateSampler (ycbcr) failed");
  }

  // Create a small (2x2) NV12 image (uninitialized content, but valid for sampling)
  VkImageCreateInfo ic{};
  ic.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
  ic.imageType = VK_IMAGE_TYPE_2D;
  ic.format = VK_FORMAT_G8_B8R8_2PLANE_420_UNORM;
  ic.extent = { 2,2,1 };
  ic.mipLevels = 1;
  ic.arrayLayers = 1;
  ic.samples = VK_SAMPLE_COUNT_1_BIT;
  ic.tiling = VK_IMAGE_TILING_OPTIMAL;
  ic.usage = VK_IMAGE_USAGE_SAMPLED_BIT;
  ic.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  ic.flags = VK_IMAGE_CREATE_DISJOINT_BIT;

  vkCheck(m_devFns->vkCreateImage(m_dev, &ic, nullptr, &m_nv12Image), "vkCreateImage nv12(dummy) failed");

  // Allocate per-plane device-local memory
  VkMemoryRequirements2 mr2{};
  mr2.sType = VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2;
  VkImageMemoryRequirementsInfo2 imr{};
  imr.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_REQUIREMENTS_INFO_2;
  imr.image = m_nv12Image;

  VkImagePlaneMemoryRequirementsInfo plane0{};
  plane0.sType = VK_STRUCTURE_TYPE_IMAGE_PLANE_MEMORY_REQUIREMENTS_INFO;
  plane0.planeAspect = VK_IMAGE_ASPECT_PLANE_0_BIT;
  imr.pNext = &plane0;
  if (!m_fpGetImageMemoryRequirements2) throw std::runtime_error("vkGetImageMemoryRequirements2 not available");
  m_fpGetImageMemoryRequirements2(m_dev, &imr, &mr2);

  VkMemoryAllocateInfo ma0{};
  ma0.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
  ma0.allocationSize = mr2.memoryRequirements.size;
  ma0.memoryTypeIndex = findMemoryType(mr2.memoryRequirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
  vkCheck(m_devFns->vkAllocateMemory(m_dev, &ma0, nullptr, &m_nv12Mem0), "vkAllocateMemory dummy plane0 failed");

  VkImagePlaneMemoryRequirementsInfo plane1{};
  plane1.sType = VK_STRUCTURE_TYPE_IMAGE_PLANE_MEMORY_REQUIREMENTS_INFO;
  plane1.planeAspect = VK_IMAGE_ASPECT_PLANE_1_BIT;
  imr.pNext = &plane1;
  m_fpGetImageMemoryRequirements2(m_dev, &imr, &mr2);

  VkMemoryAllocateInfo ma1{};
  ma1.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
  ma1.allocationSize = mr2.memoryRequirements.size;
  ma1.memoryTypeIndex = findMemoryType(mr2.memoryRequirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
  vkCheck(m_devFns->vkAllocateMemory(m_dev, &ma1, nullptr, &m_nv12Mem1), "vkAllocateMemory dummy plane1 failed");

  VkBindImagePlaneMemoryInfo bpi0{};
  bpi0.sType = VK_STRUCTURE_TYPE_BIND_IMAGE_PLANE_MEMORY_INFO;
  bpi0.planeAspect = VK_IMAGE_ASPECT_PLANE_0_BIT;
  VkBindImagePlaneMemoryInfo bpi1{};
  bpi1.sType = VK_STRUCTURE_TYPE_BIND_IMAGE_PLANE_MEMORY_INFO;
  bpi1.planeAspect = VK_IMAGE_ASPECT_PLANE_1_BIT;

  VkBindImageMemoryInfo bi[2]{};
  bi[0].sType = VK_STRUCTURE_TYPE_BIND_IMAGE_MEMORY_INFO;
  bi[0].pNext = &bpi0;
  bi[0].image = m_nv12Image;
  bi[0].memory = m_nv12Mem0;
  bi[0].memoryOffset = 0;

  bi[1].sType = VK_STRUCTURE_TYPE_BIND_IMAGE_MEMORY_INFO;
  bi[1].pNext = &bpi1;
  bi[1].image = m_nv12Image;
  bi[1].memory = m_nv12Mem1;
  bi[1].memoryOffset = 0;

  if (!m_fpBindImageMemory2) throw std::runtime_error("vkBindImageMemory2 not available");
  vkCheck(m_fpBindImageMemory2(m_dev, 2, bi), "vkBindImageMemory2 dummy failed");

  VkSamplerYcbcrConversionInfo convInfo{};
  convInfo.sType = VK_STRUCTURE_TYPE_SAMPLER_YCBCR_CONVERSION_INFO;
  convInfo.conversion = m_ycbcrConv;

  VkImageViewCreateInfo iv{};
  iv.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
  iv.pNext = &convInfo;
  iv.image = m_nv12Image;
  iv.viewType = VK_IMAGE_VIEW_TYPE_2D;
  iv.format = VK_FORMAT_G8_B8R8_2PLANE_420_UNORM;
  iv.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  iv.subresourceRange.levelCount = 1;
  iv.subresourceRange.layerCount = 1;

  vkCheck(m_devFns->vkCreateImageView(m_dev, &iv, nullptr, &m_nv12View), "vkCreateImageView dummy nv12 failed");

  // Write descriptors
  VkDescriptorImageInfo di0{};
  di0.sampler = m_videoSampler;
  di0.imageView = m_nv12View;
  di0.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

  VkDescriptorImageInfo di1{};
  di1.sampler = m_maskSampler;
  di1.imageView = m_maskView;
  di1.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

  VkWriteDescriptorSet wds[2]{};
  wds[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
  wds[0].dstSet = m_ds;
  wds[0].dstBinding = 0;
  wds[0].descriptorCount = 1;
  wds[0].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
  wds[0].pImageInfo = &di0;

  wds[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
  wds[1].dstSet = m_ds;
  wds[1].dstBinding = 1;
  wds[1].descriptorCount = 1;
  wds[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
  wds[1].pImageInfo = &di1;

  m_devFns->vkUpdateDescriptorSets(m_dev, 2, wds, 0, nullptr);
}

void VkWarpRenderer::importNv12Dmabuf(const Nv12DmabufFrame& f) {
  // WARNING: DMABUF import is driver + platform specific.
  // For maximum compatibility, you may need VK_EXT_image_drm_format_modifier and explicit plane layouts.
  // Here we implement the "happy path" that works on many Linux iGPU/dGPU drivers with linear NV12.

  destroyNv12Resources();

  // Create ycbcr conversion object + sampler once (lazy)
  if (!m_ycbcrConv) {
    if (!m_fpCreateSamplerYcbcrConversion) {
      throw std::runtime_error("SamplerYcbcrConversion not available");
    }
    VkSamplerYcbcrConversionCreateInfo ci{};
    ci.sType = VK_STRUCTURE_TYPE_SAMPLER_YCBCR_CONVERSION_CREATE_INFO;
    ci.format = VK_FORMAT_G8_B8R8_2PLANE_420_UNORM; // NV12
    ci.ycbcrModel = VK_SAMPLER_YCBCR_MODEL_CONVERSION_YCBCR_709;
    ci.ycbcrRange = VK_SAMPLER_YCBCR_RANGE_ITU_FULL;
    ci.components = { VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY,
                      VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY };
    ci.xChromaOffset = VK_CHROMA_LOCATION_COSITED_EVEN;
    ci.yChromaOffset = VK_CHROMA_LOCATION_COSITED_EVEN;
    ci.chromaFilter = VK_FILTER_LINEAR;
    ci.forceExplicitReconstruction = VK_FALSE;
    vkCheck(m_fpCreateSamplerYcbcrConversion(m_dev, &ci, nullptr, &m_ycbcrConv), "vkCreateSamplerYcbcrConversion failed");

    VkSamplerYcbcrConversionInfo convInfo{};
    convInfo.sType = VK_STRUCTURE_TYPE_SAMPLER_YCBCR_CONVERSION_INFO;
    convInfo.conversion = m_ycbcrConv;

    VkSamplerCreateInfo sc{};
    sc.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    sc.pNext = &convInfo;
    sc.magFilter = VK_FILTER_LINEAR;
    sc.minFilter = VK_FILTER_LINEAR;
    sc.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sc.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sc.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sc.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sc.unnormalizedCoordinates = VK_FALSE;
    vkCheck(m_devFns->vkCreateSampler(m_dev, &sc, nullptr, &m_videoSampler), "vkCreateSampler (ycbcr) failed");
  }

  // Create NV12 image with external memory
  VkExternalMemoryImageCreateInfo ext{};
  ext.sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO;

// Optional: if dmabuf has a non-linear DRM modifier, we must create the image with
// VK_IMAGE_TILING_DRM_FORMAT_MODIFIER_EXT and explicit plane layouts.
VkImageDrmFormatModifierExplicitCreateInfoEXT drmInfo{};
drmInfo.sType = VK_STRUCTURE_TYPE_IMAGE_DRM_FORMAT_MODIFIER_EXPLICIT_CREATE_INFO_EXT;
VkSubresourceLayout drmPlanes[2]{};
bool useDrmModifier = false;
if (f.has_drm_modifier && f.drm_modifier != 0) {
  drmInfo.drmFormatModifier = f.drm_modifier;
  drmInfo.drmFormatModifierPlaneCount = 2;
  drmPlanes[0].offset = f.offset_plane0;
  drmPlanes[0].rowPitch = f.stride_plane0;
  drmPlanes[1].offset = f.offset_plane1;
  drmPlanes[1].rowPitch = f.stride_plane1;
  drmInfo.pPlaneLayouts = drmPlanes;
  // chain: ext.pNext -> drmInfo
  ext.pNext = &drmInfo;
  useDrmModifier = true;
}

  ext.handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT;

  VkImageCreateInfo ic{};
  ic.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
  ic.pNext = &ext;
  ic.imageType = VK_IMAGE_TYPE_2D;
  ic.format = VK_FORMAT_G8_B8R8_2PLANE_420_UNORM;
  ic.extent.width = (uint32_t)f.width;
  ic.extent.height = (uint32_t)f.height;
  ic.extent.depth = 1;
  ic.mipLevels = 1;
  ic.arrayLayers = 1;
  ic.samples = VK_SAMPLE_COUNT_1_BIT;
  ic.tiling = useDrmModifier ? VK_IMAGE_TILING_DRM_FORMAT_MODIFIER_EXT : VK_IMAGE_TILING_OPTIMAL;
  ic.usage = VK_IMAGE_USAGE_SAMPLED_BIT;
  ic.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  ic.flags = VK_IMAGE_CREATE_DISJOINT_BIT; // multi-plane

  vkCheck(m_devFns->vkCreateImage(m_dev, &ic, nullptr, &m_nv12Image), "vkCreateImage nv12 failed");

  // Allocate memory for each plane from dmabuf fds (dup ownership note below)
  VkMemoryRequirements2 mr2{};
  mr2.sType = VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2;
  VkImageMemoryRequirementsInfo2 imr{};
  imr.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_REQUIREMENTS_INFO_2;
  imr.image = m_nv12Image;

  VkImagePlaneMemoryRequirementsInfo plane0{};
  plane0.sType = VK_STRUCTURE_TYPE_IMAGE_PLANE_MEMORY_REQUIREMENTS_INFO;
  plane0.planeAspect = VK_IMAGE_ASPECT_PLANE_0_BIT;
  imr.pNext = &plane0;
  if (!m_fpGetImageMemoryRequirements2) throw std::runtime_error("vkGetImageMemoryRequirements2 not available");
  m_fpGetImageMemoryRequirements2(m_dev, &imr, &mr2);

  VkImportMemoryFdInfoKHR imp0{};
  imp0.sType = VK_STRUCTURE_TYPE_IMPORT_MEMORY_FD_INFO_KHR;
  imp0.handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT;
  imp0.fd = f.fd_plane0; // IMPORTANT: Vulkan takes ownership of fd (do NOT close it after)
  VkMemoryAllocateInfo ma0{};
  ma0.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
  ma0.pNext = &imp0;
  ma0.allocationSize = mr2.memoryRequirements.size;
  ma0.memoryTypeIndex = findMemoryType(mr2.memoryRequirements.memoryTypeBits, 0);
  vkCheck(m_devFns->vkAllocateMemory(m_dev, &ma0, nullptr, &m_nv12Mem0), "vkAllocateMemory plane0 failed");

  VkImagePlaneMemoryRequirementsInfo plane1{};
  plane1.sType = VK_STRUCTURE_TYPE_IMAGE_PLANE_MEMORY_REQUIREMENTS_INFO;
  plane1.planeAspect = VK_IMAGE_ASPECT_PLANE_1_BIT;
  imr.pNext = &plane1;
  m_fpGetImageMemoryRequirements2(m_dev, &imr, &mr2);

  VkImportMemoryFdInfoKHR imp1{};
  imp1.sType = VK_STRUCTURE_TYPE_IMPORT_MEMORY_FD_INFO_KHR;
  imp1.handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT;
  imp1.fd = f.fd_plane1; // ownership transferred
  VkMemoryAllocateInfo ma1{};
  ma1.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
  ma1.pNext = &imp1;
  ma1.allocationSize = mr2.memoryRequirements.size;
  ma1.memoryTypeIndex = findMemoryType(mr2.memoryRequirements.memoryTypeBits, 0);
  vkCheck(m_devFns->vkAllocateMemory(m_dev, &ma1, nullptr, &m_nv12Mem1), "vkAllocateMemory plane1 failed");

  // Bind plane memories with offsets
  VkBindImagePlaneMemoryInfo bpi0{};
  bpi0.sType = VK_STRUCTURE_TYPE_BIND_IMAGE_PLANE_MEMORY_INFO;
  bpi0.planeAspect = VK_IMAGE_ASPECT_PLANE_0_BIT;
  VkBindImagePlaneMemoryInfo bpi1{};
  bpi1.sType = VK_STRUCTURE_TYPE_BIND_IMAGE_PLANE_MEMORY_INFO;
  bpi1.planeAspect = VK_IMAGE_ASPECT_PLANE_1_BIT;

  VkBindImageMemoryInfo bi[2]{};
  bi[0].sType = VK_STRUCTURE_TYPE_BIND_IMAGE_MEMORY_INFO;
  bi[0].pNext = &bpi0;
  bi[0].image = m_nv12Image;
  bi[0].memory = m_nv12Mem0;
  bi[0].memoryOffset = f.offset_plane0;

  bi[1].sType = VK_STRUCTURE_TYPE_BIND_IMAGE_MEMORY_INFO;
  bi[1].pNext = &bpi1;
  bi[1].image = m_nv12Image;
  bi[1].memory = m_nv12Mem1;
  bi[1].memoryOffset = f.offset_plane1;

  if (!m_fpBindImageMemory2) throw std::runtime_error("vkBindImageMemory2 not available");
  vkCheck(m_fpBindImageMemory2(m_dev, 2, bi), "vkBindImageMemory2 failed");

  // Create view with ycbcr conversion info
  VkSamplerYcbcrConversionInfo convInfo{};
  convInfo.sType = VK_STRUCTURE_TYPE_SAMPLER_YCBCR_CONVERSION_INFO;
  convInfo.conversion = m_ycbcrConv;

  VkImageViewCreateInfo iv{};
  iv.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
  iv.pNext = &convInfo;
  iv.image = m_nv12Image;
  iv.viewType = VK_IMAGE_VIEW_TYPE_2D;
  iv.format = VK_FORMAT_G8_B8R8_2PLANE_420_UNORM;
  iv.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  iv.subresourceRange.levelCount = 1;
  iv.subresourceRange.layerCount = 1;

  vkCheck(m_devFns->vkCreateImageView(m_dev, &iv, nullptr, &m_nv12View), "vkCreateImageView nv12 failed");

  // Update descriptors
  VkDescriptorImageInfo di0{};
  di0.sampler = m_videoSampler;
  di0.imageView = m_nv12View;
  di0.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

  VkDescriptorImageInfo di1{};
  di1.sampler = m_maskSampler;
  di1.imageView = m_maskView;
  di1.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

  VkWriteDescriptorSet wds[2]{};
  wds[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
  wds[0].dstSet = m_ds;
  wds[0].dstBinding = 0;
  wds[0].descriptorCount = 1;
  wds[0].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
  wds[0].pImageInfo = &di0;

  wds[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
  wds[1].dstSet = m_ds;
  wds[1].dstBinding = 1;
  wds[1].descriptorCount = 1;
  wds[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
  wds[1].pImageInfo = &di1;

  m_devFns->vkUpdateDescriptorSets(m_dev, 2, wds, 0, nullptr);
}

} // namespace runtime_vk
