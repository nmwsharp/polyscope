// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run

#pragma once

#include <iostream>
#include <map>
#include <memory>
#include <string>

#include "glm/glm.hpp"

#include "polyscope/floating_quantity.h"
#include "polyscope/persistent_value.h"
#include "polyscope/pick.h"
#include "polyscope/quantity.h"
#include "polyscope/render/engine.h"
#include "polyscope/transformation_gizmo.h"
#include "polyscope/weak_handle.h"

#include "polyscope/render/managed_buffer.h"

namespace polyscope {

// forward declarations
class Quantity;

// Floating quantity things
class FloatingQuantity;
class ScalarImageQuantity;
class ColorImageQuantity;
class ColorAlphaImageQuantity;
class IntegerLabelQuantity;
class IndexLabelQuantity;
class DepthRenderImageQuantity;
class ColorRenderImageQuantity;
class ScalarRenderImageQuantity;
class RawColorRenderImageQuantity;
class RawColorAlphaRenderImageQuantity;


// forward declarations
class Group;


// A 'structure' in Polyscope terms, is an object with which we can associate data in the UI, such as a point cloud,
// or a mesh. This in contrast to 'quantities', which we associate with the structures. For instance, a surface mesh
// (which is a structure), might have two scalar functions and a vector field associated with it (which are quantities).
//
// Polyscope expects that (1) the name member is unique of all structures with that type registered with the UI, and (2)
// the type member is a consistent name for the type (I strongly suggest setting it from a constant in the derived
// type). These two properties are not great polymorphic design, but they seem to be the lowest-effort way to allow a
// user to utilize and access custom structures with little code.


class Structure : public render::ManagedBufferRegistry, public virtual WeakReferrable {

public:
  Structure(std::string name, std::string subtypeName);
  virtual ~Structure() = 0;

  // ====================================================================
  // ==== Basic Meta-Management =========================================
  // ====================================================================

  // = Identifying data
  const std::string name;        // should be unique amongst registered structures with this type
  const std::string subtypeName; // specific type name, like "Point Cloud"
  std::string uniquePrefix();
  std::string getName() { return name; }; // used by pybind to access the name property
  virtual std::string typeName() = 0;

  // Re-perform any setup work, including refreshing all quantities
  virtual void refresh();

  // Get rid of it (invalidates the object and all pointers, etc!)
  void remove();

  // ====================================================================
  // ==== Rendering =====================================================
  // ====================================================================

  virtual void draw() = 0;
  virtual void drawPick() = 0;
  virtual void drawDelayed() = 0; // a second render pass
  virtual void drawPickDelayed() = 0;

  // Helpers to add rendering rules
  std::vector<std::string> addStructureRules(std::vector<std::string> initRules);

  // ====================================================================
  // ==== ImGui UI elements =============================================
  // ====================================================================

  virtual void buildUI();
  virtual void buildCustomUI() = 0;       // overridden by childen to add custom UI data
  virtual void buildCustomOptionsUI();    // overridden by childen to add to the options menu
  virtual void buildStructureOptionsUI(); // overridden by structure quantities to add to the options menu
  virtual void buildQuantitiesUI();       // build quantities, if they exist.
  virtual void buildSharedStructureUI();  // Draw any UI elements shared between all instances of the structure
  virtual void buildPickUI(const PickResult& result) = 0; // Draw pick UI elements based on a selection result


  // ====================================================================
  // ==== Transform to position in the scene ============================
  // ====================================================================

  // Transform management
  glm::mat4 getModelView();
  void centerBoundingBox();
  void rescaleToUnit();
  void resetTransform();
  void setTransform(glm::mat4x4 transform);
  void setPosition(glm::vec3 vec); // set the transform translation to be vec
  void translate(glm::vec3 vec);   // *adds* vec to the position
  glm::mat4x4 getTransform();
  glm::vec3 getPosition();
  TransformationGizmo& getTransformGizmo();
  glm::vec3 worldToObjectPosition(glm::vec3 worldPos); // undo the object transform

  // = Length and bounding box
  // (returned in world coordinates, after the object transform is applied)
  std::tuple<glm::vec3, glm::vec3> boundingBox(); // get axis-aligned bounding box
  float lengthScale();                            // get characteristic length
  virtual bool hasExtents();                      // bounding box and length scale are only meaningful if true
  virtual void updateObjectSpaceBounds() = 0;     // force an update of bbox and length scale, only rarely needs to be
                                                  // called if certain kinds of updates are performed

  // ====================================================================
  // ==== Enabling, Selection, and Groups ===============================
  // ====================================================================

