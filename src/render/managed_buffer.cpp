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

// === ManagedBufferBase implementations ===

ManagedBufferBase::ManagedBufferBase(ManagedBufferRegistry* registry_, const std::string& name_, bool dataGetsComputed_,
                                     bool hostBufferValid_)
    : name(name_), uniqueID(internal::getNextUniqueID()), registry(registry_), dataGetsComputed(dataGetsComputed_),
      hostBufferValid(hostBufferValid_), deviceBufferValid(false) {}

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
                                std::function<void()> computeFunc_)
    : ManagedBufferBase(registry_, name_, /*dataGetsComputed=*/true, /*hostBufferValid=*/false) {

  computeFunc = computeFunc_;
  managedCapacity = 0;
  currentSize = 0;

  if (registry) {
    registry->addManagedBuffer<T>(this);
  }
}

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
  if (dimsChanged && renderTextureBuffer) renderTextureBuffer->resize(sizeX_, sizeY_);
  hostBufferValid = true;
  deviceBufferValid = false;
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
  if (dimsChanged && renderTextureBuffer) renderTextureBuffer->resize(sizeX_, sizeY_, sizeZ_);
  hostBufferValid = true;
  deviceBufferValid = false;
}

template <typename T>
std::array<uint32_t, 3> ManagedBuffer<T>::getTextureSize() const {
  if (deviceBufferType == DeviceBufferType::Attribute) exception("managed buffer is not a texture");
  return std::array<uint32_t, 3>{sizeX, sizeY, sizeZ};
}

template <typename T>
size_t ManagedBuffer<T>::capacity() const {
  return managedCapacity;
}

template <typename T>
bool ManagedBuffer<T>::resize(size_t newSize) {
  if (deviceBufferType == DeviceBufferType::Texture2d || deviceBufferType == DeviceBufferType::Texture3d)
    exception("resize() is not valid for 2D/3D texture buffers; use setTextureSize() instead");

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

    invalidateIndexedViews();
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

  if (isInNeedsComputeState()) {
    // Stay in NeedsCompute state — record the capacity (and resize any existing GPU buffer)
    // without marking host data valid or prematurely allocating the host vector.
    managedCapacity = newCapacity;
    if (renderAttributeBuffer) renderAttributeBuffer->setBufferSize(newCapacity);
    if (renderTextureBuffer) renderTextureBuffer->resize(static_cast<uint32_t>(newCapacity));
    return;
  }

  // Before invalidating the GPU buffer, copy any device-side changes back to the host.
  ensureHostBufferPopulated();

  // Resize data to the new capacity (maintaining the invariant data.size() == managedCapacity).
  data.resize(newCapacity);
  managedCapacity = newCapacity;

  // Reallocate any existing GPU buffer in-place to accommodate the new capacity.
  if (renderAttributeBuffer) renderAttributeBuffer->setBufferSize(newCapacity);
  if (renderTextureBuffer) renderTextureBuffer->resize(static_cast<uint32_t>(newCapacity));

  hostBufferValid = true;
  deviceBufferValid = false;
}


