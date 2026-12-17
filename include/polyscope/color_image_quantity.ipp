// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run

#pragma once

#include "polyscope/standardize_data_array.h"

namespace polyscope {

template <class T>
void ColorImageQuantity::updateData(const T& values_rgb) {
  validateSize(values_rgb, dimX * dimY, "floating color image " + name);
  colors.setDataHost(standardizeVectorArray<glm::vec3, 3>(values_rgb));
}

template <class T>
void ColorAlphaImageQuantity::updateData(const T& values_rgba) {
  validateSize(values_rgba, dimX * dimY, "floating color alpha image " + name);
  colors.setDataHost(standardizeVectorArray<glm::vec4, 4>(values_rgba));
}

} // namespace polyscope
