// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run

#pragma once

#include "polyscope/persistent_value.h"
#include "polyscope/polyscope.h"
#include "polyscope/render/engine.h"
#include "polyscope/render/managed_buffer.h"
#include "polyscope/standardize_data_array.h"

namespace polyscope {

// Encapsulates logic which is common to all scalar quantities

template <typename QuantityT>
class ColorQuantity {
public:
  ColorQuantity(QuantityT& parent, const std::vector<glm::vec3>& colors, bool allowSizeUpdates = false);

  // Build the ImGUI UIs for colors
  void buildColorUI();
  virtual void buildColorOptionsUI(); // called inside of an options menu

  // Add rules to rendering programs for scalars
  std::vector<std::string> addColorRules(std::vector<std::string> rules);

  // Set uniforms in rendering programs for scalars
  void setColorUniforms(render::ShaderProgram& p);

  // Replace the data currently in the quantity.
  // Some structures allow the size to change, others do not.
  template <class V>
  void updateData(const V& newColors);

  // When calling updateData() on a structure that allows size change, this (optionally) pre-allocates a maximum
  // capacity internally. It is not mandatory to call this function; otherwise amortized doubling will be used.
  void reserveCapacity(size_t newCapacity);

  // === Members
  QuantityT& quantity;

  // Wrapper around the actual buffer of color data stored in the class.
  // Interaction with the data (updating it on CPU or GPU side, accessing it, etc) happens through this wrapper.
  render::ManagedBuffer<glm::vec3> colors;

  // Whether updateData() / reserveCapacity() may change the number of elements
  const bool allowSizeUpdates;

  // === Get/set visualization parameters

  // === ~DANGER~ experimental/unsupported functions

protected:
  // === Visualization parameters

  // Parameters
};

} // namespace polyscope


#include "polyscope/color_quantity.ipp"