  // Selection tools
  virtual Structure* setEnabled(bool newEnabled);
  bool isEnabled();
  void enableIsolate();                      // enable this structure, disable all of same type
  void setEnabledAllOfType(bool newEnabled); // enable/disable all structures of this type
  void addToGroup(std::string groupName);
  void addToGroup(Group& group);

  // Viewport visibility
  // If true, the structure (and any of its quantities) are visible on the i'th viewport
  void setViewportVisibility(int32_t viewportInd, bool assigned);
  void setViewportVisibilityAll(bool assigned);             // set visibility true/false for all viewports
  void setViewportVisibilityExclusive(int32_t viewportInd); // only visible in the i'th viewport
  bool getViewportVisibility(int32_t viewportInd = -1);     // test visibility for the i'th viewport,
                                                            // -1 means currently active viewport

  // ====================================================================
  // ==== Options =======================================================
  // ====================================================================

  Structure* setTransparency(float newVal); // also enables transparency if <1 and transparency is not enabled
  float getTransparency();

  Structure* setCullWholeElements(bool newVal);
  bool getCullWholeElements();

  Structure* setIgnoreSlicePlane(std::string name, bool newValue);
  bool getIgnoreSlicePlane(std::string name);

  Structure* setTransformGizmoEnabled(bool newVal);
  bool getTransformGizmoEnabled();


  // ====================================================================
  // ==== Manage quantities =============================================
  // ====================================================================

  // Primary storage to hold quantities
  // Note that floating quantities are tracked separately throughout
  std::map<std::string, std::unique_ptr<Quantity>> quantities;
  std::map<std::string, std::unique_ptr<FloatingQuantity>> floatingQuantities;

  // Note: takes ownership of pointer after it is passed in
  void addQuantity(Quantity* q, bool allowReplacement = true);
  void addQuantity(FloatingQuantity* q, bool allowReplacement = true);

  // Get a quantity by name
  Quantity* getQuantity(std::string name); // NOTE: will _not_ return floating quantities, must use other version below
  template <class S>
  S* getStructureQuantity(std::string name);               // Cast to a structure-specific version
  FloatingQuantity* getFloatingQuantity(std::string name); // Get general floating quantities

  // Meta quantity management
  void checkForQuantityWithNameAndDeleteOrError(std::string name, bool allowReplacement = true);
  void removeQuantity(std::string name, bool errorIfAbsent = false);
  void removeAllQuantities();
  void setAllQuantitiesEnabled(bool newEnabled);

  // Maintain a _dominant_ quantity
  // If non-null, a special quantity of which only one can be drawn for the structure. Handles common case of a surface
  // color, e.g. color of a mesh or point cloud. The dominant quantity must always be enabled.
  Quantity* dominantQuantity = nullptr;
  void setDominantQuantity(Quantity* q);
  void clearDominantQuantity();

  // Helpers for quantities
  void setStructureUniforms(render::ShaderProgram& p);
  bool wantsCullPosition();


  // === Floating Quantities
  template <class T>
  ScalarImageQuantity* addScalarImageQuantity(std::string name, size_t dimX, size_t dimY, const T& values,
                                              ImageOrigin imageOrigin = ImageOrigin::UpperLeft,
                                              DataType type = DataType::STANDARD);

  template <class T>
  ColorImageQuantity* addColorImageQuantity(std::string name, size_t dimX, size_t dimY, const T& values_rgb,
                                            ImageOrigin imageOrigin = ImageOrigin::UpperLeft);

  template <class T>
  ColorAlphaImageQuantity* addColorAlphaImageQuantity(std::string name, size_t dimX, size_t dimY, const T& values_rgba,
                                                      ImageOrigin imageOrigin = ImageOrigin::UpperLeft);

  template <class T1, class T2>
  DepthRenderImageQuantity* addDepthRenderImageQuantity(std::string name, size_t dimX, size_t dimY, const T1& depthData,
                                                        const T2& normalData,
                                                        ImageOrigin imageOrigin = ImageOrigin::UpperLeft);

  template <class T1, class T2, class T3>
  ColorRenderImageQuantity* addColorRenderImageQuantity(std::string name, size_t dimX, size_t dimY, const T1& depthData,
                                                        const T2& normalData, const T3& colorData,
                                                        ImageOrigin imageOrigin = ImageOrigin::UpperLeft);

  template <class T1, class T2, class T3>
  ScalarRenderImageQuantity*
  addScalarRenderImageQuantity(std::string name, size_t dimX, size_t dimY, const T1& depthData, const T2& normalData,
                               const T3& scalarData, ImageOrigin imageOrigin = ImageOrigin::UpperLeft,
                               DataType type = DataType::STANDARD);

  template <class T1, class T2>
  RawColorRenderImageQuantity* addRawColorRenderImageQuantity(std::string name, size_t dimX, size_t dimY,
                                                              const T1& depthData, const T2& colorData,
                                                              ImageOrigin imageOrigin = ImageOrigin::UpperLeft);

