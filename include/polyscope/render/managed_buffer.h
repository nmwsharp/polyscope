// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run

#pragma once

#include <cstdint>
#include <functional>
#include <unordered_map>
#include <vector>

#include "polyscope/render/engine.h"
#include "polyscope/utilities.h"
#include "polyscope/weak_handle.h"

namespace polyscope {
namespace render {

// forward declarations
class ManagedBufferRegistry;
template <typename T>
struct GatherFromSpec;

/*
 * Non-templated base class for ManagedBuffer<T>.
 * Contains all type-independent members, in particular ensureDeviceBufferPopulated() which needs
 * to be called without the type known.
 */
class ManagedBufferBase {
public:
  virtual ~ManagedBufferBase();

  // Ensure the GPU-side buffer is allocated and holds current data (running computeFunc() if needed/stale
  // and uploading host data if deviceBufferValid is false). Called by ShaderProgram::draw() before drawing.
  virtual void ensureDeviceBufferPopulated() = 0;

  // Tell Polyscope that you wrote updated data directly into the device-side attribute or texture buffer.
  virtual void markDeviceBufferUpdated() = 0;

  // Get the size / capacity of the data in the buffer (always size() <= capacity()).
  // For lazy/computed buffers, reflects the size/capacity as of the most recent compute/setCapacity().
  size_t size() const { return currentSize; }
  size_t capacity() const { return managedCapacity; }

  // Get a reference to the underlying GPU-side attribute buffer (for DeviceBufferType::Attribute),
  // allocating and populating it on the device if needed.
  // (Note that if you write to this buffer externally, you MUST call markDeviceBufferUpdated().)
  std::shared_ptr<render::AttributeBuffer> getRenderAttributeBuffer();

  // Returns true if a GPU-side attribute or texture buffer is currently allocated.
  bool hasDeviceBuffer() const;

  // Whether this buffer's size/capacity may be changed after initial population.
  // Defaults to false. Structures/quantities that support dynamic resizing opt in.
  bool getAllowResize() const { return allowResize; }
  void setAllowResize(bool val) { allowResize = val; }

  // Register a listener called whenever this buffer's contents or logical size change (via setDataHost(),
  // markHostBufferUpdated(), markDeviceBufferUpdated(), resize(), getRenderAttributeBufferForOverwrite(), or
  // setTextureSize()). The bool argument is true if the logical size changed.
  uint64_t addDataChangedCallback(std::function<void(bool)> cb);
  void removeDataChangedCallback(uint64_t callbackID);

  // Register a global listener called right before any ManagedBuffer reallocates, releases, or destroys
  // its GPU buffer (this exists mainly so CUDA-GL interop caches can unregister resources)
  static uint64_t addDeviceBufferInvalidationCallback(std::function<void(uint64_t)> cb);
  static void removeDeviceBufferInvalidationCallback(uint64_t callbackID);

  const std::string name;
  const uint64_t uniqueID;

protected:
  // protected constructors — only ManagedBuffer<T> should construct this
  ManagedBufferBase(ManagedBufferRegistry* registry_, const std::string& name_, bool dataGetsComputed_,
                    bool hostBufferValid_);

  // Internal helpers that don't depend on T
  void invalidateHostBuffer();
  bool deviceBufferTypeIsTexture() const;
  void checkDeviceBufferTypeIs(DeviceBufferType targetType) const;
  void checkDeviceBufferTypeIsTexture() const;
  bool hasStaleDependency() const;
  void recordDependencyVersions();
  void releaseDeviceBufferIfUnused();
  void notifyDeviceBufferWillInvalidate();
  void notifyDataChanged(bool sizeChanged);
  void runComputeFunc();

  // True when the buffer has no valid data on host or device and is waiting to be computed.
  bool isInNeedsComputeState() const { return !hostBufferValid && !deviceBufferValid && dataGetsComputed; }

  ManagedBufferRegistry* registry;

  bool dataGetsComputed;             // if true, the value gets computed on-demand by calling computeFunc()
  std::function<void()> computeFunc; // (optional) callback which populates the buffer

  // Pull-based dependency tracking: each entry records an upstream ManagedBuffer and the dataVersion last
  // observed when this buffer was computed. Checked recursively in hasStaleDependency().
  uint64_t dataVersion = 1;
  std::vector<std::pair<ManagedBufferBase*, uint64_t>> dependencies;

