// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run

#pragma once

#include "polyscope/affine_remapper.h"
#include "polyscope/color_management.h"
#include "polyscope/curve_network_quantity.h"
#include "polyscope/integer_label_quantity.h"
#include "polyscope/polyscope.h"
#include "polyscope/render/engine.h"
#include "polyscope/standardize_data_array.h"
#include "polyscope/structure.h"

#include "polyscope/curve_network_color_quantity.h"
#include "polyscope/curve_network_scalar_quantity.h"
#include "polyscope/curve_network_vector_quantity.h"

#include <cstdint>
#include <vector>

namespace polyscope {

// Forward declare curve network
class CurveNetwork;

// Forward declare quantity types
class CurveNetworkNodeScalarQuantity;
class CurveNetworkEdgeScalarQuantity;
class CurveNetworkNodeColorQuantity;
class CurveNetworkEdgeColorQuantity;
class CurveNetworkNodeVectorQuantity;
class CurveNetworkEdgeVectorQuantity;


struct CurveNetworkPickResult {
  CurveNetworkElement elementType; // which kind of element did we click
  int64_t index;                   // index of the clicked element
  float tEdge = -1;                // if the pick is an edge, the t-value in [0,1] along the edge
};

class CurveNetwork : public Structure {
public:
  // === Member functions ===

  // Construct a new curve network structure
  CurveNetwork(std::string name, std::vector<glm::vec3> nodes, std::vector<std::array<size_t, 2>> edges);

  // === Overloads

  // Build the imgui display
  virtual void buildCustomUI() override;
  virtual void buildCustomOptionsUI() override;
  virtual void buildPickUI(const PickResult&) override;

  virtual void draw() override;
  virtual void drawDelayed() override;
  virtual void drawPick() override;
  virtual void drawPickDelayed() override;

  virtual void updateObjectSpaceBounds() override;
  virtual std::string typeName() override;

  virtual void refresh() override;

  // === Geometry members

  // node positions
  render::ManagedBuffer<glm::vec3> nodePositions;

  // connectivity / indices
  render::ManagedBuffer<uint32_t> edgeTailInds; // E indices into the node list
  render::ManagedBuffer<uint32_t> edgeTipInds;  // E indices into the node list

  // internally-computed geometry
  render::ManagedBuffer<glm::vec3> edgeCenters;

  // Transient gathered buffers for rendering, lazily gathered on GPU from nodePositions
  render::ManagedBuffer<glm::vec3> edgeTailPositions;
  render::ManagedBuffer<glm::vec3> edgeTipPositions;

  // === Quantities

  // Scalars
  template <class T>
  CurveNetworkNodeScalarQuantity* addNodeScalarQuantity(std::string name, const T& values,
                                                        DataType type = DataType::STANDARD);
  template <class T>
  CurveNetworkEdgeScalarQuantity* addEdgeScalarQuantity(std::string name, const T& values,
                                                        DataType type = DataType::STANDARD);

  // Colors
  template <class T>
  CurveNetworkNodeColorQuantity* addNodeColorQuantity(std::string name, const T& values);
  template <class T>
  CurveNetworkEdgeColorQuantity* addEdgeColorQuantity(std::string name, const T& values);

  // Vectors
  template <class T>
  CurveNetworkNodeVectorQuantity* addNodeVectorQuantity(std::string name, const T& vectors,
                                                        VectorType vectorType = VectorType::STANDARD);
  template <class T>
  CurveNetworkEdgeVectorQuantity* addEdgeVectorQuantity(std::string name, const T& vectors,
                                                        VectorType vectorType = VectorType::STANDARD);
  template <class T>
  CurveNetworkNodeVectorQuantity* addNodeVectorQuantity2D(std::string name, const T& vectors,
                                                          VectorType vectorType = VectorType::STANDARD);
  template <class T>
  CurveNetworkEdgeVectorQuantity* addEdgeVectorQuantity2D(std::string name, const T& vectors,
                                                          VectorType vectorType = VectorType::STANDARD);


  // === Members and utilities

