// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run

#include "polyscope/integer_label_quantity.h"

#include "polyscope/polyscope.h"
#include "polyscope/render/digit_atlas_defs.h"
#include "polyscope/render/engine.h"
#include "polyscope/structure.h"
#include "polyscope/view.h"

#include "imgui.h"

namespace polyscope {

IntegerLabelQuantityBase::IntegerLabelQuantityBase(std::string name, Structure& parentStructure,
                                                   render::ManagedBuffer<glm::vec3>& positions_)
    : FloatingQuantity(name, parentStructure), positions(positions_),
      color(uniquePrefix() + "color", glm::vec3(1.f, 1.f, 1.f)),
      backgroundColor(uniquePrefix() + "backgroundColor", glm::vec3(.1f, .1f, .1f)),
      backgroundAlpha(uniquePrefix() + "backgroundAlpha", .5f), size(uniquePrefix() + "size", 1.f),
      depthOffset(uniquePrefix() + "depthOffset", absoluteValue(0.f)),
      labelDepthOffset(uniquePrefix() + "labelDepthOffset", 1.f) {}

std::string IntegerLabelQuantityBase::niceName() { return name + " (integer labels)"; }

void IntegerLabelQuantityBase::refresh() {
  program.reset();
  FloatingQuantity::refresh();
}

void IntegerLabelQuantityBase::ensureProgramPrepared() {
  if (program) return;

  // (slice planes cull the labels by their position, rather than the structure rules, which cull by fragment or
  // element)
  std::vector<std::string> rules = {"INVERSE_TONEMAP", getValueRuleName()};
  if (render::engine->slicePlanesEnabled()) rules.push_back("INTEGER_LABEL_CULLPOS");
  program = render::engine->requestShader("INTEGER_LABEL", rules);

  setDataAttributes(*program);
  program->setTexture2D("t_glyphs", const_cast<unsigned char*>(render::bindata_digit_atlas.data()),
                        render::DIGIT_ATLAS_WIDTH, render::DIGIT_ATLAS_CELL_HEIGHT, true, false, false);
}

// Drawn in the delayed phase, so labels are tested against the final depth of all the opaque scene geometry
void IntegerLabelQuantityBase::drawDelayed() {
  if (!isEnabled()) return;

  // (preparing the program is what populates lazily computed buffers, like face centers, so only then is the count
  // known)
  ensureProgramPrepared();

  parent.setStructureUniforms(*program);
  render::engine->setTonemapUniforms(*program);

  // sizes in pixels of the scene buffer
  glm::vec4 viewport = render::engine->getCurrentViewport();
  float windowToBuffer = render::engine->getSSAAFactor() * static_cast<float>(view::bufferWidth) / view::windowWidth;
  float fontHeight = render::engine->monoFont->LegacySize * options::uiScale * getSize() * windowToBuffer;
  float glyphHeight = fontHeight * render::DIGIT_ATLAS_CELL_HEIGHT / render::DIGIT_ATLAS_FONT_SIZE;
  float glyphWidth = glyphHeight * render::DIGIT_ATLAS_CELL_WIDTH / render::DIGIT_ATLAS_CELL_HEIGHT;

  program->setUniform("u_viewportSize", glm::vec2{viewport.z, viewport.w});
  program->setUniform("u_glyphSize", glm::vec2{glyphWidth, glyphHeight});
  program->setUniform("u_padding", 0.2f * glyphHeight);
  program->setUniform("u_backgroundColor", getBackgroundColor());
  program->setUniform("u_depthOffset", getDepthOffset().asAbsolute());
  program->setUniform("u_labelDepthOffset", getLabelDepthOffset());
  program->setUniform("u_color", glm::vec4(getColor(), 1.f));
  program->setUniform("u_numGlyphs", static_cast<float>(render::DIGIT_ATLAS_NUM_GLYPHS));
  program->setUniform("u_sdfPixelScale",
                      2.f * render::DIGIT_ATLAS_SDF_SPREAD * glyphHeight / render::DIGIT_ATLAS_CELL_HEIGHT);

  program->setDrawCount(positions.size());
  program->draw();
}

void IntegerLabelQuantityBase::buildCustomUI() {
  ImGui::SameLine();
  if (ImGui::ColorEdit3("##color", &color.get()[0], ImGuiColorEditFlags_NoInputs)) {
    setColor(getColor());
  }
  ImGui::SameLine();
  glm::vec4 backgroundRGBA = getBackgroundColor();
  if (ImGui::ColorEdit4("##backgroundColor", &backgroundRGBA[0],
                        ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaPreviewHalf)) {
    setBackgroundColor(backgroundRGBA);
  }
  // (the size goes on its own line, to fit in the default panel width)
  ImGui::PushItemWidth(100 * options::uiScale);
  if (ImGui::SliderFloat("Size", &size.get(), 0.25f, 4.f, "%.2f", ImGuiSliderFlags_Logarithmic)) {
    size.manuallyChanged();
    requestRedraw();
  }
  ImGui::PopItemWidth();
}

IntegerLabelQuantityBase* IntegerLabelQuantityBase::setColor(glm::vec3 newVal) {
  color = newVal;
  requestRedraw();
  return this;
}
glm::vec3 IntegerLabelQuantityBase::getColor() { return color.get(); }

IntegerLabelQuantityBase* IntegerLabelQuantityBase::setBackgroundColor(glm::vec4 newVal) {
  backgroundColor = glm::vec3(newVal);
  backgroundAlpha = newVal.a;
  requestRedraw();
  return this;
}
glm::vec4 IntegerLabelQuantityBase::getBackgroundColor() {
  return glm::vec4(backgroundColor.get(), backgroundAlpha.get());
}

IntegerLabelQuantityBase* IntegerLabelQuantityBase::setSize(float newVal) {
  size = newVal;
  requestRedraw();
  return this;
}
float IntegerLabelQuantityBase::getSize() { return size.get(); }

IntegerLabelQuantityBase* IntegerLabelQuantityBase::setDepthOffset(ScaledValue<float> newVal) {
  depthOffset = newVal;
  requestRedraw();
  return this;
}
ScaledValue<float> IntegerLabelQuantityBase::getDepthOffset() { return depthOffset.get(); }

IntegerLabelQuantityBase* IntegerLabelQuantityBase::setLabelDepthOffset(float newVal) {
  labelDepthOffset = newVal;
  requestRedraw();
  return this;
}
float IntegerLabelQuantityBase::getLabelDepthOffset() { return labelDepthOffset.get(); }

size_t IntegerLabelQuantityBase::nLabels() { return positions.size(); }

// === Labels with explicit positions and values

IntegerLabelQuantity::IntegerLabelQuantity(std::string name, Structure& parentStructure,
                                           std::vector<glm::vec3> positions_, std::vector<int32_t> values_)
    : IntegerLabelQuantityBase(name, parentStructure, ownedPositions),
      ownedPositions(this, uniquePrefix() + "positions", std::move(positions_)),
      values(this, uniquePrefix() + "values", std::move(values_)) {
  ownedPositions.setAllowResize(true);
  values.setAllowResize(true);
}

void IntegerLabelQuantity::drawDelayed() {
  if (!isEnabled()) return;
  if (ownedPositions.size() != values.size()) {
    exception("IntegerLabelQuantity [" + name + "] positions (" + std::to_string(ownedPositions.size()) +
              ") and values (" + std::to_string(values.size()) + ") have mismatched sizes");
  }
  IntegerLabelQuantityBase::drawDelayed();
}

void IntegerLabelQuantity::reserveCapacity(size_t newCapacity) {
  ownedPositions.setCapacity(newCapacity);
  values.setCapacity(newCapacity);
}

void IntegerLabelQuantity::setDataAttributes(render::ShaderProgram& p) {
  p.setAttribute("a_position", positions);
  p.setAttribute("a_value", values);
}

std::string IntegerLabelQuantity::getValueRuleName() { return "INTEGER_LABEL_VALUE_FROM_BUFFER"; }


// === Labels of the indices of an existing buffer

IndexLabelQuantity::IndexLabelQuantity(std::string name, Structure& parentStructure,
                                       render::ManagedBuffer<glm::vec3>& sharedPositions)
    : IntegerLabelQuantityBase(name, parentStructure, sharedPositions) {}

void IndexLabelQuantity::setDataAttributes(render::ShaderProgram& p) { p.setAttribute("a_position", positions); }

std::string IndexLabelQuantity::getValueRuleName() { return "INTEGER_LABEL_VALUE_FROM_VERTEX_ID"; }


// === Menu helper

void buildIndexLabelsMenuItem(Structure& structure, std::string itemName, std::string quantityName,
                              std::function<void()> addLabels) {

  // TODO: This finds the labels by their name, so it relies on that matching the name used by the add...IndexLabels()
  // helpers. It would be cleaner for each structure to track its labels with a WeakHandle member instead, but
  // quantities are not WeakReferrable. Clean this up if they ever are.
  FloatingQuantity* existing = structure.getFloatingQuantity(quantityName);
  if (existing != nullptr && dynamic_cast<IndexLabelQuantity*>(existing) == nullptr) {
    // some other kind of quantity has this name, so show the item disabled rather than risk replacing it
    ImGui::BeginDisabled();
    ImGui::MenuItem(itemName.c_str(), nullptr, false);
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
      ImGui::SetTooltip("Unavailable: the structure already has a quantity named '%s'", quantityName.c_str());
    }
    return;
  }

  bool labelsExist = (existing != nullptr);
  if (ImGui::MenuItem(itemName.c_str(), nullptr, labelsExist)) {
    if (labelsExist) {
      structure.removeQuantity(quantityName);
    } else {
      addLabels();
    }
  }
}

} // namespace polyscope
