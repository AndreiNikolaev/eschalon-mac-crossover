#include "dxvk_barrier.h"
#include "dxvk_buffer.h"
#include "dxvk_device.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>

namespace dxvk {
  
  DxvkBuffer::DxvkBuffer(
          DxvkDevice*           device,
    const DxvkBufferCreateInfo& createInfo,
          DxvkMemoryAllocator&  memAlloc,
          VkMemoryPropertyFlags memFlags)
  : m_device        (device),
    m_info          (createInfo),
    m_memAlloc      (&memAlloc),
    m_memFlags      (memFlags) {
    // Align slices so that we don't violate any alignment
    // requirements imposed by the Vulkan device/driver
    VkDeviceSize sliceAlignment = computeSliceAlignment();
    m_physSliceLength = createInfo.size;
    m_physSliceStride = align(createInfo.size, sliceAlignment);
    m_physSliceCount  = std::max<VkDeviceSize>(1, 256 / m_physSliceStride);

    // Limit size of multi-slice buffers to reduce fragmentation
    constexpr VkDeviceSize MaxBufferSize = 256 << 10;

    m_physSliceMaxCount = MaxBufferSize >= m_physSliceStride
      ? MaxBufferSize / m_physSliceStride
      : 1;

    // Allocate the initial set of buffer slices. Only clear
    // buffer memory if there is more than one slice, since
    // we expect the client api to initialize the first slice.
    m_buffer = allocBuffer(m_physSliceCount, m_physSliceCount > 1);

    DxvkBufferSliceHandle slice;
    slice.handle = m_buffer.buffer;
    slice.offset = 0;
    slice.length = m_physSliceLength;
    slice.mapPtr = m_buffer.memory.mapPtr(0);

    m_physSlice = slice;
    m_lazyAlloc = m_physSliceCount > 1;
  }


