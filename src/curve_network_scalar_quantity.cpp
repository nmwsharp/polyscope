// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run

#include "polyscope/curve_network_scalar_quantity.h"

#include "polyscope/file_helpers.h"
#include "polyscope/polyscope.h"

#include "imgui.h"

namespace polyscope {

CurveNetworkScalarQuantity::CurveNetworkScalarQuantity(std::string name, CurveNetwork& network_, std::string definedOn_,
                                                       const std::vector<float>& values_, DataType dataType_)
    : CurveNetworkQuantity(name, network_, true), ScalarQuantity(*this, values_, dataType_, true),
      definedOn(definedOn_) {}

void CurveNetworkScalarQuantity::checkQuantitySizeMatchesParentStructure() {
  size_t expected = (definedOn == "node") ? parent.nNodes() : parent.nEdges();
  if (values.size() != expected) {
    exception("CurveNetwork scalar quantity '" + name + "' has " + std::to_string(values.size()) +
              " values but parent curve network has " + std::to_string(expected) + " " + definedOn + "s");
  }
}

void CurveNetworkScalarQuantity::draw() {
  if (!isEnabled()) return;

  if (edgeProgram == nullptr || nodeProgram == nullptr) {
    createProgram();
  }

  // Set uniforms
  parent.setStructureUniforms(*edgeProgram);
  parent.setStructureUniforms(*nodeProgram);

  parent.setCurveNetworkEdgeUniforms(*edgeProgram);
  parent.setCurveNetworkNodeUniforms(*nodeProgram);

  setScalarUniforms(*edgeProgram);
  setScalarUniforms(*nodeProgram);

  render::engine->setMaterialUniforms(*edgeProgram, parent.getMaterial());
  render::engine->setMaterialUniforms(*nodeProgram, parent.getMaterial());

  edgeProgram->draw();
  nodeProgram->draw();
}

void CurveNetworkScalarQuantity::buildCustomUI() {
  ImGui::SameLine();

  // == Options popup
  if (ImGui::Button("Options")) {
    ImGui::OpenPopup("OptionsPopup");
  }
  if (ImGui::BeginPopup("OptionsPopup")) {

    buildScalarOptionsUI();

    ImGui::EndPopup();
  }

  buildScalarUI();
}

void CurveNetworkScalarQuantity::refresh() {
  nodeProgram.reset();
  edgeProgram.reset();
  Quantity::refresh();
}

std::string CurveNetworkScalarQuantity::niceName() { return name + " (" + definedOn + " scalar)"; }

// ========================================================
// ==========             Node Scalar            ==========
// ========================================================

CurveNetworkNodeScalarQuantity::CurveNetworkNodeScalarQuantity(std::string name, const std::vector<float>& values_,
                                                               CurveNetwork& network_, DataType dataType_)
    : CurveNetworkScalarQuantity(name, network_, "node", values_, dataType_),
      edgeTailValues(this, uniquePrefix() + "edgeTailValues", render::gatherFrom(values, parent.edgeTailInds)),
      edgeTipValues(this, uniquePrefix() + "edgeTipValues", render::gatherFrom(values, parent.edgeTipInds)) {}

void CurveNetworkNodeScalarQuantity::createProgram() {
  // Create the program to draw this quantity
  // clang-format off
  nodeProgram = render::engine->requestShader("RAYCAST_SPHERE", 
      render::engine->addMaterialRules(parent.getMaterial(),
        addScalarRules(
          parent.addCurveNetworkNodeRules(
            {"SPHERE_PROPAGATE_VALUE"}
          )
        )
      )
    );
  edgeProgram = render::engine->requestShader("RAYCAST_CYLINDER", 
      render::engine->addMaterialRules(parent.getMaterial(),
        addScalarRules(
          parent.addCurveNetworkEdgeRules(
            {dataType == DataType::CATEGORICAL ? "CYLINDER_PROPAGATE_NEAREST_VALUE" : "CYLINDER_PROPAGATE_BLEND_VALUE"}
          )
        )
      )
    );
  // clang-format on

  // Fill geometry buffers
  parent.fillNodeGeometryBuffers(*nodeProgram);
  parent.fillEdgeGeometryBuffers(*edgeProgram);

  { // Fill node color buffers
    nodeProgram->setAttribute("a_value", values);
  }

  { // Fill edge color buffers
    edgeProgram->setAttribute("a_value_tail", edgeTailValues);
    edgeProgram->setAttribute("a_value_tip", edgeTipValues);
  }

  edgeProgram->setTextureFromColormap("t_colormap", cMap.get());
  nodeProgram->setTextureFromColormap("t_colormap", cMap.get());
  render::engine->setMaterial(*nodeProgram, parent.getMaterial());
  render::engine->setMaterial(*edgeProgram, parent.getMaterial());
}


void CurveNetworkNodeScalarQuantity::buildNodeInfoGUI(size_t nInd) {
  ImGui::TextUnformatted(name.c_str());
  ImGui::NextColumn();
  ImGui::Text("%g", values.getValue(nInd));
  ImGui::NextColumn();
}


// ========================================================
// ==========            Edge Scalar             ==========
// ========================================================

CurveNetworkEdgeScalarQuantity::CurveNetworkEdgeScalarQuantity(std::string name, const std::vector<float>& values_,
                                                               CurveNetwork& network_, DataType dataType_)
    : CurveNetworkScalarQuantity(name, network_, "edge", values_, dataType_),
      nodeAverageValues(this, uniquePrefix() + "#nodeAverageValues",
                        std::bind(&CurveNetworkEdgeScalarQuantity::updateNodeAverageValues, this),
                        {&values, &parent.edgeTailInds, &parent.edgeTipInds}) {}

void CurveNetworkEdgeScalarQuantity::draw() {
  if (!isEnabled()) return;

  // Connectivity changes are mostly tracked via edgeTailInds/edgeTipInds dependencies; this handles the unlikely case
  // where nodePositions changes size alone without modifying edges; this essentially just sets the default value for
  // the new unused nodes which must now exist.
  if (nodeAverageValues.size() != parent.nNodes()) {
    nodeAverageValues.recomputeIfPopulated();
  }

  CurveNetworkScalarQuantity::draw();
}

void CurveNetworkEdgeScalarQuantity::createProgram() {
  // Create the program to draw this quantity

  // clang-format off
  nodeProgram = render::engine->requestShader("RAYCAST_SPHERE", 
      render::engine->addMaterialRules(parent.getMaterial(),
        addScalarRules(
          parent.addCurveNetworkNodeRules(
            {"SPHERE_PROPAGATE_VALUE"}
          )
        )
      )
    );
  edgeProgram = render::engine->requestShader("RAYCAST_CYLINDER", 
      render::engine->addMaterialRules(parent.getMaterial(),
        addScalarRules(
          parent.addCurveNetworkEdgeRules(
            {"CYLINDER_PROPAGATE_VALUE"}
          )
        )
      )
    );
  // clang-format on

  // Fill geometry buffers
  parent.fillEdgeGeometryBuffers(*edgeProgram);
  parent.fillNodeGeometryBuffers(*nodeProgram);

  { // Fill node color buffers
    nodeProgram->setAttribute("a_value", nodeAverageValues);
  }

  { // Fill edge color buffers
    edgeProgram->setAttribute("a_value", values);
  }

  edgeProgram->setTextureFromColormap("t_colormap", cMap.get());
  nodeProgram->setTextureFromColormap("t_colormap", cMap.get());
  render::engine->setMaterial(*nodeProgram, parent.getMaterial());
  render::engine->setMaterial(*edgeProgram, parent.getMaterial());
}

// NOTE: Computed on CPU (scatter from edges to nodes), so updating edge scalars on-device incurs a host readback
// to recompute these averaged node values.
void CurveNetworkEdgeScalarQuantity::updateNodeAverageValues() {
  parent.edgeTailInds.ensureHostBufferPopulated();
  parent.edgeTipInds.ensureHostBufferPopulated();
  values.ensureHostBufferPopulated();
  size_t nN = parent.nNodes();
  size_t nE = parent.nEdges();
  nodeAverageValues.resize(nN);

  if (dataType == DataType::CATEGORICAL) {
    // uncommon case: take the mode of adjacent values

    // count how many times each value occurs incident on the node
    std::vector<std::unordered_map<float, int32_t>> valueCounts(nN);
    auto incrementValueCount = [&](size_t ind, float val) {
      std::unordered_map<float, int32_t>& map = valueCounts[ind];
      if (map.find(val) == map.end()) {
        map[val] = 1;
      } else {
        map[val] += 1;
      }
    };

    for (size_t iE = 0; iE < nE; iE++) {
      size_t eTail = parent.edgeTailInds.getHostValue(iE);
      size_t eTip = parent.edgeTipInds.getHostValue(iE);
      if (eTail >= nN || eTip >= nN) {
        exception("CurveNetwork [" + parent.name + "] edge " + std::to_string(iE) +
                  " has out-of-bounds node indices { " + std::to_string(eTail) + " , " + std::to_string(eTip) +
                  " } for " + std::to_string(nN) + " nodes");
      }

      incrementValueCount(eTail, values.getHostValue(iE));
      incrementValueCount(eTip, values.getHostValue(iE));
    }

    for (size_t iN = 0; iN < nN; iN++) {
      // find the value which occured most often in the counts
      int32_t maxCount = 0;
      float maxVal = 0.;
      for (const auto& entry : valueCounts[iN]) {
        if (entry.second > maxCount) {
          maxCount = entry.second;
          maxVal = entry.first;
        }
      }
      nodeAverageValues.setHostValue(iN, maxVal);
    }
  } else {
    // common case: take the mean of adjacent values
    std::vector<size_t> degrees(nN, 0);

    // initialize to zero before accumulation
    for (size_t iN = 0; iN < nN; iN++) nodeAverageValues.setHostValue(iN, 0.f);

    // mean reduction
    for (size_t iE = 0; iE < nE; iE++) {
      size_t eTail = parent.edgeTailInds.getHostValue(iE);
      size_t eTip = parent.edgeTipInds.getHostValue(iE);
      float v = values.getHostValue(iE);

      if (eTail >= nN || eTip >= nN) {
        exception("CurveNetwork [" + parent.name + "] edge " + std::to_string(iE) +
                  " has out-of-bounds node indices { " + std::to_string(eTail) + " , " + std::to_string(eTip) +
                  " } for " + std::to_string(nN) + " nodes");
      }

      nodeAverageValues.setHostValue(eTail, nodeAverageValues.getHostValue(eTail) + v);
      degrees[eTail]++;
      nodeAverageValues.setHostValue(eTip, nodeAverageValues.getHostValue(eTip) + v);
      degrees[eTip]++;
    }

    for (size_t iN = 0; iN < nN; iN++) {
      if (degrees[iN] == 0) {
        nodeAverageValues.setHostValue(iN, 0.f);
      } else {
        nodeAverageValues.setHostValue(iN, nodeAverageValues.getHostValue(iN) / static_cast<float>(degrees[iN]));
      }
    }
  }

  nodeAverageValues.markHostBufferUpdated();
}

void CurveNetworkEdgeScalarQuantity::buildEdgeInfoGUI(size_t eInd) {
  ImGui::TextUnformatted(name.c_str());
  ImGui::NextColumn();
  ImGui::Text("%g", values.getValue(eInd));
  ImGui::NextColumn();
}


} // namespace polyscope
