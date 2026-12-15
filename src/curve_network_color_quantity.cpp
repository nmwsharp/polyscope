// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run

#include "polyscope/curve_network_color_quantity.h"

#include "polyscope/polyscope.h"

#include "imgui.h"

namespace polyscope {

CurveNetworkColorQuantity::CurveNetworkColorQuantity(std::string name, CurveNetwork& network_, std::string definedOn_,
                                                     const std::vector<glm::vec3>& colorValues_)
    : CurveNetworkQuantity(name, network_, true), ColorQuantity(*this, colorValues_, true), definedOn(definedOn_) {}

void CurveNetworkColorQuantity::checkQuantitySizeMatchesParentStructure() {
  size_t expected = (definedOn == "node") ? parent.nNodes() : parent.nEdges();
  if (colors.size() != expected) {
    exception("CurveNetwork color quantity '" + name + "' has " + std::to_string(colors.size()) +
              " values but parent curve network has " + std::to_string(expected) + " " + definedOn + "s");
  }
}

void CurveNetworkColorQuantity::draw() {
  if (!isEnabled()) return;

  if (edgeProgram == nullptr || nodeProgram == nullptr) {
    createProgram();
  }

  // Set uniforms
  parent.setStructureUniforms(*edgeProgram);
  parent.setStructureUniforms(*nodeProgram);

  parent.setCurveNetworkEdgeUniforms(*edgeProgram);
  parent.setCurveNetworkNodeUniforms(*nodeProgram);

  render::engine->setMaterialUniforms(*edgeProgram, parent.getMaterial());
  render::engine->setMaterialUniforms(*nodeProgram, parent.getMaterial());

  edgeProgram->draw();
  nodeProgram->draw();
}

// ========================================================
// ==========           Node Color            ==========
// ========================================================

CurveNetworkNodeColorQuantity::CurveNetworkNodeColorQuantity(std::string name, std::vector<glm::vec3> values_,
                                                             CurveNetwork& network_)
    : CurveNetworkColorQuantity(name, network_, "node", values_),
      edgeTailColors(this, uniquePrefix() + "edgeTailColors", render::gatherFrom(colors, parent.edgeTailInds)),
      edgeTipColors(this, uniquePrefix() + "edgeTipColors", render::gatherFrom(colors, parent.edgeTipInds)) {}

void CurveNetworkNodeColorQuantity::createProgram() {

  // Create the program to draw this quantity
  // clang-format off
  nodeProgram = render::engine->requestShader("RAYCAST_SPHERE", 
      render::engine->addMaterialRules(parent.getMaterial(),
        addColorRules(
          parent.addCurveNetworkNodeRules(
            {"SPHERE_PROPAGATE_COLOR", "SHADE_COLOR"}
          )
        )
      )
    );
  edgeProgram = render::engine->requestShader("RAYCAST_CYLINDER", 
      render::engine->addMaterialRules(parent.getMaterial(),
        addColorRules(
          parent.addCurveNetworkEdgeRules(
            {"CYLINDER_PROPAGATE_BLEND_COLOR", "SHADE_COLOR"}
          )
        )
      )
    );
  // clang-format on

  // Fill geometry buffers
  parent.fillEdgeGeometryBuffers(*edgeProgram);
  parent.fillNodeGeometryBuffers(*nodeProgram);

  { // Fill node color buffers
    nodeProgram->setAttribute("a_color", colors);
  }

  { // Fill edge color buffers
    edgeProgram->setAttribute("a_color_tail", edgeTailColors);
    edgeProgram->setAttribute("a_color_tip", edgeTipColors);
  }

  render::engine->setMaterial(*nodeProgram, parent.getMaterial());
  render::engine->setMaterial(*edgeProgram, parent.getMaterial());
}


void CurveNetworkNodeColorQuantity::buildNodeInfoGUI(size_t vInd) {
  ImGui::TextUnformatted(name.c_str());
  ImGui::NextColumn();

  glm::vec3 tempColor = colors.getValue(vInd);
  ImGui::ColorEdit3("", &tempColor[0], ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoPicker);
  ImGui::SameLine();
  std::string colorStr = to_string_short(tempColor);
  ImGui::TextUnformatted(colorStr.c_str());
  ImGui::NextColumn();
}

std::string CurveNetworkColorQuantity::niceName() { return name + " (" + definedOn + " color)"; }

void CurveNetworkColorQuantity::refresh() {
  nodeProgram.reset();
  edgeProgram.reset();
  Quantity::refresh();
}

// ========================================================
// ==========            Edge Color              ==========
// ========================================================

CurveNetworkEdgeColorQuantity::CurveNetworkEdgeColorQuantity(std::string name, std::vector<glm::vec3> values_,
                                                             CurveNetwork& network_)
    : CurveNetworkColorQuantity(name, network_, "edge", values_),
      nodeAverageColors(this, uniquePrefix() + "#nodeAverageColors",
                        std::bind(&CurveNetworkEdgeColorQuantity::updateNodeAverageColors, this),
                        {&colors, &parent.edgeTailInds, &parent.edgeTipInds}) {}

void CurveNetworkEdgeColorQuantity::draw() {
  if (!isEnabled()) return;

  // Connectivity changes are mostly tracked via edgeTailInds/edgeTipInds dependencies; this handles the unlikely case
  // where nodePositions changes size alone without modifying edges; this essentially just sets the default value for
  // the new unused nodes which must now exist.
  if (nodeAverageColors.size() != parent.nNodes()) {
    nodeAverageColors.recomputeIfPopulated();
  }

  CurveNetworkColorQuantity::draw();
}

void CurveNetworkEdgeColorQuantity::createProgram() {

  // clang-format off
  nodeProgram = render::engine->requestShader("RAYCAST_SPHERE", 
      render::engine->addMaterialRules(parent.getMaterial(),
        addColorRules(
          parent.addCurveNetworkNodeRules(
            {"SPHERE_PROPAGATE_COLOR", "SHADE_COLOR"}
          )
        )
      )
    );
  edgeProgram = render::engine->requestShader("RAYCAST_CYLINDER", 
      render::engine->addMaterialRules(parent.getMaterial(),
        addColorRules(
          parent.addCurveNetworkEdgeRules(
            {"CYLINDER_PROPAGATE_COLOR", "SHADE_COLOR"}
          )
        )
      )
    );
  // clang-format on

  // Fill geometry buffers
  parent.fillEdgeGeometryBuffers(*edgeProgram);
  parent.fillNodeGeometryBuffers(*nodeProgram);

  { // Fill node color buffers
    nodeProgram->setAttribute("a_color", nodeAverageColors);
  }

  { // Fill edge color buffers
    edgeProgram->setAttribute("a_color", colors);
  }

  render::engine->setMaterial(*nodeProgram, parent.getMaterial());
  render::engine->setMaterial(*edgeProgram, parent.getMaterial());
}

// NOTE: Computed on CPU (scatter from edges to nodes), so updating edge colors on-device incurs a host readback
// to recompute these averaged node colors.
void CurveNetworkEdgeColorQuantity::updateNodeAverageColors() {
  parent.edgeTailInds.ensureHostBufferPopulated();
  parent.edgeTipInds.ensureHostBufferPopulated();
  colors.ensureHostBufferPopulated();
  size_t nN = parent.nNodes();
  size_t nE = parent.nEdges();
  nodeAverageColors.resize(nN);
  std::vector<size_t> degrees(nN, 0);

  // initialize to zero before accumulation
  for (size_t iN = 0; iN < nN; iN++) nodeAverageColors.setHostValue(iN, glm::vec3{0., 0., 0.});

  for (size_t iE = 0; iE < nE; iE++) {
    size_t eTail = parent.edgeTailInds.getHostValue(iE);
    size_t eTip = parent.edgeTipInds.getHostValue(iE);
    glm::vec3 c = colors.getHostValue(iE);

    if (eTail >= nN || eTip >= nN) {
      exception("CurveNetwork [" + parent.name + "] edge " + std::to_string(iE) + " has out-of-bounds node indices { " +
                std::to_string(eTail) + " , " + std::to_string(eTip) + " } for " + std::to_string(nN) + " nodes");
    }

    nodeAverageColors.setHostValue(eTail, nodeAverageColors.getHostValue(eTail) + c);
    degrees[eTail]++;

    nodeAverageColors.setHostValue(eTip, nodeAverageColors.getHostValue(eTip) + c);
    degrees[eTip]++;
  }

  for (size_t iN = 0; iN < nN; iN++) {
    if (degrees[iN] == 0) {
      nodeAverageColors.setHostValue(iN, glm::vec3{0., 0., 0.});
    } else {
      nodeAverageColors.setHostValue(iN, nodeAverageColors.getHostValue(iN) / static_cast<float>(degrees[iN]));
    }
  }

  nodeAverageColors.markHostBufferUpdated();
}


void CurveNetworkEdgeColorQuantity::buildEdgeInfoGUI(size_t eInd) {
  ImGui::TextUnformatted(name.c_str());
  ImGui::NextColumn();

  glm::vec3 tempColor = colors.getValue(eInd);
  ImGui::ColorEdit3("", &tempColor[0], ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoPicker);
  ImGui::SameLine();
  std::stringstream buffer;
  buffer << tempColor;
  ImGui::TextUnformatted(buffer.str().c_str());
  ImGui::NextColumn();
}

} // namespace polyscope
