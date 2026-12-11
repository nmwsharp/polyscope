// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run

#pragma once

#include "polyscope/color_management.h"
#include "polyscope/integer_label_quantity.h"
#include "polyscope/persistent_value.h"
#include "polyscope/polyscope.h"
#include "polyscope/render/engine.h"
#include "polyscope/render/managed_buffer.h"
#include "polyscope/scaled_value.h"
#include "polyscope/standardize_data_array.h"
#include "polyscope/structure.h"
#include "polyscope/types.h"

#include "polyscope/simple_triangle_mesh_color_quantity.h"
#include "polyscope/simple_triangle_mesh_quantity.h"
#include "polyscope/simple_triangle_mesh_scalar_quantity.h"

#include <vector>

namespace polyscope {

// Forward declare simple triangle mesh
class SimpleTriangleMesh;

// Forward declare quantity types
class SimpleTriangleMeshScalarQuantity;
class SimpleTriangleMeshVertexScalarQuantity;
class SimpleTriangleMeshFaceScalarQuantity;
class SimpleTriangleMeshColorQuantity;
class SimpleTriangleMeshVertexColorQuantity;
class SimpleTriangleMeshFaceColorQuantity;

struct SimpleTriangleMeshPickResult {
  MeshElement elementType = MeshElement::FACE; // which kind of element was clicked
  int64_t index = -1;                          // index of the clicked element (vertex or face)
};

class SimpleTriangleMesh : public Structure {
public:
  // === Member functions ===

  // Construct a new simple triangle mesh structure
  SimpleTriangleMesh(std::string name, std::vector<glm::vec3> vertices, std::vector<glm::uvec3> faces);

  // === Overrides

  // Build the imgui display
  virtual void buildCustomUI() override;
  virtual void buildCustomOptionsUI() override;
  virtual void buildPickUI(const PickResult& result) override;

  // Standard structure overrides
  virtual void draw() override;
  virtual void drawDelayed() override;
  virtual void drawPick() override;
  virtual void drawPickDelayed() override;
  virtual void updateObjectSpaceBounds() override;
  virtual std::string typeName() override;
  virtual void refresh() override;

  // === Geometry members
  render::ManagedBuffer<glm::vec3> vertices;
  render::ManagedBuffer<glm::uvec3> faces;

  size_t nVertices() { return vertices.size(); }
  size_t nFaces() { return faces.size(); }

  // === Quantities

  // Scalars
  template <class T>
  SimpleTriangleMeshVertexScalarQuantity* addVertexScalarQuantity(std::string name, const T& values,
                                                                  DataType type = DataType::STANDARD);

  template <class T>
  SimpleTriangleMeshFaceScalarQuantity* addFaceScalarQuantity(std::string name, const T& values,
                                                              DataType type = DataType::STANDARD);

  // Colors
  template <class T>
  SimpleTriangleMeshVertexColorQuantity* addVertexColorQuantity(std::string name, const T& values);

  template <class T>
  SimpleTriangleMeshFaceColorQuantity* addFaceColorQuantity(std::string name, const T& values);

  // === Mutate

  // update only positions (vertex count must stay the same).
  template <class V>
  void updateVertexPositions(const V& newPositions);

  // update both vertices and faces; vertex/face counts may change
  template <class V, class F>
  void updateMesh(const V& newVertices, const F& newFaces);
  
  // optionally pre-allocates capacity to avoid reallocations on future updateMesh() calls.
  void reserveMeshCapacity(size_t nVerts, size_t nFaces);

  // Misc data
  static const std::string structureTypeName;

  // get data related to picking/selection
  SimpleTriangleMeshPickResult interpretPickResult(const PickResult& result);

  // === Get/set visualization parameters

  // set the base color of the surface
  SimpleTriangleMesh* setSurfaceColor(glm::vec3 newVal);
  glm::vec3 getSurfaceColor();

  // set the color of the edges
  SimpleTriangleMesh* setEdgeColor(glm::vec3 newVal);
  glm::vec3 getEdgeColor();

