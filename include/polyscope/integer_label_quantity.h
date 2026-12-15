// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run

#pragma once

#include "polyscope/floating_quantity.h"
#include "polyscope/persistent_value.h"
#include "polyscope/render/engine.h"
#include "polyscope/render/managed_buffer.h"
#include "polyscope/scaled_value.h"
#include "polyscope/standardize_data_array.h"

#include <functional>
#include <memory>
#include <vector>

namespace polyscope {

// Integer labels at points in space, drawn efficiently enough to label e.g. every vertex of a big mesh. Each label is
// the digits of an integer (in a fixed-width font), centered on a 3D position, with a fixed size on the screen.
//
// Labels are hidden behind geometry in the scene. Like other floating quantities, they can be attached to a particular
// structure (adopting its transformation), or added globally with addIntegerLabelQuantity().
//
// There are two kinds of integer labels, which share their appearance options and drawing:
//  - IntegerLabelQuantity: the user supplies the positions and the integer values. This is the one for general use.
//  - IndexLabelQuantity: labels the positions in an existing buffer with their indices. This is mainly for labeling the
//    elements of structures, like the vertices of a mesh.

// The common base class. Not constructed directly.
class IntegerLabelQuantityBase : public FloatingQuantity {
public:
  virtual void drawDelayed() override;
  virtual void buildCustomUI() override;
  virtual void refresh() override;
  virtual std::string niceName() override;

  // == Appearance

  // Label color. Default: white.
  IntegerLabelQuantityBase* setColor(glm::vec3 newVal);
  glm::vec3 getColor();

  // RGBA color of a box behind each label, which helps with readability. Alpha 0 disables it. Default: translucent
  // dark gray.
  IntegerLabelQuantityBase* setBackgroundColor(glm::vec4 newVal);
  glm::vec4 getBackgroundColor();

  // Label size, as a multiplier on the default UI font size. Default: 1.
  IntegerLabelQuantityBase* setSize(float newVal);
  float getSize();

  // Labels are moved towards the camera when testing against scene depth, so that labels on a surface are not hidden
  // by it. There are two offsets, which add together.
  //  - depthOffset is a distance in world-space (as a ScaledValue, so by default relative to state::lengthScale).
  //  Default: 0.
  //  - labelDepthOffset is a multiple of the label's own size, measured at the depth of the label. This adapts as the
  //    camera zooms in and out. Default: 1.
  IntegerLabelQuantityBase* setDepthOffset(ScaledValue<float> newVal);
  ScaledValue<float> getDepthOffset();
  IntegerLabelQuantityBase* setLabelDepthOffset(float newVal);
  float getLabelDepthOffset();

  // The number of labels
  size_t nLabels();

  // The label positions, one per label (owned by the subclass, or shared)
  render::ManagedBuffer<glm::vec3>& positions;

protected:
  IntegerLabelQuantityBase(std::string name, Structure& parentStructure, render::ManagedBuffer<glm::vec3>& positions_);

  // Subclasses say where the positions and values of the labels come from
  virtual void setDataAttributes(render::ShaderProgram& p) = 0;
  virtual std::string getValueRuleName() = 0; // a shader rule which provides the values

private:
  PersistentValue<glm::vec3> color;
  PersistentValue<glm::vec3> backgroundColor; // (the alpha is stored separately)
  PersistentValue<float> backgroundAlpha;
  PersistentValue<float> size;
  PersistentValue<ScaledValue<float>> depthOffset;
  PersistentValue<float> labelDepthOffset;

  std::shared_ptr<render::ShaderProgram> program;
  void ensureProgramPrepared();
};


// Labels with explicitly given positions and values. Both are copied in to buffers owned by the quantity.
class IntegerLabelQuantity : public IntegerLabelQuantityBase {
public:
  IntegerLabelQuantity(std::string name, Structure& parentStructure, std::vector<glm::vec3> positions,
                       std::vector<int32_t> values);

  virtual void drawDelayed() override;

  // Update only positions or only values; label count must stay the same (use updateData() to change count).
  template <class P>
  void updatePositions(const P& newPositions);
  template <class V>
  void updateValues(const V& newValues);

  // Update both positions and values; label count may change.
  template <class P, class V>
  void updateData(const P& newPositions, const V& newValues);

  // (optionally) pre-allocates capacity to avoid reallocations on future updateData() calls.
  void reserveCapacity(size_t newCapacity);

  // The values have one entry per label, matching positions.
  render::ManagedBuffer<glm::vec3> ownedPositions;
  render::ManagedBuffer<int32_t> values;

protected:
  virtual void setDataAttributes(render::ShaderProgram& p) override;
  virtual std::string getValueRuleName() override;
};


// Labels the positions in an existing buffer with their indices (0, 1, 2, ...), without any additional data: the
// buffer is shared rather than copied, so the labels follow any updates to it, and the index of each label is
// generated implicitly by the shader via enumeration. The buffer must live at least as long as the parent structure.
// This is usually one of the structure's own buffers, such as the points of a point cloud, and the labels are in the
// same order as that buffer.
//
// This is a lower level class than IntegerLabelQuantity, meant for building helpers like
// PointCloud::addIndexLabels(). Use Structure::addIndexLabelQuantity() to create one.
class IndexLabelQuantity : public IntegerLabelQuantityBase {
public:
  IndexLabelQuantity(std::string name, Structure& parentStructure, render::ManagedBuffer<glm::vec3>& sharedPositions);

protected:
  virtual void setDataAttributes(render::ShaderProgram& p) override;
  virtual std::string getValueRuleName() override;
};


// An orange-ish color used as a default for some built-in structure labels
inline glm::vec3 altIndexLabelColor() { return glm::vec3{1.f, .8f, .5f}; }

// Helper for building the options menu of a structure which can label its elements with their indices.
void buildIndexLabelsMenuItem(Structure& structure, std::string itemName, std::string quantityName,
                              std::function<void()> addLabels);

} // namespace polyscope

#include "polyscope/integer_label_quantity.ipp"