  bool hostBufferValid;   // true if host-side data is current
  bool deviceBufferValid; // true if device-side buffer is allocated and holds current data
  bool allowResize = false;
  std::vector<std::pair<uint64_t, std::function<void(bool)>>> dataChangedCallbacks;

  // Explicit size and capacity.
  // Invariant: when hostBufferValid, data.size() == managedCapacity (the vector is always kept at full
  // capacity — data.capacity() (std::vector internal) is never relied on for anything).
  // currentSize <= managedCapacity is the number of logically valid elements.
  size_t managedCapacity = 0;
  size_t currentSize = 0;

  std::shared_ptr<render::AttributeBuffer> renderAttributeBuffer;
  std::shared_ptr<render::TextureBuffer> renderTextureBuffer;

  DeviceBufferType deviceBufferType = DeviceBufferType::Attribute;

  uint32_t sizeX = 0; // only populated if texture
  uint32_t sizeY = 0; // only populated if texture
  uint32_t sizeZ = 0; // only populated if texture
};


/*
 * This class owns and manages a typed data buffer in Polyscope, handling common data-management concerns of:
 *
 *      (a) mirroring the buffer to the GPU/rendering framework
 *      (b) allowing external users to update data either on the CPU- or GPU-side, and updating mirrored copies
 * appropriately
 *      (c) lazily computing derived buffers (including GPU-gathered buffers) with pull-based dependency
 *          tracking on upstream buffers.
 *
 * Most often this class is used to hold structure/quantity data passed in by the user, such as a scalar quantity, but
 * it also sometimes holds automatically-computed values within Polyscope, such as a vertex normal buffer for
 * rendering.
 *
 * Use the public accessor API (getHostValue, setHostValue, setDataHost, begin/end, etc.) to interact with the buffer.
 */
template <typename T>
class ManagedBuffer : public ManagedBufferBase, public virtual WeakReferrable {
public:
  // ========================================================================
  // == Constructors
  // ========================================================================

  // Create an empty buffer with no data. Use resize()+setHostValue() or setDataHost() to populate.
  ManagedBuffer(ManagedBufferRegistry* registry, const std::string& name);

  // Manage a buffer of data which is explicitly set externally.
  ManagedBuffer(ManagedBufferRegistry* registry, const std::string& name, std::vector<T> data);

  // Manage a buffer of data which gets computed lazily on demand (on host or on device).
  // Optional `dependencies` are upstream ManagedBuffers whose mutations automatically mark this buffer
  // stale so it recomputes on next access or draw.
  ManagedBuffer(ManagedBufferRegistry* registry, const std::string& name, std::function<void()> computeFunc,
                std::vector<ManagedBufferBase*> dependencies = {});

  // Manage a lazy GPU-gathered buffer: out[i] = source[indices[i]].
  // Pass render::gatherFrom(source, indices). Automatically tracks dependencies on both `source`
  // and `indices` and recomputes on-device via Engine::gatherIndexedAttributeBuffer().
  ManagedBuffer(ManagedBufferRegistry* registry, const std::string& name, GatherFromSpec<T> gatherSpec);

  ~ManagedBuffer();


  // ========================================================================
  // == Size, capacity, and type management
  // ========================================================================

  // The .size() of the buffer is the number of data elements it holds.
  //
  // The .capacity() of the buffer is the number of data elements it has capacity for without needing to reallocate
  // (similar to std::vector).
  //
  // In a simple flow where we put data in a buffer once, the capacity is the same as the size and neither ever changes.
  // But in settings where we e.g. incrementally add elements or change the number of data elements on each frame, we
  // may want to allocate a larger capacity to avoid expensive re-allocation each time.

  // (size() and capacity() are inherited from ManagedBufferBase.)

  // Set the managed capacity to newCapacity. Unlike resize(), which grows capacity via amortized
  // doubling, this sets the logical capacity to a precise value. Error if newCapacity < size().
  // Reallocates the GPU buffer in-place (same buffer object, new backing memory) if one exists.
  //
  // Valid for attributes and 1D textures only; multidimensional textures always have capacity
  // equal to their size, so use setTextureSize() instead.
  void setCapacity(size_t newCapacity);

