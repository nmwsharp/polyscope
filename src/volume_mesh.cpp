// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run

#include "polyscope/volume_mesh.h"

#include "polyscope/color_management.h"
#include "polyscope/combining_hash_functions.h"
#include "polyscope/integer_label_quantity.h"
#include "polyscope/pick.h"
#include "polyscope/polyscope.h"
#include "polyscope/render/engine.h"
#include "polyscope/utilities.h"
#include "polyscope/volume_mesh_quantity.h"

#include "imgui.h"

#include <algorithm>
#include <numeric>
#include <unordered_map>
#include <utility>

namespace polyscope {

// Initialize statics
const std::string VolumeMesh::structureTypeName = "Volume Mesh";

// clang-format off
const std::vector<std::vector<std::array<size_t, 3>>> VolumeMesh::stencilTet = 
 {
   {{0,2,1}}, 
   {{0,1,3}}, 
   {{0,3,2}}, 
   {{1,2,3}},
 };
const std::vector<std::vector<size_t>> VolumeMesh::facesTet =
{
  {0,2,1},
  {0,1,3},
  {0,3,2},
  {1,2,3}
};


const std::vector<std::vector<std::array<size_t, 3>>> VolumeMesh::stencilHex = 
  // numbered like in this diagram, except with 6/7 swapped
  // https://vtk.org/wp-content/uploads/2015/04/file-formats.pdf
 {
   {{2,1,0}, {2,0,3}}, 
   {{4,0,1}, {4,1,5}}, 
   {{5,1,2}, {5,2,6}}, 
   {{7,3,0}, {7,0,4}}, 
   {{6,2,3}, {6,3,7}}, 
   {{7,4,5}, {7,5,6}}, 
 };

 const std::vector<std::vector<size_t>> VolumeMesh::facesHex =
 {
  {2,1,0,3},
  {4,0,1,5},
  {5,1,2,6},
  {7,3,0,4},
  {6,2,3,7},
  {7,4,5,6}
 };

 const std::vector<std::vector<std::array<size_t, 3>>> VolumeMesh::stencilPrism =
 {
   {{0,2,1}},
   {{0,5,2}, {0,3,5}},
   {{2,5,4}, {2,4,1}},
   {{3,0,4}, {0,1,4}},
   {{3,4,5}},
 };

 const std::vector<std::vector<size_t>> VolumeMesh::facesPrism =
 {
  {0,2,1},
  {0,3,5,2},
  {2,5,4,1},
  {0,1,4,3},
  {3,4,5}
 };

 const std::vector<std::vector<std::array<size_t, 3>>> VolumeMesh::stencilPyramid = 
 {
   {{0,3,2}, {0,2,1}}, 
   {{0,1,4}}, 
   {{1,2,4}}, 
   {{2,3,4}}, 
   {{3,0,4}}, 
 };

