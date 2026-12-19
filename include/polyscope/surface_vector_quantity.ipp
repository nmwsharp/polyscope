// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run

#pragma once

#include "polyscope/standardize_data_array.h"

namespace polyscope {

template <class T>
void SurfaceOneFormTangentVectorQuantity::updateData(const T& newOneForm) {
  updateDataImpl(standardizeArray<float, T>(newOneForm));
}

template <class T, class O>
void SurfaceOneFormTangentVectorQuantity::updateData(const T& newOneForm, const O& newOrientations) {
  updateDataImpl(standardizeArray<float, T>(newOneForm), standardizeArray<char, O>(newOrientations));
}

} // namespace polyscope