  // Set the device buffer type. Call once at construction time before setTextureSize().
  // All buffers are Attribute by default, and can be switched to texture exactly once.
  // NOTE: Texture1d is limited to OpenGL's GL_MAX_TEXTURE_SIZE (typically 16k-32k elements);
  // for large 1D arrays, keep the default Attribute type (perhaps binding as a buffer texture if needed).
  void setAsType(DeviceBufferType type);

  // Is it an attribute, texture1d, texture2d, etc?
  DeviceBufferType getDeviceBufferType() const;

  // Set or update the texture dimensions (no-op if unchanged). Updates size() and capacity() to
  // the new element count and reallocates any existing GPU texture in-place. Existing data is not
  // preserved when dimensions change (except on the initial call when constructed with
  // matching-size data); repopulate the buffer after resizing.
  // Requires setAsType() to have been called first with the matching texture type.
  // For 1D textures, resize() may be used instead.
  void setTextureSize(uint32_t sizeX);
  void setTextureSize(uint32_t sizeX, uint32_t sizeY);
  void setTextureSize(uint32_t sizeX, uint32_t sizeY, uint32_t sizeZ);
  std::array<uint32_t, 3> getTextureSize() const;


  // Resize the buffer to newSize elements.
  //
  // If newSize <= capacity(), this is a cheap constant-time operation which just updates metadata,
  // leaving data residency unchanged (or allocating the host buffer if not yet populated).
  //
  // If newSize > capacity(), this triggers a full reallocation. The new capacity is set to at least
  // 2*oldCapacity (amortized doubling). Any data that was GPU-resident is first copied back to the
  // host, then the GPU buffer is reallocated in-place (same buffer object, new backing memory).
  // ShaderPrograms holding a reference to the GPU buffer remain valid.
  //
  // Returns true if a reallocation occurred, false if the resize stayed within capacity.
  //
  // Valid for attributes and 1D textures only; call setTextureSize() for multidimensional textures.
  bool resize(size_t newSize);


  // ========================================================================
  // == Basic data access
  // ========================================================================

  // The functions are always valid to call, but might be expensive to call in a type loop or if the data resides
  // only on the device.

  // Get the value at index `i`. It may be dynamically fetched from either the cpu-side `data` member or the render
  // buffer, depending on where the data currently lives.
  // If the data lives only on the device-side render buffer, this function is expensive, so don't call it in a
  // loop.
  T getValue(size_t ind);
  T getValue(size_t indX, size_t indY);              // only valid for 2d texture data
  T getValue(size_t indX, size_t indY, size_t indZ); // only valid for 3d texture data


  // Copy newData into the host buffer. Errors if newSize > capacity() — call resize() or
  // setCapacity() first if needed. Does not change capacity. Marks any allocated device buffers
  // as needing lazy sync on the next draw, and triggers a redraw. Prefer this over setHostValue()
  // for bulk writes.
  void setDataHost(const T* newData, size_t newDataSize);
  void setDataHost(const std::vector<T>& newData);

  // Returns a full copy of the host data, populating it from device if needed.
  std::vector<T> getDataCopy();


  // ========================================================================
  // == Low-level data access
  // ========================================================================

  // These functions provide direct access to the underlying host side buffer.
  // Callers are generally _required_ to call ensureHostBufferPopulated() before using these, and
  // markHostBufferUpdated() after making any changes, to maintain the validity of the host/device mirroring.

  // Ensure that the host buffer is populated with the current values. In the common case where the user sets data
  // and it never changes, this does nothing. However, if the value is being updated directly from GPU memory, this
  // mirrors the updates to the host-side buffer. Also, if the value is lazily computed by computeFunc(), it ensures
  // that function has been called.
  void ensureHostBufferPopulated();

  // If the contents of the host buffer have been updated via the functions below, this must be called once updates are
  // finished. It internally handles concerns like reflecting updates to the render buffer.
  void markHostBufferUpdated();

  // Single-element read. Caller MUST call ensureHostBufferPopulated() first.
  T getHostValue(size_t ind) const;
  T getHostValue(size_t indX, size_t indY) const;              // only valid for 2d texture data
  T getHostValue(size_t indX, size_t indY, size_t indZ) const; // only valid for 3d texture data

  // Single-element write. Caller MUST call ensureHostBufferPopulated() first, and MUST call markHostBufferUpdated()
  // after all writes are complete.
  void setHostValue(size_t ind, T val);
  void setHostValue(size_t indX, size_t indY, T val);              // only valid for 2d texture data
  void setHostValue(size_t indX, size_t indY, size_t indZ, T val); // only valid for 3d texture data