  template <class T1, class T2>
  RawColorAlphaRenderImageQuantity*
  addRawColorAlphaRenderImageQuantity(std::string name, size_t dimX, size_t dimY, const T1& depthData,
                                      const T2& colorData, ImageOrigin imageOrigin = ImageOrigin::UpperLeft);

  // Integer labels at 3D positions, which are drawn as the digits of the integer
  template <class P, class V>
  IntegerLabelQuantity* addIntegerLabelQuantity(std::string name, const P& positions, const V& values);

  // Label the elements of a buffer of positions with their indices, as an IndexLabelQuantity. The buffer is shared
  // rather than copied, so the labels follow any updates to it, and it must live at least as long as this structure.
  IndexLabelQuantity* addIndexLabelQuantity(std::string name, render::ManagedBuffer<glm::vec3>& positions);

  // === Floating Quantity impls
  IntegerLabelQuantity* addIntegerLabelQuantityImpl(std::string name, const std::vector<glm::vec3>& positions,
                                                    const std::vector<int32_t>& values);

  ScalarImageQuantity* addScalarImageQuantityImpl(std::string name, size_t dimX, size_t dimY,
                                                  const std::vector<float>& values, ImageOrigin imageOrigin,
                                                  DataType type);

  ColorImageQuantity* addColorImageQuantityImpl(std::string name, size_t dimX, size_t dimY,
                                                const std::vector<glm::vec3>& values, ImageOrigin imageOrigin);

  ColorAlphaImageQuantity* addColorAlphaImageQuantityImpl(std::string name, size_t dimX, size_t dimY,
                                                          const std::vector<glm::vec4>& values,
                                                          ImageOrigin imageOrigin);

  DepthRenderImageQuantity* addDepthRenderImageQuantityImpl(std::string name, size_t dimX, size_t dimY,
                                                            const std::vector<float>& depthData,
                                                            const std::vector<glm::vec3>& normalData,
                                                            ImageOrigin imageOrigin);

  ColorRenderImageQuantity* addColorRenderImageQuantityImpl(std::string name, size_t dimX, size_t dimY,
                                                            const std::vector<float>& depthData,
                                                            const std::vector<glm::vec3>& normalData,
                                                            const std::vector<glm::vec3>& colorData,
                                                            ImageOrigin imageOrigin);

  ScalarRenderImageQuantity* addScalarRenderImageQuantityImpl(std::string name, size_t dimX, size_t dimY,
                                                              const std::vector<float>& depthData,
                                                              const std::vector<glm::vec3>& normalData,
                                                              const std::vector<float>& scalarData,
                                                              ImageOrigin imageOrigin, DataType type);

  RawColorRenderImageQuantity* addRawColorRenderImageQuantityImpl(std::string name, size_t dimX, size_t dimY,
                                                                  const std::vector<float>& depthData,
                                                                  const std::vector<glm::vec3>& colorData,
                                                                  ImageOrigin imageOrigin);

  RawColorAlphaRenderImageQuantity* addRawColorAlphaRenderImageQuantityImpl(std::string name, size_t dimX, size_t dimY,
                                                                            const std::vector<float>& depthData,
                                                                            const std::vector<glm::vec4>& colorData,
                                                                            ImageOrigin imageOrigin);

protected:
  // = State

  PersistentValue<bool> enabled;

  // Used to implement viewport visibility
  PersistentValue<uint64_t> viewportVisibilityMask;

  PersistentValue<glm::mat4> objectTransform; // rigid transform

  // 0 for transparent, 1 for opaque, only has effect if engine transparency is set
  PersistentValue<float> transparency;

  // Widget that wraps the transform
  TransformationGizmo transformGizmo;

  PersistentValue<bool> cullWholeElements;

  PersistentValue<std::vector<std::string>> ignoredSlicePlaneNames;

  // Manage the bounding box & length scale
  // (this is defined _before_ the object transform is applied. To get the scale/bounding box after transforms, use the
  // boundingBox() and lengthScale() member function)
  // The STRUCTURE is responsible for making sure updateObjectSpaceBounds() gets called any time the geometry changes
  std::tuple<glm::vec3, glm::vec3> objectSpaceBoundingBox;
  float objectSpaceLengthScale;
};


// Register a structure with polyscope
// Structure name must be a globally unique identifier for the structure.
bool registerStructure(Structure* structure, bool replaceIfPresent = true);


// A few template implementations

template <class S>
S* Structure::getStructureQuantity(std::string name) {
  Quantity* q = getQuantity(name);
  return static_cast<S*>(q);
}

} // namespace polyscope

#include "polyscope/structure.ipp"