  DxvkBuffer::~DxvkBuffer() {
    auto vkd = m_device->vkd();

    for (const auto& buffer : m_buffers)
      vkd->vkDestroyBuffer(vkd->device(), buffer.buffer, nullptr);
    vkd->vkDestroyBuffer(vkd->device(), m_buffer.buffer, nullptr);

    for (auto& buffer : m_buffers)
      buffer = DxvkBufferHandle();

    DxvkBufferHandle buffer = std::exchange(m_buffer, DxvkBufferHandle());

    // Imported host pages stay live until the Vulkan buffer and its memory
    // handle have been destroyed. GPU retirement is governed by the normal
    // command-list tracker before this buffer destructor is reached.
    if (m_importedHostPointer != nullptr)
      m_memAlloc->freeImportedHostPointer(m_importedHostPointer);

    for (auto& entry : m_importedBuffers)
      m_memAlloc->freeImportedHostPointer(entry.hostPointer);

    const uint32_t importedCount = (m_importedHostPointer != nullptr ? 1 : 0)
      + uint32_t(m_importedBuffers.size());
    if (importedCount != 0) {
      static std::atomic<uint32_t> releases = 0;
      releases.fetch_add(importedCount, std::memory_order_relaxed);
      Logger::warn(str::format("AM host_release count=", importedCount));
    }
  }
  
  
  DxvkBufferHandle DxvkBuffer::allocBuffer(VkDeviceSize sliceCount, bool clear) {
    const bool profile = env::getEnvVar("DXVK_LOG_UPLOAD_STAGES") == "1"
                      && (m_memFlags & (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                        VK_MEMORY_PROPERTY_HOST_CACHED_BIT)) ==
                         (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                          VK_MEMORY_PROPERTY_HOST_CACHED_BIT);
    const auto totalStart = std::chrono::high_resolution_clock::now();
    const auto elapsedUs = [](std::chrono::high_resolution_clock::time_point start) {
      return uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::high_resolution_clock::now() - start).count());
    };

    auto vkd = m_device->vkd();

    VkBufferCreateInfo info;
    info.sType                 = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    info.pNext                 = nullptr;
    info.flags                 = 0;
    info.size                  = m_physSliceStride * sliceCount;
    info.usage                 = m_info.usage;
    info.sharingMode           = VK_SHARING_MODE_EXCLUSIVE;
    info.queueFamilyIndexCount = 0;
    info.pQueueFamilyIndices   = nullptr;
    
    DxvkBufferHandle handle;

    const auto vkCreateStart = std::chrono::high_resolution_clock::now();
    if (vkd->vkCreateBuffer(vkd->device(),
          &info, nullptr, &handle.buffer) != VK_SUCCESS) {
      throw DxvkError(str::format(
        "DxvkBuffer: Failed to create buffer:"
        "\n  size:  ", info.size,
        "\n  usage: ", info.usage));
    }
    const uint64_t vkCreateUs = elapsedUs(vkCreateStart);

    VkMemoryDedicatedRequirements dedicatedRequirements;
    dedicatedRequirements.sType                       = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS;
    dedicatedRequirements.pNext                       = VK_NULL_HANDLE;
    dedicatedRequirements.prefersDedicatedAllocation  = VK_FALSE;
    dedicatedRequirements.requiresDedicatedAllocation = VK_FALSE;
    
    VkMemoryRequirements2 memReq;
    memReq.sType = VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2;
    memReq.pNext = &dedicatedRequirements;
    
    VkBufferMemoryRequirementsInfo2 memReqInfo;
    memReqInfo.sType  = VK_STRUCTURE_TYPE_BUFFER_MEMORY_REQUIREMENTS_INFO_2;
    memReqInfo.buffer = handle.buffer;
    memReqInfo.pNext  = VK_NULL_HANDLE;
    
    VkMemoryDedicatedAllocateInfo dedMemoryAllocInfo;
    dedMemoryAllocInfo.sType  = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO;
    dedMemoryAllocInfo.pNext  = VK_NULL_HANDLE;
    dedMemoryAllocInfo.buffer = handle.buffer;
    dedMemoryAllocInfo.image  = VK_NULL_HANDLE;

    const auto requirementsStart = std::chrono::high_resolution_clock::now();
    vkd->vkGetBufferMemoryRequirements2(
       vkd->device(), &memReqInfo, &memReq);
    const uint64_t requirementsUs = elapsedUs(requirementsStart);

    // Use high memory priority for GPU-writable resources
    bool isGpuWritable = (m_info.access & (
      VK_ACCESS_SHADER_WRITE_BIT |
      VK_ACCESS_TRANSFORM_FEEDBACK_WRITE_BIT_EXT)) != 0;

    DxvkMemoryFlags hints(DxvkMemoryFlag::GpuReadable);

    if (isGpuWritable)
      hints.set(DxvkMemoryFlag::GpuWritable);

    // Staging buffers that can't even be used as a transfer destinations
    // are likely short-lived, so we should put them on a separate memory
    // pool in order to avoid fragmentation
    if ((DxvkBarrierSet::getAccessTypes(m_info.access) == DxvkAccess::Read)
     && (m_info.usage & VK_BUFFER_USAGE_TRANSFER_SRC_BIT))
      hints.set(DxvkMemoryFlag::Transient);

    void* hostPointer = nullptr;
    bool importedHostMemory = false;

    const bool tryHostImport = m_info.importHostMemory
      && m_device->extensions().extExternalMemoryHost;
    const auto importStart = std::chrono::high_resolution_clock::now();

    if (tryHostImport) {
      hostPointer = VirtualAlloc(nullptr, info.size,
        MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);

      if (hostPointer != nullptr) {
        importedHostMemory = m_memAlloc->allocateImportedHostMemory(
          &memReq.memoryRequirements, dedicatedRequirements, dedMemoryAllocInfo,
          m_memFlags, hostPointer, &handle.memory);
      }

      if (!importedHostMemory) {
        if (hostPointer != nullptr)
          m_memAlloc->freeImportedHostPointer(hostPointer);
        hostPointer = nullptr;

        static std::atomic<uint32_t> failures = 0;
        if (failures.fetch_add(1, std::memory_order_relaxed) < 16)
          Logger::warn(str::format("AM host_import fallback size=", info.size));
      }

      static std::atomic<uint32_t> attempts = 0;
      if (attempts.fetch_add(1, std::memory_order_relaxed) < 256) {
        Logger::warn(str::format("AM host_import success=", importedHostMemory,
          " elapsed_us=", elapsedUs(importStart), " size=", info.size,
          " req_size=", memReq.memoryRequirements.size,
          " req_alignment=", memReq.memoryRequirements.alignment));
      }
    }

    // Ask driver whether we should be using a dedicated allocation
    const auto allocStart = std::chrono::high_resolution_clock::now();
    if (!importedHostMemory) {
      handle.memory = m_memAlloc->alloc(&memReq.memoryRequirements,
        dedicatedRequirements, dedMemoryAllocInfo, m_memFlags, hints);
    }
    const uint64_t allocUs = elapsedUs(allocStart);

    const auto bindStart = std::chrono::high_resolution_clock::now();
    if (vkd->vkBindBufferMemory(vkd->device(), handle.buffer,
        handle.memory.memory(), handle.memory.offset()) != VK_SUCCESS) {
      if (importedHostMemory)
        m_memAlloc->freeImportedHostPointer(hostPointer);
      throw DxvkError("DxvkBuffer: Failed to bind device memory");
    }
    const uint64_t bindUs = elapsedUs(bindStart);

    const auto clearStart = std::chrono::high_resolution_clock::now();
    if (clear && (m_memFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT))
      std::memset(handle.memory.mapPtr(0), 0, info.size);
    const uint64_t clearUs = elapsedUs(clearStart);

    const uint64_t totalUs = elapsedUs(totalStart);
    static std::atomic<uint32_t> records = 0;
    if (profile && totalUs >= 10000
     && records.fetch_add(1, std::memory_order_relaxed) < 128) {
      Logger::warn(str::format("AI vk_buffer total_us=", totalUs,
        " vk_create_us=", vkCreateUs, " requirements_us=", requirementsUs,
        " alloc_us=", allocUs, " bind_us=", bindUs, " clear_us=", clearUs,
        " size=", info.size, " slices=", sliceCount, " stride=", m_physSliceStride,
        " mem_flags=", m_memFlags, " host_import=", importedHostMemory));
    }

    if (importedHostMemory) {
      if (m_buffer.buffer == VK_NULL_HANDLE)
        m_importedHostPointer = hostPointer;
      else
        m_importedBuffers.push_back({ handle.buffer, hostPointer });
    }

    return handle;
  }


  VkDeviceSize DxvkBuffer::computeSliceAlignment() const {
    const auto& devInfo = m_device->properties().core.properties;

    VkDeviceSize result = sizeof(uint32_t);

    if (m_info.usage & VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT)
      result = std::max(result, devInfo.limits.minUniformBufferOffsetAlignment);

    if (m_info.usage & VK_BUFFER_USAGE_STORAGE_BUFFER_BIT)
      result = std::max(result, devInfo.limits.minStorageBufferOffsetAlignment);

    if (m_info.usage & (VK_BUFFER_USAGE_STORAGE_TEXEL_BUFFER_BIT | VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT)) {
      result = std::max(result, devInfo.limits.minTexelBufferOffsetAlignment);
      result = std::max(result, VkDeviceSize(16));
    }

    if (m_info.usage & (VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT)
     && m_info.size > (devInfo.limits.optimalBufferCopyOffsetAlignment / 2))
      result = std::max(result, devInfo.limits.optimalBufferCopyOffsetAlignment);

    // For some reason, Warhammer Chaosbane breaks otherwise
    if (m_info.usage & (VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT))
      result = std::max(result, VkDeviceSize(256));

    if (m_memFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) {
      result = std::max(result, devInfo.limits.nonCoherentAtomSize);
      result = std::max(result, VkDeviceSize(64));
    }

    return result;
  }



  
  DxvkBufferView::DxvkBufferView(
    const Rc<vk::DeviceFn>&         vkd,
    const Rc<DxvkBuffer>&           buffer,
    const DxvkBufferViewCreateInfo& info)
  : m_vkd(vkd), m_info(info), m_buffer(buffer),
    m_bufferSlice (getSliceHandle()),
    m_bufferView  (createBufferView(m_bufferSlice)) {
    
  }
  
  
  DxvkBufferView::~DxvkBufferView() {
    if (m_views.empty()) {
      m_vkd->vkDestroyBufferView(
        m_vkd->device(), m_bufferView, nullptr);
    } else {
      for (const auto& pair : m_views) {
        m_vkd->vkDestroyBufferView(
          m_vkd->device(), pair.second, nullptr);
      }
    }
  }
  
  
  VkBufferView DxvkBufferView::createBufferView(
    const DxvkBufferSliceHandle& slice) {
    VkBufferViewCreateInfo viewInfo;
    viewInfo.sType  = VK_STRUCTURE_TYPE_BUFFER_VIEW_CREATE_INFO;
    viewInfo.pNext  = nullptr;
    viewInfo.flags  = 0;
    viewInfo.buffer = slice.handle;
    viewInfo.format = m_info.format;
    viewInfo.offset = slice.offset;
    viewInfo.range  = slice.length;
    
    VkBufferView result = VK_NULL_HANDLE;

    if (m_vkd->vkCreateBufferView(m_vkd->device(),
          &viewInfo, nullptr, &result) != VK_SUCCESS) {
      throw DxvkError(str::format(
        "DxvkBufferView: Failed to create buffer view:",
        "\n  Offset: ", viewInfo.offset,
        "\n  Range:  ", viewInfo.range,
        "\n  Format: ", viewInfo.format));
    }

    return result;
  }


  void DxvkBufferView::updateBufferView(
    const DxvkBufferSliceHandle& slice) {
    if (m_views.empty())
      m_views.insert({ m_bufferSlice, m_bufferView });
    
    m_bufferSlice = slice;
    
    auto entry = m_views.find(slice);
    if (entry != m_views.end()) {
      m_bufferView = entry->second;
    } else {
      m_bufferView = createBufferView(m_bufferSlice);
      m_views.insert({ m_bufferSlice, m_bufferView });
    }
  }
  
  
  DxvkBufferTracker:: DxvkBufferTracker() { }
  DxvkBufferTracker::~DxvkBufferTracker() { }
  
  
  void DxvkBufferTracker::reset() {
    std::sort(m_entries.begin(), m_entries.end(),
      [] (const Entry& a, const Entry& b) {
        return a.slice.handle < b.slice.handle;
      });

    for (const auto& e : m_entries)
      e.buffer->freeSlice(e.slice);
      
    m_entries.clear();
  }
  
}