  // The nodes that make up this curve network
  std::vector<size_t> nodeDegrees; // populated on construction
  size_t nNodes() { return nodePositions.size(); }
  size_t nEdges() { return edgeTailInds.size(); }

  // Misc data
  static const std::string structureTypeName;

  // Small utilities
  void setCurveNetworkNodeUniforms(render::ShaderProgram& p);
  void setCurveNetworkEdgeUniforms(render::ShaderProgram& p);
  void fillEdgeGeometryBuffers(render::ShaderProgram& program);
  void fillNodeGeometryBuffers(render::ShaderProgram& program);
  std::vector<std::string> addCurveNetworkNodeRules(std::vector<std::string> initRules);
  std::vector<std::string> addCurveNetworkEdgeRules(std::vector<std::string> initRules);

  // === Mutate
  // Update only node positions; node count must stay the same (use updateCurveNetwork() / updateCurveNetwork2D()
  // to change node or edge counts).
  template <class V>
  void updateNodePositions(const V& newPositions);
  template <class V>
  void updateNodePositions2D(const V& newPositions);

  // Update both nodes and edges; node/edge counts may change.
  template <class P, class E>
  void updateCurveNetwork(const P& newNodes, const E& newEdges);
  template <class P, class E>
  void updateCurveNetwork2D(const P& newNodes2D, const E& newEdges);

  // Update nodes (node counts may change) and implicitly construct line / loop / segments edges.
  template <class P>
  void updateCurveNetworkLine(const P& newNodes);
  template <class P>
  void updateCurveNetworkLine2D(const P& newNodes2D);
  template <class P>
  void updateCurveNetworkLoop(const P& newNodes);
  template <class P>
  void updateCurveNetworkLoop2D(const P& newNodes2D);
  template <class P>
  void updateCurveNetworkSegments(const P& newNodes);
  template <class P>
  void updateCurveNetworkSegments2D(const P& newNodes2D);

  // Set edges implicitly from the current node count (computed on-device via transform feedback; useful after
  // updating nodePositions directly on the GPU).
  void setEdgesLine();
  void setEdgesLoop();
  void setEdgesSegments();

  // (optionally) pre-allocates capacity to avoid reallocations on future updateCurveNetwork() calls.
  void reserveCurveNetworkCapacity(size_t nNodes, size_t nEdges);

  // get data related to picking/selection
  CurveNetworkPickResult interpretPickResult(const PickResult& result);

  // === Get/set visualization parameters

  // set the base color of the points
  CurveNetwork* setColor(glm::vec3 newVal);
  glm::vec3 getColor();


  // === Set radius from a scalar quantity
  // effect is multiplicative with pointRadius
  // negative values are always clamped to 0
  // if autoScale==true, values are rescaled such that the largest has size pointRadius

  void setNodeRadiusQuantity(CurveNetworkNodeScalarQuantity* quantity, bool autoScale = true);
  void setNodeRadiusQuantity(std::string name, bool autoScale = true);
  void clearNodeRadiusQuantity();

  void setEdgeRadiusQuantity(CurveNetworkEdgeScalarQuantity* quantity, bool autoScale = true);
  void setEdgeRadiusQuantity(std::string name, bool autoScale = true);
  void clearEdgeRadiusQuantity();

  // set the radius of the points
  CurveNetwork* setRadius(float newVal, bool isRelative = true);
  float getRadius();

  // Material
  CurveNetwork* setMaterial(std::string name);
  std::string getMaterial();

  // == Additional visualization utilities

  // Label every node (or edge) with its index, as a floating integer label quantity attached to this curve network. The
  // labels share the node positions (or edge centers), so they follow any updates. (These are also available in the
  // "Index Labels" menu in the curve network's UI.)
  IndexLabelQuantity* addNodeIndexLabels(std::string name = "node index labels");
  IndexLabelQuantity* addEdgeIndexLabels(std::string name = "edge index labels"); // at the edge centers

private:
  void computeEdgeCenters();

