// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run
//
// Opt-in header-only CUDA <-> OpenGL interop helpers for updating Polyscope ManagedBuffers on the GPU.
// Not included by polyscope.h; include in CUDA translation units and link against CUDA::cudart.
//
// Primary functions (in namespace polyscope::cuda):
//   - updateBuffer(buf, dPtr, count)   : async D2D copy into an attribute or 2D/3D texture ManagedBuffer
//   - mapBuffer<DevT>(buf[, count])    : RAII zero-copy R/W device pointer for CUDA kernels (attributes)
//   - mapTexture2D(buf)                : RAII zero-copy cudaSurfaceObject_t / cudaArray_t (2D textures)
//
// Example:
//   // Copy from an existing CUDA array:
//   polyscope::cuda::updateBuffer(mesh->faces, dFaces, nFaces);
//
//   // Or write directly into Polyscope's VBO from a kernel (auto-unmaps on scope exit):
//   {
//     auto verts = polyscope::cuda::mapBuffer<float3>(mesh->vertices);
//     myKernel<<<blocks, threads>>>(verts.data(), verts.size());
//   }
//
// Note: GL resource registrations are cached internally (and automatically invalidated before reallocation or
// destruction), so per-frame updates only map/unmap. 2D/3D texture interop supports 1/2/4-channel formats (not RGB32F).

#pragma once

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#if defined(__arm__) || defined(__aarch64__)
#ifndef GL_VERSION
#include <GL/gl.h>
#endif
#endif

#include <cuda_gl_interop.h>
#include <cuda_runtime.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <utility>

#include "polyscope/messages.h"
#include "polyscope/render/managed_buffer.h"

