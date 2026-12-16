// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run

#include "polyscope/sparse_volume_grid.h"
#include "polyscope/sparse_volume_grid_color_quantity.h"
#include "polyscope/sparse_volume_grid_scalar_quantity.h"

#include "polyscope/integer_label_quantity.h"
#include "polyscope/pick.h"
#include "polyscope/view.h"

#include "imgui.h"

#include <algorithm>
#include <numeric>
#include <unordered_map>

namespace polyscope {

// Initialize statics
const std::string SparseVolumeGrid::structureTypeName = "Sparse Volume Grid";

namespace {

// comparator for sorting int3 vecs
bool ivec3Less(const glm::ivec3& a, const glm::ivec3& b) {
  if (a.x != b.x) return a.x < b.x;
  if (a.y != b.y) return a.y < b.y;
  return a.z < b.z;
};
} // namespace

SparseVolumeGrid::SparseVolumeGrid(std::string name, glm::vec3 origin_, glm::vec3 gridCellWidth_,
                                   std::vector<glm::ivec3> occupiedCells)
    : Structure(name, typeName()),
      // clang-format off
      // == managed quantities
      cellIndices(this, uniquePrefix() + "#cellIndices", std::move(occupiedCells)),
      cellPositions(this, uniquePrefix() + "#cellPositions",
                    std::bind(&SparseVolumeGrid::computeCellPositions, this), {&cellIndices}),
      cornerNodeInds{
        render::ManagedBuffer<uint32_t>(this, uniquePrefix() + "#cornerNodeInds0"),
        render::ManagedBuffer<uint32_t>(this, uniquePrefix() + "#cornerNodeInds1"),
        render::ManagedBuffer<uint32_t>(this, uniquePrefix() + "#cornerNodeInds2"),
        render::ManagedBuffer<uint32_t>(this, uniquePrefix() + "#cornerNodeInds3"),
        render::ManagedBuffer<uint32_t>(this, uniquePrefix() + "#cornerNodeInds4"),
        render::ManagedBuffer<uint32_t>(this, uniquePrefix() + "#cornerNodeInds5"),
        render::ManagedBuffer<uint32_t>(this, uniquePrefix() + "#cornerNodeInds6"),
        render::ManagedBuffer<uint32_t>(this, uniquePrefix() + "#cornerNodeInds7"),
      },

      origin(origin_), gridCellWidth(gridCellWidth_),

