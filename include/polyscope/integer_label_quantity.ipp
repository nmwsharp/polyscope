// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run

#pragma once

namespace polyscope {

template <class P, class V>
void IntegerLabelQuantity::updateData(const P& newPositions, const V& newValues) {
  auto posStd = standardizeVectorArray<glm::vec3, 3>(newPositions);
  auto valStd = standardizeArray<int32_t, V>(newValues);
  if (posStd.size() != valStd.size()) {
    exception("IntegerLabelQuantity [" + name + "] updateData() size mismatch: got " + std::to_string(posStd.size()) +
              " positions and " + std::to_string(valStd.size()) + " values.");
  }
  ownedPositions.resize(posStd.size());
  ownedPositions.setDataHost(posStd);
  values.resize(valStd.size());
  values.setDataHost(valStd);
}

template <class P>
void IntegerLabelQuantity::updatePositions(const P& newPositions) {
  size_t newSize = adaptorF_size(newPositions);
  if (newSize != nLabels()) {
    exception("IntegerLabelQuantity [" + name + "] updatePositions() size mismatch: expected " +
              std::to_string(nLabels()) + " positions, got " + std::to_string(newSize) +
              ". Use updateData() if you want to change the number of labels.");
  }
  ownedPositions.setDataHost(standardizeVectorArray<glm::vec3, 3>(newPositions));
}

template <class V>
void IntegerLabelQuantity::updateValues(const V& newValues) {
  size_t newSize = adaptorF_size(newValues);
  if (newSize != nLabels()) {
    exception("IntegerLabelQuantity [" + name + "] updateValues() size mismatch: expected " +
              std::to_string(nLabels()) + " values, got " + std::to_string(newSize) +
              ". Use updateData() if you want to change the number of labels.");
  }
  values.setDataHost(standardizeArray<int32_t, V>(newValues));
}

} // namespace polyscope