  // Raw pointer iteration support. Caller MUST call ensureHostBufferPopulated() before using these.
  const T* begin() const;
  const T* end() const;

  // ========================================================================
  // == Misc meta functions and data management
  // ========================================================================

  // If computeFunc() has already been called to populate the stored data, call it again to recompute the data, and
  // re-fill the buffer if necessary. This function is only meaningful in the case where `dataGetsComputed = true`.
  void recomputeIfPopulated();

  // Get an info string for debugging
  std::string summaryString() const;

  // Throw exception if the buffer contains any values which are NaN or Inf as in polyscope::isInvalidValue().
  void checkInvalidValues();

  // Get a host-side copy of the data viewed through an index, such that view[i] = data[indices[i]].
  std::vector<T> getIndexedDataCopy(ManagedBuffer<uint32_t>& indices);


  // ========================================================================
  // == Direct access to the GPU (device-side) render buffers
  // ========================================================================

  // NOTE: This class follows a lazy-sync policy: once the render buffer is allocated, it is kept up to date
  // with host-side changes lazily — the actual GPU upload/recompute happens in ensureDeviceBufferPopulated(),
  // which is called by ShaderProgram::draw() just before the draw call (and by getRender*Buffer()).
  // External writes to the GPU buffer (via markDeviceBufferUpdated()) invalidate the host copy until
  // ensureHostBufferPopulated() is called.

  // Ensure the device-side attribute or texture buffer is allocated and holds current data,
  // running computeFunc() if needed/stale and uploading from host if necessary.
  void ensureDeviceBufferPopulated() override;

  // (getRenderAttributeBuffer() is inherited from ManagedBufferBase.)

  // Get a reference to the underlying GPU-side texture buffer (for DeviceBufferType::Texture1d/2d/3d),
  // allocating and populating it on the device if needed.
  // (Note that if you write to this buffer externally, you MUST call markDeviceBufferUpdated() below.)
  std::shared_ptr<render::TextureBuffer> getRenderTextureBuffer();

  // Resize to newSize (with amortized capacity doubling) and return renderAttributeBuffer allocated
  // at managedCapacity, discarding any existing host or device data (no host readback or allocation).
  // The caller MUST overwrite all newSize elements in the returned buffer and call markDeviceBufferUpdated()
  // afterward; otherwise the buffer is left with no valid data.
  std::shared_ptr<render::AttributeBuffer> getRenderAttributeBufferForOverwrite(size_t newSize);

  // Tell Polyscope that you wrote updated data directly into the device-side attribute or texture buffer.
  // This MUST be called after externally writing to the buffer from getRenderAttributeBuffer() /
  // getRenderTextureBuffer() / getRenderAttributeBufferForOverwrite() above.
  void markDeviceBufferUpdated() override;


protected:
  // Override invalidateHostBuffer to also clear the typed data vector.
  void invalidateHostBuffer();

  enum class CanonicalDataSource { HostData = 0, NeedsCompute, RenderBuffer };
  CanonicalDataSource currentCanonicalDataSource();

private:
  template <typename U>
  friend class ManagedBuffer;

  // The raw underlying buffer which this class owns and holds the data.
  //
  // It is possible that data.size() == 0 if the data is lazily computed and has not been computed yet, or if this
  // host-side buffer is invalidated because it is being updated externally directly on the render device.
  //
  // Use the accessor API (getHostValue, setHostValue, setDataHost, begin/end) to interact
  // with this buffer rather than accessing it directly.
  std::vector<T> data;
};


// == Constructor specs for built-in derived ManagedBuffers
// These are helpers to share logic for a few common-case policies for buffers whose contents are computed from other
// buffers.

// Spec passed to the ManagedBuffer constructor to create a lazy GPU-gathered buffer.
// Construct via the named helper render::gatherFrom(source, indices) or render::gatherFrom(source, indexPairs, comp).
template <typename T>
struct GatherFromSpec {
  ManagedBuffer<T>& source;
  ManagedBufferBase& indices;
  uint32_t indexStride;
  uint32_t indexOffset;
};

template <typename T>
GatherFromSpec<T> gatherFrom(ManagedBuffer<T>& source, ManagedBuffer<uint32_t>& indices) {
  return GatherFromSpec<T>{source, indices, 1, 0};
}

template <typename T>
GatherFromSpec<T> gatherFrom(ManagedBuffer<T>& source, ManagedBuffer<glm::uvec2>& indices, uint32_t component) {
  return GatherFromSpec<T>{source, indices, 2, component};
}


// == Manage a store of all registered managed buffers

// Helper class representing a map [name] --> [buffer]
template <typename T>
struct ManagedBufferMap {
public:
  void addManagedBuffer(ManagedBuffer<T>* buffer);
  void removeManagedBuffer(ManagedBuffer<T>* buffer);

