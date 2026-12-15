// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run

#include "polyscope/curve_network.h"

#include "polyscope/elementary_geometry.h"
#include "polyscope/integer_label_quantity.h"
#include "polyscope/pick.h"
#include "polyscope/polyscope.h"
#include "polyscope/render/engine.h"

#include "imgui.h"

#include <fstream>
#include <iostream>

namespace polyscope {

// Initialize statics
const std::string CurveNetwork::structureTypeName = "Curve Network";

// Constructor
CurveNetwork::CurveNetwork(std::string name, std::vector<glm::vec3> nodes_, std::vector<std::array<size_t, 2>> edges_)
    : // clang-format off
      Structure(name, typeName()),
      nodePositions(this, uniquePrefix() + "nodePositions", std::move(nodes_)),
      edgeTailInds(this, uniquePrefix() + "edgeTailInds"),
      edgeTipInds(this, uniquePrefix() + "edgeTipInds"),
      edgeCenters(this, uniquePrefix() + "edgeCenters", std::bind(&CurveNetwork::computeEdgeCenters, this),
                  {&nodePositions, &edgeTailInds, &edgeTipInds}),
      edgeTailPositions(this, uniquePrefix() + "edgeTailPositions", render::gatherFrom(nodePositions, edgeTailInds)),
      edgeTipPositions(this, uniquePrefix() + "edgeTipPositions", render::gatherFrom(nodePositions, edgeTipInds)),
      color(uniquePrefix() + "#color", getNextUniqueColor()),
      radius(uniquePrefix() + "#radius", relativeValue(0.005)),
      material(uniquePrefix() + "#material", "clay")
// clang-format on
{
  nodePositions.setAllowResize(true);
  edgeTailInds.setAllowResize(true);
  edgeTipInds.setAllowResize(true);
  auto onSizeChanged = [this](bool sizeChanged) {
    if (sizeChanged) resetSelectionIfStructure(this);
  };
  nodePositions.addDataChangedCallback(onSizeChanged);
  edgeTailInds.addDataChangedCallback(onSizeChanged);
  edgeTipInds.addDataChangedCallback(onSizeChanged);

  nodePositions.checkInvalidValues();

  updateEdgesHost(edges_);

  updateObjectSpaceBounds();
}

void CurveNetwork::updateEdgesHost(const std::vector<std::array<size_t, 2>>& edges_) {
  size_t nE = edges_.size();
  size_t maxInd = nodePositions.size();

  std::vector<uint32_t> tails(nE);
  std::vector<uint32_t> tips(nE);
  nodeDegrees.assign(maxInd, 0);

  for (size_t iE = 0; iE < nE; iE++) {
    size_t nA = std::get<0>(edges_[iE]);
    size_t nB = std::get<1>(edges_[iE]);

    // Make sure there are no out of bounds indices
    if (nA >= maxInd || nB >= maxInd) {
      exception("CurveNetwork [" + name + "] edge " + std::to_string(iE) + " has bad node indices { " +
                std::to_string(nA) + " , " + std::to_string(nB) + " } but there are " + std::to_string(maxInd) +
                " nodes.");
    }

    tails[iE] = static_cast<uint32_t>(nA);
    tips[iE] = static_cast<uint32_t>(nB);
    nodeDegrees[nA]++;
    nodeDegrees[nB]++;
  }

  edgeTailInds.resize(nE);
  edgeTailInds.setDataHost(tails);
  edgeTipInds.resize(nE);
  edgeTipInds.setDataHost(tips);
}

void CurveNetwork::reserveCurveNetworkCapacity(size_t nNodesCap, size_t nEdgesCap) {
  nodePositions.setCapacity(nNodesCap);
  edgeTailInds.setCapacity(nEdgesCap);
  edgeTipInds.setCapacity(nEdgesCap);
}

void CurveNetwork::setEdgesLine() {
  size_t nN = nNodes();
  size_t nE = (nN >= 2) ? (nN - 1) : 0;
  std::shared_ptr<render::AttributeBuffer> tailBuf = edgeTailInds.getRenderAttributeBufferForOverwrite(nE);
  std::shared_ptr<render::AttributeBuffer> tipBuf = edgeTipInds.getRenderAttributeBufferForOverwrite(nE);
  render::engine->fillLinearUInt(tailBuf, nE, 0, 1, 0);
  render::engine->fillLinearUInt(tipBuf, nE, 1, 1, 0);
  edgeTailInds.markDeviceBufferUpdated();
  edgeTipInds.markDeviceBufferUpdated();
}

void CurveNetwork::setEdgesLoop() {
  size_t nN = nNodes();
  size_t nE = nN;
  std::shared_ptr<render::AttributeBuffer> tailBuf = edgeTailInds.getRenderAttributeBufferForOverwrite(nE);
  std::shared_ptr<render::AttributeBuffer> tipBuf = edgeTipInds.getRenderAttributeBufferForOverwrite(nE);
  render::engine->fillLinearUInt(tailBuf, nE, 0, 1, 0);
  render::engine->fillLinearUInt(tipBuf, nE, 1, 1, static_cast<uint32_t>(nN));
  edgeTailInds.markDeviceBufferUpdated();
  edgeTipInds.markDeviceBufferUpdated();
}

void CurveNetwork::setEdgesSegments() {
  size_t nN = nNodes();
  if (nN % 2 != 0) {
    exception("CurveNetwork [" + name + "] setEdgesSegments() requires an even number of nodes (got " +
              std::to_string(nN) + ")");
  }
  size_t nE = nN / 2;
  std::shared_ptr<render::AttributeBuffer> tailBuf = edgeTailInds.getRenderAttributeBufferForOverwrite(nE);
  std::shared_ptr<render::AttributeBuffer> tipBuf = edgeTipInds.getRenderAttributeBufferForOverwrite(nE);
  render::engine->fillLinearUInt(tailBuf, nE, 0, 2, 0);
  render::engine->fillLinearUInt(tipBuf, nE, 1, 2, 0);
  edgeTailInds.markDeviceBufferUpdated();
  edgeTipInds.markDeviceBufferUpdated();
}

void CurveNetwork::checkAllQuantitySizesMatch() {
  if (edgeTailInds.size() != edgeTipInds.size()) {
    exception("CurveNetwork [" + name + "] edgeTailInds (" + std::to_string(edgeTailInds.size()) +
              ") and edgeTipInds (" + std::to_string(edgeTipInds.size()) + ") have mismatched sizes");
  }
  for (auto& x : quantities) {
    static_cast<CurveNetworkQuantity*>(x.second.get())->checkQuantitySizeMatchesParentStructure();
  }
}

float CurveNetwork::computeNodeRadiusMultiplierUniform() {
  float scalarQScale = 1.;
  if (nodeRadiusQuantityName != "") {
    // node radius quantity only, or both

    if (!nodeRadiusQuantityAutoscale) return 1.;

    CurveNetworkNodeScalarQuantity& radQ = resolveNodeRadiusQuantity();
    scalarQScale = std::max(0., radQ.getDataRange().second);

  } else if (edgeRadiusQuantityName != "") {
    // edge radius quantity

    if (!edgeRadiusQuantityAutoscale) return 1.;

    CurveNetworkEdgeScalarQuantity& radQ = resolveEdgeRadiusQuantity();
    scalarQScale = std::max(0., radQ.getDataRange().second);
  }

  return getRadius() / scalarQScale;
}

float CurveNetwork::computeEdgeRadiusMultiplierUniform() {

  float scalarQScale = 1.;
  if (edgeRadiusQuantityName != "") {
    // edge radius quantity only, or both

    if (!edgeRadiusQuantityAutoscale) return 1.;

    CurveNetworkEdgeScalarQuantity& radQ = resolveEdgeRadiusQuantity();
    scalarQScale = std::max(0., radQ.getDataRange().second);
  } else if (nodeRadiusQuantityName != "") {
    // node radius quantity only

    if (!nodeRadiusQuantityAutoscale) return 1.;

    CurveNetworkNodeScalarQuantity& radQ = resolveNodeRadiusQuantity();
    scalarQScale = std::max(0., radQ.getDataRange().second);
  }

  return getRadius() / scalarQScale;
}

// Helper to set uniforms
void CurveNetwork::setCurveNetworkNodeUniforms(render::ShaderProgram& p) {
  if (nodeRadiusQuantityName == "" && edgeRadiusQuantityName != "") {
    CurveNetworkEdgeScalarQuantity& edgeRadQ = resolveEdgeRadiusQuantity();
    if (edgeRadQ.nodeAverageValues.size() != nNodes()) {
      edgeRadQ.nodeAverageValues.recomputeIfPopulated();
    }
  }
  glm::mat4 P = view::getCameraPerspectiveMatrix();
  glm::mat4 Pinv = glm::inverse(P);
  p.setUniform("u_invProjMatrix", glm::value_ptr(Pinv));
  p.setUniform("u_viewport", render::engine->getCurrentViewport());
  p.setUniform("u_pointRadius", computeNodeRadiusMultiplierUniform());
  p.setDrawCount(nNodes());
}

void CurveNetwork::setCurveNetworkEdgeUniforms(render::ShaderProgram& p) {
  glm::mat4 P = view::getCameraPerspectiveMatrix();
  glm::mat4 Pinv = glm::inverse(P);
  p.setUniform("u_invProjMatrix", glm::value_ptr(Pinv));
  p.setUniform("u_viewport", render::engine->getCurrentViewport());
  p.setUniform("u_radius", computeEdgeRadiusMultiplierUniform());
  p.setDrawCount(nEdges());
}

void CurveNetwork::draw() {
  if (!isEnabled()) {
    return;
  }

  checkAllQuantitySizesMatch();

  // If there is no dominant quantity, then this class is responsible for drawing points
  if (dominantQuantity == nullptr) {

    // Ensure we have prepared buffers
    if (edgeProgram == nullptr || nodeProgram == nullptr) {
      prepare();
    }

    // Set program uniforms
    setStructureUniforms(*edgeProgram);
    setStructureUniforms(*nodeProgram);

    setCurveNetworkEdgeUniforms(*edgeProgram);
    setCurveNetworkNodeUniforms(*nodeProgram);

    edgeProgram->setUniform("u_baseColor", getColor());
    nodeProgram->setUniform("u_baseColor", getColor());

    render::engine->setMaterialUniforms(*edgeProgram, getMaterial());
    render::engine->setMaterialUniforms(*nodeProgram, getMaterial());

    // Draw the actual curve network
    edgeProgram->draw();
    nodeProgram->draw();
  }

  // Draw the quantities
  for (auto& x : quantities) {
    x.second->draw();
  }
  for (auto& x : floatingQuantities) {
    x.second->draw();
  }
}

void CurveNetwork::drawDelayed() {
  if (!isEnabled()) {
    return;
  }

  for (auto& x : quantities) {
    x.second->drawDelayed();
  }
  for (auto& x : floatingQuantities) {
    x.second->drawDelayed();
  }
}

void CurveNetwork::drawPick() {
  if (!isEnabled()) {
    return;
  }

  checkAllQuantitySizesMatch();

  // Ensure we have prepared buffers and a sufficiently large pick range
  preparePick();

  // Set uniforms
  setStructureUniforms(*edgePickProgram);
  setStructureUniforms(*nodePickProgram);

  setCurveNetworkEdgeUniforms(*edgePickProgram);
  setCurveNetworkNodeUniforms(*nodePickProgram);
  setPickUniforms();

  edgePickProgram->draw();
  nodePickProgram->draw();

  for (auto& x : quantities) {
    x.second->drawPick();
  }
  for (auto& x : floatingQuantities) {
    x.second->drawPick();
  }
}

void CurveNetwork::drawPickDelayed() {
  if (!isEnabled()) {
    return;
  }

  for (auto& x : quantities) {
    x.second->drawPickDelayed();
  }
  for (auto& x : floatingQuantities) {
    x.second->drawPickDelayed();
  }
}

std::vector<std::string> CurveNetwork::addCurveNetworkNodeRules(std::vector<std::string> initRules) {
  initRules = addStructureRules(initRules);
  initRules = swapRule(initRules, "GENERATE_VIEW_POS", "GENERATE_VIEW_POS_FROM_PHIT");

  initRules.push_back("BUILD_RAY_FOR_FRAGMENT_DYNAMIC");

  if (nodeRadiusQuantityName != "" || edgeRadiusQuantityName != "") {
    initRules.push_back("SPHERE_VARIABLE_SIZE");
  }
  if (wantsCullPosition()) {
    initRules.push_back("SPHERE_CULLPOS_FROM_CENTER");
  }
  return initRules;
}
std::vector<std::string> CurveNetwork::addCurveNetworkEdgeRules(std::vector<std::string> initRules) {
  initRules = addStructureRules(initRules);
  initRules = swapRule(initRules, "GENERATE_VIEW_POS", "GENERATE_VIEW_POS_FROM_PHIT");

  initRules.push_back("BUILD_RAY_FOR_FRAGMENT_DYNAMIC");

  // use node radius to blend cylinder radius
  if (nodeRadiusQuantityName != "" || edgeRadiusQuantityName != "") {
    initRules.push_back("CYLINDER_VARIABLE_SIZE");
  }

  if (wantsCullPosition()) {
    initRules.push_back("CYLINDER_CULLPOS_FROM_MID");
  }
  return initRules;
}

void CurveNetwork::prepare() {
  if (dominantQuantity != nullptr) {
    return;
  }

  // It no quantity is coloring the network, draw with a default color

  // clang-format off
  nodeProgram = render::engine->requestShader("RAYCAST_SPHERE",  
      render::engine->addMaterialRules(getMaterial(),
        addCurveNetworkNodeRules(
          {"SHADE_BASECOLOR"}
        )
      )
    );


  edgeProgram = render::engine->requestShader("RAYCAST_CYLINDER", 
      render::engine->addMaterialRules(getMaterial(),
        addCurveNetworkEdgeRules(
          {"SHADE_BASECOLOR"}
        )
      )
    );
  // clang-format on

  render::engine->setMaterial(*nodeProgram, getMaterial());
  render::engine->setMaterial(*edgeProgram, getMaterial());

  // Fill out the geometry data for the programs
  fillNodeGeometryBuffers(*nodeProgram);
  fillEdgeGeometryBuffers(*edgeProgram);
}

void CurveNetwork::preparePick() {
  // Pick index layout (local indices):
  //   |     --- nodes ---     |      --- edges ---      |
  //   ^                       ^
  //   0                    nNodes()

  if (!nodePickProgram) {
    nodePickProgram = render::engine->requestShader(
        "RAYCAST_SPHERE", addCurveNetworkNodeRules({"SPHERE_PROPAGATE_PICK"}), render::ShaderReplacementDefaults::Pick);
    fillNodeGeometryBuffers(*nodePickProgram);
  }

  if (!edgePickProgram) {
    edgePickProgram =
        render::engine->requestShader("RAYCAST_CYLINDER", addCurveNetworkEdgeRules({"CYLINDER_PROPAGATE_PICK"}),
                                      render::ShaderReplacementDefaults::Pick);
    edgePickProgram->setAttribute("a_tailInd", edgeTailInds);
    edgePickProgram->setAttribute("a_tipInd", edgeTipInds);
    fillEdgeGeometryBuffers(*edgePickProgram);
  }

  // Ensure pick index range covers all nodes and edges (allocate for capacity to avoid frequent reallocs)
  size_t totalPickElements = nNodes() + nEdges();
  if (totalPickElements > pickRangeSize) {
    pickRangeSize = nodePositions.capacity() + edgeTailInds.capacity();
    pickStart = pick::requestPickBufferRange(this, pickRangeSize);
  }
}

void CurveNetwork::setPickUniforms() {
  uint32_t low = static_cast<uint32_t>(pickStart & 0xFFFFFFFFull);
  uint32_t high = static_cast<uint32_t>(pickStart >> 32);
  nodePickProgram->setUniform("u_pickStartLow", low);
  nodePickProgram->setUniform("u_pickStartHigh", high);
  edgePickProgram->setUniform("u_pickStartLow", low);
  edgePickProgram->setUniform("u_pickStartHigh", high);
  edgePickProgram->setUniform("u_nNodes", static_cast<uint32_t>(nNodes()));
}

void CurveNetwork::fillNodeGeometryBuffers(render::ShaderProgram& program) {
  program.setAttribute("a_position", nodePositions);

  bool haveNodeRadiusQuantity = (nodeRadiusQuantityName != "");
  bool haveEdgeRadiusQuantity = (edgeRadiusQuantityName != "");

  if (haveNodeRadiusQuantity) {
    // have just node, or have both
    CurveNetworkNodeScalarQuantity& nodeRadQ = resolveNodeRadiusQuantity();
    program.setAttribute("a_pointRadius", nodeRadQ.values);
  } else if (haveEdgeRadiusQuantity) {
    // have just edge
    CurveNetworkEdgeScalarQuantity& edgeRadQ = resolveEdgeRadiusQuantity();
    program.setAttribute("a_pointRadius", edgeRadQ.nodeAverageValues);
  }
}

void CurveNetwork::fillEdgeGeometryBuffers(render::ShaderProgram& program) {
  program.setAttribute("a_position_tail", edgeTailPositions);
  program.setAttribute("a_position_tip", edgeTipPositions);

  bool haveNodeRadiusQuantity = (nodeRadiusQuantityName != "");
  bool haveEdgeRadiusQuantity = (edgeRadiusQuantityName != "");

  if (haveEdgeRadiusQuantity) {
    // have just edge or have both
    CurveNetworkEdgeScalarQuantity& edgeRadQ = resolveEdgeRadiusQuantity();
    program.setAttribute("a_tailRadius", edgeRadQ.values);
    program.setAttribute("a_tipRadius", edgeRadQ.values);
  } else if (haveNodeRadiusQuantity) {
    // have just node
    CurveNetworkNodeScalarQuantity& nodeRadQ = resolveNodeRadiusQuantity();
    program.setAttribute("a_tailRadius", nodeRadQ.edgeTailValues);
    program.setAttribute("a_tipRadius", nodeRadQ.edgeTipValues);
  }
}

void CurveNetwork::computeEdgeCenters() {
  size_t nE = nEdges();
  std::shared_ptr<render::AttributeBuffer> dstBuf = edgeCenters.getRenderAttributeBufferForOverwrite(nE);
  if (nE > 0) {
    std::shared_ptr<render::AttributeBuffer> posBuf = nodePositions.getRenderAttributeBuffer();
    std::shared_ptr<render::AttributeBuffer> tailBuf = edgeTailInds.getRenderAttributeBuffer();
    std::shared_ptr<render::AttributeBuffer> tipBuf = edgeTipInds.getRenderAttributeBuffer();
    render::engine->averageIndexedPairsVec3(posBuf, tailBuf, tipBuf, dstBuf, nE);
  }
  edgeCenters.markDeviceBufferUpdated();
}

void CurveNetwork::refresh() {
  nodeProgram.reset();
  edgeProgram.reset();
  nodePickProgram.reset();
  edgePickProgram.reset();
  requestRedraw();
  Structure::refresh(); // call base class version, which refreshes quantities
}

void CurveNetwork::buildPickUI(const PickResult& rawResult) {

  CurveNetworkPickResult result = interpretPickResult(rawResult);

  switch (result.elementType) {
  case CurveNetworkElement::NODE: {
    buildNodePickUI(result);
    break;
  }
  case CurveNetworkElement::EDGE: {
    buildEdgePickUI(result);
    break;
  }
  };
}

void CurveNetwork::buildNodePickUI(const CurveNetworkPickResult& result) {
  int32_t nodeInd = result.index;

  ImGui::TextUnformatted(("node #" + std::to_string(nodeInd) + "  ").c_str());
  ImGui::SameLine();
  ImGui::TextUnformatted(to_string(nodePositions.getValue(nodeInd)).c_str());

  ImGui::Spacing();
  ImGui::Spacing();
  ImGui::Spacing();
  ImGui::Indent(20.);

  // Build GUI to show the quantities
  ImGui::Columns(2);
  ImGui::SetColumnWidth(0, ImGui::GetWindowWidth() / 3);
  for (auto& x : quantities) {
    CurveNetworkQuantity* q = static_cast<CurveNetworkQuantity*>(x.second.get());
    q->buildNodeInfoGUI(nodeInd);
  }

  ImGui::Indent(-20.);
}

void CurveNetwork::buildEdgePickUI(const CurveNetworkPickResult& result) {
  int32_t edgeInd = result.index;

  ImGui::TextUnformatted(("edge #" + std::to_string(edgeInd) + "  ").c_str());
  ImGui::SameLine();
  int32_t n0 = edgeTailInds.getValue(edgeInd);
  int32_t n1 = edgeTipInds.getValue(edgeInd);
  ImGui::Text("  %d -- %d     t_select = %.4f", n0, n1, result.tEdge);

  ImGui::Spacing();
  ImGui::Spacing();
  ImGui::Spacing();
  ImGui::Indent(20.);

  // Build GUI to show the quantities
  ImGui::Columns(2);
  ImGui::SetColumnWidth(0, ImGui::GetWindowWidth() / 3);
  for (auto& x : quantities) {
    CurveNetworkQuantity* q = static_cast<CurveNetworkQuantity*>(x.second.get());
    q->buildEdgeInfoGUI(edgeInd);
  }

  ImGui::Indent(-20.);
}

void CurveNetwork::buildCustomUI() {
  ImGui::Text("nodes: %lld  edges: %lld", static_cast<long long int>(nNodes()), static_cast<long long int>(nEdges()));
  if (ImGui::ColorEdit3("Color", &color.get()[0], ImGuiColorEditFlags_NoInputs)) {
    setColor(getColor());
  }
  ImGui::SameLine();
  ImGui::PushItemWidth(100 * options::uiScale);
  if (ImGui::SliderFloat("Radius", radius.get().getValuePtr(), 0.0, .1, "%.5f",
                         ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_NoRoundToFormat)) {
    radius.manuallyChanged();
    requestRedraw();
  }
  ImGui::PopItemWidth();
}

IndexLabelQuantity* CurveNetwork::addNodeIndexLabels(std::string name) {
  IndexLabelQuantity* q = addIndexLabelQuantity(name, nodePositions);

  // float above the nodes and edges, whose radius is a fixed size in the scene (so no need for the label-relative
  // offset)
  q->setDepthOffset(absoluteValue(1.5f * getRadius()));
  q->setLabelDepthOffset(0.f);
  q->setEnabled(true);
  return q;
}

IndexLabelQuantity* CurveNetwork::addEdgeIndexLabels(std::string name) {
  IndexLabelQuantity* q = addIndexLabelQuantity(name, edgeCenters);
  q->setColor(altIndexLabelColor());

  // float above the nodes and edges, whose radius is a fixed size in the scene (so no need for the label-relative
  // offset)
  q->setDepthOffset(absoluteValue(1.5f * getRadius()));
  q->setLabelDepthOffset(0.f);
  q->setEnabled(true);
  return q;
}

void CurveNetwork::buildCustomOptionsUI() {
  if (ImGui::BeginMenu("Index Labels")) {
    buildIndexLabelsMenuItem(*this, "Nodes", "node index labels", [&]() { addNodeIndexLabels(); });
    buildIndexLabelsMenuItem(*this, "Edges", "edge index labels", [&]() { addEdgeIndexLabels(); });
    ImGui::EndMenu();
  }


  if (ImGui::BeginMenu("Node Variable Radius")) {

    if (ImGui::MenuItem("none", nullptr, nodeRadiusQuantityName == "")) clearNodeRadiusQuantity();
    ImGui::Separator();

    for (auto& q : quantities) {
      CurveNetworkNodeScalarQuantity* scalarQ = dynamic_cast<CurveNetworkNodeScalarQuantity*>(q.second.get());
      if (scalarQ != nullptr) {
        if (ImGui::MenuItem(scalarQ->name.c_str(), nullptr, nodeRadiusQuantityName == scalarQ->name))
          setNodeRadiusQuantity(scalarQ);
      }
    }

    ImGui::EndMenu();
  }

  if (ImGui::BeginMenu("Edge Variable Radius")) {

    if (ImGui::MenuItem("none", nullptr, edgeRadiusQuantityName == "")) clearEdgeRadiusQuantity();
    ImGui::Separator();

    for (auto& q : quantities) {
      CurveNetworkEdgeScalarQuantity* scalarQ = dynamic_cast<CurveNetworkEdgeScalarQuantity*>(q.second.get());
      if (scalarQ != nullptr) {
        if (ImGui::MenuItem(scalarQ->name.c_str(), nullptr, edgeRadiusQuantityName == scalarQ->name))
          setEdgeRadiusQuantity(scalarQ);
      }
    }

    ImGui::EndMenu();
  }

  if (render::buildMaterialOptionsGui(material.get())) {
    material.manuallyChanged();
    setMaterial(material.get()); // trigger the other updates that happen on set()
  }
}

void CurveNetwork::updateObjectSpaceBounds() {
  nodePositions.ensureHostBufferPopulated();

  // bounding box
  glm::vec3 min = glm::vec3{1, 1, 1} * std::numeric_limits<float>::infinity();
  glm::vec3 max = -glm::vec3{1, 1, 1} * std::numeric_limits<float>::infinity();
  for (const glm::vec3& p : nodePositions) {
    min = componentwiseMin(min, p);
    max = componentwiseMax(max, p);
  }
  objectSpaceBoundingBox = std::make_tuple(min, max);

  // length scale, as twice the radius from the center of the bounding box
  glm::vec3 center = 0.5f * (min + max);
  float lengthScale = 0.0;
  for (const glm::vec3& p : nodePositions) {
    lengthScale = std::max(lengthScale, glm::length2(p - center));
  }
  objectSpaceLengthScale = 2 * std::sqrt(lengthScale);
}

CurveNetworkPickResult CurveNetwork::interpretPickResult(const PickResult& rawResult) {

  if (rawResult.structure != this) {
    // caller must ensure that the PickResult belongs to this structure
    // by checking the structure pointer or name
    exception("called interpretPickResult(), but the pick result is not from this structure");
  }

  CurveNetworkPickResult result;

  if (rawResult.localIndex < nNodes()) {
    result.elementType = CurveNetworkElement::NODE;
    result.index = rawResult.localIndex;
  } else if (rawResult.localIndex < nNodes() + nEdges()) {
    result.elementType = CurveNetworkElement::EDGE;
    result.index = rawResult.localIndex - nNodes();

    // compute the t \in [0,1] along the edge
    int32_t iStart = edgeTailInds.getValue(result.index);
    int32_t iEnd = edgeTipInds.getValue(result.index);
    glm::vec3 pStart = nodePositions.getValue(iStart);
    glm::vec3 pEnd = nodePositions.getValue(iEnd);
    result.tEdge = computeTValAlongLine(worldToObjectPosition(rawResult.position), pStart, pEnd);
  } else {
    exception("Bad pick index in curve network");
  }

  return result;
}

CurveNetwork* CurveNetwork::setColor(glm::vec3 newVal) {
  color = newVal;
  polyscope::requestRedraw();
  return this;
}
glm::vec3 CurveNetwork::getColor() { return color.get(); }

void CurveNetwork::setNodeRadiusQuantity(CurveNetworkNodeScalarQuantity* quantity, bool autoScale) {
  setNodeRadiusQuantity(quantity->name, autoScale);
}

void CurveNetwork::setNodeRadiusQuantity(std::string name, bool autoScale) {
  nodeRadiusQuantityName = name;
  nodeRadiusQuantityAutoscale = autoScale;

  resolveNodeRadiusQuantity(); // do it once, just so we fail fast if it doesn't exist

  refresh();
}

void CurveNetwork::clearNodeRadiusQuantity() {
  nodeRadiusQuantityName = "";
  refresh();
};

void CurveNetwork::setEdgeRadiusQuantity(CurveNetworkEdgeScalarQuantity* quantity, bool autoScale) {
  setEdgeRadiusQuantity(quantity->name, autoScale);
}

void CurveNetwork::setEdgeRadiusQuantity(std::string name, bool autoScale) {
  edgeRadiusQuantityName = name;
  edgeRadiusQuantityAutoscale = autoScale;

  resolveEdgeRadiusQuantity(); // do it once, just so we fail fast if it doesn't exist

  refresh();
}

void CurveNetwork::clearEdgeRadiusQuantity() {
  edgeRadiusQuantityName = "";
  refresh();
};

CurveNetwork* CurveNetwork::setRadius(float newVal, bool isRelative) {
  radius = ScaledValue<float>(newVal, isRelative);
  polyscope::requestRedraw();
  return this;
}
float CurveNetwork::getRadius() { return radius.get().asAbsolute(); }

CurveNetwork* CurveNetwork::setMaterial(std::string m) {
  material = m;
  refresh(); // (serves the purpose of re-initializing everything, though this is a bit overkill)
  requestRedraw();
  return this;
}
std::string CurveNetwork::getMaterial() { return material.get(); }

std::string CurveNetwork::typeName() { return structureTypeName; }

// === Quantities

CurveNetworkQuantity::CurveNetworkQuantity(std::string name_, CurveNetwork& curveNetwork_, bool dominates_)
    : Quantity(name_, curveNetwork_, dominates_), parent(curveNetwork_) {}


void CurveNetworkQuantity::buildNodeInfoGUI(size_t nodeInd) {}
void CurveNetworkQuantity::buildEdgeInfoGUI(size_t edgeInd) {}

// === Quantity adders


CurveNetworkNodeColorQuantity* CurveNetwork::addNodeColorQuantityImpl(std::string name,
                                                                      const std::vector<glm::vec3>& colors) {
  checkForQuantityWithNameAndDeleteOrError(name);
  CurveNetworkNodeColorQuantity* q = new CurveNetworkNodeColorQuantity(name, colors, *this);
  addQuantity(q);
  return q;
}

CurveNetworkEdgeColorQuantity* CurveNetwork::addEdgeColorQuantityImpl(std::string name,
                                                                      const std::vector<glm::vec3>& colors) {
  checkForQuantityWithNameAndDeleteOrError(name);
  CurveNetworkEdgeColorQuantity* q = new CurveNetworkEdgeColorQuantity(name, colors, *this);
  addQuantity(q);
  return q;
}


CurveNetworkNodeScalarQuantity* CurveNetwork::addNodeScalarQuantityImpl(std::string name,
                                                                        const std::vector<float>& data, DataType type) {
  checkForQuantityWithNameAndDeleteOrError(name);
  CurveNetworkNodeScalarQuantity* q = new CurveNetworkNodeScalarQuantity(name, data, *this, type);
  addQuantity(q);
  return q;
}

CurveNetworkEdgeScalarQuantity* CurveNetwork::addEdgeScalarQuantityImpl(std::string name,
                                                                        const std::vector<float>& data, DataType type) {
  checkForQuantityWithNameAndDeleteOrError(name);
  CurveNetworkEdgeScalarQuantity* q = new CurveNetworkEdgeScalarQuantity(name, data, *this, type);
  addQuantity(q);
  return q;
}

CurveNetworkNodeVectorQuantity* CurveNetwork::addNodeVectorQuantityImpl(std::string name,
                                                                        const std::vector<glm::vec3>& vectors,
                                                                        VectorType vectorType) {
  checkForQuantityWithNameAndDeleteOrError(name);
  CurveNetworkNodeVectorQuantity* q = new CurveNetworkNodeVectorQuantity(name, vectors, *this, vectorType);
  addQuantity(q);
  return q;
}

CurveNetworkEdgeVectorQuantity* CurveNetwork::addEdgeVectorQuantityImpl(std::string name,
                                                                        const std::vector<glm::vec3>& vectors,
                                                                        VectorType vectorType) {
  checkForQuantityWithNameAndDeleteOrError(name);
  CurveNetworkEdgeVectorQuantity* q = new CurveNetworkEdgeVectorQuantity(name, vectors, *this, vectorType);
  addQuantity(q);
  return q;
}

CurveNetworkNodeScalarQuantity& CurveNetwork::resolveNodeRadiusQuantity() {
  CurveNetworkNodeScalarQuantity* sizeScalarQ = nullptr;
  CurveNetworkQuantity* sizeQ = getStructureQuantity<CurveNetworkQuantity>(nodeRadiusQuantityName);
  if (sizeQ != nullptr) {
    sizeScalarQ = dynamic_cast<CurveNetworkNodeScalarQuantity*>(sizeQ);
    if (sizeScalarQ == nullptr) {
      exception("Cannot populate node size from quantity [" + nodeRadiusQuantityName +
                "], it is not a scalar quantity");
    }
  } else {
    exception("Cannot populate node size from quantity [" + nodeRadiusQuantityName + "], it does not exist");
  }

  return *sizeScalarQ;
}

CurveNetworkEdgeScalarQuantity& CurveNetwork::resolveEdgeRadiusQuantity() {
  CurveNetworkEdgeScalarQuantity* sizeScalarQ = nullptr;
  CurveNetworkQuantity* sizeQ = getStructureQuantity<CurveNetworkQuantity>(edgeRadiusQuantityName);
  if (sizeQ != nullptr) {
    sizeScalarQ = dynamic_cast<CurveNetworkEdgeScalarQuantity*>(sizeQ);
    if (sizeScalarQ == nullptr) {
      exception("Cannot populate edge size from quantity [" + edgeRadiusQuantityName +
                "], it is not a scalar quantity");
    }
  } else {
    exception("Cannot populate edge size from quantity [" + edgeRadiusQuantityName + "], it does not exist");
  }

  return *sizeScalarQ;
}

} // namespace polyscope