namespace polyscope {
namespace cuda {

namespace detail {

inline void checkCudaError(cudaError_t err, const char* context) {
  if (err != cudaSuccess) {
    polyscope::exception(std::string("CUDA interop error in ") + context + ": " + cudaGetErrorString(err));
  }
}

inline void checkCudaGLRegisterError(cudaError_t err, const char* context) {
  if (err == cudaSuccess) return;
  std::string msg = std::string("CUDA interop error in ") + context + ": " + cudaGetErrorString(err);
  std::string vendor = render::getRenderEngineVendorName();
  std::string renderer = render::getRenderEngineRendererName();
  if (!vendor.empty()) {
    std::string vendorLower = vendor;
    std::transform(vendorLower.begin(), vendorLower.end(), vendorLower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (vendorLower.find("nvidia") == std::string::npos) {
      std::string rendererLower = renderer;
      std::transform(rendererLower.begin(), rendererLower.end(), rendererLower.begin(),
                     [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      msg += "\n  Active OpenGL context is '" + vendor + (renderer.empty() ? "" : " / " + renderer) +
             "', not an NVIDIA OpenGL context. CUDA-OpenGL interop requires OpenGL to be running on the NVIDIA driver.";
      if (rendererLower.find("d3d12") != std::string::npos) {
        msg += " CUDA-OpenGL interop is not supported under WSL2 (where OpenGL runs via Mesa D3D12 rather than the "
               "NVIDIA driver); use native Windows or native Linux instead.";
      } else if (render::getRenderEngineBackendName() == "openGL3_egl") {
        msg += " A common cause on headless Linux servers is EGL falling back to Mesa when NVIDIA's OpenGL/EGL "
               "userspace libraries (e.g. libnvidia-gl-<driver_version> providing "
               "/usr/share/glvnd/egl_vendor.d/10_nvidia.json) are not installed.";
      }
    }
  }
  polyscope::exception(msg);
}

template <typename DevT, typename T>
struct ResolveDeviceType {
  using type = typename std::conditional<std::is_void<DevT>::value, T, DevT>::type;
};

// Caches cudaGraphicsResource_t registrations keyed by ManagedBuffer::uniqueID,
// automatically unregistering via ManagedBufferBase's invalidation callback before realloc/destroy.
class ResourceCache {
public:
  struct Entry {
    cudaGraphicsResource_t resource = nullptr;
    uint32_t nativeID = 0;
    unsigned int registerFlags = 0;
    unsigned int glTarget = 0; // 0 for buffer, GL_TEXTURE_2D or GL_TEXTURE_3D for textures
  };

  ResourceCache() {
    callbackID_ =
        render::ManagedBufferBase::addDeviceBufferInvalidationCallback([this](uint64_t uid) { invalidate(uid); });
  }

  ~ResourceCache() {
    render::ManagedBufferBase::removeDeviceBufferInvalidationCallback(callbackID_);
    clear();
  }

  ResourceCache(const ResourceCache&) = delete;
  ResourceCache& operator=(const ResourceCache&) = delete;

  cudaGraphicsResource_t getOrRegisterBuffer(uint64_t uniqueID, uint32_t nativeID, unsigned int flags) {
    auto it = entries_.find(uniqueID);
    if (it != entries_.end()) {
      if (it->second.glTarget == 0 && it->second.nativeID == nativeID && it->second.registerFlags == flags) {
        return it->second.resource;
      }
      unregisterEntry(it->second);
      entries_.erase(it);
    }

    cudaGraphicsResource_t res = nullptr;
    checkCudaGLRegisterError(cudaGraphicsGLRegisterBuffer(&res, nativeID, flags), "cudaGraphicsGLRegisterBuffer");
    entries_[uniqueID] = Entry{res, nativeID, flags, 0};
    return res;
  }

  cudaGraphicsResource_t getOrRegisterTexture(uint64_t uniqueID, uint32_t nativeID, unsigned int glTarget,
                                              unsigned int flags) {
    auto it = entries_.find(uniqueID);
    if (it != entries_.end()) {
      if (it->second.glTarget == glTarget && it->second.nativeID == nativeID && it->second.registerFlags == flags) {
        return it->second.resource;
      }
      unregisterEntry(it->second);
      entries_.erase(it);
    }

    cudaGraphicsResource_t res = nullptr;
    checkCudaGLRegisterError(cudaGraphicsGLRegisterImage(&res, nativeID, glTarget, flags),
                             "cudaGraphicsGLRegisterImage");
    entries_[uniqueID] = Entry{res, nativeID, flags, glTarget};
    return res;
  }

  void invalidate(uint64_t uniqueID) {
    auto it = entries_.find(uniqueID);
    if (it == entries_.end()) return;
    Entry entry = it->second;
    entries_.erase(it);
    unregisterEntry(entry);
  }

  void clear() {
    auto old = std::move(entries_);
    entries_.clear();
    for (auto& kv : old) {
      unregisterEntry(kv.second);
    }
  }

private:
  static void unregisterEntry(const Entry& entry) {
    if (entry.resource != nullptr) {
      cudaGraphicsUnregisterResource(entry.resource);
    }
  }

  std::unordered_map<uint64_t, Entry> entries_;
  uint64_t callbackID_ = 0;
};

inline ResourceCache& getResourceCache() {
  static ResourceCache cache;
  return cache;
}

inline void registerAndMapAttributeBuffer(uint64_t uniqueID, uint32_t nativeID, size_t requiredBytes,
                                          cudaStream_t stream, const std::string& bufName,
                                          cudaGraphicsResource_t& outResource, void*& outPtr) {
  cudaGraphicsResource_t res =
      getResourceCache().getOrRegisterBuffer(uniqueID, nativeID, cudaGraphicsRegisterFlagsNone);

  checkCudaError(cudaGraphicsMapResources(1, &res, stream), "cudaGraphicsMapResources");

  void* rawPtr = nullptr;
  size_t mappedBytes = 0;
  cudaError_t err = cudaGraphicsResourceGetMappedPointer(&rawPtr, &mappedBytes, res);
  if (err != cudaSuccess) {
    cudaGraphicsUnmapResources(1, &res, stream);
    checkCudaError(err, "cudaGraphicsResourceGetMappedPointer");
  }

  if (mappedBytes < requiredBytes) {
    cudaGraphicsUnmapResources(1, &res, stream);
    polyscope::exception("polyscope::cuda: mapped OpenGL buffer size (" + std::to_string(mappedBytes) +
                         " bytes) is smaller than required (" + std::to_string(requiredBytes) + " bytes) for buffer '" +
                         bufName + "'");
  }

  outResource = res;
  outPtr = rawPtr;
}

inline void checkTextureFormatForCUDA(TextureFormat fmt, const std::string& bufName) {
  if (fmt == TextureFormat::RGB8 || fmt == TextureFormat::RGB16F || fmt == TextureFormat::RGB32F) {
    polyscope::exception(
        "polyscope::cuda: 3-channel RGB textures (buffer '" + bufName +
        "') are not supported for direct CUDA-OpenGL interop. Consider using a 4-channel RGBA variant (e.g. "
        "ColorAlphaImageQuantity or RawColorAlphaRenderImageQuantity) instead.");
  }
}

inline void registerAndMapTexture2D(uint64_t uniqueID, uint32_t nativeID, unsigned int registerFlags,
                                    uint32_t expectedWidth, uint32_t expectedHeight, size_t expectedTexelBytes,
                                    cudaStream_t stream, const std::string& bufName,
                                    cudaGraphicsResource_t& outResource, cudaArray_t& outArray) {
  cudaGraphicsResource_t res =
      getResourceCache().getOrRegisterTexture(uniqueID, nativeID, GL_TEXTURE_2D, registerFlags);

  checkCudaError(cudaGraphicsMapResources(1, &res, stream), "cudaGraphicsMapResources");

  cudaArray_t cuArr = nullptr;
  cudaError_t err = cudaGraphicsSubResourceGetMappedArray(&cuArr, res, 0, 0);
  if (err != cudaSuccess) {
    cudaGraphicsUnmapResources(1, &res, stream);
    checkCudaError(err, "cudaGraphicsSubResourceGetMappedArray");
  }

  cudaChannelFormatDesc desc;
  cudaExtent extent;
  unsigned int arrFlags = 0;
  err = cudaArrayGetInfo(&desc, &extent, &arrFlags, cuArr);
  if (err != cudaSuccess) {
    cudaGraphicsUnmapResources(1, &res, stream);
    checkCudaError(err, "cudaArrayGetInfo");
  }

  size_t actualTexelBytes = static_cast<size_t>(desc.x + desc.y + desc.z + desc.w) / 8;
  if (extent.width != expectedWidth || extent.height != expectedHeight || actualTexelBytes != expectedTexelBytes) {
    cudaGraphicsUnmapResources(1, &res, stream);
    polyscope::exception("polyscope::cuda: mapped 2D texture mismatch on buffer '" + bufName + "': texture is " +
                         std::to_string(extent.width) + "x" + std::to_string(extent.height) + " (" +
                         std::to_string(actualTexelBytes) + " B/texel), expected " + std::to_string(expectedWidth) +
                         "x" + std::to_string(expectedHeight) + " (" + std::to_string(expectedTexelBytes) +
                         " B/texel)");
  }

  outResource = res;
  outArray = cuArr;
}

} // namespace detail


// Move-only RAII guard for a CUDA-mapped attribute buffer.
// Unmaps and calls markDeviceBufferUpdated() on destruction or unmap().
template <typename DevT>
class MappedDeviceBuffer {
public:
  MappedDeviceBuffer() = default;

  MappedDeviceBuffer(render::ManagedBufferBase* buffer, cudaGraphicsResource_t resource, DevT* ptr, size_t count,
                     cudaStream_t stream)
      : buffer_(buffer), resource_(resource), ptr_(ptr), count_(count), stream_(stream), active_(true) {}

  ~MappedDeviceBuffer() {
    if (!active_) return;
    cudaGraphicsResource_t res = resource_;
    render::ManagedBufferBase* buf = buffer_;
    cudaStream_t st = stream_;
    resetState();

    if (res != nullptr) {
      cudaError_t err = cudaGraphicsUnmapResources(1, &res, st);
      if (err != cudaSuccess) {
        polyscope::warning(std::string("CUDA interop error in cudaGraphicsUnmapResources: ") + cudaGetErrorString(err));
      }
    }
    if (buf != nullptr) {
      try {
        buf->markDeviceBufferUpdated();
      } catch (...) {
      }
    }
  }

  MappedDeviceBuffer(const MappedDeviceBuffer&) = delete;
  MappedDeviceBuffer& operator=(const MappedDeviceBuffer&) = delete;

  MappedDeviceBuffer(MappedDeviceBuffer&& other) noexcept
      : buffer_(other.buffer_), resource_(other.resource_), ptr_(other.ptr_), count_(other.count_),
        stream_(other.stream_), active_(other.active_) {
    other.resetState();
  }

  MappedDeviceBuffer& operator=(MappedDeviceBuffer&& other) noexcept {
    if (this != &other) {
      if (active_) {
        MappedDeviceBuffer tmp(std::move(*this));
      }
      buffer_ = other.buffer_;
      resource_ = other.resource_;
      ptr_ = other.ptr_;
      count_ = other.count_;
      stream_ = other.stream_;
      active_ = other.active_;
      other.resetState();
    }
    return *this;
  }

  DevT* data() const { return ptr_; }
  size_t size() const { return count_; }
  size_t sizeInBytes() const { return count_ * sizeof(DevT); }
  bool empty() const { return count_ == 0; }
  explicit operator bool() const { return ptr_ != nullptr; }

  // Explicit unmap (propagates CUDA errors as exceptions).
  void unmap() {
    if (!active_) return;
    cudaGraphicsResource_t res = resource_;
    render::ManagedBufferBase* buf = buffer_;
    cudaStream_t st = stream_;
    resetState();

    if (res != nullptr) {
      detail::checkCudaError(cudaGraphicsUnmapResources(1, &res, st), "cudaGraphicsUnmapResources");
    }
    if (buf != nullptr) {
      buf->markDeviceBufferUpdated();
    }
  }

private:
  void resetState() noexcept {
    buffer_ = nullptr;
    resource_ = nullptr;
    ptr_ = nullptr;
    count_ = 0;
    stream_ = 0;
    active_ = false;
  }

  render::ManagedBufferBase* buffer_ = nullptr;
  cudaGraphicsResource_t resource_ = nullptr;
  DevT* ptr_ = nullptr;
  size_t count_ = 0;
  cudaStream_t stream_ = 0;
  bool active_ = false;
};


// Move-only RAII guard for a CUDA-mapped 2D texture (exposes cudaSurfaceObject_t and cudaArray_t).
// Destroys the surface object, unmaps, and calls markDeviceBufferUpdated() on scope exit.
class MappedDeviceTexture2D {
public:
  MappedDeviceTexture2D() = default;

  MappedDeviceTexture2D(render::ManagedBufferBase* buffer, cudaGraphicsResource_t resource, cudaArray_t array,
                        cudaSurfaceObject_t surface, uint32_t width, uint32_t height, cudaStream_t stream)
      : buffer_(buffer), resource_(resource), array_(array), surface_(surface), width_(width), height_(height),
        stream_(stream), active_(true) {}

  ~MappedDeviceTexture2D() {
    if (!active_) return;
    cudaSurfaceObject_t surf = surface_;
    cudaGraphicsResource_t res = resource_;
    render::ManagedBufferBase* buf = buffer_;
    cudaStream_t st = stream_;
    resetState();

    if (surf != 0) {
      cudaError_t err = cudaDestroySurfaceObject(surf);
      if (err != cudaSuccess) {
        polyscope::warning(std::string("CUDA interop error in cudaDestroySurfaceObject: ") + cudaGetErrorString(err));
      }
    }
    if (res != nullptr) {
      cudaError_t err = cudaGraphicsUnmapResources(1, &res, st);
      if (err != cudaSuccess) {
        polyscope::warning(std::string("CUDA interop error in cudaGraphicsUnmapResources: ") + cudaGetErrorString(err));
      }
    }
    if (buf != nullptr) {
      try {
        buf->markDeviceBufferUpdated();
      } catch (...) {
      }
    }
  }

  MappedDeviceTexture2D(const MappedDeviceTexture2D&) = delete;
  MappedDeviceTexture2D& operator=(const MappedDeviceTexture2D&) = delete;

  MappedDeviceTexture2D(MappedDeviceTexture2D&& other) noexcept
      : buffer_(other.buffer_), resource_(other.resource_), array_(other.array_), surface_(other.surface_),
        width_(other.width_), height_(other.height_), stream_(other.stream_), active_(other.active_) {
    other.resetState();
  }

  MappedDeviceTexture2D& operator=(MappedDeviceTexture2D&& other) noexcept {
    if (this != &other) {
      if (active_) {
        MappedDeviceTexture2D tmp(std::move(*this));
      }
      buffer_ = other.buffer_;
      resource_ = other.resource_;
      array_ = other.array_;
      surface_ = other.surface_;
      width_ = other.width_;
      height_ = other.height_;
      stream_ = other.stream_;
      active_ = other.active_;
      other.resetState();
    }
    return *this;
  }

  cudaSurfaceObject_t surface() const { return surface_; }
  cudaArray_t array() const { return array_; }
  uint32_t width() const { return width_; }
  uint32_t height() const { return height_; }
  bool empty() const { return width_ == 0 || height_ == 0; }
  explicit operator bool() const { return array_ != nullptr; }

  // Explicit unmap (propagates CUDA errors as exceptions).
  void unmap() {
    if (!active_) return;
    cudaSurfaceObject_t surf = surface_;
    cudaGraphicsResource_t res = resource_;
    render::ManagedBufferBase* buf = buffer_;
    cudaStream_t st = stream_;
    resetState();

    cudaError_t surfErr = (surf != 0) ? cudaDestroySurfaceObject(surf) : cudaSuccess;
    cudaError_t unmapErr = (res != nullptr) ? cudaGraphicsUnmapResources(1, &res, st) : cudaSuccess;
    detail::checkCudaError(surfErr, "cudaDestroySurfaceObject");
    detail::checkCudaError(unmapErr, "cudaGraphicsUnmapResources");

    if (buf != nullptr) {
      buf->markDeviceBufferUpdated();
    }
  }

private:
  void resetState() noexcept {
    buffer_ = nullptr;
    resource_ = nullptr;
    array_ = nullptr;
    surface_ = 0;
    width_ = 0;
    height_ = 0;
    stream_ = 0;
    active_ = false;
  }

  render::ManagedBufferBase* buffer_ = nullptr;
  cudaGraphicsResource_t resource_ = nullptr;
  cudaArray_t array_ = nullptr;
  cudaSurfaceObject_t surface_ = 0;
  uint32_t width_ = 0;
  uint32_t height_ = 0;
  cudaStream_t stream_ = 0;
  bool active_ = false;
};


// Map an attribute ManagedBuffer into CUDA for zero-copy read-write access at its current size.
// Returns an RAII MappedDeviceBuffer that auto-unmaps and marks the buffer updated on scope exit.
// Optional `DevT` may be any same-size type (e.g. `float3` for `glm::vec3`, `uint3` for `glm::uvec3`).
// Example: { auto v = ps::cuda::mapBuffer<float3>(mesh->vertices); myKernel<<<...>>>(v.data(), v.size()); }
template <typename DevT = void, typename T>
MappedDeviceBuffer<typename detail::ResolveDeviceType<DevT, T>::type> mapBuffer(render::ManagedBuffer<T>& buf,
                                                                                cudaStream_t stream = 0) {
  using ActualDevT = typename detail::ResolveDeviceType<DevT, T>::type;
  static_assert(sizeof(ActualDevT) == sizeof(T), "polyscope::cuda::mapBuffer: sizeof(DevT) must match sizeof(T) "
                                                 "(e.g. float3 for glm::vec3, uint3 for glm::uvec3).");

  if (buf.getDeviceBufferType() != DeviceBufferType::Attribute) {
    polyscope::exception("polyscope::cuda::mapBuffer() only supports attribute ManagedBuffers (got buffer '" +
                         buf.name + "'). For 2D textures, use mapTexture2D() or updateBuffer().");
  }

  std::shared_ptr<render::AttributeBuffer> attrBuf = buf.getRenderAttributeBuffer();
  size_t count = buf.size();
  if (count == 0) {
    return MappedDeviceBuffer<ActualDevT>(&buf, nullptr, nullptr, 0, stream);
  }

  cudaGraphicsResource_t res = nullptr;
  void* rawPtr = nullptr;
  detail::registerAndMapAttributeBuffer(buf.uniqueID, attrBuf->getNativeBufferID(), count * sizeof(T), stream, buf.name,
                                        res, rawPtr);

  return MappedDeviceBuffer<ActualDevT>(&buf, res, static_cast<ActualDevT*>(rawPtr), count, stream);
}

// Resize (if the buffer allows resizing) and map an attribute ManagedBuffer for `count` elements.
template <typename DevT = void, typename T, typename SizeT,
          typename std::enable_if<std::is_integral<SizeT>::value, int>::type = 0>
MappedDeviceBuffer<typename detail::ResolveDeviceType<DevT, T>::type> mapBuffer(render::ManagedBuffer<T>& buf,
                                                                                SizeT count, cudaStream_t stream = 0) {
  using ActualDevT = typename detail::ResolveDeviceType<DevT, T>::type;
  static_assert(sizeof(ActualDevT) == sizeof(T), "polyscope::cuda::mapBuffer: sizeof(DevT) must match sizeof(T) "
                                                 "(e.g. float3 for glm::vec3, uint3 for glm::uvec3).");

  if (buf.getDeviceBufferType() != DeviceBufferType::Attribute) {
    polyscope::exception("polyscope::cuda::mapBuffer() only supports attribute ManagedBuffers (got buffer '" +
                         buf.name + "'). For 2D textures, use mapTexture2D() or updateBuffer().");
  }

  size_t countSz = static_cast<size_t>(count);
  if (countSz != buf.size() && !buf.getAllowResize()) {
    polyscope::exception("polyscope::cuda::mapBuffer() size mismatch on buffer '" + buf.name + "': expected " +
                         std::to_string(buf.size()) + " elements, got " + std::to_string(countSz) +
                         " (resizing this buffer is not supported).");
  }

  if (countSz != buf.size()) {
    buf.resize(countSz);
  }
  return mapBuffer<DevT>(buf, stream);
}

// Map a 2D texture ManagedBuffer into CUDA for zero-copy read-write access (1/2/4-channel formats only).
// Returns an RAII MappedDeviceTexture2D exposing `.surface()` (cudaSurfaceObject_t for surf2Dread/write)
// and `.array()` (cudaArray_t), auto-cleaning up and marking the buffer updated on scope exit.
// Example: { auto t = ps::cuda::mapTexture2D(img->colors); myKernel<<<...>>>(t.surface(), t.width(), t.height()); }
template <typename T>
MappedDeviceTexture2D mapTexture2D(render::ManagedBuffer<T>& buf, cudaStream_t stream = 0) {
  if (buf.getDeviceBufferType() != DeviceBufferType::Texture2d) {
    polyscope::exception("polyscope::cuda::mapTexture2D() only supports Texture2d ManagedBuffers (got buffer '" +
                         buf.name + "')");
  }

  std::shared_ptr<render::TextureBuffer> texBuf = buf.getRenderTextureBuffer();
  std::array<uint32_t, 3> dims = buf.getTextureSize();
  uint32_t width = dims[0];
  uint32_t height = dims[1];
  if (width == 0 || height == 0) {
    return MappedDeviceTexture2D(&buf, nullptr, nullptr, 0, width, height, stream);
  }

  detail::checkTextureFormatForCUDA(texBuf->getFormat(), buf.name);
  size_t texelBytes = static_cast<size_t>(sizeInBytes(texBuf->getFormat()));
  cudaGraphicsResource_t res = nullptr;
  cudaArray_t cuArr = nullptr;
  detail::registerAndMapTexture2D(buf.uniqueID, texBuf->getNativeBufferID(), cudaGraphicsRegisterFlagsSurfaceLoadStore,
                                  width, height, texelBytes, stream, buf.name, res, cuArr);

  cudaResourceDesc surfDesc;
  std::memset(&surfDesc, 0, sizeof(surfDesc));
  surfDesc.resType = cudaResourceTypeArray;
  surfDesc.res.array.array = cuArr;

  cudaSurfaceObject_t surfObj = 0;
  cudaError_t surfErr = cudaCreateSurfaceObject(&surfObj, &surfDesc);
  if (surfErr != cudaSuccess) {
    cudaGraphicsUnmapResources(1, &res, stream);
    detail::checkCudaError(surfErr, "cudaCreateSurfaceObject");
  }

  return MappedDeviceTexture2D(&buf, res, cuArr, surfObj, width, height, stream);
}

namespace detail {

template <typename T>
void updateBufferRaw(render::ManagedBuffer<T>& buf, const void* devicePtr, size_t count, cudaStream_t stream) {
  DeviceBufferType bufType = buf.getDeviceBufferType();

  if (bufType == DeviceBufferType::Attribute) {
    if (count != buf.size() && !buf.getAllowResize()) {
      polyscope::exception("polyscope::cuda::updateBuffer() size mismatch on buffer '" + buf.name + "': expected " +
                           std::to_string(buf.size()) + " elements, got " + std::to_string(count) +
                           " (resizing this buffer is not supported).");
    }

    std::shared_ptr<render::AttributeBuffer> attrBuf = buf.getRenderAttributeBufferForOverwrite(count);
    if (count == 0) {
      buf.markDeviceBufferUpdated();
      return;
    }

    cudaGraphicsResource_t res = nullptr;
    void* rawPtr = nullptr;
    registerAndMapAttributeBuffer(buf.uniqueID, attrBuf->getNativeBufferID(), count * sizeof(T), stream, buf.name, res,
                                  rawPtr);

    MappedDeviceBuffer<T> mapped(&buf, res, static_cast<T*>(rawPtr), count, stream);
    checkCudaError(cudaMemcpyAsync(mapped.data(), devicePtr, count * sizeof(T), cudaMemcpyDeviceToDevice, stream),
                   "cudaMemcpyAsync");
    mapped.unmap();
    return;
  }

  if (bufType == DeviceBufferType::Texture2d) {
    std::array<uint32_t, 3> dims = buf.getTextureSize();
    uint32_t width = dims[0];
    uint32_t height = dims[1];
    size_t expectedCount = static_cast<size_t>(width) * static_cast<size_t>(height);

    if (count != expectedCount) {
      polyscope::exception("polyscope::cuda::updateBuffer() size mismatch on 2D texture buffer '" + buf.name +
                           "': expected " + std::to_string(expectedCount) + " texels (" + std::to_string(width) + "x" +
                           std::to_string(height) + "), got " + std::to_string(count) +
                           ". Call buf.setTextureSize(width, height) first if changing dimensions.");
    }

    std::shared_ptr<render::TextureBuffer> texBuf = buf.getRenderTextureBuffer();
    if (width == 0 || height == 0) {
      buf.markDeviceBufferUpdated();
      return;
    }

    checkTextureFormatForCUDA(texBuf->getFormat(), buf.name);
    size_t texelBytes = static_cast<size_t>(sizeInBytes(texBuf->getFormat()));
    cudaGraphicsResource_t res = nullptr;
    cudaArray_t cuArr = nullptr;
    registerAndMapTexture2D(buf.uniqueID, texBuf->getNativeBufferID(), cudaGraphicsRegisterFlagsWriteDiscard, width,
                            height, texelBytes, stream, buf.name, res, cuArr);

    MappedDeviceTexture2D mapped(&buf, res, cuArr, /*surface=*/0, width, height, stream);
    size_t rowBytes = static_cast<size_t>(width) * texelBytes;
    checkCudaError(cudaMemcpy2DToArrayAsync(mapped.array(), 0, 0, devicePtr, rowBytes, rowBytes, height,
                                            cudaMemcpyDeviceToDevice, stream),
                   "cudaMemcpy2DToArrayAsync");
    mapped.unmap();
    return;
  }

  if (bufType == DeviceBufferType::Texture3d) {
    constexpr unsigned int kGLTexture3D = 0x806F;
    std::array<uint32_t, 3> dims = buf.getTextureSize();
    uint32_t width = dims[0];
    uint32_t height = dims[1];
    uint32_t depth = dims[2];
    size_t expectedCount = static_cast<size_t>(width) * static_cast<size_t>(height) * static_cast<size_t>(depth);

    if (count != expectedCount) {
      polyscope::exception("polyscope::cuda::updateBuffer() size mismatch on 3D texture buffer '" + buf.name +
                           "': expected " + std::to_string(expectedCount) + " texels (" + std::to_string(width) + "x" +
                           std::to_string(height) + "x" + std::to_string(depth) + "), got " + std::to_string(count) +
                           ". Call buf.setTextureSize(width, height, depth) first if changing dimensions.");
    }

    std::shared_ptr<render::TextureBuffer> texBuf = buf.getRenderTextureBuffer();
    if (width == 0 || height == 0 || depth == 0) {
      buf.markDeviceBufferUpdated();
      return;
    }

    checkTextureFormatForCUDA(texBuf->getFormat(), buf.name);
    size_t texelBytes = static_cast<size_t>(sizeInBytes(texBuf->getFormat()));
    cudaGraphicsResource_t res = getResourceCache().getOrRegisterTexture(
        buf.uniqueID, texBuf->getNativeBufferID(), kGLTexture3D, cudaGraphicsRegisterFlagsWriteDiscard);
    checkCudaError(cudaGraphicsMapResources(1, &res, stream), "cudaGraphicsMapResources");

    cudaArray_t cuArr = nullptr;
    cudaError_t err = cudaGraphicsSubResourceGetMappedArray(&cuArr, res, 0, 0);
    if (err != cudaSuccess) {
      cudaGraphicsUnmapResources(1, &res, stream);
      checkCudaError(err, "cudaGraphicsSubResourceGetMappedArray");
    }

    MappedDeviceTexture2D mapped(&buf, res, cuArr, /*surface=*/0, width, height, stream);
    cudaMemcpy3DParms parms;
    std::memset(&parms, 0, sizeof(parms));
    parms.srcPtr =
        make_cudaPitchedPtr(const_cast<void*>(devicePtr), static_cast<size_t>(width) * texelBytes, width, height);
    parms.dstArray = mapped.array();
    parms.extent = make_cudaExtent(width, height, depth);
    parms.kind = cudaMemcpyDeviceToDevice;
    checkCudaError(cudaMemcpy3DAsync(&parms, stream), "cudaMemcpy3DAsync");
    mapped.unmap();
    return;
  }

  polyscope::exception(
      "polyscope::cuda::updateBuffer() only supports Attribute and Texture2d/3d ManagedBuffers (got '" + buf.name +
      "')");
}

} // namespace detail

// Async device-to-device copy of `count` elements from a CUDA pointer into an Attribute or Texture2d ManagedBuffer.
// Resizes attribute buffers automatically if allowed (throws otherwise); 2D textures must match `width * height`
// tightly-packed row-major texels. `SrcT` may be `T` or any same-size type (e.g. `float3*`, `uint3*`, `float4*`).
// Example: ps::cuda::updateBuffer(mesh->faces, dFaces, nFaces);
template <typename T, typename SrcT>
void updateBuffer(render::ManagedBuffer<T>& buf, const SrcT* devicePtr, size_t count, cudaStream_t stream = 0) {
  static_assert(sizeof(SrcT) == sizeof(T),
                "polyscope::cuda::updateBuffer: sizeof(SrcT) must match sizeof(T) "
                "(e.g. float3* for glm::vec3, uint3* for glm::uvec3, float4* for glm::vec4). "
                "Cast to const void* if passing a flat raw device pointer.");
  detail::updateBufferRaw(buf, static_cast<const void*>(devicePtr), count, stream);
}

// Raw pointer overload (`count` is still in elements of `T`).
template <typename T>
void updateBuffer(render::ManagedBuffer<T>& buf, const void* devicePtr, size_t count, cudaStream_t stream = 0) {
  detail::updateBufferRaw(buf, devicePtr, count, stream);
}

} // namespace cuda
} // namespace polyscope