template <typename T>
void ManagedBuffer<T>::ensureHostBufferPopulated() {

  if (hostBufferValid) {
    // good to go, nothing needs to be done
    return;
  }

  if (!hostBufferValid && deviceBufferValid) {
    // RenderBuffer case: copy data back from device to host
    if (deviceBufferTypeIsTexture()) {
      if (!renderTextureBuffer) exception("render buffer should be allocated but isn't");

      // copy the data back from the renderBuffer
      // TODO not implemented yet
      exception("copy-back from texture not implemented yet");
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

  if (isInNeedsComputeState()) {
    // NeedsCompute case: run the compute function
    computeFunc();
    // Note: computeFunc is expected to call resize()+setHostValue() or setDataHost(), which sets hostBufferValid=true
    return;
  }

  // error! should always be one of the above
  exception("ManagedBuffer " + name + " does not have data in either host or device buffers, nor a compute function.");
}


template <typename T>
void ManagedBuffer<T>::setDataHost(const std::vector<T>& newData) {
  if (deviceBufferType == DeviceBufferType::Texture2d || deviceBufferType == DeviceBufferType::Texture3d) {
    if (newData.size() != managedCapacity)
      exception("ManagedBuffer " + name + " setDataHost() called with data size (" + std::to_string(newData.size()) +
                ") that does not match texture size (" + std::to_string(managedCapacity) +
                "). Call setTextureSize() first.");
  } else if (newData.size() > managedCapacity) {
    exception("ManagedBuffer " + name + " setDataHost() called with data that exceeds capacity (" +
              std::to_string(newData.size()) + " > " + std::to_string(managedCapacity) +
              "). Call resize() or setCapacity() first.");
  }
  // Restore the invariant (data may have been cleared by invalidateHostBuffer()).
  if (data.size() != managedCapacity) data.resize(managedCapacity);
  std::copy(newData.begin(), newData.end(), data.begin());
  currentSize = newData.size();
  if (deviceBufferType == DeviceBufferType::Texture1d) {
    sizeX = static_cast<uint32_t>(newData.size());
  }
  hostBufferValid = true;
  deviceBufferValid = false;
  invalidateIndexedViews();
  requestRedraw();
}

template <typename T>
std::vector<T> ManagedBuffer<T>::getDataCopy() {
  ensureHostBufferPopulated();
  // Return only the logically-valid elements; data may have capacity slack past currentSize.
  return std::vector<T>(data.begin(), data.begin() + currentSize);
}

template <typename T>
const T* ManagedBuffer<T>::begin() const {
#ifndef NDEBUG
  if (!hostBufferValid) exception("ManagedBuffer " + name + " begin() called without ensureHostBufferPopulated()");
#endif
  return data.data();
}

template <typename T>
const T* ManagedBuffer<T>::end() const {
#ifndef NDEBUG
  if (!hostBufferValid) exception("ManagedBuffer " + name + " end() called without ensureHostBufferPopulated()");
#endif
  return data.data() + currentSize;
}

template <typename T>
T ManagedBuffer<T>::getHostValue(size_t ind) const {
#ifndef NDEBUG
  if (!hostBufferValid)
    exception("ManagedBuffer " + name + " getHostValue() called without ensureHostBufferPopulated()");
#endif
  return data[ind];
}

template <typename T>
T ManagedBuffer<T>::getHostValue(size_t indX, size_t indY) const {
#ifndef NDEBUG
  if (!hostBufferValid)
    exception("ManagedBuffer " + name + " getHostValue() called without ensureHostBufferPopulated()");
  checkDeviceBufferTypeIs(DeviceBufferType::Texture2d);
#endif
  return getHostValue(sizeY * indX + indY);
}

template <typename T>
T ManagedBuffer<T>::getHostValue(size_t indX, size_t indY, size_t indZ) const {
#ifndef NDEBUG
  if (!hostBufferValid)
    exception("ManagedBuffer " + name + " getHostValue() called without ensureHostBufferPopulated()");
  checkDeviceBufferTypeIs(DeviceBufferType::Texture3d);
#endif
  return getHostValue(sizeZ * sizeY * indX + sizeZ * indY + indZ);
}

template <typename T>
void ManagedBuffer<T>::setHostValue(size_t ind, T val) {
#ifndef NDEBUG
  if (!hostBufferValid)
    exception("ManagedBuffer " + name + " setHostValue() called without ensureHostBufferPopulated()");
#endif
  data[ind] = val;
  // NOTE: intentionally no side-effects here. Caller must call markHostBufferUpdated() after all writes are done.
}

template <typename T>
void ManagedBuffer<T>::setHostValue(size_t indX, size_t indY, T val) {
#ifndef NDEBUG
  if (!hostBufferValid)
    exception("ManagedBuffer " + name + " setHostValue() called without ensureHostBufferPopulated()");
  checkDeviceBufferTypeIs(DeviceBufferType::Texture2d);
#endif
  setHostValue(sizeY * indX + indY, val);
}

template <typename T>
void ManagedBuffer<T>::setHostValue(size_t indX, size_t indY, size_t indZ, T val) {
#ifndef NDEBUG
  if (!hostBufferValid)
    exception("ManagedBuffer " + name + " setHostValue() called without ensureHostBufferPopulated()");
  checkDeviceBufferTypeIs(DeviceBufferType::Texture3d);
#endif
  setHostValue(sizeZ * sizeY * indX + sizeZ * indY + indZ, val);
}

template <typename T>
void ManagedBuffer<T>::markHostBufferUpdated() {
  hostBufferValid = true;
  deviceBufferValid = false;
  invalidateIndexedViews();
  requestRedraw();
}

template <typename T>
void ManagedBuffer<T>::syncDeviceBufferIfNeeded() {
  bool hasDeviceBuffer = (renderAttributeBuffer || renderTextureBuffer);
  if (!hasDeviceBuffer || deviceBufferValid) return;

  if (!hostBufferValid) {
    // Neither host nor device has valid data at draw time. This is a bug: either the buffer was
    // never populated, or getRenderAttributeBuffer() was not called before draw (which would have
    // triggered the compute function and set deviceBufferValid).
    exception("ManagedBuffer " + name + " has no valid data on host or device at draw time");
  }

  // Host data is valid. Copy only the logically-valid elements [0, currentSize) to device.
  if (renderAttributeBuffer) {
    renderAttributeBuffer->setData(data, 0, currentSize);
  }
  if (renderTextureBuffer) {
    renderTextureBuffer->setData(data, 0, currentSize);
  }
  deviceBufferValid = true;
}

template <typename T>
void ManagedBuffer<T>::syncToDeviceIfNeeded() {
  bool hasDeviceBuffer = (renderAttributeBuffer || renderTextureBuffer);
  bool hasIndexedViews = !existingIndexedViews.empty();

  // Quick exit: any existing device buffer is current and indexed views are up to date.
  if ((!hasDeviceBuffer || deviceBufferValid) && (!hasIndexedViews || indexedViewsValid)) return;

  if (!deviceBufferValid && !hostBufferValid) {
    // Neither host nor device has valid data at draw time. This is a bug: either the buffer was
    // never populated, or getRenderAttributeBuffer() was not called before draw (which would have
    // triggered the compute function and set deviceBufferValid).
    exception("ManagedBuffer " + name + " has no valid data on host or device at draw time");
  }

  syncDeviceBufferIfNeeded();

  // Update all indexed views eagerly whenever the source buffer is synced. Updating all live views at once
  // (rather than tracking pull-based staleness per view in ShaderProgram) keeps the API simple, and in practice a
  // buffer almost always has only one indexed view (or views that are all used together in the same draw call).
  // TODO: revisit indexed-view updating here (and the syncDeviceBufferIfNeeded() helper split) once dependency
  // tracking is implemented, as that may give us cleaner options.
  if (hasIndexedViews && !indexedViewsValid) {
    updateIndexedViews();
  }
}

template <typename T>
T ManagedBuffer<T>::getValue(size_t ind) {

  // For the texture case, always copy to the host and pull from there
  if (deviceBufferTypeIsTexture()) {
    ensureHostBufferPopulated();
  }

  if (hostBufferValid) {
    if (ind >= currentSize)
      exception("out of bounds access in ManagedBuffer " + name + " getValue(" + std::to_string(ind) + ")");
    return data[ind];
  }

  if (isInNeedsComputeState()) {
    computeFunc();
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
size_t ManagedBuffer<T>::size() const {
  return currentSize;
}

template <typename T>
DeviceBufferType ManagedBuffer<T>::getDeviceBufferType() const {
  return deviceBufferType;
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
  computeFunc();
  markHostBufferUpdated();
}

template <typename T>
std::shared_ptr<render::AttributeBuffer> ManagedBuffer<T>::getRenderAttributeBuffer() {
  checkDeviceBufferTypeIs(DeviceBufferType::Attribute);

  if (!renderAttributeBuffer) {
    ensureHostBufferPopulated();
    renderAttributeBuffer = generateAttributeBuffer<T>(render::engine);
    renderAttributeBuffer->setBufferSize(managedCapacity);
    renderAttributeBuffer->setData(data, 0, currentSize);
    deviceBufferValid = true;
  }
  return renderAttributeBuffer;
}

template <typename T>
std::shared_ptr<render::TextureBuffer> ManagedBuffer<T>::getRenderTextureBuffer() {
  checkDeviceBufferTypeIsTexture();

  if (!renderTextureBuffer) {
    ensureHostBufferPopulated();
    renderTextureBuffer = generateTextureBuffer<T>(deviceBufferType, render::engine);

    // templatize this?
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

    renderTextureBuffer->setData(data, 0, currentSize);
    deviceBufferValid = true;
  }
  return renderTextureBuffer;
}

template <typename T>
void ManagedBuffer<T>::markRenderAttributeBufferUpdated() {
  checkDeviceBufferTypeIs(DeviceBufferType::Attribute);

  invalidateHostBuffer(); // also clears data
  deviceBufferValid = true;
  invalidateIndexedViews();
  requestRedraw();
}

template <typename T>
void ManagedBuffer<T>::markRenderTextureBufferUpdated() {
  checkDeviceBufferTypeIsTexture();

  invalidateHostBuffer(); // also clears data
  deviceBufferValid = true;
  requestRedraw();
}

template <typename T>
std::shared_ptr<render::AttributeBuffer>
ManagedBuffer<T>::getIndexedRenderAttributeBuffer(ManagedBuffer<uint32_t>& indices) {
  checkDeviceBufferTypeIs(DeviceBufferType::Attribute);

  removeDeletedIndexedViews(); // periodic filtering

  // Check if we have already created this indexed view, and if so just return it
  for (std::tuple<render::ManagedBuffer<uint32_t>*, std::weak_ptr<render::AttributeBuffer>>& existingView :
       existingIndexedViews) {

    // Check viewBufferPtr first: when the owning structure/program is destroyed, viewBufferPtr expires
    // before the cached indexPtr can dangle (see lifetime note on existingIndexedViews in managed_buffer.h).
    render::ManagedBuffer<uint32_t>* indexPtr = std::get<0>(existingView);
    std::shared_ptr<render::AttributeBuffer> viewBufferPtr = std::get<1>(existingView).lock();
    if (viewBufferPtr && indexPtr->uniqueID == indices.uniqueID) {
      return viewBufferPtr;
    }
  }

  // We don't have it. Create a new one and populate it.
  std::shared_ptr<render::AttributeBuffer> newBuffer = generateAttributeBuffer<T>(render::engine);
  updateIndexedView(indices, newBuffer);
  existingIndexedViews.emplace_back(&indices, newBuffer);

  return newBuffer;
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
void ManagedBuffer<T>::updateIndexedView(ManagedBuffer<uint32_t>& indices,
                                         std::shared_ptr<render::AttributeBuffer> viewBuffer) {
  checkDeviceBufferTypeIs(DeviceBufferType::Attribute);

  // Ensure the source and index buffers are allocated and current on device without forcing host readback.
  std::shared_ptr<render::AttributeBuffer> srcBuf = getRenderAttributeBuffer();
  syncDeviceBufferIfNeeded();

  std::shared_ptr<render::AttributeBuffer> idxBuf = indices.getRenderAttributeBuffer();
  indices.syncDeviceBufferIfNeeded();

  // Gather on-device into viewBuffer
  render::engine->gatherIndexedAttributeBuffer(srcBuf, idxBuf, viewBuffer, indices.size());
}

template <typename T>
void ManagedBuffer<T>::updateIndexedViews() {
  checkDeviceBufferTypeIs(DeviceBufferType::Attribute);

  removeDeletedIndexedViews(); // periodic filtering

  for (std::tuple<render::ManagedBuffer<uint32_t>*, std::weak_ptr<render::AttributeBuffer>>& existingView :
       existingIndexedViews) {

    std::shared_ptr<render::AttributeBuffer> viewBufferPtr = std::get<1>(existingView).lock();
    if (!viewBufferPtr) continue; // skip if it has been deleted (will be removed eventually)

    // Safe under the existingIndexedViews lifetime invariant: if viewBufferPtr is still alive, indexPtr is too.
    render::ManagedBuffer<uint32_t>* indexPtr = std::get<0>(existingView);
    updateIndexedView(*indexPtr, viewBufferPtr);
  }

  indexedViewsValid = true;
  requestRedraw();
}

template <typename T>
void ManagedBuffer<T>::removeDeletedIndexedViews() {
  checkDeviceBufferTypeIs(DeviceBufferType::Attribute);

  // "erase-remove idiom"
  // (remove list entries for which the view weak_ptr has .expired() == true)
  existingIndexedViews.erase(
      std::remove_if(
          existingIndexedViews.begin(), existingIndexedViews.end(),
          [](const std::tuple<render::ManagedBuffer<uint32_t>*, std::weak_ptr<render::AttributeBuffer>>& entry)
              -> bool { return std::get<1>(entry).expired(); }),
      existingIndexedViews.end());
}

template <typename T>
void ManagedBuffer<T>::invalidateIndexedViews() {
  if (!existingIndexedViews.empty()) {
    indexedViewsValid = false;
  }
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
