// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run

namespace polyscope {

template <typename QuantityT>
ColorQuantity<QuantityT>::ColorQuantity(QuantityT& quantity_, const std::vector<glm::vec3>& colors_,
                                        bool allowSizeUpdates_)
    : quantity(quantity_), colors(&quantity, quantity.uniquePrefix() + "colors", std::vector<glm::vec3>(colors_)),
      allowSizeUpdates(allowSizeUpdates_) {
  if (allowSizeUpdates) colors.setAllowResize(true);
  colors.checkInvalidValues();
}

template <typename QuantityT>
void ColorQuantity<QuantityT>::buildColorUI() {}

template <typename QuantityT>
void ColorQuantity<QuantityT>::buildColorOptionsUI() {}

template <typename QuantityT>
void ColorQuantity<QuantityT>::setColorUniforms(render::ShaderProgram& p) {}

template <typename QuantityT>
std::vector<std::string> ColorQuantity<QuantityT>::addColorRules(std::vector<std::string> rules) {
  return rules;
}


template <typename QuantityT>
template <class V>
void ColorQuantity<QuantityT>::updateData(const V& newColors) {
  if (!allowSizeUpdates) {
    validateSize(newColors, colors.size(), "color quantity");
  }
  auto d = standardizeVectorArray<glm::vec3, 3>(newColors);
  if (allowSizeUpdates) {
    colors.resize(d.size());
  }
  colors.setDataHost(d);
}

template <typename QuantityT>
void ColorQuantity<QuantityT>::reserveCapacity(size_t newCapacity) {
  if (!allowSizeUpdates) {
    exception("color quantity '" + quantity.name + "' does not support dynamic size updates");
  }
  colors.setCapacity(newCapacity);
}


} // namespace polyscope