  ManagedBuffer<T>& getManagedBuffer(std::string name);
  bool hasManagedBuffer(std::string name);

  // internal helper for template things
  static ManagedBufferMap<T>& getManagedBufferMapRef(ManagedBufferRegistry* r);

private:
  // the actual store
  std::vector<ManagedBuffer<T>*> allBuffers;
};


// A registry of buffer of various types
// Classes (structures, quantities) can extend this to track their own buffers
class ManagedBufferRegistry {
public:
  // get a reference to any buffer that currently exists in Polyscope, by name
  template <typename T>
  ManagedBuffer<T>& getManagedBuffer(std::string name);

  // check for the existence of a managed buffer with a given name
  template <typename T>
  bool hasManagedBuffer(std::string name);

  // checks for a managed buffer with the given name of any type
  // return value is (bool, type), the bool indicates whether the buffer was found, and if so the type indicates what
  // type it was
  std::tuple<bool, ManagedBufferType> hasManagedBufferType(std::string name);

  template <typename T>
  void addManagedBuffer(ManagedBuffer<T>* buffer);

  template <typename T>
  void removeManagedBuffer(ManagedBuffer<T>* buffer);

  // clang-format off
  ManagedBufferMap<float>        managedBufferMap_float;
  ManagedBufferMap<double>       managedBufferMap_double;
  ManagedBufferMap<glm::vec2>    managedBufferMap_vec2;
  ManagedBufferMap<glm::vec3>    managedBufferMap_vec3;
  ManagedBufferMap<glm::vec4>    managedBufferMap_vec4;
  ManagedBufferMap<std::array<glm::vec3,2>> managedBufferMap_arr2vec3;
  ManagedBufferMap<std::array<glm::vec3,3>> managedBufferMap_arr3vec3;
  ManagedBufferMap<std::array<glm::vec3,4>> managedBufferMap_arr4vec3;
  ManagedBufferMap<int32_t>      managedBufferMap_int32;
  ManagedBufferMap<glm::ivec2>   managedBufferMap_ivec2;
  ManagedBufferMap<glm::ivec3>   managedBufferMap_ivec3;
  ManagedBufferMap<glm::ivec4>   managedBufferMap_ivec4;
  ManagedBufferMap<uint32_t>     managedBufferMap_uint32;
  ManagedBufferMap<glm::uvec2>   managedBufferMap_uvec2;
  ManagedBufferMap<glm::uvec3>   managedBufferMap_uvec3;
  ManagedBufferMap<glm::uvec4>   managedBufferMap_uvec4;
  // clang-format on
};

} // namespace render

std::string typeName(ManagedBufferType type);

} // namespace polyscope

#include "polyscope/render/managed_buffer.ipp"

// Implementations of ShaderProgram's ManagedBuffer convenience overloads
// (defined here because they need the full ManagedBuffer<T> definition)
namespace polyscope {
namespace render {

template <typename T>
void ShaderProgram::setAttribute(std::string name, ManagedBuffer<T>& buf) {
  setAttribute(name, buf.getRenderAttributeBuffer(), &buf);
}

template <typename T>
void ShaderProgram::setTextureFromBuffer(std::string name, ManagedBuffer<T>& buf) {
  setTextureFromBuffer(name, buf.getRenderTextureBuffer().get(), &buf);
}

template <typename T>
void ShaderProgram::setTextureFromAttributeBuffer(std::string name, ManagedBuffer<T>& buf) {
  setTextureFromAttributeBuffer(name, buf.getRenderAttributeBuffer(), &buf);
}

template <typename T>
void ShaderProgram::setIndex(ManagedBuffer<T>& buf) {
  indexSourceManagedBuffer = &buf;
  setIndex(buf.getRenderAttributeBuffer());
}

} // namespace render
} // namespace polyscope