  // === Visualization parameters
  PersistentValue<glm::vec3> color;
  PersistentValue<ScaledValue<float>> radius;
  PersistentValue<std::string> material;

  // Drawing related things
  // if nullptr, prepare() (resp. preparePick()) needs to be called
  std::shared_ptr<render::ShaderProgram> edgeProgram;
  std::shared_ptr<render::ShaderProgram> nodeProgram;
  std::shared_ptr<render::ShaderProgram> edgePickProgram;
  std::shared_ptr<render::ShaderProgram> nodePickProgram;

  // === Helpers

  // Do setup work related to drawing, including allocating openGL data
  void prepare();
  void preparePick();
  void setPickUniforms();
  void checkAllQuantitySizesMatch();
  void updateEdgesHost(const std::vector<std::array<size_t, 2>>& edges);

  // == Picking related things
  size_t pickStart = 0;
  size_t pickRangeSize = 0;

  float computeNodeRadiusMultiplierUniform();
  float computeEdgeRadiusMultiplierUniform();

  // Pick helpers
  void buildNodePickUI(const CurveNetworkPickResult& result);
  void buildEdgePickUI(const CurveNetworkPickResult& result);

  // === Quantity adder implementations
  // clang-format off
  CurveNetworkNodeScalarQuantity* addNodeScalarQuantityImpl(std::string name, const std::vector<float>& data, DataType type);
  CurveNetworkEdgeScalarQuantity* addEdgeScalarQuantityImpl(std::string name, const std::vector<float>& data, DataType type);
  CurveNetworkNodeColorQuantity* addNodeColorQuantityImpl(std::string name, const std::vector<glm::vec3>& colors);
  CurveNetworkEdgeColorQuantity* addEdgeColorQuantityImpl(std::string name, const std::vector<glm::vec3>& colors);
  CurveNetworkNodeVectorQuantity* addNodeVectorQuantityImpl(std::string name, const std::vector<glm::vec3>& vectors, VectorType vectorType);
  CurveNetworkEdgeVectorQuantity* addEdgeVectorQuantityImpl(std::string name, const std::vector<glm::vec3>& vectors, VectorType vectorType);
  // clang-format on

  // Manage varying node, edge size
  std::string nodeRadiusQuantityName = ""; // empty string means none
  std::string edgeRadiusQuantityName = ""; // empty string means none
  bool nodeRadiusQuantityAutoscale = true;
  bool edgeRadiusQuantityAutoscale = true;
  CurveNetworkNodeScalarQuantity& resolveNodeRadiusQuantity(); // helper
  CurveNetworkEdgeScalarQuantity& resolveEdgeRadiusQuantity(); // helper
};


// Shorthand to add a curve network to polyscope
template <class P, class E>
CurveNetwork* registerCurveNetwork(std::string name, const P& points, const E& edges);
template <class P, class E>
CurveNetwork* registerCurveNetwork2D(std::string name, const P& points, const E& edges);


// Shorthand to add a curve network, automatically constructing the connectivity of a line
template <class P>
CurveNetwork* registerCurveNetworkLine(std::string name, const P& points);
template <class P>
CurveNetwork* registerCurveNetworkLine2D(std::string name, const P& points);

// Shorthand to add a curve network, automatically constructing a collection of line segments
// (connecting point 0to1, 2to3, etc)
template <class P>
CurveNetwork* registerCurveNetworkSegments(std::string name, const P& points);
template <class P>
CurveNetwork* registerCurveNetworkSegments2D(std::string name, const P& points);

// Shorthand to add a curve network, automatically constructing the connectivity of a loop
template <class P>
CurveNetwork* registerCurveNetworkLoop(std::string name, const P& points);
template <class P>
CurveNetwork* registerCurveNetworkLoop2D(std::string name, const P& points);

// Shorthand to get a curve network from polyscope
inline CurveNetwork* getCurveNetwork(std::string name = "");
inline bool hasCurveNetwork(std::string name = "");
inline void removeCurveNetwork(std::string name = "", bool errorIfAbsent = false);


} // namespace polyscope

#include "polyscope/curve_network.ipp"
