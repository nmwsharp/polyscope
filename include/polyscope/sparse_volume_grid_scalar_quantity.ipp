// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run

#pragma once

namespace polyscope {

template <class TI, class TV>
void SparseVolumeGridNodeScalarQuantity::updateData(const TI& nodeIndices, const TV& nodeValues) {
  if (adaptorF_size(nodeIndices) != adaptorF_size(nodeValues)) {
    exception("SparseVolumeGridNodeScalarQuantity::updateData: nodeIndices and nodeValues must have the same size");
  }
  updateDataImpl(standardizeVectorArray<glm::ivec3, 3>(nodeIndices), standardizeArray<float, TV>(nodeValues));
}

} // namespace polyscope
