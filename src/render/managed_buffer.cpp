// Copyright 2018-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run


#include <vector>

#include "polyscope/render/managed_buffer.h"

#include "polyscope/check_invalid_values.h"
#include "polyscope/internal.h"
#include "polyscope/messages.h"
#include "polyscope/polyscope.h"
#include "polyscope/render/engine.h"
#include "polyscope/render/templated_buffers.h"

namespace polyscope {
namespace render {

namespace {

struct DeviceBufferInvalidationCallbackEntry {
  uint64_t id;
  std::function<void(uint64_t)> fn;
};

// Intentionally heap-allocated so static destructors at process exit never touch a destroyed vector.
std::vector<DeviceBufferInvalidationCallbackEntry>& getDeviceBufferInvalidationCallbacks() {
  static auto* callbacks = new std::vector<DeviceBufferInvalidationCallbackEntry>();
  return *callbacks;
}

} // namespace

// === ManagedBufferBase implementations ===

ManagedBufferBase::ManagedBufferBase(ManagedBufferRegistry* registry_, const std::string& name_, bool dataGetsComputed_,
                                     bool hostBufferValid_)
    : name(name_), uniqueID(internal::getNextUniqueID()), registry(registry_), dataGetsComputed(dataGetsComputed_),
      hostBufferValid(hostBufferValid_), deviceBufferValid(false) {}

ManagedBufferBase::~ManagedBufferBase() {
  if (hasDeviceBuffer()) {
    notifyDeviceBufferWillInvalidate();
  }
}

uint64_t ManagedBufferBase::addDeviceBufferInvalidationCallback(std::function<void(uint64_t)> cb) {
  uint64_t id = internal::getNextUniqueID();
  getDeviceBufferInvalidationCallbacks().push_back({id, std::move(cb)});
  return id;
}

void ManagedBufferBase::removeDeviceBufferInvalidationCallback(uint64_t callbackID) {
  auto& callbacks = getDeviceBufferInvalidationCallbacks();
  for (auto it = callbacks.begin(); it != callbacks.end(); ++it) {
    if (it->id == callbackID) {
      callbacks.erase(it);
      return;
    }
  }
}

void ManagedBufferBase::notifyDeviceBufferWillInvalidate() {
  auto& callbacks = getDeviceBufferInvalidationCallbacks();
  if (callbacks.empty()) return;
  for (size_t i = 0; i < callbacks.size(); i++) {
    callbacks[i].fn(uniqueID);
  }
}

uint64_t ManagedBufferBase::addDataChangedCallback(std::function<void(bool)> cb) {
  uint64_t id = internal::getNextUniqueID();
  dataChangedCallbacks.push_back({id, std::move(cb)});
  return id;
}

void ManagedBufferBase::removeDataChangedCallback(uint64_t callbackID) {
  for (auto it = dataChangedCallbacks.begin(); it != dataChangedCallbacks.end(); ++it) {
    if (it->first == callbackID) {
      dataChangedCallbacks.erase(it);
      return;
    }
  }
}

void ManagedBufferBase::notifyDataChanged(bool sizeChanged) {
  if (dataChangedCallbacks.empty()) return;
  for (size_t i = 0; i < dataChangedCallbacks.size(); i++) {
    dataChangedCallbacks[i].second(sizeChanged);
  }
}

void ManagedBufferBase::invalidateHostBuffer() {
  hostBufferValid = false;
  // Note: data.clear() is handled by ManagedBuffer<T> which overrides this conceptually by
  // calling the base version and then clearing its own data vector.
}

bool ManagedBufferBase::deviceBufferTypeIsTexture() const {
  return ((deviceBufferType == DeviceBufferType::Texture1d) || (deviceBufferType == DeviceBufferType::Texture2d) ||
          (deviceBufferType == DeviceBufferType::Texture3d));
}

void ManagedBufferBase::checkDeviceBufferTypeIs(DeviceBufferType targetType) const {
  if (targetType != deviceBufferType) {
    exception("ManagedBuffer " + name + " has wrong type for this operation. Expected " +
              deviceBufferTypeName(targetType) + " but is " + deviceBufferTypeName(deviceBufferType));
  }
}

void ManagedBufferBase::checkDeviceBufferTypeIsTexture() const {
  if (!deviceBufferTypeIsTexture()) {
    exception("ManagedBuffer " + name + " has wrong type for this operation. Expected a Texture1d/2d/3d but is " +
              deviceBufferTypeName(deviceBufferType));
  }
}

bool ManagedBufferBase::hasStaleDependency() const {
  for (const std::pair<ManagedBufferBase*, uint64_t>& dep : dependencies) {
    if (dep.first->dataVersion != dep.second || dep.first->hasStaleDependency()) {
      return true;
    }
  }
  return false;
}

void ManagedBufferBase::recordDependencyVersions() {
  for (std::pair<ManagedBufferBase*, uint64_t>& dep : dependencies) {
    dep.second = dep.first->dataVersion;
  }
}

std::shared_ptr<render::AttributeBuffer> ManagedBufferBase::getRenderAttributeBuffer() {
  checkDeviceBufferTypeIs(DeviceBufferType::Attribute);
  ensureDeviceBufferPopulated();
  return renderAttributeBuffer;
}

bool ManagedBufferBase::hasDeviceBuffer() const {
  return renderAttributeBuffer != nullptr || renderTextureBuffer != nullptr;
}

void ManagedBufferBase::releaseDeviceBufferIfUnused() {
  // Only drop a device buffer if we can reconstruct it later (either from host data or computeFunc),
  // and no external owner (e.g. a ShaderProgram) holds a reference to it.
  if (!hostBufferValid && !dataGetsComputed) return;

  if (renderAttributeBuffer && renderAttributeBuffer.use_count() == 1) {
    notifyDeviceBufferWillInvalidate();
    renderAttributeBuffer.reset();
    deviceBufferValid = false;
  }
  if (renderTextureBuffer && renderTextureBuffer.use_count() == 1) {
    notifyDeviceBufferWillInvalidate();
    renderTextureBuffer.reset();
    deviceBufferValid = false;
  }
}

void ManagedBufferBase::runComputeFunc() {
  if (!dataGetsComputed) {
    exception("ManagedBuffer " + name + " runComputeFunc() called on non-computed buffer");
  }

  // This is a heuristic optimization: some common computeFuncs move data to the device to use
  // transform feedback computation, but would wastefully leave them there, even if not needed and
  // no updates are being performed.
  //
  // To mitigate that case, if this is a first-time computation (dataVersion == 1), and a dependency
  // buffer was moved to the device just for this function, release it afterwards. Subsequent calls
  // or buffers which were already on-device aren't released, so updates stay fast.
  bool firstCompute = (dataVersion == 1);
  std::vector<bool> depHadDeviceBuffer;
  if (firstCompute && !dependencies.empty()) {
    depHadDeviceBuffer.reserve(dependencies.size());
    for (const std::pair<ManagedBufferBase*, uint64_t>& dep : dependencies) {
      depHadDeviceBuffer.push_back(dep.first->hasDeviceBuffer());
    }
  }

  // Mark device buffer stale before recomputing: CPU computeFuncs leave data host-canonical for lazy
  // upload (and reuse existing host storage), while GPU computeFuncs re-set deviceBufferValid = true.
  deviceBufferValid = false;
  computeFunc();

  // Record dependency versions AFTER computeFunc() completes so any intermediate derived dependencies
  // that lazily recomputed during computeFunc() have already updated their versions.
  recordDependencyVersions();

  // See above; release dependent buffers moved to device
  if (firstCompute && !depHadDeviceBuffer.empty()) {
    for (size_t i = 0; i < dependencies.size(); i++) {
      if (!depHadDeviceBuffer[i]) {
        dependencies[i].first->releaseDeviceBufferIfUnused();
      }
    }
  }
}


// === ManagedBuffer<T> implementations ===

template <typename T>
ManagedBuffer<T>::ManagedBuffer(ManagedBufferRegistry* registry_, const std::string& name_)
    : ManagedBufferBase(registry_, name_, /*dataGetsComputed=*/false, /*hostBufferValid=*/true) {

  managedCapacity = 0;
  currentSize = 0;

  if (registry) {
    registry->addManagedBuffer<T>(this);
  }
}

template <typename T>
ManagedBuffer<T>::ManagedBuffer(ManagedBufferRegistry* registry_, const std::string& name_, std::vector<T> data_)
    : ManagedBufferBase(registry_, name_, /*dataGetsComputed=*/false, /*hostBufferValid=*/true),
      data(std::move(data_)) {

  managedCapacity = data.size();
  currentSize = data.size();

  if (registry) {
    registry->addManagedBuffer<T>(this);
  }
}


template <typename T>
ManagedBuffer<T>::ManagedBuffer(ManagedBufferRegistry* registry_, const std::string& name_,
                                std::function<void()> computeFunc_, std::vector<ManagedBufferBase*> dependencies_)
    : ManagedBufferBase(registry_, name_, /*dataGetsComputed=*/true, /*hostBufferValid=*/false) {

  computeFunc = computeFunc_;
  for (ManagedBufferBase* dep : dependencies_) {
    if (!dep || dep == this) {
      exception("ManagedBuffer " + name + " received null or self dependency");
    }
    dependencies.emplace_back(dep, 0);
  }
  managedCapacity = 0;
  currentSize = 0;

  if (registry) {
    registry->addManagedBuffer<T>(this);
  }
}

// A helper constructor to create computed buffers which gather their contents from other source + index buffers.
// The computeFunc gathers out[i] = source[indices[i]] (or a component of an integer-vector index buffer).
template <typename T>
ManagedBuffer<T>::ManagedBuffer(ManagedBufferRegistry* registry_, const std::string& name_,
                                GatherFromSpec<T> gatherSpec)
    : ManagedBuffer(registry_, name_,
                    // The computeFunc which does the gathering
                    [this, gatherSpec]() {
                      ManagedBuffer<T>& source = gatherSpec.source;
                      ManagedBufferBase& indices = gatherSpec.indices;

                      // Ensure upstream source and index buffers are allocated and current on device
                      // without forcing a host readback if they are device-canonical.
                      std::shared_ptr<render::AttributeBuffer> srcBuf = source.getRenderAttributeBuffer();
                      std::shared_ptr<render::AttributeBuffer> idxBuf = indices.getRenderAttributeBuffer();

                      // Fancy: on-device gather via transform feedback
                      size_t nIndices = indices.size();
                      std::shared_ptr<render::AttributeBuffer> dstBuf = getRenderAttributeBufferForOverwrite(nIndices);
                      render::engine->gatherIndexedAttributeBuffer(srcBuf, idxBuf, dstBuf, nIndices,
                                                                   gatherSpec.indexStride, gatherSpec.indexOffset);
                      markDeviceBufferUpdated();
                    },
                    {&gatherSpec.source, &gatherSpec.indices}) {}

template <typename T>
ManagedBuffer<T>::~ManagedBuffer() {
  if (registry) {
    registry->removeManagedBuffer<T>(this);
  }
}

template <typename T>
void ManagedBuffer<T>::checkInvalidValues() {
  ensureHostBufferPopulated();
  // Only check the logically-valid elements; slack in [currentSize, managedCapacity) is uninitialized.
  polyscope::checkInvalidValues(name, std::vector<T>(data.begin(), data.begin() + currentSize));
}

template <typename T>
void ManagedBuffer<T>::setAsType(DeviceBufferType type) {
  if (deviceBufferType != DeviceBufferType::Attribute)
    exception("ManagedBuffer " + name + " setAsType(): type has already been set");
  deviceBufferType = type;
}

template <typename T>
void ManagedBuffer<T>::setTextureSize(uint32_t sizeX_) {
  checkDeviceBufferTypeIs(DeviceBufferType::Texture1d);
  resize(static_cast<size_t>(sizeX_));
}

template <typename T>
void ManagedBuffer<T>::setTextureSize(uint32_t sizeX_, uint32_t sizeY_) {
  checkDeviceBufferTypeIs(DeviceBufferType::Texture2d);
  bool dimsChanged = (sizeX_ != sizeX || sizeY_ != sizeY);
  if (!dimsChanged && (hostBufferValid || deviceBufferValid)) return; // no-op
  sizeX = sizeX_;
  sizeY = sizeY_;
  managedCapacity = static_cast<size_t>(sizeX_) * sizeY_;
  currentSize = managedCapacity;
  if (data.size() != managedCapacity) data.resize(managedCapacity);
  if (dimsChanged && renderTextureBuffer) {
    notifyDeviceBufferWillInvalidate();
    renderTextureBuffer->resize(sizeX_, sizeY_);
  }
  hostBufferValid = true;
  deviceBufferValid = false;
  if (dimsChanged) {
    dataVersion++;
    notifyDataChanged(true);
  }
}

template <typename T>
void ManagedBuffer<T>::setTextureSize(uint32_t sizeX_, uint32_t sizeY_, uint32_t sizeZ_) {
  checkDeviceBufferTypeIs(DeviceBufferType::Texture3d);
  bool dimsChanged = (sizeX_ != sizeX || sizeY_ != sizeY || sizeZ_ != sizeZ);
  if (!dimsChanged && (hostBufferValid || deviceBufferValid)) return; // no-op
  sizeX = sizeX_;
  sizeY = sizeY_;
  sizeZ = sizeZ_;
  managedCapacity = static_cast<size_t>(sizeX_) * sizeY_ * sizeZ_;
  currentSize = managedCapacity;
  if (data.size() != managedCapacity) data.resize(managedCapacity);
  if (dimsChanged && renderTextureBuffer) {
    notifyDeviceBufferWillInvalidate();
    renderTextureBuffer->resize(sizeX_, sizeY_, sizeZ_);
  }
  hostBufferValid = true;
  deviceBufferValid = false;
  if (dimsChanged) {
    dataVersion++;
    notifyDataChanged(true);
  }
}

template <typename T>
std::array<uint32_t, 3> ManagedBuffer<T>::getTextureSize() const {
  if (deviceBufferType == DeviceBufferType::Attribute) exception("managed buffer is not a texture");
  return std::array<uint32_t, 3>{sizeX, sizeY, sizeZ};
}

template <typename T>
bool ManagedBuffer<T>::resize(size_t newSize) {
  if (deviceBufferType == DeviceBufferType::Texture2d || deviceBufferType == DeviceBufferType::Texture3d)
    exception("resize() is not valid for 2D/3D texture buffers; use setTextureSize() instead");

  bool sizeChanged = (newSize != currentSize);
  if (sizeChanged && !allowResize && !dataGetsComputed && currentSize != 0) {
    exception("ManagedBuffer '" + name + "' does not allow resizing (current size " + std::to_string(currentSize) +
              ", requested " + std::to_string(newSize) + ")");
  }

  if (newSize > managedCapacity) {
    // Reallocation needed: use amortized doubling for the new capacity.
    size_t newCapacity = std::max(newSize, 2 * managedCapacity);
    setCapacity(newCapacity); // handles host/device sync and GPU buffer resize

    if (data.size() != managedCapacity) data.resize(managedCapacity);
    currentSize = newSize;
    hostBufferValid = true;
    deviceBufferValid = false;

    if (deviceBufferType == DeviceBufferType::Texture1d) {
      sizeX = static_cast<uint32_t>(newSize);
    }

    if (sizeChanged) {
      dataVersion++;
      notifyDataChanged(true);
    }
    return true;
  } else {
    // No reallocation: just update currentSize.
    currentSize = newSize;

    // If data lives exclusively on the device, keep it device-canonical rather than clobbering it
    // with empty host data. Otherwise ensure data is allocated at managedCapacity.
    if (hostBufferValid || !deviceBufferValid) {
      if (data.size() != managedCapacity) data.resize(managedCapacity);
      hostBufferValid = true;
      deviceBufferValid = false;
    }

    if (deviceBufferType == DeviceBufferType::Texture1d) {
      sizeX = static_cast<uint32_t>(newSize);
    }

    if (sizeChanged) {
      dataVersion++;
      notifyDataChanged(true);
    }
    return false;
  }
}

template <typename T>
void ManagedBuffer<T>::setCapacity(size_t newCapacity) {
  if (deviceBufferType == DeviceBufferType::Texture2d || deviceBufferType == DeviceBufferType::Texture3d)
    exception("setCapacity() is not valid for 2D/3D texture buffers");

  if (newCapacity < currentSize)
    exception("setCapacity() cannot set capacity below current size (" + std::to_string(currentSize) + ")");

  if (newCapacity == managedCapacity) return; // no-op

  if (!allowResize && !dataGetsComputed && currentSize != 0) {
    exception("ManagedBuffer '" + name + "' does not allow capacity changes (current capacity " +
              std::to_string(managedCapacity) + ", requested " + std::to_string(newCapacity) + ")");
  }

  if (isInNeedsComputeState() || hasStaleDependency()) {
    // Buffer has no valid current data to preserve — record the new capacity (and resize any
    // existing GPU buffer) and leave it in NeedsCompute state without allocating host storage.
    invalidateHostBuffer();
    deviceBufferValid = false;
    managedCapacity = newCapacity;
    if (renderAttributeBuffer || renderTextureBuffer) notifyDeviceBufferWillInvalidate();
    if (renderAttributeBuffer) renderAttributeBuffer->setBufferSize(newCapacity);
    if (renderTextureBuffer) renderTextureBuffer->resize(static_cast<uint32_t>(newCapacity));
    return;
  }

  // Before invalidating the GPU buffer, copy any device-side changes back to the host.
  if (!hostBufferValid && deviceBufferValid) {
    ensureHostBufferPopulated();
  }

  // Resize data to the new capacity (maintaining the invariant data.size() == managedCapacity).
  data.resize(newCapacity);
  managedCapacity = newCapacity;

  // Reallocate any existing GPU buffer in-place to accommodate the new capacity.
  if (renderAttributeBuffer || renderTextureBuffer) notifyDeviceBufferWillInvalidate();
  if (renderAttributeBuffer) renderAttributeBuffer->setBufferSize(newCapacity);
  if (renderTextureBuffer) renderTextureBuffer->resize(static_cast<uint32_t>(newCapacity));

  hostBufferValid = true;
  deviceBufferValid = false;
}

template <typename T>
std::shared_ptr<render::AttributeBuffer> ManagedBuffer<T>::getRenderAttributeBufferForOverwrite(size_t newSize) {
  checkDeviceBufferTypeIs(DeviceBufferType::Attribute);
  bool sizeChanged = (newSize != currentSize);
  if (sizeChanged && !allowResize && !dataGetsComputed && currentSize != 0) {
    exception("ManagedBuffer '" + name + "' does not allow resizing (current size " + std::to_string(currentSize) +
              ", requested " + std::to_string(newSize) + ")");
  }
  invalidateHostBuffer();
  deviceBufferValid = false;
  if (!renderAttributeBuffer) {
    renderAttributeBuffer = generateAttributeBuffer<T>(render::engine);
  }
  if (newSize > managedCapacity) {
    managedCapacity = std::max(newSize, 2 * managedCapacity);
  }
  if (!renderAttributeBuffer->isSet() || renderAttributeBuffer->getBufferSize() != managedCapacity) {
    if (renderAttributeBuffer->isSet()) notifyDeviceBufferWillInvalidate();
    renderAttributeBuffer->setBufferSize(managedCapacity);
  }
  currentSize = newSize;
  if (sizeChanged) {
    notifyDataChanged(true);
  }
  return renderAttributeBuffer;
}

template <typename T>
void ManagedBuffer<T>::ensureHostBufferPopulated() {

  if (isInNeedsComputeState() || hasStaleDependency()) {
    runComputeFunc();
  }

  if (hostBufferValid) {
    // good to go, nothing needs to be done
    return;
  }

  if (!hostBufferValid && deviceBufferValid) {
    // RenderBuffer case: copy data back from device to host
    if (deviceBufferTypeIsTexture()) {
      if (!renderTextureBuffer) exception("render buffer should be allocated but isn't");

      // copy the data back from the texture buffer
      std::vector<T> readback = getTextureBufferData<T>(*renderTextureBuffer);
      data.resize(managedCapacity); // maintain invariant: data.size() == managedCapacity
      size_t nCopy = std::min(currentSize, readback.size());
      std::copy(readback.begin(), readback.begin() + nCopy, data.begin());
      hostBufferValid = true;
    } else {
      // sanity check
      if (!renderAttributeBuffer) exception("render buffer should be allocated but isn't");

      // copy the data back from the renderBuffer
      // The GPU buffer is always managedCapacity-sized; only currentSize elements are valid.
      // currentSize is already correct (set at the last resize/setDataHost); don't overwrite it.
      std::vector<T> readback = getAttributeBufferDataRange<T>(*renderAttributeBuffer, 0, currentSize);
      data.resize(managedCapacity); // maintain invariant: data.size() == managedCapacity
      std::copy(readback.begin(), readback.end(), data.begin());
      hostBufferValid = true;
    }
    return;
  }

  // error! should always be one of the above
  exception("ManagedBuffer " + name + " does not have data in either host or device buffers, nor a compute function.");
}


template <typename T>
void ManagedBuffer<T>::setDataHost(const T* newData, size_t newDataSize) {
  if (deviceBufferType == DeviceBufferType::Texture2d || deviceBufferType == DeviceBufferType::Texture3d) {
    if (newDataSize != managedCapacity)
      exception("ManagedBuffer " + name + " setDataHost() called with data size (" + std::to_string(newDataSize) +
                ") that does not match texture size (" + std::to_string(managedCapacity) +
                "). Call setTextureSize() first.");
  } else if (newDataSize > managedCapacity) {
    exception("ManagedBuffer " + name + " setDataHost() called with data that exceeds capacity (" +
              std::to_string(newDataSize) + " > " + std::to_string(managedCapacity) +
              "). Call resize() or setCapacity() first.");
  }
  if (newDataSize > 0 && newData == nullptr) {
    exception("ManagedBuffer " + name + " setDataHost() called with null pointer and non-zero size (" +
              std::to_string(newDataSize) + ").");
  }
  // Restore the invariant (data may have been cleared by invalidateHostBuffer()).
  if (data.size() != managedCapacity) data.resize(managedCapacity);
  if (newDataSize > 0) {
    std::copy(newData, newData + newDataSize, data.begin());
  }
  bool sizeChanged = (newDataSize != currentSize);
  currentSize = newDataSize;
  if (deviceBufferType == DeviceBufferType::Texture1d) {
    sizeX = static_cast<uint32_t>(newDataSize);
  }
  hostBufferValid = true;
  deviceBufferValid = false;
  dataVersion++;
  notifyDataChanged(sizeChanged);
  requestRedraw();
}

template <typename T>
void ManagedBuffer<T>::setDataHost(const std::vector<T>& newData) {
  setDataHost(newData.data(), newData.size());
}

template <typename T>
std::vector<T> ManagedBuffer<T>::getDataCopy() {
  ensureHostBufferPopulated();
  // Return only the logically-valid elements; data may have capacity slack past currentSize.
  return std::vector<T>(data.begin(), data.begin() + currentSize);
}

template <typename T>
void ManagedBuffer<T>::markHostBufferUpdated() {
  hostBufferValid = true;
  deviceBufferValid = false;
  dataVersion++;
  notifyDataChanged(false);
  requestRedraw();
}

template <typename T>
void ManagedBuffer<T>::ensureDeviceBufferPopulated() {

  // Handle computed buffers
  if (isInNeedsComputeState() || hasStaleDependency()) {
    runComputeFunc();
    // some compute funcs operate directly on the device buffer, others populate the host buffer,
    // the logic below will do the right thing in either case
  }

  if (hasDeviceBuffer() && deviceBufferValid) return;

  // Populate from host data (will throw if neither host nor device has valid data)
  ensureHostBufferPopulated();

  if (deviceBufferType == DeviceBufferType::Attribute) {
    if (!renderAttributeBuffer) {
      renderAttributeBuffer = generateAttributeBuffer<T>(render::engine);
      renderAttributeBuffer->setBufferSize(managedCapacity);
    }
    renderAttributeBuffer->setData(data, 0, currentSize);
  } else {
    if (!renderTextureBuffer) {
      renderTextureBuffer = generateTextureBuffer<T>(deviceBufferType, render::engine);
      switch (deviceBufferType) {
      case DeviceBufferType::Attribute:
        exception("bad call");
        break;
      case DeviceBufferType::Texture1d:
        // Allocate GPU texture at the full managed capacity so future within-capacity resizes
        // don't require a new GPU buffer. setData() below uploads only currentSize elements.
        renderTextureBuffer->resize(static_cast<uint32_t>(managedCapacity));
        break;
      case DeviceBufferType::Texture2d:
        renderTextureBuffer->resize(sizeX, sizeY);
        break;
      case DeviceBufferType::Texture3d:
        renderTextureBuffer->resize(sizeX, sizeY, sizeZ);
        break;
      }
    }
    renderTextureBuffer->setData(data, 0, currentSize);
  }

  deviceBufferValid = true;
}

template <typename T>
T ManagedBuffer<T>::getValue(size_t ind) {

  // For the texture case, always copy to the host and pull from there
  if (deviceBufferTypeIsTexture()) {
    ensureHostBufferPopulated();
  }

  if (isInNeedsComputeState() || hasStaleDependency()) {
    runComputeFunc();
  }

  if (hostBufferValid) {
    if (ind >= currentSize)
      exception("out of bounds access in ManagedBuffer " + name + " getValue(" + std::to_string(ind) + ")");
    return data[ind];
  }

  if (!hostBufferValid && deviceBufferValid) {
    // NOTE: right now this case should never happen unless deviceBufferType == DeviceBufferType::Attribute.
    // In the texture case, we cannot get a single pixel from the backend anyway, so we always
    // call ensureHostBufferPopulated() above and do the host access.

    if (ind >= currentSize)
      exception("out of bounds access in ManagedBuffer " + name + " getValue(" + std::to_string(ind) + ")");

    return getAttributeBufferData<T>(*renderAttributeBuffer, ind);
  }

  exception("ManagedBuffer " + name + " getValue() called with no valid data on host or device");
  return T(); // dummy return
}

template <typename T>
T ManagedBuffer<T>::getValue(size_t indX, size_t indY) {
  checkDeviceBufferTypeIs(DeviceBufferType::Texture2d);
  // always call the single-indexed version, which will default to a host copy and host lookup
  // we can't grab a single texture pixel from the openGL backend anyway
  return getValue(sizeY * indX + indY);
}

template <typename T>
T ManagedBuffer<T>::getValue(size_t indX, size_t indY, size_t indZ) {
  checkDeviceBufferTypeIs(DeviceBufferType::Texture3d);
  // always call the single-indexed version, which will default to a host copy and host lookup
  // we can't grab a single texture pixel from the openGL backend anyway
  return getValue(sizeZ * sizeY * indX + sizeZ * indY + indZ);
}

template <typename T>
std::string ManagedBuffer<T>::summaryString() const {

  std::string str = "";

  str += "[" + name + "]";
  str += "  hostValid: " + std::string(hostBufferValid ? "T" : "F");
  str += "  deviceValid: " + std::string(deviceBufferValid ? "T" : "F");
  str += "  hasComputeFunc: " + std::string(dataGetsComputed ? "T" : "F");
  str += "  size: " + std::to_string(currentSize) + " / " + std::to_string(managedCapacity);
  str += "  device type: ";
  switch (deviceBufferType) {
  case DeviceBufferType::Attribute:
    str += "Attribute";
    break;
  case DeviceBufferType::Texture1d:
    str += "Texture1d";
    break;
  case DeviceBufferType::Texture2d:
    str += "Texture2d";
    break;
  case DeviceBufferType::Texture3d:
    str += "Texture3d";
    break;
  }

  return str;
}


template <typename T>
void ManagedBuffer<T>::recomputeIfPopulated() {
  if (!dataGetsComputed) { // sanity check
    exception("called recomputeIfPopulated() on buffer which does not get computed");
  }

  // if not populated (NeedsCompute state), quick out
  if (!hostBufferValid && !deviceBufferValid) {
    return;
  }

  invalidateHostBuffer();
  deviceBufferValid = false;
  runComputeFunc();
  if (hostBufferValid) {
    markHostBufferUpdated();
  }
}

template <typename T>
std::shared_ptr<render::TextureBuffer> ManagedBuffer<T>::getRenderTextureBuffer() {
  checkDeviceBufferTypeIsTexture();
  ensureDeviceBufferPopulated();
  return renderTextureBuffer;
}

template <typename T>
void ManagedBuffer<T>::markDeviceBufferUpdated() {
  invalidateHostBuffer(); // also clears data
  deviceBufferValid = true;
  dataVersion++;
  notifyDataChanged(false);
  requestRedraw();
}

template <typename T>
std::vector<T> ManagedBuffer<T>::getIndexedDataCopy(ManagedBuffer<uint32_t>& indices) {
  checkDeviceBufferTypeIs(DeviceBufferType::Attribute);
  ensureHostBufferPopulated();
  indices.ensureHostBufferPopulated();
  size_t nInds = indices.size();
  std::vector<T> result(nInds);
  for (size_t i = 0; i < nInds; i++) {
    result[i] = data[indices.data[i]];
  }
  return result;
}

template <typename T>
void ManagedBuffer<T>::invalidateHostBuffer() {
  ManagedBufferBase::invalidateHostBuffer();
  data.clear();
}

template <typename T>
typename ManagedBuffer<T>::CanonicalDataSource ManagedBuffer<T>::currentCanonicalDataSource() {

  // Always prefer the host data if it is up to date
  if (hostBufferValid) {
    return CanonicalDataSource::HostData;
  }

  // Check if the render buffer contains the canonical data
  if (deviceBufferValid) {
    return CanonicalDataSource::RenderBuffer;
  }

  if (dataGetsComputed) {
    return CanonicalDataSource::NeedsCompute;
  }

  // error! should always be one of the above
  exception("ManagedBuffer " + name +
            " does not have a data in either host or device buffers, nor a compute function.");
  return CanonicalDataSource::HostData; // dummy return
}


// === Interact with the buffer registry

std::tuple<bool, ManagedBufferType> ManagedBufferRegistry::hasManagedBufferType(std::string name) {

  // clang-format off

  if (hasManagedBuffer<float>(name))  return std::make_tuple(true, ManagedBufferType::Float);
  if (hasManagedBuffer<double>(name)) return std::make_tuple(true, ManagedBufferType::Double);

  if (hasManagedBuffer<glm::vec2>(name)) return std::make_tuple(true, ManagedBufferType::Vec2);
  if (hasManagedBuffer<glm::vec3>(name)) return std::make_tuple(true, ManagedBufferType::Vec3);
  if (hasManagedBuffer<glm::vec4>(name)) return std::make_tuple(true, ManagedBufferType::Vec4);
  
  if (hasManagedBuffer<std::array<glm::vec3,2>>(name)) return std::make_tuple(true, ManagedBufferType::Arr2Vec3);
  if (hasManagedBuffer<std::array<glm::vec3,3>>(name)) return std::make_tuple(true, ManagedBufferType::Arr3Vec3);
  if (hasManagedBuffer<std::array<glm::vec3,4>>(name)) return std::make_tuple(true, ManagedBufferType::Arr4Vec3);
  
  if (hasManagedBuffer<int32_t>(name))  return std::make_tuple(true, ManagedBufferType::Int32);
  if (hasManagedBuffer<glm::ivec2>(name)) return std::make_tuple(true, ManagedBufferType::IVec2);
  if (hasManagedBuffer<glm::ivec3>(name)) return std::make_tuple(true, ManagedBufferType::IVec3);
  if (hasManagedBuffer<glm::ivec4>(name)) return std::make_tuple(true, ManagedBufferType::IVec4);

  if (hasManagedBuffer<uint32_t>(name)) return std::make_tuple(true, ManagedBufferType::UInt32);
  if (hasManagedBuffer<glm::uvec2>(name)) return std::make_tuple(true, ManagedBufferType::UVec2);
  if (hasManagedBuffer<glm::uvec3>(name)) return std::make_tuple(true, ManagedBufferType::UVec3);
  if (hasManagedBuffer<glm::uvec4>(name)) return std::make_tuple(true, ManagedBufferType::UVec4);

  // clang-format on

  return std::make_tuple(false, ManagedBufferType::Float);
}

// === Explicit template instantiation for the supported types

// Attribute versions

template class ManagedBuffer<float>;
template class ManagedBuffer<double>;

template class ManagedBuffer<glm::vec2>;
template class ManagedBuffer<glm::vec3>;
template class ManagedBuffer<glm::vec4>;

template class ManagedBuffer<std::array<glm::vec3, 2>>;
template class ManagedBuffer<std::array<glm::vec3, 3>>;
template class ManagedBuffer<std::array<glm::vec3, 4>>;

template class ManagedBuffer<int32_t>;
template class ManagedBuffer<glm::ivec2>;
template class ManagedBuffer<glm::ivec3>;
template class ManagedBuffer<glm::ivec4>;

template class ManagedBuffer<uint32_t>;
template class ManagedBuffer<glm::uvec2>;
template class ManagedBuffer<glm::uvec3>;
template class ManagedBuffer<glm::uvec4>;

// Buffer maps

template struct ManagedBufferMap<float>;
template struct ManagedBufferMap<double>;

template struct ManagedBufferMap<glm::vec2>;
template struct ManagedBufferMap<glm::vec3>;
template struct ManagedBufferMap<glm::vec4>;

template struct ManagedBufferMap<std::array<glm::vec3, 2>>;
template struct ManagedBufferMap<std::array<glm::vec3, 3>>;
template struct ManagedBufferMap<std::array<glm::vec3, 4>>;

template struct ManagedBufferMap<int32_t>;
template struct ManagedBufferMap<glm::ivec2>;
template struct ManagedBufferMap<glm::ivec3>;
template struct ManagedBufferMap<glm::ivec4>;

template struct ManagedBufferMap<uint32_t>;
template struct ManagedBufferMap<glm::uvec2>;
template struct ManagedBufferMap<glm::uvec3>;
template struct ManagedBufferMap<glm::uvec4>;


// clang-format off

template<> ManagedBufferMap<float>&                    ManagedBufferMap<float>::getManagedBufferMapRef                   (ManagedBufferRegistry* r) { return r->managedBufferMap_float; }
template<> ManagedBufferMap<double>&                   ManagedBufferMap<double>::getManagedBufferMapRef                  (ManagedBufferRegistry* r) { return r->managedBufferMap_double; }
template<> ManagedBufferMap<glm::vec2>&                ManagedBufferMap<glm::vec2>::getManagedBufferMapRef               (ManagedBufferRegistry* r) { return r->managedBufferMap_vec2; }
template<> ManagedBufferMap<glm::vec3>&                ManagedBufferMap<glm::vec3>::getManagedBufferMapRef               (ManagedBufferRegistry* r) { return r->managedBufferMap_vec3; }
template<> ManagedBufferMap<glm::vec4>&                ManagedBufferMap<glm::vec4>::getManagedBufferMapRef               (ManagedBufferRegistry* r) { return r->managedBufferMap_vec4; }
template<> ManagedBufferMap<std::array<glm::vec3,2>>&  ManagedBufferMap<std::array<glm::vec3,2>>::getManagedBufferMapRef (ManagedBufferRegistry* r) { return r->managedBufferMap_arr2vec3; }
template<> ManagedBufferMap<std::array<glm::vec3,3>>&  ManagedBufferMap<std::array<glm::vec3,3>>::getManagedBufferMapRef (ManagedBufferRegistry* r) { return r->managedBufferMap_arr3vec3; }
template<> ManagedBufferMap<std::array<glm::vec3,4>>&  ManagedBufferMap<std::array<glm::vec3,4>>::getManagedBufferMapRef (ManagedBufferRegistry* r) { return r->managedBufferMap_arr4vec3; }
template<> ManagedBufferMap<int32_t>&                  ManagedBufferMap<int32_t>::getManagedBufferMapRef                 (ManagedBufferRegistry* r) { return r->managedBufferMap_int32; }
template<> ManagedBufferMap<glm::ivec2>&               ManagedBufferMap<glm::ivec2>::getManagedBufferMapRef              (ManagedBufferRegistry* r) { return r->managedBufferMap_ivec2; }
template<> ManagedBufferMap<glm::ivec3>&               ManagedBufferMap<glm::ivec3>::getManagedBufferMapRef              (ManagedBufferRegistry* r) { return r->managedBufferMap_ivec3; }
template<> ManagedBufferMap<glm::ivec4>&               ManagedBufferMap<glm::ivec4>::getManagedBufferMapRef              (ManagedBufferRegistry* r) { return r->managedBufferMap_ivec4; }
template<> ManagedBufferMap<uint32_t>&                 ManagedBufferMap<uint32_t>::getManagedBufferMapRef                (ManagedBufferRegistry* r) { return r->managedBufferMap_uint32; }
template<> ManagedBufferMap<glm::uvec2>&               ManagedBufferMap<glm::uvec2>::getManagedBufferMapRef              (ManagedBufferRegistry* r) { return r->managedBufferMap_uvec2; }
template<> ManagedBufferMap<glm::uvec3>&               ManagedBufferMap<glm::uvec3>::getManagedBufferMapRef              (ManagedBufferRegistry* r) { return r->managedBufferMap_uvec3; }
template<> ManagedBufferMap<glm::uvec4>&               ManagedBufferMap<glm::uvec4>::getManagedBufferMapRef              (ManagedBufferRegistry* r) { return r->managedBufferMap_uvec4; }

// clang-format on

} // namespace render

std::string typeName(ManagedBufferType type) { return enum_to_string(type); };

} // namespace polyscope