 const std::vector<std::vector<size_t>> VolumeMesh::facesPyramid =
 {
  {0,3,2,1},
  {0,1,4},
  {1,2,4},
  {2,3,4},
  {3,0,4}
 };
// clang-format on

namespace {
// Computes, for each face/tri/edge in a stencil, whether that triangle edge lies on the polygon boundary.
std::vector<std::vector<std::array<bool, 3>>>
buildRealEdgeStencil(const std::vector<std::vector<std::array<size_t, 3>>>& stencil,
                     const std::vector<std::vector<size_t>>& faces) {
  std::vector<std::vector<std::array<bool, 3>>> result;
  result.reserve(stencil.size());
  for (size_t f = 0; f < stencil.size(); f++) {
    const auto& poly = faces[f];
    std::set<std::pair<size_t, size_t>> realEdges;
    for (size_t p = 0; p < poly.size(); p++) {
      size_t a = poly[p], b = poly[(p + 1) % poly.size()];
      if (a > b) std::swap(a, b);
      realEdges.insert({a, b});
    }
    std::vector<std::array<bool, 3>> faceResult;
    faceResult.reserve(stencil[f].size());
    for (const auto& tri : stencil[f]) {
      std::array<bool, 3> edgeReal;
      for (size_t k = 0; k < 3; k++) {
        size_t a = tri[k], b = tri[(k + 1) % 3];
        if (a > b) std::swap(a, b);
        edgeReal[k] = realEdges.count({a, b}) > 0;
      }
      faceResult.push_back(edgeReal);
    }
    result.push_back(std::move(faceResult));
  }
  return result;
}
} // namespace

std::vector<std::vector<std::array<bool, 3>>> VolumeMesh::realEdgeStencilTet;
std::vector<std::vector<std::array<bool, 3>>> VolumeMesh::realEdgeStencilHex;
std::vector<std::vector<std::array<bool, 3>>> VolumeMesh::realEdgeStencilPrism;
std::vector<std::vector<std::array<bool, 3>>> VolumeMesh::realEdgeStencilPyramid;
bool VolumeMesh::constantDataInitialized = false;

void VolumeMesh::initializeConstantData() {
  realEdgeStencilTet = buildRealEdgeStencil(stencilTet, facesTet);
  realEdgeStencilHex = buildRealEdgeStencil(stencilHex, facesHex);
  realEdgeStencilPrism = buildRealEdgeStencil(stencilPrism, facesPrism);
  realEdgeStencilPyramid = buildRealEdgeStencil(stencilPyramid, facesPyramid);
  constantDataInitialized = true;
}

// some internal helpers for connectivity management
namespace {

using Tet = std::array<uint32_t, 4>;
using Prism = std::array<uint32_t, 6>;
using Pyramid = std::array<uint32_t, 5>;
using Cell = std::array<uint32_t, 8>;
using Tets = std::vector<Tet>;

Tets decomposePrism(const Cell& cell) {
  // A helper to decompose a prism cell into tets.
  //
  // The challenge is to make sure we tet-decompse adjacent cells in a consistent way, so there are not little gaps
  // between mismatched tetrahedralizations for non-planar cell faces.
  //
  // WARNING: I'm not sure if we handle all mixed-element cases correctly

  auto rotatePrism = [](const Prism& p, int rot) -> Prism {
    static constexpr int bottomRot[3][3] = {{0, 1, 2}, {1, 2, 0}, {2, 0, 1}};
    static constexpr int topRot[3][3] = {{3, 4, 5}, {4, 5, 3}, {5, 3, 4}};
    Prism r;
    for (int i = 0; i < 3; ++i) r[i] = p[bottomRot[rot][i]];
    for (int i = 0; i < 3; ++i) r[i + 3] = p[topRot[rot][i]];
    return r;
  };

  Prism p = {cell[0], cell[1], cell[2], cell[3], cell[4], cell[5]};
  int minIdx = std::min_element(p.begin(), p.end()) - p.begin();
  int rot = 0;
  // If smallest vertex is in bottom triangle
  if (minIdx < 3) {
    // rotate bottom triangle so min vertex is V0
    int bPos = (minIdx == 0 ? 0 : (minIdx == 1 ? 2 : 1)); // mapping from input idx to rot
    rot = bPos;
  } else {
    // smallest vertex in top triangle, reflect wedge
    int topPos = minIdx - 3;
    rot = (topPos == 0 ? 0 : (topPos == 1 ? 2 : 1));
    // swap top/bottom
    std::swap(p[0], p[3]);
    std::swap(p[1], p[4]);
    std::swap(p[2], p[5]);
  }
  // Rotate prism to have V0 in bottom left corner
  p = rotatePrism(p, rot);
  // Now, decide how to split the quad opposite V0
  if (std::min(p[2], p[4]) < std::min(p[1], p[5])) {
    // Split along diagonal 2-4
    return {{p[0], p[5], p[4], p[3]}, {p[0], p[4], p[5], p[2]}, {p[0], p[4], p[2], p[1]}};
  } else {
    // Split along diagonal 1-5
    return {{p[0], p[5], p[4], p[3]}, {p[0], p[1], p[5], p[2]}, {p[0], p[5], p[1], p[4]}};
  }
}
Tets decomposePyramid(const Cell& cell) {
  // A helper to decompose a pyramid cell into tets.
  //
  // The challenge is to make sure we tet-decompse adjacent cells in a consistent way, so there are not little gaps
  // between mismatched tetrahedralizations for non-planar cell faces.
  //
  // WARNING: I'm not sure if we handle all mixed-element cases correctly

  Pyramid p = {cell[0], cell[1], cell[2], cell[3], cell[4]};
  if (std::min(p[0], p[2]) < std::min(p[1], p[3])) {
    // Split along diagonal 0-2
    return {{p[0], p[2], p[4], p[1]}, {p[0], p[4], p[2], p[3]}};
  } else {
    // Split along diagonal 1-3
    return {{p[1], p[3], p[4], p[2]}, {p[1], p[4], p[3], p[0]}};
  }
}
Tets decomposeHex(const Cell& cell) {
  // A helper to decompose a hex cell into tets.
  //
  // The challenge is to make sure we tet-decompse adjacent cells in a consistent way, so there are not little gaps
  // between mismatched tetrahedralizations for non-planar cell faces. This implements a strategy that gets it right, at
  // least for pure hex meshes.
  //
  // WARNING: I'm not sure if we handle all mixed-element cases correctly
  //
  // This approach is adapted from
  // https://www.researchgate.net/profile/Julien-Dompierre/publication/221561839_How_to_Subdivide_Pyramids_Prisms_and_Hexahedra_into_Tetrahedra/links/0912f509c0b7294059000000/How-to-Subdivide-Pyramids-Prisms-and-Hexahedra-into-Tetrahedra.pdf?origin=publication_detail
  // It's a bit hard to look at but it works.
  // The resulting tet counts are either 5 or 6 per hex. Like the rest of this class, this function only really works
  // for convex cells, there is no attempt to handle the nonconvex case.

  // clang-format off

  // Indirection to place vertex 0 always in the bottom left corner
  const std::array<std::array<size_t, 8>, 8> rotationMap = {{{0, 1, 2, 3, 4, 5, 7, 6},
                                                             {1, 0, 4, 5, 2, 3, 6, 7},
                                                             {2, 1, 5, 6, 3, 0, 7, 4},
                                                             {3, 0, 1, 2, 7, 4, 6, 5},
                                                             {4, 0, 3, 7, 5, 1, 6, 2},
                                                             {5, 1, 0, 4, 7, 2, 6, 3},
                                                             {7, 3, 2, 6, 4, 0, 5, 1},
                                                             {6, 2, 1, 5, 7, 3, 4, 0}}};


  // Map indirected cube to tets 
  const std::array<std::array<std::array<size_t, 4>, 6>, 4> diagonalMap = 
  {{
    {{
      {0, 1, 2, 5},
      {0, 2, 6, 5},
      {0, 2, 3, 6},
      {0, 5, 6, 4},
      {2, 6, 5, 7},
      {0, 0, 0, 0}
    }},
    {{
      {0, 5, 6, 4},
      {0, 1, 6, 5},
      {1, 7, 6, 5},
      {0, 6, 2, 3},
      {0, 6, 1, 2},
      {1, 6, 7, 2}
    }},
    {{
      {0, 4, 5, 7},
      {0, 3, 6, 7},
      {0, 6, 4, 7},
      {0, 1, 2, 5},
      {0, 3, 7, 2},
      {0, 7, 5, 2}
    }},
    {{
      {0, 2, 3, 7},
      {0, 3, 6, 7},
      {0, 6, 4, 7},
      {0, 5, 7, 4},
      {1, 5, 7, 0},
      {1, 7, 2, 0}
    }}
  }};
  // clang-format on


  std::array<size_t, 8> sortedNumbering;
  std::iota(sortedNumbering.begin(), sortedNumbering.end(), 0);
  std::sort(sortedNumbering.begin(), sortedNumbering.end(),
            [&cell](size_t a, size_t b) -> bool { return cell[a] < cell[b]; });
  std::array<size_t, 8> rotatedNumbering;
  std::copy(rotationMap[sortedNumbering[0]].begin(), rotationMap[sortedNumbering[0]].end(), rotatedNumbering.begin());
  size_t n = 0;
  size_t diagCount = 0;
  auto checkDiagonal = [&cell, &rotatedNumbering](size_t a1, size_t a2, size_t b1, size_t b2) {
    return (cell[rotatedNumbering[a1]] < cell[rotatedNumbering[b1]] &&
            cell[rotatedNumbering[a1]] < cell[rotatedNumbering[b2]]) ||
           (cell[rotatedNumbering[a2]] < cell[rotatedNumbering[b1]] &&
            cell[rotatedNumbering[a2]] < cell[rotatedNumbering[b2]]);
  };
  if (checkDiagonal(1, 7, 2, 5)) {
    n += 4;
    diagCount++;
  }
  if (checkDiagonal(3, 7, 2, 6)) {
    n += 2;
    diagCount++;
  }
  if (checkDiagonal(4, 7, 5, 6)) {
    n += 1;
    diagCount++;
  }
  if (n == 1 || n == 6) {
    size_t temp = rotatedNumbering[1];
    rotatedNumbering[1] = rotatedNumbering[4];
    rotatedNumbering[4] = rotatedNumbering[3];
    rotatedNumbering[3] = temp;
    temp = rotatedNumbering[5];
    rotatedNumbering[5] = rotatedNumbering[6];
    rotatedNumbering[6] = rotatedNumbering[2];
    rotatedNumbering[2] = temp;
  } else if (n == 2 || n == 5) {
    size_t temp = rotatedNumbering[1];
    rotatedNumbering[1] = rotatedNumbering[3];
    rotatedNumbering[3] = rotatedNumbering[4];
    rotatedNumbering[4] = temp;
    temp = rotatedNumbering[5];
    rotatedNumbering[5] = rotatedNumbering[2];
    rotatedNumbering[2] = rotatedNumbering[6];
    rotatedNumbering[6] = temp;
  }
  size_t tetCount = (diagCount == 0 ? 5 : 6);
  std::array<std::array<size_t, 4>, 6> tetMap = diagonalMap[diagCount];
  Tets result(tetCount);
  for (size_t k = 0; k < tetCount; k++) {
    for (size_t i = 0; i < 4; i++) {
      result[k][i] = cell[rotatedNumbering[tetMap[k][i]]];
    }
  }
  return result;
}
} // namespace

VolumeMesh::VolumeMesh(std::string name, const std::vector<glm::vec3>& vertexPositions_,
                       const std::vector<std::array<uint32_t, 8>>& cellIndices_)
    : Structure(name, typeName()),
      // clang-format off

// == managed quantities

// positions
vertexPositions(        this, uniquePrefix() + "vertexPositions",     std::vector<glm::vec3>(vertexPositions_)),

// connectivity / indices
faceIndsStart(          this, uniquePrefix() + "faceIndsStart"),
faceIndsEntries(        this, uniquePrefix() + "faceIndsEntries"),
cellIndsStart(          this, uniquePrefix() + "cellIndsStart"),
cellIndsEntries(        this, uniquePrefix() + "cellIndsEntries"),
triangleVertexInds(     this, uniquePrefix() + "triangleVertexInds"),
triangleFaceInds(       this, uniquePrefix() + "triangleFaceInds"),
triangleCellInds(       this, uniquePrefix() + "triangleCellInds"),

// internal triangle data for rendering
edgeIsReal(             this, uniquePrefix() + "edgeIsReal"),
faceType(               this, uniquePrefix() + "faceType"),

// other internally-computed geometry
faceNormals(            this, uniquePrefix() + "faceNormals",         std::bind(&VolumeMesh::computeFaceNormals, this), {&vertexPositions, &faceIndsStart, &faceIndsEntries}),
cellCenters(            this, uniquePrefix() + "cellCenters",         std::bind(&VolumeMesh::computeCellCenters, this), {&vertexPositions, &cellIndsStart, &cellIndsEntries}),

// transient gathered buffers for rendering
triangleVertexPositions(this, uniquePrefix() + "triangleVertexPositions", render::gatherFrom(vertexPositions, triangleVertexInds)),
triangleFaceNormals(    this, uniquePrefix() + "triangleFaceNormals",     render::gatherFrom(faceNormals,     triangleFaceInds)),
triangleCellCenters(    this, uniquePrefix() + "triangleCellCenters",     render::gatherFrom(cellCenters,     triangleCellInds)),
triangleFaceTypes(      this, uniquePrefix() + "triangleFaceTypes",       render::gatherFrom(faceType,        triangleFaceInds)),


// == core input data
cells(cellIndices_),

// == persistent options
color(uniquePrefix() + "color", getNextUniqueColor()),
interiorColor(uniquePrefix() + "interiorColor", color.get()),
edgeColor(uniquePrefix() + "edgeColor", glm::vec3{0., 0., 0.}), 
material(uniquePrefix() + "material", "clay"),
edgeWidth(uniquePrefix() + "edgeWidth", 0.), 

// == misc values
activeLevelSetQuantity(nullptr) 

{
  // clang-format on

  if (!constantDataInitialized) {
    initializeConstantData();
  }

  vertexPositions.checkInvalidValues();

  cullWholeElements.setPassive(true);

  // set the interior color to be a desaturated version of the normal one
  glm::vec3 desatColorHSV = RGBtoHSV(color.get());
  desatColorHSV.y *= 0.3;
  interiorColor.setPassive(HSVtoRGB(desatColorHSV));

  computeCounts();
  computeConnectivityData();
  updateObjectSpaceBounds();

  // Refresh legacy CPU-filled level-set / volume-slice shaders when vertexPositions changes (host or GPU).
  vertexPositions.addDataChangedCallback([this](bool) {
    if (activeLevelSetQuantity != nullptr) activeLevelSetQuantity->levelSetProgram.reset();
    if (!volumeSlicePlaneListeners.empty()) {
      refreshVolumeMeshListeners();
      for (auto& q : quantities) {
        static_cast<VolumeMeshQuantity*>(q.second.get())->resetSliceProgram();
      }
    }
  });
}

void VolumeMesh::computeCounts() {

  // == Populate counts
  nFacesCount = 0;
  nFacesTriangulationCount = 0;

  // == Populate interior/exterior faces
  for (size_t iC = 0; iC < nCells(); iC++) {
    const std::array<uint32_t, 8>& cell = cells[iC];
    VolumeCellType cellT = cellType(iC);
    // Iterate over faces
    for (const std::vector<std::array<size_t, 3>>& face : cellStencil(cellT)) {
      nFacesCount++;
      nFacesTriangulationCount += face.size();
    }
  }

  // == Step 1: count occurences of each face
  std::unordered_map<std::array<uint32_t, 4>, int, polyscope::hash_combine::hash<std::array<uint32_t, 4>>> faceCounts;

  std::set<size_t> faceInds; // Scratch map

  // Build a sorted list of the indices of this face

  // Helper to build a sorted-index array for a face
  auto generateSortedFace = [&](const std::array<uint32_t, 8>& cell, const std::vector<std::array<size_t, 3>>& face) {
    faceInds.clear();
    for (const std::array<size_t, 3>& tri : face) {
      for (int j = 0; j < 3; j++) {
        faceInds.insert(cell[tri[j]]);
      }
    }
    std::array<uint32_t, 4> sortedFace{7777, 7777, 7777, 7777};
    int j = 0;
    for (size_t ind : faceInds) {
      sortedFace[j] = ind;
      j++;
    }
    return sortedFace;
  };

  // Iterate over cells
  for (size_t iC = 0; iC < nCells(); iC++) {
    const std::array<uint32_t, 8>& cell = cells[iC];
    VolumeCellType cellT = cellType(iC);

    // Iterate over faces
    for (const std::vector<std::array<size_t, 3>>& face : cellStencil(cellT)) {
      std::array<uint32_t, 4> sortedFace = generateSortedFace(cell, face);
      // Add to the count
      if (faceCounts.find(sortedFace) == faceCounts.end()) {
        faceCounts[sortedFace] = 0;
      }
      faceCounts[sortedFace]++;
    }
  }

  // Iterate a second time; all faces which were seen more than once are inteior
  faceIsInterior.clear();
  for (size_t iC = 0; iC < nCells(); iC++) {
    const std::array<uint32_t, 8>& cell = cells[iC];
    VolumeCellType cellT = cellType(iC);

    // Iterate over faces
    for (const std::vector<std::array<size_t, 3>>& face : cellStencil(cellT)) {
      std::array<uint32_t, 4> sortedFace = generateSortedFace(cell, face);
      faceIsInterior.push_back(faceCounts[sortedFace] > 1);
    }
  }
}


void VolumeMesh::computeTets() {
  tets.clear();
  auto addTets = [&](const Tets& newTets) {
    for (const auto& tet : newTets) tets.push_back(tet);
  };
  for (size_t iC = 0; iC < nCells(); iC++) {
    switch (cellType(iC)) {
    case VolumeCellType::HEX:
      addTets(decomposeHex(cells[iC]));
      break;
    case VolumeCellType::TET:
      tets.push_back({cells[iC][0], cells[iC][1], cells[iC][2], cells[iC][3]});
      break;
    case VolumeCellType::PRISM:
      addTets(decomposePrism(cells[iC]));
      break;
    case VolumeCellType::PYRAMID:
      addTets(decomposePyramid(cells[iC]));
      break;
    }
  }
}

void VolumeMesh::ensureHaveTets() {
  if (tets.empty()) {
    computeTets();
  }
}

size_t VolumeMesh::nTets() {
  ensureHaveTets();
  return tets.size();
}

void VolumeMesh::addSlicePlaneListener(polyscope::SlicePlane* sp) { volumeSlicePlaneListeners.push_back(sp); }

void VolumeMesh::removeSlicePlaneListener(polyscope::SlicePlane* sp) {
  for (size_t i = 0; i < volumeSlicePlaneListeners.size(); i++) {
    if (volumeSlicePlaneListeners[i] == sp) {
      volumeSlicePlaneListeners.erase(volumeSlicePlaneListeners.begin() + i);
      break;
    }
  }
}

void VolumeMesh::fillSliceGeometryBuffers(render::ShaderProgram& program) {

  // TODO update this to use new standalone buffers

  ensureHaveTets();
  vertexPositions.ensureHostBufferPopulated();

  // TODO port this to managed buffers

  std::vector<glm::vec3> point1;
  std::vector<glm::vec3> point2;
  std::vector<glm::vec3> point3;
  std::vector<glm::vec3> point4;
  size_t tetCount = tets.size();
  point1.resize(tetCount);
  point2.resize(tetCount);
  point3.resize(tetCount);
  point4.resize(tetCount);
  vertexPositions.ensureHostBufferPopulated();
  for (size_t tetIdx = 0; tetIdx < tets.size(); tetIdx++) {
    point1[tetIdx] = vertexPositions.getHostValue(tets[tetIdx][0]);
    point2[tetIdx] = vertexPositions.getHostValue(tets[tetIdx][1]);
    point3[tetIdx] = vertexPositions.getHostValue(tets[tetIdx][2]);
    point4[tetIdx] = vertexPositions.getHostValue(tets[tetIdx][3]);
  }

  program.setAttribute("a_point_1", point1);
  program.setAttribute("a_point_2", point2);
  program.setAttribute("a_point_3", point3);
  program.setAttribute("a_point_4", point4);
  program.setAttribute("a_slice_1", point1);
  program.setAttribute("a_slice_2", point2);
  program.setAttribute("a_slice_3", point3);
  program.setAttribute("a_slice_4", point4);

  program.setDrawCount(tetCount);
}


VolumeMeshVertexScalarQuantity* VolumeMesh::getLevelSetQuantity() { return activeLevelSetQuantity; }

void VolumeMesh::setLevelSetQuantity(VolumeMeshVertexScalarQuantity* quantity) {
  if (activeLevelSetQuantity != nullptr && activeLevelSetQuantity != quantity) {
    activeLevelSetQuantity->isDrawingLevelSet = false;
  }
  activeLevelSetQuantity = quantity;
}


void VolumeMesh::draw() {
  if (!isEnabled()) {
    return;
  }

  render::engine->setBackfaceCull();

  // If no quantity is drawing the volume, we should draw it
  if (dominantQuantity == nullptr) {

    if (program == nullptr) {
      prepare();

      // do this now to reduce lag when picking later, etc
      preparePick();
    }

    // Set uniforms
    setStructureUniforms(*program);
    setVolumeMeshUniforms(*program);
    glm::mat4 viewMat = getModelView();
    glm::mat4 projMat = view::getCameraPerspectiveMatrix();
    program->setUniform("u_baseColor1", getColor());
    program->setUniform("u_baseColor2", getInteriorColor());
    render::engine->setMaterialUniforms(*program, getMaterial());

    program->draw();
  }

  if (activeLevelSetQuantity != nullptr && activeLevelSetQuantity->isEnabled()) {
    // Draw the quantities
    activeLevelSetQuantity->draw();

    return;
  }

  // Draw the quantities
  for (auto& x : quantities) {
    x.second->draw();
  }
  for (auto& x : floatingQuantities) {
    x.second->draw();
  }
}

void VolumeMesh::drawDelayed() {
  if (!isEnabled()) {
    return;
  }

  // Draw the quantities
  for (auto& x : quantities) {
    x.second->drawDelayed();
  }
  for (auto& x : floatingQuantities) {
    x.second->drawDelayed();
  }
}

void VolumeMesh::drawPick() {
  if (!isEnabled()) {
    return;
  }

  if (pickProgram == nullptr) {
    preparePick();
  }

  // Set uniforms
  setVolumeMeshUniforms(*pickProgram);
  setStructureUniforms(*pickProgram);
  pickProgram->setUniform("u_vertPickRadius", 0.2);

  pickProgram->draw();

  for (auto& x : quantities) {
    x.second->drawPick();
  }
  for (auto& x : floatingQuantities) {
    x.second->drawPick();
  }
}

void VolumeMesh::drawPickDelayed() {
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

void VolumeMesh::prepare() {
  // clang-format off
  program = render::engine->requestShader("MESH", 
      render::engine->addMaterialRules(getMaterial(),
        addVolumeMeshRules(
          {"MESH_PROPAGATE_TYPE_AND_BASECOLOR2_SHADE"}
        )
      )
    );
  // clang-format on
  // Populate draw buffers
  fillGeometryBuffers(*program);
  render::engine->setMaterial(*program, getMaterial());
}

void VolumeMesh::preparePick() {

  // Create a new program
  pickProgram = render::engine->requestShader("MESH", addVolumeMeshRules({"MESH_PROPAGATE_PICK_SIMPLE"}),
                                              render::ShaderReplacementDefaults::Pick);

  fillGeometryBuffers(*pickProgram);

  // == Sort out element counts and index ranges

  // TODO for now only picking cells and vertices

  // Get element indices
  size_t totalPickElements = nVertices() + nCells();

  // In "local" indices, indexing elements only within this mesh, used for reading later
  cellPickIndStart = nVertices();

  // In "global" indices, indexing all elements in the scene, used to fill buffers for drawing here
  size_t pickStart = pick::requestPickBufferRange(this, totalPickElements);
  size_t cellGlobalPickIndStart = pickStart + nVertices();

  // == Fill buffers

  std::vector<std::array<glm::vec3, 3>> vertexColors, edgeColors, halfedgeColors, cornerColors;
  std::vector<glm::vec3> faceColor;

  // Reserve space
  vertexColors.resize(3 * nFacesTriangulation());
  edgeColors.resize(3 * nFacesTriangulation());
  halfedgeColors.resize(3 * nFacesTriangulation());
  cornerColors.resize(3 * nFacesTriangulation());
  faceColor.resize(3 * nFacesTriangulation());

  size_t iFront = 0;
  size_t iBack = nFacesTriangulation() - 1;
  size_t iF = 0;
  for (size_t iC = 0; iC < nCells(); iC++) {
    const std::array<uint32_t, 8>& cell = cells[iC];
    VolumeCellType cellT = cellType(iC);

    glm::vec3 cellColor = pick::indToVec(cellGlobalPickIndStart + iC);
    std::array<glm::vec3, 3> cellColorArr{cellColor, cellColor, cellColor};

    for (const std::vector<std::array<size_t, 3>>& face : cellStencil(cellT)) {

      // Emit the actual face in the triangulation
      for (size_t j = 0; j < face.size(); j++) {
        const std::array<size_t, 3>& tri = face[j];

        std::array<glm::vec3, 3> vColor;
        for (int k = 0; k < 3; k++) {
          vColor[k] = pick::indToVec(static_cast<size_t>(cell[tri[k]]) + pickStart);
        }

        // Push exterior faces to the front of the draw buffer, and interior faces to the back.
        // (see note above)
        size_t iData;
        if (faceIsInterior[iF]) {
          iData = iBack;
          iBack--;
        } else {
          iData = iFront;
          iFront++;
        }

        for (int k = 0; k < 3; k++) faceColor[3 * iData + k] = cellColor;
        for (int k = 0; k < 3; k++) vertexColors[3 * iData + k] = vColor;
      }

      iF++;
    }
  }

  // === Store data in buffers
  pickProgram->setAttribute("a_vertexColors", vertexColors);
  pickProgram->setAttribute("a_faceColor", faceColor);
}

std::vector<std::string> VolumeMesh::addVolumeMeshRules(std::vector<std::string> initRules, bool withSurfaceShade,
                                                        bool isSlice) {

  initRules = addStructureRules(initRules);
  if (!isSlice) {
    initRules = swapRule(initRules, "GENERATE_VIEW_POS", "MESH_PROPAGATE_VIEW_POS");
  }

  if (withSurfaceShade) {
    if (getEdgeWidth() > 0) {
      if (isSlice) {
        initRules.push_back("SLICE_TETS_MESH_WIREFRAME");
        initRules.push_back("MESH_WIREFRAME");
      } else {
        initRules.push_back("MESH_WIREFRAME_FROM_BARY");
        initRules.push_back("MESH_WIREFRAME");
      }
    }
  }

  initRules.push_back("MESH_BACKFACE_NORMAL_FLIP");

  if (wantsCullPosition() && !isSlice) {
    initRules.push_back("MESH_PROPAGATE_CULLPOS");
  }

  return initRules;
}

void VolumeMesh::setVolumeMeshUniforms(render::ShaderProgram& p) {
  if (getEdgeWidth() > 0) {
    p.setUniform("u_edgeWidth", getEdgeWidth() * render::engine->getCurrentPixelScaling());
    p.setUniform("u_edgeColor", getEdgeColor());
  }
}

void VolumeMesh::fillGeometryBuffers(render::ShaderProgram& p) {

  p.setAttribute("a_vertexPositions", triangleVertexPositions);

  p.setAttribute("a_vertexNormals", triangleFaceNormals);

  bool wantsAttrCullPosition = wantsCullPosition();
  bool wantsFaceType = p.hasAttribute("a_faceColorType");

  if (p.hasTexture("t_edgeIsReal")) {
    p.setTextureFromAttributeBuffer("t_edgeIsReal", edgeIsReal);
  }
  if (wantsAttrCullPosition) {
    p.setAttribute("a_cullPos", triangleCellCenters);
  }
  if (wantsFaceType) {
    p.setAttribute("a_faceColorType", triangleFaceTypes);
  }

  p.setDrawCount(3 * nFacesTriangulation());
}

void VolumeMesh::computeConnectivityData() {
  // NOTE: If we were to fill buffers naively via a loop over cells, we get pretty bad z-fighting artifacts where
  // interior edges ever-so-slightly show through the exterior boundary (more generally, any place 3 faces meet at an
  // edge, which happens everywhere in a tet mesh).
  //
  // To mitigate this issue, we fill the buffer such that all exterior faces come first, then all interior faces, so
  // that exterior faces always win depth ties. This doesn't totally eliminate the problem, but greatly improves the
  // most egregious cases.
  // == Allocate buffers
  triangleVertexInds.resize(3 * nFacesTriangulation());
  triangleFaceInds.resize(3 * nFacesTriangulation());
  triangleCellInds.resize(3 * nFacesTriangulation());
  edgeIsReal.resize(nFacesTriangulation());
  faceType.resize(nFaces());

  std::vector<uint32_t> faceStarts;
  std::vector<uint32_t> faceEntries;
  std::vector<uint32_t> cellStarts;
  std::vector<uint32_t> cellEntries;
  faceStarts.reserve(nFaces() + 1);
  faceEntries.reserve(4 * nFaces());
  cellStarts.reserve(nCells() + 1);
  cellEntries.reserve(8 * nCells());

  size_t iF = 0; // face counter
  size_t iFront = 0;
  size_t iBack = nFacesTriangulation() - 1;

  // Loop over all cells
  for (size_t iC = 0; iC < nCells(); iC++) {
    const std::array<uint32_t, 8>& cell = cells[iC];
    VolumeCellType cellT = cellType(iC);

    cellStarts.push_back(static_cast<uint32_t>(cellEntries.size()));
    for (int j = 0; j < 8; j++) {
      if (cell[j] < INVALID_IND_32) {
        cellEntries.push_back(cell[j]);
      }
    }

    const auto& faceTris = cellStencil(cellT);              // triangulated faces
    const auto& facePolys = cellFaces(cellT);               // polygonal faces (CCW outward winding)
    const auto& faceRealEdges = cellRealEdgeStencil(cellT); // real-edge flags per face/tri/edge

    // Loop over all faces of the cell
    for (size_t f = 0; f < faceTris.size(); f++) {

      faceStarts.push_back(static_cast<uint32_t>(faceEntries.size()));
      for (size_t vLocal : facePolys[f]) {
        faceEntries.push_back(cell[vLocal]);
      }

      const auto& triList = faceTris[f];

      // Loop over triangles in the triangulation of this face
      for (size_t j = 0; j < triList.size(); j++) {
        const auto& tri = triList[j];

        // Decide where to store (front for exterior, back for interior)
        size_t iData;
        if (faceIsInterior[iF]) {
          iData = iBack--;
        } else {
          iData = iFront++;
        }

        // Store triangle vertices
        for (size_t k = 0; k < 3; k++) {
          triangleVertexInds.setHostValue(3 * iData + k, cell[tri[k]]);
        }
        // Face & cell indices
        for (size_t k = 0; k < 3; k++) triangleFaceInds.setHostValue(3 * iData + k, (uint32_t)iF);
        for (size_t k = 0; k < 3; k++) triangleCellInds.setHostValue(3 * iData + k, (uint32_t)iC);

        // Mark edges as real or not (3-bit mask per triangle)
        uint32_t edgeMask = (faceRealEdges[f][j][0] ? 1u : 0u) | (faceRealEdges[f][j][1] ? 2u : 0u) |
                            (faceRealEdges[f][j][2] ? 4u : 0u);
        edgeIsReal.setHostValue(iData, edgeMask);
      }

      // Face type: 1 for interior, 0 for exterior
      faceType.setHostValue(iF, faceIsInterior[iF] ? 1.f : 0.f);

      iF++;
    }
  }

  faceStarts.push_back(static_cast<uint32_t>(faceEntries.size()));
  cellStarts.push_back(static_cast<uint32_t>(cellEntries.size()));

  faceIndsStart.resize(faceStarts.size());
  faceIndsStart.setDataHost(faceStarts);
  faceIndsEntries.resize(faceEntries.size());
  faceIndsEntries.setDataHost(faceEntries);
  cellIndsStart.resize(cellStarts.size());
  cellIndsStart.setDataHost(cellStarts);
  cellIndsEntries.resize(cellEntries.size());
  cellIndsEntries.setDataHost(cellEntries);

  // Mark buffers updated
  triangleVertexInds.markHostBufferUpdated();
  triangleFaceInds.markHostBufferUpdated();
  triangleCellInds.markHostBufferUpdated();
  edgeIsReal.markHostBufferUpdated();
  faceType.markHostBufferUpdated();
}

const std::vector<std::vector<std::array<size_t, 3>>>& VolumeMesh::cellStencil(VolumeCellType type) {
  switch (type) {
  case VolumeCellType::TET:
    return stencilTet;
  case VolumeCellType::HEX:
    return stencilHex;
  case VolumeCellType::PRISM:
    return stencilPrism;
  case VolumeCellType::PYRAMID:
    return stencilPyramid;
  }
  // unreachable
  return stencilTet;
}

const std::vector<std::vector<size_t>>& VolumeMesh::cellFaces(VolumeCellType type) {
  switch (type) {
  case VolumeCellType::TET:
    return facesTet;
  case VolumeCellType::HEX:
    return facesHex;
  case VolumeCellType::PRISM:
    return facesPrism;
  case VolumeCellType::PYRAMID:
    return facesPyramid;
  }
  // unreachable
  return facesTet;
}

const std::vector<std::vector<std::array<bool, 3>>>& VolumeMesh::cellRealEdgeStencil(VolumeCellType type) {
  switch (type) {
  case VolumeCellType::TET:
    return realEdgeStencilTet;
  case VolumeCellType::HEX:
    return realEdgeStencilHex;
  case VolumeCellType::PRISM:
    return realEdgeStencilPrism;
  case VolumeCellType::PYRAMID:
    return realEdgeStencilPyramid;
  }
  // unreachable
  return realEdgeStencilTet;
}


void VolumeMesh::computeFaceNormals() {
  // on-device computation via transform feedback

  std::shared_ptr<render::AttributeBuffer> posBuf = vertexPositions.getRenderAttributeBuffer();
  std::shared_ptr<render::AttributeBuffer> startBuf = faceIndsStart.getRenderAttributeBuffer();
  std::shared_ptr<render::AttributeBuffer> entriesBuf = faceIndsEntries.getRenderAttributeBuffer();
  std::shared_ptr<render::AttributeBuffer> dstBuf = faceNormals.getRenderAttributeBufferForOverwrite(nFaces());
  render::engine->computePolygonNormalsCSR(posBuf, startBuf, entriesBuf, dstBuf, nFaces());
  faceNormals.markDeviceBufferUpdated();
}


void VolumeMesh::computeCellCenters() {
  // on-device computation via transform feedback

  std::shared_ptr<render::AttributeBuffer> posBuf = vertexPositions.getRenderAttributeBuffer();
  std::shared_ptr<render::AttributeBuffer> startBuf = cellIndsStart.getRenderAttributeBuffer();
  std::shared_ptr<render::AttributeBuffer> entriesBuf = cellIndsEntries.getRenderAttributeBuffer();
  std::shared_ptr<render::AttributeBuffer> dstBuf = cellCenters.getRenderAttributeBufferForOverwrite(nCells());
  render::engine->averageIndexedCSRVec3(posBuf, startBuf, entriesBuf, dstBuf, nCells());
  cellCenters.markDeviceBufferUpdated();
}


VolumeMeshPickResult VolumeMesh::interpretPickResult(const PickResult& rawResult) {

  if (rawResult.structure != this) {
    // caller must ensure that the PickResult belongs to this structure
    // by checking the structure pointer or name
    exception("called interpretPickResult(), but the pick result is not from this structure");
  }

  VolumeMeshPickResult result;

  // Selection type
  if (rawResult.localIndex < cellPickIndStart) {
    result.elementType = VolumeMeshElement::VERTEX;
    result.index = rawResult.localIndex;
  } else if (rawResult.localIndex < nVertices() + nCells()) {
    result.elementType = VolumeMeshElement::CELL;
    result.index = rawResult.localIndex - cellPickIndStart;
  } else {
    exception("Bad pick index in volume mesh");
  }

  return result;
}

void VolumeMesh::buildPickUI(const PickResult& rawResult) {

  VolumeMeshPickResult result = interpretPickResult(rawResult);

  switch (result.elementType) {
  case VolumeMeshElement::VERTEX: {
    buildVertexInfoGui(result.index);
    break;
  }
  case VolumeMeshElement::CELL: {
    buildCellInfoGUI(result.index);
    break;
  }
  default: {
    /* do nothing */
    break;
  }
  };
}

void VolumeMesh::buildVertexInfoGui(size_t vInd) {

  size_t displayInd = vInd;
  ImGui::TextUnformatted(("Vertex #" + std::to_string(displayInd)).c_str());

  std::stringstream buffer;
  buffer << vertexPositions.getValue(vInd);
  ImGui::TextUnformatted(("Position: " + buffer.str()).c_str());

  ImGui::Spacing();
  ImGui::Spacing();
  ImGui::Spacing();
  ImGui::Indent(20.);

  // Build GUI to show the quantities
  ImGui::Columns(2);
  ImGui::SetColumnWidth(0, ImGui::GetWindowWidth() / 3);
  for (auto& x : quantities) {
    VolumeMeshQuantity* q = static_cast<VolumeMeshQuantity*>(x.second.get());
    q->buildVertexInfoGUI(vInd);
  }

  ImGui::Indent(-20.);
}

void VolumeMesh::buildCellInfoGUI(size_t cellInd) {
  size_t displayInd = cellInd;
  ImGui::TextUnformatted(("Cell #" + std::to_string(displayInd)).c_str());

  ImGui::Spacing();
  ImGui::Spacing();
  ImGui::Spacing();
  ImGui::Indent(20.);

  // Build GUI to show the quantities
  ImGui::Columns(2);
  ImGui::SetColumnWidth(0, ImGui::GetWindowWidth() / 3);
  for (auto& x : quantities) {
    VolumeMeshQuantity* q = static_cast<VolumeMeshQuantity*>(x.second.get());
    q->buildCellInfoGUI(cellInd);
  }

  ImGui::Indent(-20.);
}


void VolumeMesh::buildCustomUI() {

  // Print stats
  long long int nVertsL = static_cast<long long int>(nVertices());
  long long int nCellsL = static_cast<long long int>(nCells());
  ImGui::Text("#verts: %lld  #cells: %lld", nVertsL, nCellsL);

  { // colors
    if (ImGui::ColorEdit3("Color", &color.get()[0], ImGuiColorEditFlags_NoInputs)) setColor(color.get());
    ImGui::SameLine();

    if (ImGui::ColorEdit3("Interior", &interiorColor.get()[0], ImGuiColorEditFlags_NoInputs))
      setInteriorColor(interiorColor.get());
    ImGui::SameLine();
  }

  ImGui::SameLine();
  { // Edge options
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
      ImGui::PushItemWidth(60 * options::uiScale);
      if (ImGui::SliderFloat("Width", &edgeWidth.get(), 0.001, 2.)) {
        // NOTE: this intentionally circumvents the setEdgeWidth() setter to avoid repopulating the buffer as the
        // slider is dragged---otherwise we repopulate the buffer on every change, which mostly works fine. This is a
        // lazy solution instead of better state/buffer management. setEdgeWidth(getEdgeWidth());
        edgeWidth.manuallyChanged();
        requestRedraw();
      }
      ImGui::PopItemWidth();
    }
    ImGui::PopItemWidth();
  }
}

IndexLabelQuantity* VolumeMesh::addVertexIndexLabels(std::string name) {
  IndexLabelQuantity* q = addIndexLabelQuantity(name, vertexPositions);
  q->setEnabled(true);
  return q;
}

IndexLabelQuantity* VolumeMesh::addCellIndexLabels(std::string name) {
  IndexLabelQuantity* q = addIndexLabelQuantity(name, cellCenters);
  q->setColor(altIndexLabelColor());

  // The cell centers are inside the cells, so float the labels up out of them, by the typical distance from a cell's
  // center to its corners (which is about as far as the surface of a cell can be along a line of sight)
  // This is an imperfect heurstic, sometimes the labels will be trapped in large cells, or floating in front of tiny
  // ones, but it's hard to do anything better.
  vertexPositions.ensureHostBufferPopulated();
  cellCenters.ensureHostBufferPopulated();
  double radiusSum = 0.;
  for (size_t iC = 0; iC < nCells(); iC++) {
    glm::vec3 center = cellCenters.getHostValue(iC);
    float maxDist = 0.f;
    for (uint32_t iV : cells[iC]) {
      if (iV < INVALID_IND_32) maxDist = std::max(maxDist, glm::length(vertexPositions.getHostValue(iV) - center));
    }
    radiusSum += maxDist;
  }
  if (nCells() > 0) {
    q->setDepthOffset(absoluteValue(static_cast<float>(radiusSum / nCells())));
    q->setLabelDepthOffset(0.f);
  }
  q->setEnabled(true);
  return q;
}

void VolumeMesh::buildCustomOptionsUI() {
  if (ImGui::BeginMenu("Index Labels")) {
    buildIndexLabelsMenuItem(*this, "Vertices", "vertex index labels", [&]() { addVertexIndexLabels(); });
    buildIndexLabelsMenuItem(*this, "Cells", "cell index labels", [&]() { addCellIndexLabels(); });
    ImGui::EndMenu();
  }

  if (render::buildMaterialOptionsGui(material.get())) {
    material.manuallyChanged();
    setMaterial(material.get()); // trigger the other updates that happen on set()
  }

  if (ImGui::BeginMenu("Inspect with slice plane")) {
    if (state::slicePlanes.empty()) {
      if (ImGui::Button("Add slice plane")) {
        SlicePlane* sp = addSlicePlane();
        sp->setVolumeMeshToInspect(getName());
      }
    } else {
      for (auto& sp : state::slicePlanes) {
        bool isInspecting = sp->getVolumeMeshToInspect() == getName();
        if (ImGui::MenuItem(sp->name.c_str(), NULL, isInspecting)) {
          sp->setVolumeMeshToInspect(isInspecting ? "" : getName());
        }
      }
    }
    ImGui::EndMenu();
  }
}


void VolumeMesh::refreshVolumeMeshListeners() {
  for (size_t i = 0; i < volumeSlicePlaneListeners.size(); i++) {
    volumeSlicePlaneListeners[i]->resetVolumeSliceProgram();
  }
}

void VolumeMesh::refresh() {
  program.reset();
  pickProgram.reset();
  refreshVolumeMeshListeners();
  requestRedraw();
  Structure::refresh(); // call base class version, which refreshes quantities
}

void VolumeMesh::geometryChanged() {
  requestRedraw();
  Structure::refresh(); // TODO unneeded once VolumeMeshVertexScalarQuantity::fillLevelSetData() uses ManagedBuffers
}

VolumeCellType VolumeMesh::cellType(size_t i) const {
  auto sentinelIndices = std::count(cells[i].begin(), cells[i].end(), INVALID_IND_32);
  switch (sentinelIndices) {
  case 0: // no sentinel indices, must be a hex
    return VolumeCellType::HEX;
  case 2: // two sentinel indices, must be a prism
    return VolumeCellType::PRISM;
  case 3: // three sentinel indices, must be a pyramid
    return VolumeCellType::PYRAMID;
  case 4: // four sentinel indices, must be a tet
    return VolumeCellType::TET;
  default:
    throw std::runtime_error("VolumeMesh::cellType: Invalid number of sentinel indices in cell");
  }
};

void VolumeMesh::updateObjectSpaceBounds() {

  vertexPositions.ensureHostBufferPopulated();

  // bounding box
  glm::vec3 min = glm::vec3{1, 1, 1} * std::numeric_limits<float>::infinity();
  glm::vec3 max = -glm::vec3{1, 1, 1} * std::numeric_limits<float>::infinity();
  for (const glm::vec3& p : vertexPositions) {
    min = componentwiseMin(min, p);
    max = componentwiseMax(max, p);
  }
  objectSpaceBoundingBox = std::make_tuple(min, max);

  // length scale, as twice the radius from the center of the bounding box
  glm::vec3 center = 0.5f * (min + max);
  float lengthScale = 0.0;
  for (const glm::vec3& p : vertexPositions) {
    lengthScale = std::max(lengthScale, glm::length2(p - center));
  }
  objectSpaceLengthScale = 2 * std::sqrt(lengthScale);
}

std::string VolumeMesh::typeName() { return structureTypeName; }


// === Option getters and setters

VolumeMesh* VolumeMesh::setColor(glm::vec3 val) {
  color = val;
  requestRedraw();
  return this;
}
glm::vec3 VolumeMesh::getColor() { return color.get(); }

VolumeMesh* VolumeMesh::setInteriorColor(glm::vec3 val) {
  interiorColor = val;
  requestRedraw();
  return this;
}
glm::vec3 VolumeMesh::getInteriorColor() { return interiorColor.get(); }


VolumeMesh* VolumeMesh::setEdgeColor(glm::vec3 val) {
  edgeColor = val;
  requestRedraw();
  return this;
}
glm::vec3 VolumeMesh::getEdgeColor() { return edgeColor.get(); }

VolumeMesh* VolumeMesh::setMaterial(std::string m) {
  material = m;
  refresh(); // (serves the purpose of re-initializing everything, though this is a bit overkill)
  requestRedraw();
  return this;
}
std::string VolumeMesh::getMaterial() { return material.get(); }

VolumeMesh* VolumeMesh::setEdgeWidth(double newVal) {
  edgeWidth = newVal;
  refresh();
  requestRedraw();
  return this;
}
double VolumeMesh::getEdgeWidth() { return edgeWidth.get(); }


// === Quantity adder}

VolumeMeshVertexColorQuantity* VolumeMesh::addVertexColorQuantityImpl(std::string name,
                                                                      const std::vector<glm::vec3>& colors) {
  checkForQuantityWithNameAndDeleteOrError(name);
  VolumeMeshVertexColorQuantity* q = new VolumeMeshVertexColorQuantity(name, *this, colors);
  addQuantity(q);
  return q;
}

VolumeMeshCellColorQuantity* VolumeMesh::addCellColorQuantityImpl(std::string name,
                                                                  const std::vector<glm::vec3>& colors) {
  checkForQuantityWithNameAndDeleteOrError(name);
  VolumeMeshCellColorQuantity* q = new VolumeMeshCellColorQuantity(name, *this, colors);
  addQuantity(q);
  return q;
}

VolumeMeshVertexScalarQuantity* VolumeMesh::addVertexScalarQuantityImpl(std::string name,
                                                                        const std::vector<float>& data, DataType type) {
  checkForQuantityWithNameAndDeleteOrError(name);
  VolumeMeshVertexScalarQuantity* q = new VolumeMeshVertexScalarQuantity(name, data, *this, type);
  addQuantity(q);
  return q;
}

VolumeMeshCellScalarQuantity* VolumeMesh::addCellScalarQuantityImpl(std::string name, const std::vector<float>& data,
                                                                    DataType type) {
  checkForQuantityWithNameAndDeleteOrError(name);
  VolumeMeshCellScalarQuantity* q = new VolumeMeshCellScalarQuantity(name, data, *this, type);
  addQuantity(q);
  return q;
}

VolumeMeshVertexVectorQuantity* VolumeMesh::addVertexVectorQuantityImpl(std::string name,
                                                                        const std::vector<glm::vec3>& vectors,
                                                                        VectorType vectorType) {
  checkForQuantityWithNameAndDeleteOrError(name);
  VolumeMeshVertexVectorQuantity* q = new VolumeMeshVertexVectorQuantity(name, vectors, *this, vectorType);
  addQuantity(q);
  return q;
}

VolumeMeshCellVectorQuantity*
VolumeMesh::addCellVectorQuantityImpl(std::string name, const std::vector<glm::vec3>& vectors, VectorType vectorType) {

  checkForQuantityWithNameAndDeleteOrError(name);
  VolumeMeshCellVectorQuantity* q = new VolumeMeshCellVectorQuantity(name, vectors, *this, vectorType);
  addQuantity(q);
  return q;
}


VolumeMeshQuantity::VolumeMeshQuantity(std::string name, VolumeMesh& parentStructure, bool dominates)
    : Quantity(name, parentStructure, dominates), parent(parentStructure) {}
std::shared_ptr<render::ShaderProgram> VolumeMeshQuantity::createSliceProgram() { return nullptr; }
void VolumeMeshQuantity::drawSlice(polyscope::SlicePlane*) {}
void VolumeMeshQuantity::resetSliceProgram() {}
void VolumeMeshQuantity::buildVertexInfoGUI(size_t) {}
void VolumeMeshQuantity::buildFaceInfoGUI(size_t) {}
void VolumeMeshQuantity::buildEdgeInfoGUI(size_t) {}
void VolumeMeshQuantity::buildCellInfoGUI(size_t) {}

} // namespace polyscope
