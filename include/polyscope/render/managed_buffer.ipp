// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run

#pragma once

namespace polyscope {
namespace render {

// === Inlined ManagedBuffer<T> accessors ===

template <typename T>
inline size_t ManagedBuffer<T>::size() const {
  return currentSize;
}

template <typename T>
inline size_t ManagedBuffer<T>::capacity() const {
  return managedCapacity;
}

template <typename T>
inline DeviceBufferType ManagedBuffer<T>::getDeviceBufferType() const {
  return deviceBufferType;
}

template <typename T>
inline const T* ManagedBuffer<T>::begin() const {
#ifndef NDEBUG
  if (!hostBufferValid) exception("ManagedBuffer " + name + " begin() called without ensureHostBufferPopulated()");
#endif
  return data.data();
}

template <typename T>
inline const T* ManagedBuffer<T>::end() const {
#ifndef NDEBUG
  if (!hostBufferValid) exception("ManagedBuffer " + name + " end() called without ensureHostBufferPopulated()");
#endif
  return data.data() + currentSize;
}

template <typename T>
inline T ManagedBuffer<T>::getHostValue(size_t ind) const {
#ifndef NDEBUG
  if (!hostBufferValid)
    exception("ManagedBuffer " + name + " getHostValue() called without ensureHostBufferPopulated()");
#endif
  return data[ind];
}

template <typename T>
inline T ManagedBuffer<T>::getHostValue(size_t indX, size_t indY) const {
#ifndef NDEBUG
  if (!hostBufferValid)
    exception("ManagedBuffer " + name + " getHostValue() called without ensureHostBufferPopulated()");
  checkDeviceBufferTypeIs(DeviceBufferType::Texture2d);
#endif
  return getHostValue(sizeY * indX + indY);
}

template <typename T>
inline T ManagedBuffer<T>::getHostValue(size_t indX, size_t indY, size_t indZ) const {
#ifndef NDEBUG
  if (!hostBufferValid)
    exception("ManagedBuffer " + name + " getHostValue() called without ensureHostBufferPopulated()");
  checkDeviceBufferTypeIs(DeviceBufferType::Texture3d);
#endif
  return getHostValue(sizeZ * sizeY * indX + sizeZ * indY + indZ);
}

template <typename T>
inline void ManagedBuffer<T>::setHostValue(size_t ind, T val) {
#ifndef NDEBUG
  if (!hostBufferValid)
    exception("ManagedBuffer " + name + " setHostValue() called without ensureHostBufferPopulated()");
#endif
  data[ind] = val;
  // NOTE: intentionally no side-effects here. Caller must call markHostBufferUpdated() after all writes are done.
}

template <typename T>
inline void ManagedBuffer<T>::setHostValue(size_t indX, size_t indY, T val) {
#ifndef NDEBUG
  if (!hostBufferValid)
    exception("ManagedBuffer " + name + " setHostValue() called without ensureHostBufferPopulated()");
  checkDeviceBufferTypeIs(DeviceBufferType::Texture2d);
#endif
  setHostValue(sizeY * indX + indY, val);
}

template <typename T>
inline void ManagedBuffer<T>::setHostValue(size_t indX, size_t indY, size_t indZ, T val) {
#ifndef NDEBUG
  if (!hostBufferValid)
    exception("ManagedBuffer " + name + " setHostValue() called without ensureHostBufferPopulated()");
  checkDeviceBufferTypeIs(DeviceBufferType::Texture3d);
#endif
  setHostValue(sizeZ * sizeY * indX + sizeZ * indY + indZ, val);
}


// === ManagedBufferRegistry / ManagedBufferMap templates ===

template <typename T>
ManagedBuffer<T>& ManagedBufferRegistry::getManagedBuffer(std::string name) {
  return ManagedBufferMap<T>::getManagedBufferMapRef(this).getManagedBuffer(name);
}

template <typename T>
bool ManagedBufferRegistry::hasManagedBuffer(std::string name) {
  return ManagedBufferMap<T>::getManagedBufferMapRef(this).hasManagedBuffer(name);
}

template <typename T>
void ManagedBufferRegistry::addManagedBuffer(ManagedBuffer<T>* buffer) {
  ManagedBufferMap<T>::getManagedBufferMapRef(this).addManagedBuffer(buffer);
}

template <typename T>
void ManagedBufferMap<T>::addManagedBuffer(ManagedBuffer<T>* buffer) {
  for (ManagedBuffer<T>* buff : allBuffers) {
    if (buff->name == buffer->name) {
      exception("managed buffer map already contains buffer of name " + buff->name);
    }
  }
  allBuffers.push_back(buffer);
}


template <typename T>
void ManagedBufferRegistry::removeManagedBuffer(ManagedBuffer<T>* buffer) {
  ManagedBufferMap<T>::getManagedBufferMapRef(this).removeManagedBuffer(buffer);
}

template <typename T>
void ManagedBufferMap<T>::removeManagedBuffer(ManagedBuffer<T>* buffer) {
  for (auto it = allBuffers.begin(); it != allBuffers.end(); ++it) {
    if ((*it)->name == buffer->name) {
      allBuffers.erase(it);
      return;
    }
  }

  // if it is not present, this will silently do nothing
}

template <typename T>
ManagedBuffer<T>& ManagedBufferMap<T>::getManagedBuffer(std::string name) {

  // WARNING: this logic is duplicated between has- and get- functions

  auto endsWith = [](std::string const& str, std::string const& query) -> bool {
    if (query.size() > str.size()) return false;
    return std::equal(query.rbegin(), query.rend(), str.rbegin());
  };


  for (ManagedBuffer<T>* buff : allBuffers) {
    if (endsWith(buff->name, "#" + name)) {
      return *buff;
    }
  }

  exception("managed buffer map does not contain buffer of name " + name);
  return *allBuffers[0]; // invalid, never executed
}

template <typename T>
bool ManagedBufferMap<T>::hasManagedBuffer(std::string name) {

  // WARNING: this logic is duplicated between has- and get- functions

  auto endsWith = [](std::string const& str, std::string const& query) -> bool {
    if (query.size() > str.size()) return false;
    return std::equal(query.rbegin(), query.rend(), str.rbegin());
  };


  for (ManagedBuffer<T>* buff : allBuffers) {
    if (endsWith(buff->name, "#" + name)) {
      return true;
    }
  }

  return false;
}

} // namespace render
} // namespace polyscope
