// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run

#pragma once

namespace polyscope {

template <class TI, class TC>
void SparseVolumeGridNodeColorQuantity::updateData(const TI& nodeIndices, const TC& nodeColors) {
  if (adaptorF_size(nodeIndices) != adaptorF_size(nodeColors)) {
    exception("SparseVolumeGridNodeColorQuantity::updateData: nodeIndices and nodeColors must have the same size");
  }
  updateDataImpl(standardizeVectorArray<glm::ivec3, 3>(nodeIndices), standardizeVectorArray<glm::vec3, 3>(nodeColors));
}

} // namespace polyscope