      // == persistent options
      color(               uniquePrefix() + "color",             getNextUniqueColor()),
      edgeWidth(           uniquePrefix() + "edgeWidth",         0.f),
      edgeColor(           uniquePrefix() + "edgeColor",         glm::vec3{0., 0., 0.}), 
      material(            uniquePrefix() + "material",          "clay"),
      cubeSizeFactor(      uniquePrefix() + "cubeSizeFactor",    0.f),
      renderMode(          uniquePrefix() + "renderMode",        SparseVolumeGridRenderMode::Gridcube),
      wireframeRadius(     uniquePrefix() + "wireframeRadius",   1.f),
      wireframeColor(      uniquePrefix() + "wireframeColor",    glm::vec3{0., 0., 0.})
    {
  // clang-format on
  cellIndices.setAllowResize(true);
  cellIndices.addDataChangedCallback([this](bool sizeChanged) {
    haveCornerNodeIndices = false;
    wireframeNodeProgram.reset();
    wireframeEdgeProgram.reset();
    if (sizeChanged) resetSelectionIfStructure(this);
  });
  for (int c = 0; c < 8; c++) {
    cornerNodeInds[c].setAllowResize(true);
  }

  checkForDuplicateCells();

  cullWholeElements.setPassive(true);
  updateObjectSpaceBounds();
}

void SparseVolumeGrid::checkForDuplicateCells() {

  // sort occupied cells and check for duplicates
  std::vector<glm::ivec3> sortedCells = cellIndices.getDataCopy();
  std::sort(sortedCells.begin(), sortedCells.end(), [](const glm::ivec3& a, const glm::ivec3& b) {
    if (a.x != b.x) return a.x < b.x;
    if (a.y != b.y) return a.y < b.y;
    return a.z < b.z;
  });

  // count all of the duplicates first, so we report a single error rather than one per repeated cell
  size_t nRepeated = 0;
  glm::ivec3 firstRepeated{0, 0, 0};
  for (size_t i = 1; i < sortedCells.size(); i++) {
    if (sortedCells[i] == sortedCells[i - 1]) {
      if (nRepeated == 0) firstRepeated = sortedCells[i];
      nRepeated++;
    }
  }

  if (nRepeated > 0) {
    error("sparse volume grid " + name + " has " + std::to_string(nRepeated) + " repeated cell(s), for example (" +
          std::to_string(firstRepeated.x) + "," + std::to_string(firstRepeated.y) + "," +
          std::to_string(firstRepeated.z) + ")");
  }
}

void SparseVolumeGrid::reserveCellCapacity(size_t newCapacity) {
  cellIndices.setCapacity(newCapacity);
  cellPositions.setCapacity(newCapacity);
}

void SparseVolumeGrid::computeCellPositions() {
  size_t n = nCells();
  std::shared_ptr<render::AttributeBuffer> dstBuf = cellPositions.getRenderAttributeBufferForOverwrite(n);
  if (n > 0) {
    std::shared_ptr<render::AttributeBuffer> idxBuf = cellIndices.getRenderAttributeBuffer();
    render::engine->affineIVec3ToVec3(idxBuf, dstBuf, n, gridCellWidth, origin + 0.5f * gridCellWidth);
  }
  cellPositions.markDeviceBufferUpdated();
}


void SparseVolumeGrid::ensureHaveCornerNodeIndices() {
  if (haveCornerNodeIndices) return;
  computeCornerNodeIndices();
  haveCornerNodeIndices = true;
}

void SparseVolumeGrid::computeCornerNodeIndices() {
  cellIndices.ensureHostBufferPopulated();
  size_t n = nCells();

  // Collect all node ivec3 from all cells
  std::vector<glm::ivec3> allNodes;
  allNodes.reserve(n * 8);
  for (size_t i = 0; i < n; i++) {
    glm::ivec3 ci = cellIndices.getHostValue(i);
    for (int dx = 0; dx < 2; dx++)
      for (int dy = 0; dy < 2; dy++)
        for (int dz = 0; dz < 2; dz++) allNodes.push_back(glm::ivec3(ci.x + dx, ci.y + dy, ci.z + dz));
  }

  // Sort and deduplicate to get canonical order
  std::sort(allNodes.begin(), allNodes.end(), ivec3Less);
  allNodes.erase(std::unique(allNodes.begin(), allNodes.end()), allNodes.end());
  canonicalNodeIndsData = std::move(allNodes);

  // Build a hashmap from node ivec3 to canonical index
  auto ivec3Hash = [](const glm::ivec3& v) {
    size_t h = std::hash<int>()(v.x);
    h ^= std::hash<int>()(v.y) + 0x9e3779b9 + (h << 6) + (h >> 2);
    h ^= std::hash<int>()(v.z) + 0x9e3779b9 + (h << 6) + (h >> 2);
    return h;
  };
  auto ivec3Equal = [](const glm::ivec3& a, const glm::ivec3& b) { return a == b; };
  std::unordered_map<glm::ivec3, uint32_t, decltype(ivec3Hash), decltype(ivec3Equal)> nodeToIndex(
      canonicalNodeIndsData.size(), ivec3Hash, ivec3Equal);
  for (size_t i = 0; i < canonicalNodeIndsData.size(); i++) {
    nodeToIndex[canonicalNodeIndsData[i]] = static_cast<uint32_t>(i);
  }

  // Build corner index buffers using hashmap lookup
  for (int c = 0; c < 8; c++) {
    cornerNodeInds[c].resize(n);
  }

  for (size_t i = 0; i < n; i++) {
    glm::ivec3 ci = cellIndices.getHostValue(i);
    for (int dx = 0; dx < 2; dx++) {
      for (int dy = 0; dy < 2; dy++) {
        for (int dz = 0; dz < 2; dz++) {
          int c = dx * 4 + dy * 2 + dz;
          glm::ivec3 nodeIjk(ci.x + dx, ci.y + dy, ci.z + dz);
          cornerNodeInds[c].setHostValue(i, nodeToIndex[nodeIjk]);
        }
      }
    }
  }

  for (int c = 0; c < 8; c++) {
    cornerNodeInds[c].markHostBufferUpdated();
  }
}


void SparseVolumeGrid::buildCustomUI() {
  ImGui::Text("%llu cells", static_cast<unsigned long long>(nCells()));
  if (haveCornerNodeIndices) {
    ImGui::SameLine();
    ImGui::Text(" %llu nodes", static_cast<unsigned long long>(nNodes()));
  }

  // Gridcube options (only when gridcube mode is active)
  if (renderMode.get() == SparseVolumeGridRenderMode::Gridcube) {
    { // Color
      if (ImGui::ColorEdit3("Color##gridcube", &color.get()[0], ImGuiColorEditFlags_NoInputs)) setColor(color.get());
    }

    { // Edge options
      ImGui::SameLine();
      ImGui::PushItemWidth(100 * options::uiScale);
      if (edgeWidth.get() == 0.) {
        bool showEdges = false;
        if (ImGui::Checkbox("Edges", &showEdges)) {
          setEdgeWidth(1.);
        }
      } else {
        bool showEdges = true;
        if (ImGui::Checkbox("Edges", &showEdges)) {
          setEdgeWidth(0.);
        }

        // Edge color
        ImGui::PushItemWidth(100 * options::uiScale);
        if (ImGui::ColorEdit3("Edge Color", &edgeColor.get()[0], ImGuiColorEditFlags_NoInputs))
          setEdgeColor(edgeColor.get());
        ImGui::PopItemWidth();

        // Edge width
        ImGui::SameLine();
        ImGui::PushItemWidth(75 * options::uiScale);
        if (ImGui::SliderFloat("Width", &edgeWidth.get(), 0.001, 2.)) {
          // NOTE: this intentionally circumvents the setEdgeWidth() setter to avoid repopulating the buffer as the
          // slider is dragged---otherwise we repopulate the buffer on every change. This is a
          // lazy solution instead of better state/buffer management.
          edgeWidth.manuallyChanged();
          requestRedraw();
        }
        ImGui::PopItemWidth();
      }
      ImGui::PopItemWidth();
    }
  }

  // Wireframe options (only when wireframe mode is active)
  if (renderMode.get() == SparseVolumeGridRenderMode::Wireframe) {
    if (ImGui::ColorEdit3("Color##wireframe", &wireframeColor.get()[0], ImGuiColorEditFlags_NoInputs))
      setWireframeColor(wireframeColor.get());

    ImGui::SameLine();
    ImGui::PushItemWidth(100 * options::uiScale);
    if (ImGui::SliderFloat("Radius##wireframe", &wireframeRadius.get(), 0.01, 10., "%.3f",
                           ImGuiSliderFlags_Logarithmic)) {
      wireframeRadius.manuallyChanged();
      requestRedraw();
    }
    ImGui::PopItemWidth();
  }
}


IndexLabelQuantity* SparseVolumeGrid::addCellIndexLabels(std::string name) {
  IndexLabelQuantity* q = addIndexLabelQuantity(name, cellPositions);
  q->setColor(altIndexLabelColor());

  // The cell centers are inside the cells, so float the labels up out of them (by the distance from the center to a
  // corner, which is as far as the surface of a cell can be along any line of sight)
  q->setDepthOffset(absoluteValue(0.5f * glm::length(getGridCellWidth())));
  q->setLabelDepthOffset(0.f);
  q->setEnabled(true);
  return q;
}

void SparseVolumeGrid::buildCustomOptionsUI() {
  if (ImGui::BeginMenu("Index Labels")) {
    buildIndexLabelsMenuItem(*this, "Cells", "cell index labels", [&]() { addCellIndexLabels(); });
    ImGui::EndMenu();
  }

  if (render::buildMaterialOptionsGui(material.get())) {
    material.manuallyChanged();
    setMaterial(material.get());
  }

  // Render mode
  {
    int currentMode = static_cast<int>(renderMode.get());
    ImGui::PushItemWidth(150 * options::uiScale);
    if (ImGui::Combo("Render Mode", &currentMode, "Gridcube\0Wireframe\0")) {
      setRenderMode(static_cast<SparseVolumeGridRenderMode>(currentMode));
    }
    ImGui::PopItemWidth();
  }

  // Shrinky effect
  ImGui::PushItemWidth(150 * options::uiScale);
  if (ImGui::SliderFloat("Cell Shrink", &cubeSizeFactor.get(), 0.0, 1., "%.3f", ImGuiSliderFlags_Logarithmic)) {
    cubeSizeFactor.manuallyChanged();
    requestRedraw();
  }
  ImGui::PopItemWidth();
}


void SparseVolumeGrid::checkAllQuantitySizesMatch() {
  for (auto& x : quantities) {
    static_cast<SparseVolumeGridQuantity*>(x.second.get())->checkQuantitySizeMatchesParentStructure();
  }
}

void SparseVolumeGrid::draw() {
  if (!enabled.get()) return;

  checkAllQuantitySizesMatch();

  switch (renderMode.get()) {
  case SparseVolumeGridRenderMode::Gridcube: {
    if (dominantQuantity == nullptr) { // if there is no dominant quantity, the structure handles drawing
      // Gridcube mode: draw as little cubes
      ensureRenderProgramPrepared();

      // Set program uniforms
      setSparseVolumeGridUniforms(*program);
      program->setUniform("u_baseColor", color.get());

      // Draw the actual grid
      program->draw();
      render::engine->setBackfaceCull(true);
    }
    break;
  }
  case SparseVolumeGridRenderMode::Wireframe: {
    // Wireframe mode: draw as spheres and cylinders
    // NOTE there is no dominant quantity check here, we draw this no matter what
    ensureWireframeProgramsPrepared();

    setStructureUniforms(*wireframeNodeProgram);
    setStructureUniforms(*wireframeEdgeProgram);

    glm::mat4 P = view::getCameraPerspectiveMatrix();
    glm::mat4 Pinv = glm::inverse(P);

    float halfMinWidth = 0.5f * std::min({gridCellWidth.x, gridCellWidth.y, gridCellWidth.z});
    float nodeRadius = halfMinWidth * wireframeRadius.get() * 0.08f;
    float edgeRadius = nodeRadius;

    wireframeNodeProgram->setUniform("u_invProjMatrix", glm::value_ptr(Pinv));
    wireframeNodeProgram->setUniform("u_viewport", render::engine->getCurrentViewport());
    wireframeNodeProgram->setUniform("u_pointRadius", nodeRadius);
    wireframeNodeProgram->setUniform("u_baseColor", wireframeColor.get());
    render::engine->setMaterialUniforms(*wireframeNodeProgram, material.get());

    wireframeEdgeProgram->setUniform("u_invProjMatrix", glm::value_ptr(Pinv));
    wireframeEdgeProgram->setUniform("u_viewport", render::engine->getCurrentViewport());
    wireframeEdgeProgram->setUniform("u_radius", edgeRadius);
    wireframeEdgeProgram->setUniform("u_baseColor", wireframeColor.get());
    render::engine->setMaterialUniforms(*wireframeEdgeProgram, material.get());

    wireframeNodeProgram->draw();
    wireframeEdgeProgram->draw();
    break;
  }
  }

  // Draw the quantities
  if (renderMode.get() == SparseVolumeGridRenderMode::Gridcube) {
    // quantities on the grid only get drawn in gridcube mode
    for (auto& x : quantities) {
      x.second->draw();
    }
  }
  for (auto& x : floatingQuantities) {
    x.second->draw();
  }
}


void SparseVolumeGrid::drawDelayed() {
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


void SparseVolumeGrid::drawPick() {
  if (!isEnabled()) return;

  checkAllQuantitySizesMatch();

  ensurePickProgramPrepared();

  // Set program uniforms
  setSparseVolumeGridUniforms(*pickProgram, true);
  setPickUniforms(*pickProgram);

  // Draw the actual grid
  render::engine->setBackfaceCull(true);
  pickProgram->draw();
}


void SparseVolumeGrid::drawPickDelayed() {
  if (!isEnabled()) return;
}


void SparseVolumeGrid::ensureRenderProgramPrepared() {
  if (program) return;

  // clang-format off
  program = render::engine->requestShader("GRIDCUBE",
      render::engine->addMaterialRules(material.get(),
        addSparseGridShaderRules({"SHADE_BASECOLOR"})
      )
  );
  // clang-format on

  program->setAttribute("a_cellPosition", cellPositions);
  program->setAttribute("a_cellInd", cellIndices);

  render::engine->setMaterial(*program, material.get());
}

void SparseVolumeGrid::buildWireframeGeometry(std::vector<glm::vec3>& nodePositionsOut,
                                              std::vector<glm::vec3>& edgeTailPositionsOut,
                                              std::vector<glm::vec3>& edgeTipPositionsOut) {
  cellIndices.ensureHostBufferPopulated();
  size_t n = nCells();

  // 8 corner positions per cell, 12 edges per cell (naive, no deduplication)
  nodePositionsOut.clear();
  nodePositionsOut.reserve(n * 8);
  edgeTailPositionsOut.clear();
  edgeTailPositionsOut.reserve(n * 12);
  edgeTipPositionsOut.clear();
  edgeTipPositionsOut.reserve(n * 12);

  // The 12 edges of a cube as pairs of corner indices (corner = dx*4 + dy*2 + dz)
  static const int edgePairs[12][2] = {
      // edges along x axis (dy,dz fixed)
      {0, 4},
      {2, 6},
      {1, 5},
      {3, 7},
      // edges along y axis (dx,dz fixed)
      {0, 2},
      {4, 6},
      {1, 3},
      {5, 7},
      // edges along z axis (dx,dy fixed)
      {0, 1},
      {4, 5},
      {2, 3},
      {6, 7},
  };

  for (size_t i = 0; i < n; i++) {
    glm::vec3 cellOrigin = origin + glm::vec3(cellIndices.getHostValue(i)) * gridCellWidth;

    // Build the 8 corner positions
    glm::vec3 corners[8];
    for (int dx = 0; dx < 2; dx++) {
      for (int dy = 0; dy < 2; dy++) {
        for (int dz = 0; dz < 2; dz++) {
          int c = dx * 4 + dy * 2 + dz;
          corners[c] = cellOrigin + glm::vec3(dx, dy, dz) * gridCellWidth;
        }
      }
    }

    for (int c = 0; c < 8; c++) {
      nodePositionsOut.push_back(corners[c]);
    }

    for (int e = 0; e < 12; e++) {
      edgeTailPositionsOut.push_back(corners[edgePairs[e][0]]);
      edgeTipPositionsOut.push_back(corners[edgePairs[e][1]]);
    }
  }
}


void SparseVolumeGrid::ensureWireframeProgramsPrepared() {
  if (wireframeNodeProgram && wireframeEdgeProgram) return;

  std::vector<glm::vec3> nodePositionsVec, edgeTailPositions, edgeTipPositions;
  buildWireframeGeometry(nodePositionsVec, edgeTailPositions, edgeTipPositions);

  // Node (sphere) program
  {
    std::vector<std::string> rules = addStructureRules({"BUILD_RAY_FOR_FRAGMENT_DYNAMIC", "SHADE_BASECOLOR"});
    rules = swapRule(rules, "GENERATE_VIEW_POS", "GENERATE_VIEW_POS_FROM_PHIT");
    if (wantsCullPosition()) rules.push_back("SPHERE_CULLPOS_FROM_CENTER");
    rules = render::engine->addMaterialRules(material.get(), rules);
    wireframeNodeProgram = render::engine->requestShader("RAYCAST_SPHERE", rules);

    wireframeNodeProgram->setAttribute("a_position", nodePositionsVec);
    wireframeNodeProgram->setDrawCount(nodePositionsVec.size());
    render::engine->setMaterial(*wireframeNodeProgram, material.get());
  }

  // Edge (cylinder) program
  {
    std::vector<std::string> rules = addStructureRules({"BUILD_RAY_FOR_FRAGMENT_DYNAMIC", "SHADE_BASECOLOR"});
    rules = swapRule(rules, "GENERATE_VIEW_POS", "GENERATE_VIEW_POS_FROM_PHIT");
    if (wantsCullPosition()) rules.push_back("CYLINDER_CULLPOS_FROM_MID");
    rules = render::engine->addMaterialRules(material.get(), rules);
    wireframeEdgeProgram = render::engine->requestShader("RAYCAST_CYLINDER", rules);

    wireframeEdgeProgram->setAttribute("a_position_tail", edgeTailPositions);
    wireframeEdgeProgram->setAttribute("a_position_tip", edgeTipPositions);
    wireframeEdgeProgram->setDrawCount(edgeTailPositions.size());
    render::engine->setMaterial(*wireframeEdgeProgram, material.get());
  }
}

void SparseVolumeGrid::ensurePickProgramPrepared() {
  if (!pickProgram) {
    // clang-format off
    pickProgram = render::engine->requestShader(
        "GRIDCUBE",
        addSparseGridShaderRules({"SPHERE_PROPAGATE_PICK"}, true),
        render::ShaderReplacementDefaults::Pick
    );
    // clang-format on

    pickProgram->setAttribute("a_cellPosition", cellPositions);
    pickProgram->setAttribute("a_cellInd", cellIndices);
  }

  // Ensure pick index range covers all cells (allocate for capacity so amortized doubling avoids frequent reallocs)
  if (nCells() > pickRangeSize) {
    pickRangeSize = cellIndices.capacity();
    pickStart = pick::requestPickBufferRange(this, pickRangeSize);
  }
}

void SparseVolumeGrid::setPickUniforms(render::ShaderProgram& p) {
  // Encode pickStart as two uint uniforms for the shader's 64-bit index arithmetic.
  // NOTE: must stay in sync with SPHERE_PROPAGATE_PICK in sphere_shaders.cpp
  // and with pick::indToVec() / pick::bitsForPickPacking in pick.ipp.
  p.setUniform("u_pickStartLow", static_cast<uint32_t>(pickStart & 0xFFFFFFFFull));
  p.setUniform("u_pickStartHigh", static_cast<uint32_t>(pickStart >> 32));
}


void SparseVolumeGrid::updateObjectSpaceBounds() {

  size_t n = nCells();
  if (n == 0) {
    // no cells, degenerate bounds at origin
    objectSpaceBoundingBox = std::make_tuple(origin, origin);
    objectSpaceLengthScale = glm::length(gridCellWidth);
    return;
  }

  cellIndices.ensureHostBufferPopulated();
  glm::ivec3 minIjk = cellIndices.getHostValue(0);
  glm::ivec3 maxIjk = minIjk;
  for (size_t i = 1; i < n; i++) {
    glm::ivec3 ijk = cellIndices.getHostValue(i);
    minIjk = glm::min(minIjk, ijk);
    maxIjk = glm::max(maxIjk, ijk);
  }

  glm::vec3 bboxMin = origin + glm::vec3(minIjk) * gridCellWidth;
  glm::vec3 bboxMax = origin + (glm::vec3(maxIjk) + 1.f) * gridCellWidth;

  objectSpaceBoundingBox = std::make_tuple(bboxMin, bboxMax);
  objectSpaceLengthScale = glm::length(bboxMax - bboxMin);
}


std::string SparseVolumeGrid::typeName() { return structureTypeName; }


void SparseVolumeGrid::refresh() {
  Structure::refresh();

  program.reset();
  pickProgram.reset();
  wireframeNodeProgram.reset();
  wireframeEdgeProgram.reset();
}


SparseVolumeGridPickResult SparseVolumeGrid::interpretPickResult(const PickResult& rawResult) {
  const float nodePickRad = 0.8; // threshold to click node, measured in a [-1,1] cube

  if (rawResult.structure != this) {
    exception("called interpretPickResult(), but the pick result is not from this structure");
  }
  if (rawResult.localIndex >= nCells()) {
    exception("SparseVolumeGrid::interpretPickResult(): pick index " + std::to_string(rawResult.localIndex) +
              " is out of range for sparse volume grid with " + std::to_string(nCells()) + " cells");
  }

  SparseVolumeGridPickResult result;
  result.cellIndex = glm::vec3{0, 0, 0};
  result.cellFlatIndex = INVALID_IND_64;
  result.nodeIndex = glm::vec3{0, 0, 0};

  glm::vec3 localPos = (worldToObjectPosition(rawResult.position) - origin) / gridCellWidth;

  // Find the cell index
  cellIndices.ensureHostBufferPopulated();
  glm::ivec3 cellInd3 = cellIndices.getHostValue(rawResult.localIndex);

  // Fractional position within cell [0,1]
  glm::vec3 fractional = localPos - glm::vec3(cellInd3);

  // Local coordinates in [-1,1] within the scaled cell
  glm::vec3 coordModShift = 2.f * fractional - 1.f;
  float csf = cubeSizeFactor.get();
  glm::vec3 coordLocal = (csf < 1.f) ? (coordModShift / (1.f - csf)) : coordModShift;
  float distFromCorner = glm::length(1.f - glm::abs(coordLocal));

  bool doPickNodes;
  if (nodesHaveBeenUsed) {
    doPickNodes = distFromCorner < nodePickRad;
  } else {
    doPickNodes = false;
  }

  if (doPickNodes) {
    // return a node pick

    ensureHaveCornerNodeIndices();

    // find the nearest corner
    int cornerDx = fractional.x > 0.5f ? 1 : 0;
    int cornerDy = fractional.y > 0.5f ? 1 : 0;
    int cornerDz = fractional.z > 0.5f ? 1 : 0;
    glm::ivec3 nodeInd3(cellInd3.x + cornerDx, cellInd3.y + cornerDy, cellInd3.z + cornerDz);

    result.elementType = SparseVolumeGridElement::NODE;
    result.nodeIndex = nodeInd3;

  } else {
    // return a cell pick

    result.elementType = SparseVolumeGridElement::CELL;
    result.cellIndex = cellInd3;
    result.cellFlatIndex = rawResult.localIndex;
  }

  return result;
}


void SparseVolumeGrid::buildPickUI(const PickResult& rawResult) {

  checkAllQuantitySizesMatch();

  SparseVolumeGridPickResult result = interpretPickResult(rawResult);

  switch (result.elementType) {
  case SparseVolumeGridElement::NODE: {
    buildNodeInfoGUI(result);
    break;
  }
  case SparseVolumeGridElement::CELL: {
    buildCellInfoGUI(result);
    break;
  }
  };
}


void SparseVolumeGrid::buildCellInfoGUI(const SparseVolumeGridPickResult& result) {

  glm::ivec3 cellInd3 = result.cellIndex;
  size_t flatInd = result.cellFlatIndex;

  ImGui::TextUnformatted(("Cell index: (" + std::to_string(cellInd3.x) + "," + std::to_string(cellInd3.y) + "," +
                          std::to_string(cellInd3.z) + ")")
                             .c_str());
  if (flatInd != INVALID_IND_64) {
    ImGui::TextUnformatted(("Cell #" + std::to_string(flatInd)).c_str());
  }

  glm::vec3 cellCenter = origin + (glm::vec3(cellInd3) + 0.5f) * gridCellWidth;
  std::stringstream buffer;
  buffer << cellCenter;
  ImGui::TextUnformatted(("Position: " + buffer.str()).c_str());

  if (flatInd != INVALID_IND_64) {
    ImGui::Spacing();
    ImGui::Spacing();
    ImGui::Spacing();
    ImGui::Indent(20.);

    // Build GUI to show the quantities
    ImGui::Columns(2);
    ImGui::SetColumnWidth(0, ImGui::GetWindowWidth() / 3);
    for (auto& x : quantities) {
      SparseVolumeGridQuantity* q = static_cast<SparseVolumeGridQuantity*>(x.second.get());
      q->buildCellInfoGUI(flatInd);
    }

    ImGui::Indent(-20.);
  }
}


void SparseVolumeGrid::buildNodeInfoGUI(const SparseVolumeGridPickResult& result) {

  glm::ivec3 nodeInd3 = result.nodeIndex;

  ImGui::TextUnformatted(("Node index: (" + std::to_string(nodeInd3.x) + "," + std::to_string(nodeInd3.y) + "," +
                          std::to_string(nodeInd3.z) + ")")
                             .c_str());

  // Find canonical node index
  ensureHaveCornerNodeIndices();
  auto it = std::lower_bound(canonicalNodeIndsData.begin(), canonicalNodeIndsData.end(), nodeInd3, ivec3Less);
  size_t canonicalInd = INVALID_IND_64;
  if (it != canonicalNodeIndsData.end() && *it == nodeInd3) {
    canonicalInd = static_cast<size_t>(it - canonicalNodeIndsData.begin());
    ImGui::TextUnformatted(("Node #" + std::to_string(canonicalInd)).c_str());
  }

  glm::vec3 nodePos = origin + glm::vec3(nodeInd3) * gridCellWidth;
  std::stringstream buffer;
  buffer << nodePos;
  ImGui::TextUnformatted(("Position: " + buffer.str()).c_str());

  if (canonicalInd != INVALID_IND_64) {
    ImGui::Spacing();
    ImGui::Spacing();
    ImGui::Spacing();
    ImGui::Indent(20.);

    // Build GUI to show the quantities
    ImGui::Columns(2);
    ImGui::SetColumnWidth(0, ImGui::GetWindowWidth() / 3);
    for (auto& x : quantities) {
      SparseVolumeGridQuantity* q = static_cast<SparseVolumeGridQuantity*>(x.second.get());
      q->buildNodeInfoGUI(canonicalInd);
    }

    ImGui::Indent(-20.);
  }
}


size_t SparseVolumeGrid::findCellFlatIndex(glm::ivec3 cellInd3) {
  cellIndices.ensureHostBufferPopulated();
  size_t n = nCells();
  for (size_t i = 0; i < n; i++) {
    if (cellIndices.getHostValue(i) == cellInd3) return i;
  }
  return INVALID_IND_64;
}

size_t SparseVolumeGrid::findNodeFlatIndex(glm::ivec3 nodeInd3) {

  if (!haveCornerNodeIndices) {
    error("findFlatNodeIndex requires that node indices have been prepared");
    return INVALID_IND_64;
  }

  // binary search
  auto it = std::lower_bound(canonicalNodeIndsData.begin(), canonicalNodeIndsData.end(), nodeInd3, ivec3Less);
  size_t canonicalInd = INVALID_IND_64;
  if (it != canonicalNodeIndsData.end() && *it == nodeInd3) {
    return static_cast<size_t>(it - canonicalNodeIndsData.begin());
  }

  return INVALID_IND_64;
}

void SparseVolumeGrid::markNodesAsUsed() { nodesHaveBeenUsed = true; }


// === Option getters and setters

SparseVolumeGrid* SparseVolumeGrid::setColor(glm::vec3 val) {
  color = val;
  requestRedraw();
  return this;
}
glm::vec3 SparseVolumeGrid::getColor() { return color.get(); }

SparseVolumeGrid* SparseVolumeGrid::setEdgeWidth(double newVal) {
  double oldEdgeWidth = edgeWidth.get();
  edgeWidth = newVal;
  if ((oldEdgeWidth != 0) != (newVal != 0)) {
    // if it changed to/from zero, we disabled/enabled edgges, and need a new program
    refresh();
  }
  requestRedraw();
  return this;
}
double SparseVolumeGrid::getEdgeWidth() { return edgeWidth.get(); }

SparseVolumeGrid* SparseVolumeGrid::setEdgeColor(glm::vec3 val) {
  edgeColor = val;
  requestRedraw();
  return this;
}
glm::vec3 SparseVolumeGrid::getEdgeColor() { return edgeColor.get(); }

SparseVolumeGrid* SparseVolumeGrid::setMaterial(std::string m) {
  material = m;
  refresh();
  requestRedraw();
  return this;
}
std::string SparseVolumeGrid::getMaterial() { return material.get(); }

SparseVolumeGrid* SparseVolumeGrid::setCubeSizeFactor(double newVal) {
  cubeSizeFactor = newVal;
  requestRedraw();
  return this;
}
double SparseVolumeGrid::getCubeSizeFactor() { return cubeSizeFactor.get(); }

SparseVolumeGrid* SparseVolumeGrid::setRenderMode(SparseVolumeGridRenderMode mode) {
  renderMode = mode;
  refresh();
  requestRedraw();
  return this;
}
SparseVolumeGridRenderMode SparseVolumeGrid::getRenderMode() { return renderMode.get(); }

SparseVolumeGrid* SparseVolumeGrid::setWireframeRadius(double newVal) {
  wireframeRadius = newVal;
  requestRedraw();
  return this;
}
double SparseVolumeGrid::getWireframeRadius() { return wireframeRadius.get(); }

SparseVolumeGrid* SparseVolumeGrid::setWireframeColor(glm::vec3 val) {
  wireframeColor = val;
  requestRedraw();
  return this;
}
glm::vec3 SparseVolumeGrid::getWireframeColor() { return wireframeColor.get(); }


void SparseVolumeGrid::setCellGeometryAttributes(render::ShaderProgram& p) {
  p.setAttribute("a_cellPosition", cellPositions);
  p.setAttribute("a_cellInd", cellIndices);
}

std::vector<std::string> SparseVolumeGrid::addSparseGridShaderRules(std::vector<std::string> initRules, bool pickOnly) {
  if (!pickOnly) {
    if (getEdgeWidth() > 0) {
      initRules.push_back("GRIDCUBE_WIREFRAME");
      initRules.push_back("MESH_WIREFRAME");
    }
  }

  if (wantsCullPosition()) {
    initRules.push_back("GRIDCUBE_CULLPOS_FROM_CENTER");
  }

  return addStructureRules(initRules);
}

void SparseVolumeGrid::setSparseVolumeGridUniforms(render::ShaderProgram& p, bool pickOnly) {
  setStructureUniforms(p);
  p.setUniform("u_gridSpacing", gridCellWidth);
  p.setUniform("u_cubeSizeFactor", 1.f - cubeSizeFactor.get());
  if (!pickOnly) {
    if (getEdgeWidth() > 0) {
      float edgeMult = 2.0f; // need to be a bit thicker to look nice for these
      p.setUniform("u_edgeWidth", edgeMult * getEdgeWidth() * render::engine->getCurrentPixelScaling());
      p.setUniform("u_edgeColor", getEdgeColor());
    }

    render::engine->setMaterialUniforms(p, material.get());
  }

  p.setDrawCount(nCells());
}

// === Register functions (non-template overload)

SparseVolumeGrid* registerSparseVolumeGrid(std::string name, glm::vec3 origin, glm::vec3 gridCellWidth,
                                           const std::vector<glm::ivec3>& occupiedCells) {
  checkInitialized();

  SparseVolumeGrid* s = new SparseVolumeGrid(name, origin, gridCellWidth, occupiedCells);

  bool success = registerStructure(s);
  if (!success) {
    safeDelete(s);
  }

  return s;
}

// === Quantity base class

SparseVolumeGridQuantity::SparseVolumeGridQuantity(std::string name_, SparseVolumeGrid& grid_, bool dominates_)
    : Quantity(name_, grid_, dominates_), parent(grid_) {}

// Default implementations
void SparseVolumeGridQuantity::buildCellInfoGUI(size_t cellInd) {}
void SparseVolumeGridQuantity::buildNodeInfoGUI(size_t nodeInd) {}

// === Quantity adders

SparseVolumeGridCellScalarQuantity*
SparseVolumeGrid::addCellScalarQuantityImpl(std::string name, const std::vector<float>& data, DataType type) {
  checkForQuantityWithNameAndDeleteOrError(name);
  SparseVolumeGridCellScalarQuantity* q = new SparseVolumeGridCellScalarQuantity(name, *this, data, type);
  addQuantity(q);
  return q;
}

SparseVolumeGridNodeScalarQuantity*
SparseVolumeGrid::addNodeScalarQuantityImpl(std::string name, const std::vector<glm::ivec3>& nodeIndices,
                                            const std::vector<float>& nodeValues, DataType type) {
  checkForQuantityWithNameAndDeleteOrError(name);
  SparseVolumeGridNodeScalarQuantity* q =
      new SparseVolumeGridNodeScalarQuantity(name, *this, nodeIndices, nodeValues, type);
  addQuantity(q);
  markNodesAsUsed();
  return q;
}

SparseVolumeGridCellColorQuantity* SparseVolumeGrid::addCellColorQuantityImpl(std::string name,
                                                                              const std::vector<glm::vec3>& colors) {
  checkForQuantityWithNameAndDeleteOrError(name);
  SparseVolumeGridCellColorQuantity* q = new SparseVolumeGridCellColorQuantity(name, *this, colors);
  addQuantity(q);
  return q;
}

SparseVolumeGridNodeColorQuantity*
SparseVolumeGrid::addNodeColorQuantityImpl(std::string name, const std::vector<glm::ivec3>& nodeIndices,
                                           const std::vector<glm::vec3>& nodeColors) {
  checkForQuantityWithNameAndDeleteOrError(name);
  SparseVolumeGridNodeColorQuantity* q = new SparseVolumeGridNodeColorQuantity(name, *this, nodeIndices, nodeColors);
  addQuantity(q);
  markNodesAsUsed();
  return q;
}


} // namespace polyscope