  // Material
  SimpleTriangleMesh* setMaterial(std::string name);
  std::string getMaterial();

  // Width of the edges. Scaled such that 1 is a reasonable weight for visible edges, but values >1 can be used for
  // bigger edges. Use 0. to disable.
  SimpleTriangleMesh* setEdgeWidth(double newVal);
  double getEdgeWidth();

  // Backface color
  SimpleTriangleMesh* setBackFaceColor(glm::vec3 val);
  glm::vec3 getBackFaceColor();

  // Backface policy
  SimpleTriangleMesh* setBackFacePolicy(BackFacePolicy newPolicy);
  BackFacePolicy getBackFacePolicy();

  // Selection mode (controls vertex vs face pick threshold)
  SimpleTriangleMesh* setSelectionMode(MeshSelectionMode newMode);
  MeshSelectionMode getSelectionMode();

  // == Additional visualization utilities

  // Label every vertex with its index, as a floating integer label quantity attached to this mesh. The labels share
  // the vertex positions, so they follow any updates. (This is also available in the "Index Labels" menu in the mesh's
  // UI.)
  IndexLabelQuantity* addVertexIndexLabels(std::string name = "vertex index labels");

  // Rendering helpers used by quantities
  void setSimpleTriangleMeshUniforms(render::ShaderProgram& p, bool withSurfaceShade = true);
  void setSimpleTriangleMeshProgramGeometryAttributes(render::ShaderProgram& p);
  std::vector<std::string> addSimpleTriangleMeshRules(std::vector<std::string> initRules, bool withSurfaceShade = true);

  // === ~DANGER~ experimental/unsupported functions


private:
  // === Visualization parameters
  PersistentValue<glm::vec3> surfaceColor;
  PersistentValue<glm::vec3> edgeColor;
  PersistentValue<std::string> material;
  PersistentValue<float> edgeWidth;
  PersistentValue<BackFacePolicy> backFacePolicy;
  PersistentValue<glm::vec3> backFaceColor;
  PersistentValue<MeshSelectionMode> selectionMode;

  // Drawing related things
  // if nullptr, prepare() (resp. preparePick()) needs to be called
  std::shared_ptr<render::ShaderProgram> program;
  std::shared_ptr<render::ShaderProgram> pickProgram;

  // === Helpers
  // Do setup work related to drawing, including allocating openGL data
  void ensureRenderProgramPrepared();
  void ensurePickProgramPrepared();
  void setPickUniforms(render::ShaderProgram& p); // sets u_pickStartLow/High for SIMPLE_MESH_PROPAGATE_FACE_PICK
  void checkAllQuantitySizesMatch();

  // === Quantity adder implementations
  SimpleTriangleMeshVertexScalarQuantity* addVertexScalarQuantityImpl(std::string name, const std::vector<float>& data,
                                                                      DataType type);
  SimpleTriangleMeshFaceScalarQuantity* addFaceScalarQuantityImpl(std::string name, const std::vector<float>& data,
                                                                  DataType type);
  SimpleTriangleMeshVertexColorQuantity* addVertexColorQuantityImpl(std::string name,
                                                                    const std::vector<glm::vec3>& colors);
  SimpleTriangleMeshFaceColorQuantity* addFaceColorQuantityImpl(std::string name, const std::vector<glm::vec3>& colors);

  // == Picking related things
  size_t pickStart = 0;
  size_t pickRangeSize = 0;
};


// Shorthand to add a simple triangle mesh to polyscope
template <class V, class F>
SimpleTriangleMesh* registerSimpleTriangleMesh(std::string name, const V& vertices, const F& faces);

// Shorthand to get a simple triangle mesh from polyscope
inline SimpleTriangleMesh* getSimpleTriangleMesh(std::string name = "");
inline bool hasSimpleTriangleMesh(std::string name = "");
inline void removeSimpleTriangleMesh(std::string name = "", bool errorIfAbsent = false);


} // namespace polyscope

#include "polyscope/simple_triangle_mesh.ipp"
