// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run

#include "polyscope/surface_mesh.h"

#include "polyscope/combining_hash_functions.h"
#include "polyscope/elementary_geometry.h"
#include "polyscope/integer_label_quantity.h"
#include "polyscope/pick.h"
#include "polyscope/polyscope.h"
#include "polyscope/render/engine.h"

#include "imgui.h"
#include "polyscope/types.h"
#include "polyscope/utilities.h"

#include <unordered_map>
#include <utility>

namespace polyscope {

// Initialize statics
const std::string SurfaceMesh::structureTypeName = "Surface Mesh";


SurfaceMesh::SurfaceMesh(std::string name_)
    : Structure(name_, typeName()),
      // clang-format off

// == managed quantities

// positions
vertexPositions(           this, uniquePrefix() + "vertexPositions"),

// connectivity / indices
// (triangle and face inds are always computed initially when we triangulate the mesh)
faceIndsStart(             this, uniquePrefix() + "faceIndsStart"),
faceIndsEntries(           this, uniquePrefix() + "faceIndsEntries"),
triangleVertexInds(        this, uniquePrefix() + "triangleVertexInds"),
triangleFaceInds(          this, uniquePrefix() + "triangleFaceInds"),
triangleAllVertexInds(     this, uniquePrefix() + "triangleAllVertexInds",       std::bind(&SurfaceMesh::computeTriangleAllVertexInds, this)),
triangleCornerInds(        this, uniquePrefix() + "triangleCornerInds",          std::bind(&SurfaceMesh::computeTriangleCornerInds, this)),
triangleAllEdgeInds(       this, uniquePrefix() + "triangleAllEdgeInds",         std::bind(&SurfaceMesh::computeTriangleAllEdgeInds, this)),
triangleAllHalfedgeInds(   this, uniquePrefix() + "triangleHalfedgeInds",        std::bind(&SurfaceMesh::computeTriangleAllHalfedgeInds, this)),
triangleAllCornerInds(     this, uniquePrefix() + "triangleAllCornerInds",       std::bind(&SurfaceMesh::computeTriangleAllCornerInds, this)),

// internal triangle data for rendering
baryCoord(              this, uniquePrefix() + "baryCoord"),
edgeIsReal(             this, uniquePrefix() + "edgeIsReal"),

// other internally-computed geometry
faceNormals(            this, uniquePrefix() + "faceNormals",         std::bind(&SurfaceMesh::computeFaceNormals, this), {&vertexPositions, &faceIndsStart, &faceIndsEntries}),
faceCenters(            this, uniquePrefix() + "faceCenters",         std::bind(&SurfaceMesh::computeFaceCenters, this), {&vertexPositions, &faceIndsStart, &faceIndsEntries}),
faceAreas(              this, uniquePrefix() + "faceAreas",           std::bind(&SurfaceMesh::computeFaceAreas, this), {&vertexPositions}),
vertexNormals(          this, uniquePrefix() + "vertexNormals",       std::bind(&SurfaceMesh::computeVertexNormals, this), {&faceNormals, &faceAreas}),
vertexAreas(            this, uniquePrefix() + "vertexAreas",         std::bind(&SurfaceMesh::computeVertexAreas, this), {&faceAreas}),

// tangent spaces
defaultFaceTangentBasisX(   this, uniquePrefix() + "defaultFaceTangentBasisX",  std::bind(&SurfaceMesh::computeDefaultFaceTangentBasisX, this), {&vertexPositions, &faceNormals}),
defaultFaceTangentBasisY(   this, uniquePrefix() + "defaultFaceTangentBasisY",  std::bind(&SurfaceMesh::computeDefaultFaceTangentBasisY, this), {&vertexPositions, &faceNormals}),

// transient gathered buffers for rendering
triangleVertexPositions(this, uniquePrefix() + "triangleVertexPositions", render::gatherFrom(vertexPositions, triangleVertexInds)),
triangleFaceNormals(    this, uniquePrefix() + "triangleFaceNormals",     render::gatherFrom(faceNormals,     triangleFaceInds)),
triangleVertexNormals(  this, uniquePrefix() + "triangleVertexNormals",   render::gatherFrom(vertexNormals,   triangleVertexInds)),
triangleFaceCenters(    this, uniquePrefix() + "triangleFaceCenters",     render::gatherFrom(faceCenters,     triangleFaceInds)),

// == persistent options
surfaceColor(           uniquePrefix() + "surfaceColor",    getNextUniqueColor()),
edgeColor(              uniquePrefix() + "edgeColor",       glm::vec3{0., 0., 0.}), material(uniquePrefix() + "material", "clay"),
edgeWidth(              uniquePrefix() + "edgeWidth",       0.),
backFacePolicy(         uniquePrefix() + "backFacePolicy",  BackFacePolicy::Different),
backFaceColor(          uniquePrefix() + "backFaceColor",   glm::vec3(1.f - surfaceColor.get().r, 1.f - surfaceColor.get().g, 1.f - surfaceColor.get().b)),
shadeStyle(             uniquePrefix() + "shadeStyle",      MeshShadeStyle::Flat),
selectionMode(          uniquePrefix() + "selectionMode",   MeshSelectionMode::Auto)

// clang-format on
{}

SurfaceMesh::SurfaceMesh(std::string name_, const std::vector<glm::vec3>& vertexPositions_,
                         const std::vector<uint32_t>& faceIndsEntries_, const std::vector<uint32_t>& faceIndsStart_)
    : SurfaceMesh(name_) {

  vertexPositions.resize(vertexPositions_.size());
  vertexPositions.setDataHost(vertexPositions_);
  faceIndsEntries.resize(faceIndsEntries_.size());
  faceIndsEntries.setDataHost(faceIndsEntries_);
  faceIndsStart.resize(faceIndsStart_.size());
  faceIndsStart.setDataHost(faceIndsStart_);

  vertexPositions.checkInvalidValues();
  computeConnectivityData();
  updateObjectSpaceBounds();
}

SurfaceMesh::SurfaceMesh(std::string name_, const std::vector<glm::vec3>& vertexPositions_,
                         const std::vector<std::vector<size_t>>& facesIn)
    : SurfaceMesh(name_) {

  vertexPositions.resize(vertexPositions_.size());
  vertexPositions.setDataHost(vertexPositions_);
  nestedFacesToFlat(facesIn);

  vertexPositions.checkInvalidValues();
  computeConnectivityData();
  updateObjectSpaceBounds();
}

void SurfaceMesh::nestedFacesToFlat(const std::vector<std::vector<size_t>>& nestedInds) {

  std::vector<uint32_t> starts;
  std::vector<uint32_t> entries;
  starts.reserve(nestedInds.size() + 1);
  starts.push_back(0);

  for (const std::vector<size_t>& face : nestedInds) {
    for (size_t iV : face) {
      entries.push_back(static_cast<uint32_t>(iV));
    }
    starts.push_back(static_cast<uint32_t>(entries.size()));
  }

  faceIndsStart.resize(starts.size());
  faceIndsStart.setDataHost(starts);
  faceIndsEntries.resize(entries.size());
  faceIndsEntries.setDataHost(entries);
}

void SurfaceMesh::computeConnectivityData() {

  faceIndsStart.ensureHostBufferPopulated();
  faceIndsEntries.ensureHostBufferPopulated();

  // some number-of-elements arithmetic
  size_t numFaces = faceIndsStart.size() - 1;
  nCornersCount = faceIndsEntries.size();
  nFacesTriangulationCount = nCornersCount - 2 * numFaces;

  // fill out these buffers as we construct the triangulation
  triangleVertexInds.resize(3 * nFacesTriangulationCount);
  triangleFaceInds.resize(3 * nFacesTriangulationCount);
  baryCoord.resize(3 * nFacesTriangulationCount);
  edgeIsReal.resize(3 * nFacesTriangulationCount);

  // validate the face-vertex indices
  for (uint32_t iV : faceIndsEntries) {
    if (iV >= vertexPositions.size())
      exception("SurfaceMesh " + name + " has face vertex index " + std::to_string(iV) +
                " out of bounds for number of vertices " + std::to_string(vertexPositions.size()));
  }

  // construct the triangualted draw list and all other related data
  size_t iTriFace = 0;
  for (size_t iF = 0; iF < numFaces; iF++) {
    size_t iStart = faceIndsStart.getHostValue(iF);
    size_t D = faceIndsStart.getHostValue(iF + 1) - iStart;

    uint32_t vRoot = faceIndsEntries.getHostValue(iStart);

    // implicitly triangulate from root
    for (size_t j = 1; (j + 1) < D; j++) {
      uint32_t vB = faceIndsEntries.getHostValue(iStart + j);
      uint32_t vC = faceIndsEntries.getHostValue(iStart + ((j + 1) % D));

      // triangle vertex indices
      triangleVertexInds.setHostValue(3 * iTriFace + 0, vRoot);
      triangleVertexInds.setHostValue(3 * iTriFace + 1, vB);
      triangleVertexInds.setHostValue(3 * iTriFace + 2, vC);

      // triangle face indices
      for (size_t k = 0; k < 3; k++) triangleFaceInds.setHostValue(3 * iTriFace + k, static_cast<uint32_t>(iF));

      // barycentric coordinates
      baryCoord.setHostValue(3 * iTriFace + 0, glm::vec3{1., 0., 0.});
      baryCoord.setHostValue(3 * iTriFace + 1, glm::vec3{0., 1., 0.});
      baryCoord.setHostValue(3 * iTriFace + 2, glm::vec3{0., 0., 1.});

      // internal edges for triangulated polygons
      glm::vec3 edgeRealV{0., 1., 0.};
      if (j == 1) {
        edgeRealV.x = 1.;
      }
      if (j + 2 == D) {
        edgeRealV.z = 1.;
      }
      for (size_t k = 0; k < 3; k++) edgeIsReal.setHostValue(3 * iTriFace + k, edgeRealV);

      iTriFace++;
    }
  }

  vertexDataSize = nVertices();
  faceDataSize = nFaces();
  // edgeDataSize = ... we don't know this yet, gets set below
  halfedgeDataSize = nHalfedges();
  cornerDataSize = nCorners();

  triangleVertexInds.markHostBufferUpdated();
  triangleFaceInds.markHostBufferUpdated();
  baryCoord.markHostBufferUpdated();
  edgeIsReal.markHostBufferUpdated();
}

// =================================================
// =====    Lazily-Populated Connectivity   ========
// =================================================

bool SurfaceMesh::resolvePermutationDataSize(const std::vector<size_t>& perm, size_t expectedSize,
                                             const std::string& elemName, size_t& dataSizeOut) {
  size_t newDataSize = expectedSize;
  if (newDataSize == 0) {
    // Find max element to set the data size
    for (size_t i : perm) {
      newDataSize = std::max(newDataSize, i + 1);
    }
  } else {
    for (size_t i : perm) {
      if (i >= newDataSize) {
        exception("SurfaceMesh " + name + " " + elemName + " permutation contains index " + std::to_string(i) +
                  " which is out of bounds for expectedSize " + std::to_string(newDataSize));
        return false;
      }
    }
  }
  dataSizeOut = newDataSize;
  return true;
}

void SurfaceMesh::computeTriangleAllEdgeInds() {

  // WARNING: logic duplicated in countEdges()

  if (edgePerm.empty())
    exception("SurfaceMesh " + name +
              " performed an operation which requires edge indices to be specified, but none have been set. "
              "Call setEdgePermutation().");

  triangleVertexInds.ensureHostBufferPopulated();
  triangleAllEdgeInds.resize(3 * 3 * nFacesTriangulation());
  halfedgeEdgeCorrespondence.assign(halfedgeDataSize, std::numeric_limits<uint32_t>::max());

  bool haveCustomHalfedgeIndex = !halfedgePerm.empty();

  // used to loop over edges
  std::unordered_map<std::pair<size_t, size_t>, size_t, polyscope::hash_combine::hash<std::pair<size_t, size_t>>>
      seenEdgeInds;

  auto createEdgeKey = [&](size_t a, size_t b) -> std::pair<size_t, size_t> {
    return std::make_pair(std::min(a, b), std::max(a, b));
  };

  faceIndsStart.ensureHostBufferPopulated();
  size_t psEdgeInd = 0; // polyscope's edge index, iterated according to Polyscope's canonical ordering
  for (size_t iF = 0; iF < nFaces(); iF++) {
    size_t start = faceIndsStart.getHostValue(iF);
    size_t D = faceIndsStart.getHostValue(iF + 1) - start;

    // TODO why can't we use edges on non triangular meshes? Implement it.

    if (D != 3) {
      exception("SurfaceMesh " + name +
                " attempted to access triangle-edge indices, but it has non-triangular faces. These indices are "
                "only well-defined on a pure-triangular mesh.");
    }

    glm::uvec3 thisTriInds{0, 0, 0};
    for (size_t j = 0; j < 3; j++) {
      size_t vA = triangleVertexInds.getHostValue(3 * iF + j);
      size_t vB = triangleVertexInds.getHostValue(3 * iF + ((j + 1) % 3));

      std::pair<size_t, size_t> key = createEdgeKey(vA, vB);

      size_t thisEdgeInd;
      if (seenEdgeInds.find(key) == seenEdgeInds.end()) {
        // process a new edge in the canonical ordering
        if (psEdgeInd >= edgePerm.size()) {
          exception("SurfaceMesh " + name +
                    " edge indexing out of bounds. Did you pass an edge ordering that is too short?");
        }
        thisEdgeInd = edgePerm[psEdgeInd];
        seenEdgeInds[key] = thisEdgeInd;
        psEdgeInd++;
      } else {
        // we've processed this edge before, retrieve its assigned index
        thisEdgeInd = seenEdgeInds[key];
      }

      size_t he = start + j;
      if (haveCustomHalfedgeIndex) he = halfedgePerm[he];
      halfedgeEdgeCorrespondence[he] = thisEdgeInd;
      thisTriInds[j] = thisEdgeInd;
    }

    for (size_t j = 0; j < 3; j++) {
      for (size_t k = 0; k < 3; k++) {
        triangleAllEdgeInds.setHostValue(9 * iF + 3 * j + k, thisTriInds[k]);
      }
    }
  }

  triangleAllEdgeInds.markHostBufferUpdated();
  nEdgesCount = psEdgeInd;
}

void SurfaceMesh::countEdges() {

  // WARNING: logic duplicated in computeTriangleAllEdgeInds()

  // used to loop over edges
  std::unordered_map<std::pair<size_t, size_t>, size_t, polyscope::hash_combine::hash<std::pair<size_t, size_t>>>
      seenEdgeInds;

  auto createEdgeKey = [&](size_t a, size_t b) -> std::pair<size_t, size_t> {
    return std::make_pair(std::min(a, b), std::max(a, b));
  };

  triangleVertexInds.ensureHostBufferPopulated();
  faceIndsStart.ensureHostBufferPopulated();
  size_t psEdgeInd = 0; // polyscope's edge index, iterated according to Polyscope's canonical ordering
  for (size_t iF = 0; iF < nFaces(); iF++) {
    size_t start = faceIndsStart.getHostValue(iF);
    size_t D = faceIndsStart.getHostValue(iF + 1) - start;

    if (D != 3) {
      exception("SurfaceMesh " + name +
                " attempted to count edges, but mesh has non-triangular faces. Edge functions are only implemented on "
                "a pure-triangular mesh.");
    }

    for (size_t j = 0; j < 3; j++) {
      size_t vA = triangleVertexInds.getHostValue(3 * iF + j);
      size_t vB = triangleVertexInds.getHostValue(3 * iF + ((j + 1) % 3));

      std::pair<size_t, size_t> key = createEdgeKey(vA, vB);

      if (seenEdgeInds.find(key) == seenEdgeInds.end()) {
        size_t thisEdgeInd = psEdgeInd;
        seenEdgeInds[key] = thisEdgeInd;
        psEdgeInd++;
      }
    }
  }

  nEdgesCount = psEdgeInd;
}

size_t SurfaceMesh::nEdges() {
  if (nEdgesCount == INVALID_IND) countEdges();
  return nEdgesCount;
}

void SurfaceMesh::computeTriangleCornerInds() {

  faceIndsStart.ensureHostBufferPopulated();
  size_t totalCount = 3 * nFacesTriangulation();
  triangleCornerInds.resize(totalCount);
  size_t idx = 0;

  bool haveCustomIndex = !cornerPerm.empty();

  for (size_t iF = 0; iF < nFaces(); iF++) {
    size_t iStart = faceIndsStart.getHostValue(iF);
    size_t D = faceIndsStart.getHostValue(iF + 1) - iStart;

    // emit the data for triangles triangulating this face
    for (size_t j = 1; (j + 1) < D; j++) {
      uint32_t c0 = iStart;
      uint32_t c1 = iStart + j;
      uint32_t c2 = iStart + j + 1;

      if (haveCustomIndex) {
        c0 = cornerPerm[c0];
        c1 = cornerPerm[c1];
        c2 = cornerPerm[c2];
      }

      triangleCornerInds.setHostValue(idx++, c0);
      triangleCornerInds.setHostValue(idx++, c1);
      triangleCornerInds.setHostValue(idx++, c2);
    }
  }

  triangleCornerInds.markHostBufferUpdated();
}

void SurfaceMesh::computeTriangleAllVertexInds() {

  faceIndsStart.ensureHostBufferPopulated();
  faceIndsEntries.ensureHostBufferPopulated();
  size_t totalCount = 3 * 3 * nFacesTriangulation();
  triangleAllVertexInds.resize(totalCount);
  size_t idx = 0;

  for (size_t iF = 0; iF < nFaces(); iF++) {
    size_t iStart = faceIndsStart.getHostValue(iF);
    size_t D = faceIndsStart.getHostValue(iF + 1) - iStart;
    uint32_t vRoot = faceIndsEntries.getHostValue(iStart);

    // implicitly triangulate from root
    for (size_t j = 1; (j + 1) < D; j++) {
      uint32_t vB = faceIndsEntries.getHostValue(iStart + j);
      uint32_t vC = faceIndsEntries.getHostValue(iStart + ((j + 1) % D));

      // triangle vertex indices, all three values-each
      for (size_t k = 0; k < 3; k++) {
        triangleAllVertexInds.setHostValue(idx++, vRoot);
        triangleAllVertexInds.setHostValue(idx++, vB);
        triangleAllVertexInds.setHostValue(idx++, vC);
      }
    }
  }

  triangleAllVertexInds.markHostBufferUpdated();
}

void SurfaceMesh::computeTriangleAllHalfedgeInds() {

  faceIndsStart.ensureHostBufferPopulated();
  size_t totalCount = 3 * 3 * nFacesTriangulation();
  triangleAllHalfedgeInds.resize(totalCount);
  size_t idx = 0;

  bool haveCustomIndex = !halfedgePerm.empty();

  for (size_t iF = 0; iF < nFaces(); iF++) {
    size_t iStart = faceIndsStart.getHostValue(iF);
    size_t D = faceIndsStart.getHostValue(iF + 1) - iStart;

    // emit the data for triangles triangulating this face
    for (size_t j = 1; (j + 1) < D; j++) {

      // FORNOW: for polygonal faces, substitute the opposite-edge value for all internal edges of the triangulation

      uint32_t he0 = iStart + j; // this is a dummy value due to triangulation of polygons
      uint32_t he1 = iStart + j; // this is the actual right value for the opposite edge
      uint32_t he2 = iStart + j; // this is a dummy value due to triangulation of polygons

      // substitute non-dummy values for first and last edge if this is not an internal tri
      if (j == 1) he0 = iStart;
      if (j + 2 == D) he2 = iStart + D - 1;

      if (haveCustomIndex) {
        he0 = halfedgePerm[he0];
        he1 = halfedgePerm[he1];
        he2 = halfedgePerm[he2];
      }

      for (size_t k = 0; k < 3; k++) {
        triangleAllHalfedgeInds.setHostValue(idx++, he0);
        triangleAllHalfedgeInds.setHostValue(idx++, he1);
        triangleAllHalfedgeInds.setHostValue(idx++, he2);
      }
    }
  }

  triangleAllHalfedgeInds.markHostBufferUpdated();
}

void SurfaceMesh::computeTriangleAllCornerInds() {

  faceIndsStart.ensureHostBufferPopulated();
  size_t totalCount = 3 * 3 * nFacesTriangulation();
  triangleAllCornerInds.resize(totalCount);
  size_t idx = 0;

  bool haveCustomIndex = !cornerPerm.empty();

  for (size_t iF = 0; iF < nFaces(); iF++) {
    size_t iStart = faceIndsStart.getHostValue(iF);
    size_t D = faceIndsStart.getHostValue(iF + 1) - iStart;

    // emit the data for triangles triangulating this face
    for (size_t j = 1; (j + 1) < D; j++) {
      uint32_t c0 = iStart;
      uint32_t c1 = iStart + j;
      uint32_t c2 = iStart + j + 1;

      if (haveCustomIndex) {
        c0 = cornerPerm[c0];
        c1 = cornerPerm[c1];
        c2 = cornerPerm[c2];
      }

      for (size_t k = 0; k < 3; k++) {
        triangleAllCornerInds.setHostValue(idx++, c0);
        triangleAllCornerInds.setHostValue(idx++, c1);
        triangleAllCornerInds.setHostValue(idx++, c2);
      }
    }
  }

  triangleAllCornerInds.markHostBufferUpdated();
}


// =================================================
// ========    Geometric Quantities      ==========
// =================================================


size_t SurfaceMesh::nVertices() { return vertexPositions.size(); }

void SurfaceMesh::computeFaceNormals() {
  // fancy on-device computation via transform feedback

  std::shared_ptr<render::AttributeBuffer> posBuf = vertexPositions.getRenderAttributeBuffer();
  std::shared_ptr<render::AttributeBuffer> startBuf = faceIndsStart.getRenderAttributeBuffer();
  std::shared_ptr<render::AttributeBuffer> entriesBuf = faceIndsEntries.getRenderAttributeBuffer();
  std::shared_ptr<render::AttributeBuffer> dstBuf = faceNormals.prepareDeviceAttributeBuffer(nFaces());
  render::engine->computePolygonNormalsCSR(posBuf, startBuf, entriesBuf, dstBuf, nFaces());
  faceNormals.markDeviceBufferUpdated();
}

void SurfaceMesh::computeFaceCenters() {
  // fancy on-device computation via transform feedback

  std::shared_ptr<render::AttributeBuffer> posBuf = vertexPositions.getRenderAttributeBuffer();
  std::shared_ptr<render::AttributeBuffer> startBuf = faceIndsStart.getRenderAttributeBuffer();
  std::shared_ptr<render::AttributeBuffer> entriesBuf = faceIndsEntries.getRenderAttributeBuffer();
  std::shared_ptr<render::AttributeBuffer> dstBuf = faceCenters.prepareDeviceAttributeBuffer(nFaces());
  render::engine->averageIndexedCSRVec3(posBuf, startBuf, entriesBuf, dstBuf, nFaces());
  faceCenters.markDeviceBufferUpdated();
}

void SurfaceMesh::computeFaceAreas() {

  vertexPositions.ensureHostBufferPopulated();
  faceIndsStart.ensureHostBufferPopulated();
  faceIndsEntries.ensureHostBufferPopulated();

  faceAreas.resize(nFaces());

  // Loop over faces to compute face-valued quantities
  for (size_t iF = 0; iF < nFaces(); iF++) {
    size_t start = faceIndsStart.getHostValue(iF);
    size_t D = faceIndsStart.getHostValue(iF + 1) - start;

    // Compute a face normal
    double fA;
    if (D == 3) {
      glm::vec3 pA = vertexPositions.getHostValue(faceIndsEntries.getHostValue(start + 0));
      glm::vec3 pB = vertexPositions.getHostValue(faceIndsEntries.getHostValue(start + 1));
      glm::vec3 pC = vertexPositions.getHostValue(faceIndsEntries.getHostValue(start + 2));
      glm::vec3 fN = glm::cross(pB - pA, pC - pA);
      fA = 0.5 * glm::length(fN);
    } else {
      fA = 0;
      glm::vec3 pRoot = vertexPositions.getHostValue(faceIndsEntries.getHostValue(start));
      for (size_t j = 1; j + 1 < D; j++) {
        glm::vec3 pA = vertexPositions.getHostValue(faceIndsEntries.getHostValue(start + j));
        glm::vec3 pB = vertexPositions.getHostValue(faceIndsEntries.getHostValue(start + j + 1));
        fA += 0.5 * glm::length(glm::cross(pA - pRoot, pB - pRoot));
      }
    }

    faceAreas.setHostValue(iF, fA);
  }

  faceAreas.markHostBufferUpdated();
}


void SurfaceMesh::computeVertexNormals() {

  faceNormals.ensureHostBufferPopulated();
  faceAreas.ensureHostBufferPopulated();
  faceIndsStart.ensureHostBufferPopulated();
  faceIndsEntries.ensureHostBufferPopulated();

  vertexNormals.resize(nVertices());

  const glm::vec3 zero{0., 0., 0.};

  for (size_t iV = 0; iV < nVertices(); iV++) vertexNormals.setHostValue(iV, zero);

  // Accumulate quantities from each face
  for (size_t iF = 0; iF < nFaces(); iF++) {
    size_t start = faceIndsStart.getHostValue(iF);
    size_t D = faceIndsStart.getHostValue(iF + 1) - start;

    // degenerate faces have NaN normals, skip them so they don't spread to the neighboring vertices
    glm::vec3 fN = faceNormals.getHostValue(iF);
    if (glm::any(glm::isnan(fN))) continue;

    for (size_t j = 0; j < D; j++) {
      size_t iV = faceIndsEntries.getHostValue(start + j);
      vertexNormals.setHostValue(iV,
                                 vertexNormals.getHostValue(iV) + fN * static_cast<float>(faceAreas.getHostValue(iF)));
    }
  }

  // Normalize
  for (size_t iV = 0; iV < nVertices(); iV++) {
    vertexNormals.setHostValue(iV, glm::normalize(vertexNormals.getHostValue(iV)));
  }

  vertexNormals.markHostBufferUpdated();
}

void SurfaceMesh::computeVertexAreas() {

  faceAreas.ensureHostBufferPopulated();
  faceIndsStart.ensureHostBufferPopulated();
  faceIndsEntries.ensureHostBufferPopulated();

  vertexAreas.resize(nVertices());

  for (size_t iV = 0; iV < nVertices(); iV++) vertexAreas.setHostValue(iV, 0.);

  // Accumulate quantities from each face
  for (size_t iF = 0; iF < nFaces(); iF++) {
    size_t start = faceIndsStart.getHostValue(iF);
    size_t D = faceIndsStart.getHostValue(iF + 1) - start;
    for (size_t j = 0; j < D; j++) {
      size_t iV = faceIndsEntries.getHostValue(start + j);
      vertexAreas.setHostValue(iV, vertexAreas.getHostValue(iV) + faceAreas.getHostValue(iF) / D);
    }
  }

  vertexAreas.markHostBufferUpdated();
}

void SurfaceMesh::computeDefaultFaceTangentBasisX() {

  // NOTE: this function is weirdly duplicated into an 'X' and 'Y' paradigm to fit the compute-function-per-buffer
  // paradigm

  vertexPositions.ensureHostBufferPopulated();
  faceNormals.ensureHostBufferPopulated();
  faceIndsStart.ensureHostBufferPopulated();
  faceIndsEntries.ensureHostBufferPopulated();

  defaultFaceTangentBasisX.resize(nFaces());

  for (size_t iF = 0; iF < nFaces(); iF++) {
    size_t start = faceIndsStart.getHostValue(iF);
    size_t D = faceIndsStart.getHostValue(iF + 1) - start;
    if (D != 3) exception("Default face tangent spaces only available for pure-triangular meshes");

    glm::vec3 pA = vertexPositions.getHostValue(faceIndsEntries.getHostValue(start + 0));
    glm::vec3 pB = vertexPositions.getHostValue(faceIndsEntries.getHostValue(start + 1));
    glm::vec3 N = faceNormals.getHostValue(iF);

    glm::vec3 basisX = pB - pA;
    basisX = glm::normalize(basisX - N * glm::dot(N, basisX));

    glm::vec3 basisY = glm::normalize(-glm::cross(basisX, N));

    defaultFaceTangentBasisX.setHostValue(iF, basisX);
  }

  defaultFaceTangentBasisX.markHostBufferUpdated();
}

void SurfaceMesh::computeDefaultFaceTangentBasisY() {

  // NOTE: this function is weirdly duplicated into an 'X' and 'Y' paradigm to fit the compute-function-per-buffer
  // paradigm

  vertexPositions.ensureHostBufferPopulated();
  faceNormals.ensureHostBufferPopulated();
  faceIndsStart.ensureHostBufferPopulated();
  faceIndsEntries.ensureHostBufferPopulated();

  defaultFaceTangentBasisY.resize(nFaces());

  for (size_t iF = 0; iF < nFaces(); iF++) {
    size_t start = faceIndsStart.getHostValue(iF);
    size_t D = faceIndsStart.getHostValue(iF + 1) - start;
    if (D != 3) exception("Default face tangent spaces only available for pure-triangular meshes");

    glm::vec3 pA = vertexPositions.getHostValue(faceIndsEntries.getHostValue(start + 0));
    glm::vec3 pB = vertexPositions.getHostValue(faceIndsEntries.getHostValue(start + 1));
    glm::vec3 N = faceNormals.getHostValue(iF);

    glm::vec3 basisX = pB - pA;
    basisX = glm::normalize(basisX - N * glm::dot(N, basisX));

    glm::vec3 basisY = glm::normalize(-glm::cross(basisX, N));

    defaultFaceTangentBasisY.setHostValue(iF, basisY);
  }

  defaultFaceTangentBasisY.markHostBufferUpdated();
}

// === Edge Lengths ===

// void SurfaceMesh::computeEdgeLengths() {
//
//   vertexPositions.ensureHostBufferPopulated();
//
//   edgeLengths.data.resize(nEdges());
//
//   // Compute edge lengths
//   for (size_t iF = 0; iF < nFaces(); iF++) {
//     size_t D = faceIndsStart[iF + 1] - faceIndsStart[iF];
//     size_t start = faceIndsStart[iF];
//     for (size_t j = 0; j < D; j++) {
//       size_t iA = faceIndsEntries[start + j];
//       size_t iB = faceIndsEntries[start + (j + 1) % D];
//       glm::vec3 pA = vertexPositions.data[iA];
//       glm::vec3 pB = vertexPositions.data[iB];
//       edgeLengths.data[edgeIndices[iF][j]] = glm::length(pA - pB);
//     }
//   }
//
//   edgeLengths.markHostBufferUpdated();
// }

void SurfaceMesh::checkTriangular() {
  if (nFacesTriangulation() != nFaces()) {
    exception("Cannot proceed, SurfaceMesh " + name + " is not a triangular mesh.");
  }
}

void SurfaceMesh::ensureHaveManifoldConnectivity() {
  if (!twinHalfedge.empty()) return; // already populated

  triangleVertexInds.ensureHostBufferPopulated();

  twinHalfedge.resize(nHalfedges());

  // Maps from edge (sorted) to all halfedges incident on that edge
  std::unordered_map<std::pair<size_t, size_t>, std::vector<size_t>,
                     polyscope::hash_combine::hash<std::pair<size_t, size_t>>>
      edgeInds;

  // Fill out faceForHalfedge and populate edge lookup map
  for (size_t iF = 0; iF < nFacesTriangulation(); iF++) {
    for (size_t j = 0; j < 3; j++) {
      size_t iV = triangleVertexInds.getHostValue(3 * iF + j);
      size_t iVNext = triangleVertexInds.getHostValue(3 * iF + ((j + 1) % 3));
      size_t iHe = 3 * iF + j;


      std::pair<size_t, size_t> edgeKey(std::min(iV, iVNext), std::max(iV, iVNext));

      // Make sure the key is populated
      auto it = edgeInds.find(edgeKey);
      if (it == edgeInds.end()) {
        it = edgeInds.insert(it, {edgeKey, std::vector<size_t>()});
      }

      // Add this halfedge to the entry
      it->second.push_back(iHe);
    }
  }

  // Second walk through, setting twins
  for (size_t iF = 0; iF < nFacesTriangulation(); iF++) {
    for (size_t j = 0; j < 3; j++) {
      size_t iV = triangleVertexInds.getHostValue(3 * iF + j);
      size_t iVNext = triangleVertexInds.getHostValue(3 * iF + ((j + 1) % 3));
      size_t iHe = 3 * iF + j;

      std::pair<size_t, size_t> edgeKey(std::min(iV, iVNext), std::max(iV, iVNext));
      std::vector<size_t>& edgeHalfedges = edgeInds.find(edgeKey)->second;

      // Pick the first halfedge we find which is not this one
      size_t myTwin = INVALID_IND;
      for (size_t t : edgeHalfedges) {
        if (t != iHe) {
          myTwin = t;
          break;
        }
      }

      twinHalfedge[iHe] = myTwin;
    }
  }
}

void SurfaceMesh::draw() {
  if (!isEnabled()) {
    return;
  }

  render::engine->setBackfaceCull(backFacePolicy.get() == BackFacePolicy::Cull);

  // If no quantity is drawing the surface, we should draw it
  if (dominantQuantity == nullptr) {

    if (program == nullptr) {
      prepare();

      // do this now to reduce lag when picking later
      // preparePick();
    }

    // Set uniforms
    setStructureUniforms(*program);
    setSurfaceMeshUniforms(*program);
    program->setUniform("u_baseColor", getSurfaceColor());
    render::engine->setMaterialUniforms(*program, getMaterial());

    program->draw();
  }

  // Draw the quantities
  for (auto& x : quantities) {
    x.second->draw();
  }

  render::engine->setBackfaceCull(); // return to default setting

  for (auto& x : floatingQuantities) {
    x.second->draw();
  }
}

void SurfaceMesh::drawDelayed() {
  if (!isEnabled()) {
    return;
  }

  render::engine->setBackfaceCull(backFacePolicy.get() == BackFacePolicy::Cull);

  for (auto& x : quantities) {
    x.second->drawDelayed();
  }

  render::engine->setBackfaceCull(); // return to default setting

  for (auto& x : floatingQuantities) {
    x.second->drawDelayed();
  }
}

void SurfaceMesh::drawPick() {
  if (!isEnabled()) {
    return;
  }

  if (pickProgram == nullptr) {
    preparePick();
  }

  render::engine->setBackfaceCull(backFacePolicy.get() == BackFacePolicy::Cull);

  // Set uniforms
  setStructureUniforms(*pickProgram);

  if (usingSimplePick) {
    float radVal;
    switch (selectionMode.get()) {
    case MeshSelectionMode::Auto:
      radVal = 0.2;
      break;
    case MeshSelectionMode::VerticesOnly:
      radVal = 1.;
      break;
    case MeshSelectionMode::FacesOnly:
      radVal = 0.;
      break;
    }
    pickProgram->setUniform("u_vertPickRadius", radVal);
  }
  pickProgram->setDrawCount(nFacesTriangulation() * 3);

  pickProgram->draw();

  for (auto& x : quantities) {
    x.second->drawPick();
  }

  render::engine->setBackfaceCull(); // return to default setting

  for (auto& x : floatingQuantities) {
    x.second->drawPick();
  }
}

void SurfaceMesh::drawPickDelayed() {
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

void SurfaceMesh::prepare() {
  // clang-format off
  program = render::engine->requestShader( "MESH", 
      render::engine->addMaterialRules(getMaterial(),
        addSurfaceMeshRules({"SHADE_BASECOLOR"})
      )
  );
  // clang-format on

  // Populate draw buffers
  setMeshGeometryAttributes(*program);
  render::engine->setMaterial(*program, getMaterial());
}

void SurfaceMesh::preparePick() {

  switch (selectionMode.get()) {
  case MeshSelectionMode::Auto:
    usingSimplePick = !(edgesHaveBeenUsed || halfedgesHaveBeenUsed || cornersHaveBeenUsed);
    break;
  case MeshSelectionMode::VerticesOnly:
    usingSimplePick = true;
    break;
  case MeshSelectionMode::FacesOnly:
    usingSimplePick = true;
    break;
  }

  if (usingSimplePick) {
    pickProgram =
        render::engine->requestShader("MESH", addSurfaceMeshRules({"MESH_PROPAGATE_PICK_SIMPLE"}, true, false),
                                      render::ShaderReplacementDefaults::Pick);
  } else {
    pickProgram = render::engine->requestShader("MESH", addSurfaceMeshRules({"MESH_PROPAGATE_PICK"}, true, false),
                                                render::ShaderReplacementDefaults::Pick);
  }

  // Populate draw buffers
  setMeshGeometryAttributes(*pickProgram);
  setMeshPickAttributes(*pickProgram);
}

void SurfaceMesh::setMeshGeometryAttributes(render::ShaderProgram& p) {
  if (p.hasAttribute("a_vertexPositions")) {
    p.setAttribute("a_vertexPositions", triangleVertexPositions);
  }
  if (p.hasAttribute("a_vertexNormals")) {

    if (getShadeStyle() == MeshShadeStyle::Smooth) {
      p.setAttribute("a_vertexNormals", triangleVertexNormals);
    } else {
      // these aren't actually used in in the automatically-generated case, but the shader is set up in a lazy way so
      // it is still needed
      p.setAttribute("a_vertexNormals", triangleFaceNormals);
    }
  }
  if (p.hasAttribute("a_normal")) {
    p.setAttribute("a_normal", triangleFaceNormals);
  }
  if (p.hasAttribute("a_barycoord")) {
    p.setAttribute("a_barycoord", baryCoord);
  }
  if (p.hasAttribute("a_edgeIsReal")) {
    p.setAttribute("a_edgeIsReal", edgeIsReal);
  }
  if (wantsCullPosition()) {
    p.setAttribute("a_cullPos", triangleFaceCenters);
  }

  if (transparencyQuantityName != "") {
    SurfaceScalarQuantity& transparencyQ = resolveTransparencyQuantity();
    p.setAttribute("a_valueAlpha", transparencyQ.getTriangleValuesBuffer());
  }
}

void SurfaceMesh::setMeshPickAttributes(render::ShaderProgram& p) {

  // TODO in principle all of the data this shader needs is already available on the GPU via the [...]Inds attribute
  // buffers. We could move the encoding / offsetting logic to happen in a shader with some uniforms, and avoid any
  // CPU-side processing. Maybe the solution is to directly render ints?

  // make sure we have the relevant indexing data
  triangleVertexInds.ensureHostBufferPopulated();
  triangleFaceInds.ensureHostBufferPopulated();
  if (edgesHaveBeenUsed) triangleAllEdgeInds.ensureHostBufferPopulated();
  if (halfedgesHaveBeenUsed) triangleAllHalfedgeInds.ensureHostBufferPopulated();
  if (cornersHaveBeenUsed) triangleCornerInds.ensureHostBufferPopulated();

  // Pick buffers store permuted indices from the triangle*Inds buffers directly, which range in [0, *DataSize)
  // rather than [0, n*()) (e.g., on meshes with boundary where user halfedge/corner index spaces include exterior
  // elements). Only allocate ranges for element types that are in use.
  size_t nEdgesPick = edgesHaveBeenUsed ? edgeDataSize : 0;
  size_t nHalfedgesPick = halfedgesHaveBeenUsed ? halfedgeDataSize : 0;
  size_t nCornersPick = cornersHaveBeenUsed ? cornerDataSize : 0;

  // Get element indices
  size_t totalPickElements = nVertices() + nFaces() + nEdgesPick + nHalfedgesPick + nCornersPick;

  // In "local" indices, indexing elements only within this mesh, used for reading later
  facePickIndStart = nVertices();
  edgePickIndStart = facePickIndStart + nFaces();
  halfedgePickIndStart = edgePickIndStart + nEdgesPick;
  cornerPickIndStart = halfedgePickIndStart + nHalfedgesPick;
  cornerPickIndEnd = cornerPickIndStart + nCornersPick;

  // In "global" indices, indexing all elements in the scene, used to fill buffers for drawing here
  size_t pickStart = pick::requestPickBufferRange(this, totalPickElements);
  size_t vertexGlobalPickIndStart = pickStart;
  size_t faceGlobalPickIndStart = pickStart + facePickIndStart;
  size_t edgeGlobalPickIndStart = pickStart + edgePickIndStart;
  size_t halfedgeGlobalPickIndStart = pickStart + halfedgePickIndStart;
  size_t cornerGlobalPickIndStart = pickStart + cornerPickIndStart;

  // == Fill buffers
  std::vector<std::array<glm::vec3, 3>> vertexColors, halfedgeColors, cornerColors;
  std::vector<glm::vec3> faceColor;

  // Reserve space
  vertexColors.reserve(3 * nFacesTriangulation());
  faceColor.reserve(3 * nFacesTriangulation());
  if (!usingSimplePick) {
    halfedgeColors.reserve(3 * nFacesTriangulation());
    cornerColors.reserve(3 * nFacesTriangulation());
  }


  // Build all quantities in each face
  faceIndsStart.ensureHostBufferPopulated();
  size_t iFTri = 0;
  for (size_t iF = 0; iF < nFaces(); iF++) {
    size_t D = faceIndsStart.getHostValue(iF + 1) - faceIndsStart.getHostValue(iF);

    glm::vec3 fColor = pick::indToVec(iF + faceGlobalPickIndStart);

    for (size_t j = 1; (j + 1) < D; j++) {

      // == Build face & vertex index data

      // clang-format off
      std::array<glm::vec3, 3> vColor = {
        pick::indToVec(triangleVertexInds.getHostValue(3*iFTri + 0) + vertexGlobalPickIndStart),
        pick::indToVec(triangleVertexInds.getHostValue(3*iFTri + 1) + vertexGlobalPickIndStart),
        pick::indToVec(triangleVertexInds.getHostValue(3*iFTri + 2) + vertexGlobalPickIndStart),
      };
      // clang-format on

      for (int j = 0; j < 3; j++) {
        faceColor.push_back(fColor);
        vertexColors.push_back(vColor);
      }

      // Second half does halfedges/edges/corners, not used for simple mode
      if (usingSimplePick) {
        iFTri++;
        continue;
      }


      // Fill the halfedge buffer with edge or halfedge data, depending on which are in use
      // In the pick function we will use the halfedge to look up the edge if needed
      // (this is an optimization to use one less array of values, because we hit implementation limits in the shader)

      // == Build edge index data, if needed

      if (!usingSimplePick) {
        if (edgesHaveBeenUsed || halfedgesHaveBeenUsed) {

          const uint32_t* eDataVec = (edgesHaveBeenUsed && !halfedgesHaveBeenUsed) ? triangleAllEdgeInds.begin()
                                                                                   : triangleAllHalfedgeInds.begin();
          size_t offset =
              (edgesHaveBeenUsed && !halfedgesHaveBeenUsed) ? edgeGlobalPickIndStart : halfedgeGlobalPickIndStart;

          // clang-format off
        std::array<glm::vec3, 3> eColor = {
          fColor,
          pick::indToVec(eDataVec[9*iFTri + 1] + offset),
          fColor
        };
          // clang-format on
          if (j == 1) eColor[0] = pick::indToVec(eDataVec[9 * iFTri + 0] + offset);
          if (j + 2 == D) eColor[2] = pick::indToVec(eDataVec[9 * iFTri + 2] + offset);

          for (int j = 0; j < 3; j++) halfedgeColors.push_back(eColor);
        } else {
          for (int j = 0; j < 3; j++) halfedgeColors.push_back({fColor, fColor, fColor});
        }
      }

      // == Build corner index data, if needed

      if (!usingSimplePick) {
        if (cornersHaveBeenUsed) {
          // clang-format off
        std::array<glm::vec3, 3> cColor = {
          pick::indToVec(triangleCornerInds.getHostValue(3*iFTri + 0) + cornerGlobalPickIndStart),
          pick::indToVec(triangleCornerInds.getHostValue(3*iFTri + 1) + cornerGlobalPickIndStart),
          pick::indToVec(triangleCornerInds.getHostValue(3*iFTri + 2) + cornerGlobalPickIndStart),
        };
          // clang-format on
          for (int j = 0; j < 3; j++) cornerColors.push_back(cColor);
        } else {
          for (int j = 0; j < 3; j++) cornerColors.push_back({vColor[0], vColor[1], vColor[2]});
        }
      }

      iFTri++;
    }
  }

  // == Store data in buffers

  pickProgram->setAttribute("a_vertexColors", vertexColors);
  pickProgram->setAttribute("a_faceColor", faceColor);
  if (!usingSimplePick) {
    pickProgram->setAttribute("a_halfedgeColors", halfedgeColors);
    pickProgram->setAttribute("a_cornerColors", cornerColors);
  }
}


std::vector<std::string> SurfaceMesh::addSurfaceMeshRules(std::vector<std::string> initRules, bool withMesh,
                                                          bool withSurfaceShade) {
  initRules = addStructureRules(initRules);

  if (withMesh) {
    initRules = swapRule(initRules, "GENERATE_VIEW_POS", "MESH_PROPAGATE_VIEW_POS");

    if (withSurfaceShade) {
      // rules that only get used when we're shading the surface of the mesh
      if (getEdgeWidth() > 0) {
        initRules.push_back("MESH_WIREFRAME_FROM_BARY");
        initRules.push_back("MESH_WIREFRAME");
      }

      if (shadeStyle.get() == MeshShadeStyle::TriFlat) {
        if (!hasRule(initRules, "MESH_PROPAGATE_VIEW_POS")) {
          initRules.push_back("MESH_PROPAGATE_VIEW_POS");
        }
        initRules.push_back("MESH_COMPUTE_SHADE_NORMAL_FROM_VIEW_POS");
      }

      if (backFacePolicy.get() == BackFacePolicy::Different) {
        initRules.push_back("MESH_BACKFACE_DARKEN");
      }
      if (backFacePolicy.get() == BackFacePolicy::Custom) {
        initRules.push_back("MESH_BACKFACE_DIFFERENT");
      }
    }

    if (backFacePolicy.get() == BackFacePolicy::Identical) {
      initRules.push_back("MESH_BACKFACE_NORMAL_FLIP");
    }

    if (backFacePolicy.get() == BackFacePolicy::Different) {
      initRules.push_back("MESH_BACKFACE_NORMAL_FLIP");
    }

    if (backFacePolicy.get() == BackFacePolicy::Custom) {
      initRules.push_back("MESH_BACKFACE_NORMAL_FLIP");
    }

    if (wantsCullPosition()) {
      initRules.push_back("MESH_PROPAGATE_CULLPOS");
    }

    if (transparencyQuantityName != "") {
      initRules.push_back("MESH_PROPAGATE_VALUEALPHA");
    }
  }
  return initRules;
}

void SurfaceMesh::setSurfaceMeshUniforms(render::ShaderProgram& p) {
  if (getEdgeWidth() > 0) {
    p.setUniform("u_edgeWidth", getEdgeWidth() * render::engine->getCurrentPixelScaling());
    p.setUniform("u_edgeColor", getEdgeColor());
  }
  if (backFacePolicy.get() == BackFacePolicy::Custom) {
    p.setUniform("u_backfaceColor", getBackFaceColor());
  }
  p.setDrawCount(nFacesTriangulation() * 3);
}


void SurfaceMesh::buildPickUI(const PickResult& rawResult) {

  SurfaceMeshPickResult result = interpretPickResult(rawResult);

  switch (result.elementType) {
  case MeshElement::VERTEX: {
    buildVertexInfoGui(result);
    break;
  }
  case MeshElement::FACE: {
    buildFaceInfoGui(result);
    break;
  }
  case MeshElement::EDGE: {
    buildEdgeInfoGui(result);
    break;
  }
  case MeshElement::HALFEDGE: {
    buildHalfedgeInfoGui(result);

    // Also build the edge gui while we're here
    if (edgesHaveBeenUsed) {
      // do the edge one too (see note in pick buffer filler)
      uint32_t halfedgeInd = result.index;
      if (halfedgeInd >= halfedgeEdgeCorrespondence.size() ||
          halfedgeEdgeCorrespondence[halfedgeInd] == std::numeric_limits<uint32_t>::max()) {
        exception("problem with halfedge edge indices");
      }
      uint32_t edgeInd = halfedgeEdgeCorrespondence[halfedgeInd];

      // construct a pick result for the edge
      SurfaceMeshPickResult edgePickResult = result;
      edgePickResult.elementType = MeshElement::EDGE;
      edgePickResult.index = edgeInd;

      ImGui::NewLine();
      buildEdgeInfoGui(edgePickResult);
    }

    break;
  }
  case MeshElement::CORNER: {
    buildCornerInfoGui(result);
    break;
  }
  };
}

IndexLabelQuantity* SurfaceMesh::addVertexIndexLabels(std::string name) {
  IndexLabelQuantity* q = addIndexLabelQuantity(name, vertexPositions);
  q->setEnabled(true);
  return q;
}


glm::vec2 SurfaceMesh::projectToScreenSpace(glm::vec3 coord) {

  glm::mat4 viewMat = getModelView();
  glm::mat4 projMat = view::getCameraPerspectiveMatrix();
  glm::vec4 coord4(coord.x, coord.y, coord.z, 1.0);
  glm::vec4 screenPoint = projMat * viewMat * coord4;

  return glm::vec2{screenPoint.x, screenPoint.y} / screenPoint.w;
}

void SurfaceMesh::buildVertexInfoGui(const SurfaceMeshPickResult& result) {
  size_t vInd = result.index;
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
    SurfaceMeshQuantity* q = static_cast<SurfaceMeshQuantity*>(x.second.get());
    q->buildVertexInfoGUI(vInd);
  }

  ImGui::Indent(-20.);
  ImGui::Columns(1);
}

void SurfaceMesh::buildFaceInfoGui(const SurfaceMeshPickResult& result) {
  size_t fInd = result.index;
  size_t displayInd = fInd;
  ImGui::TextUnformatted(("Face #" + std::to_string(displayInd)).c_str());

  if (result.baryCoords != glm::vec3{-1., -1., -1.}) {
    ImGui::Text("selected barycoords = <%.3f, %.3f, %.3f>", result.baryCoords.x, result.baryCoords.y,
                result.baryCoords.z);
  }

  ImGui::Spacing();
  ImGui::Spacing();
  ImGui::Spacing();
  ImGui::Indent(20.);

  // Build GUI to show the quantities
  ImGui::Columns(2);
  ImGui::SetColumnWidth(0, ImGui::GetWindowWidth() / 3);
  for (auto& x : quantities) {
    SurfaceMeshQuantity* q = static_cast<SurfaceMeshQuantity*>(x.second.get());
    q->buildFaceInfoGUI(fInd);
  }

  ImGui::Indent(-20.);
  ImGui::Columns(1);
}

void SurfaceMesh::buildEdgeInfoGui(const SurfaceMeshPickResult& result) {
  // Note: permutation was already applied in computeTriangleAllEdgeInds
  size_t eInd = result.index;
  size_t displayInd = eInd;
  ImGui::TextUnformatted(("Edge #" + std::to_string(displayInd)).c_str());

  ImGui::Spacing();
  ImGui::Spacing();
  ImGui::Spacing();
  ImGui::Indent(20.);

  // Build GUI to show the quantities
  ImGui::Columns(2);
  ImGui::SetColumnWidth(0, ImGui::GetWindowWidth() / 3);
  for (auto& x : quantities) {
    SurfaceMeshQuantity* q = static_cast<SurfaceMeshQuantity*>(x.second.get());
    q->buildEdgeInfoGUI(eInd);
  }

  ImGui::Indent(-20.);
  ImGui::Columns(1);
}

void SurfaceMesh::buildHalfedgeInfoGui(const SurfaceMeshPickResult& result) {
  // Note: permutation was already applied in computeTriangleAllHalfedgeInds
  size_t heInd = result.index;
  size_t displayInd = heInd;
  ImGui::TextUnformatted(("Halfedge #" + std::to_string(displayInd)).c_str());

  ImGui::Spacing();
  ImGui::Spacing();
  ImGui::Spacing();
  ImGui::Indent(20.);

  // Build GUI to show the quantities
  ImGui::Columns(2);
  ImGui::SetColumnWidth(0, ImGui::GetWindowWidth() / 3);
  for (auto& x : quantities) {
    SurfaceMeshQuantity* q = static_cast<SurfaceMeshQuantity*>(x.second.get());
    q->buildHalfedgeInfoGUI(heInd);
  }

  ImGui::Indent(-20.);
  ImGui::Columns(1);
}

void SurfaceMesh::buildCornerInfoGui(const SurfaceMeshPickResult& result) {
  // Note: permutation was already applied in computeTriangleCornerInds
  size_t cInd = result.index;
  size_t displayInd = cInd;
  ImGui::TextUnformatted(("Corner #" + std::to_string(displayInd)).c_str());

  ImGui::Spacing();
  ImGui::Spacing();
  ImGui::Spacing();
  ImGui::Indent(20.);

  // Build GUI to show the quantities
  ImGui::Columns(2);
  ImGui::SetColumnWidth(0, ImGui::GetWindowWidth() / 3);
  for (auto& x : quantities) {
    SurfaceMeshQuantity* q = static_cast<SurfaceMeshQuantity*>(x.second.get());
    q->buildCornerInfoGUI(cInd);
  }

  ImGui::Indent(-20.);
  ImGui::Columns(1);
}


void SurfaceMesh::buildCustomUI() {

  // Print stats
  long long int nVertsL = static_cast<long long int>(nVertices());
  long long int nFacesL = static_cast<long long int>(nFaces());
  ImGui::Text("#verts: %lld  #faces: %lld", nVertsL, nFacesL);

  { // Colors
    if (ImGui::ColorEdit3("Color", &surfaceColor.get()[0], ImGuiColorEditFlags_NoInputs))
      setSurfaceColor(surfaceColor.get());
    ImGui::SameLine();
  }


  { // Flat shading or smooth shading?
    ImGui::SameLine();
    ImGui::PushItemWidth(85 * options::uiScale);

    auto styleName = [](const MeshShadeStyle& m) -> std::string {
      switch (m) {
      case MeshShadeStyle::Smooth:
        return "Smooth";
      case MeshShadeStyle::Flat:
        return "Flat";
      case MeshShadeStyle::TriFlat:
        return "Tri Flat";
      }
      return "";
    };

    if (ImGui::BeginCombo("##Mode", styleName(getShadeStyle()).c_str())) {
      for (MeshShadeStyle s : {MeshShadeStyle::Flat, MeshShadeStyle::Smooth, MeshShadeStyle::TriFlat}) {
        std::string sName = styleName(s);
        if (ImGui::Selectable(sName.c_str(), getShadeStyle() == s)) {
          setShadeStyle(s);
        }
      }
      ImGui::EndCombo();
    }

    ImGui::PopItemWidth();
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
        // slider is dragged---otherwise we repopulate the buffer on every change, which mostly works fine. This is a
        // lazy solution instead of better state/buffer management. setEdgeWidth(getEdgeWidth());
        edgeWidth.manuallyChanged();
        requestRedraw();
      }
      ImGui::PopItemWidth();
    }
    ImGui::PopItemWidth();
  }


  { // Backface color (only visible if policy is selected)
    if (backFacePolicy.get() == BackFacePolicy::Custom) {
      if (ImGui::ColorEdit3("Backface Color", &backFaceColor.get()[0], ImGuiColorEditFlags_NoInputs))
        setBackFaceColor(backFaceColor.get());
    }
  }
}


IndexLabelQuantity* SurfaceMesh::addFaceIndexLabels(std::string name) {
  IndexLabelQuantity* q = addIndexLabelQuantity(name, faceCenters);
  q->setColor(altIndexLabelColor());
  q->setEnabled(true);
  return q;
}

void SurfaceMesh::buildCustomOptionsUI() {
  if (ImGui::BeginMenu("Index Labels")) {
    buildIndexLabelsMenuItem(*this, "Vertices", "vertex index labels", [&]() { addVertexIndexLabels(); });
    buildIndexLabelsMenuItem(*this, "Faces", "face index labels", [&]() { addFaceIndexLabels(); });
    ImGui::EndMenu();
  }

  if (render::buildMaterialOptionsGui(material.get())) {
    material.manuallyChanged();
    setMaterial(material.get()); // trigger the other updates that happen on set()
  }

  // backfaces
  if (ImGui::BeginMenu("Back Face Policy")) {
    if (ImGui::MenuItem("identical shading", NULL, backFacePolicy.get() == BackFacePolicy::Identical))
      setBackFacePolicy(BackFacePolicy::Identical);
    if (ImGui::MenuItem("different shading", NULL, backFacePolicy.get() == BackFacePolicy::Different))
      setBackFacePolicy(BackFacePolicy::Different);
    if (ImGui::MenuItem("custom shading", NULL, backFacePolicy.get() == BackFacePolicy::Custom))
      setBackFacePolicy(BackFacePolicy::Custom);
    if (ImGui::MenuItem("cull", NULL, backFacePolicy.get() == BackFacePolicy::Cull))
      setBackFacePolicy(BackFacePolicy::Cull);
    ImGui::EndMenu();
  }

  // transparency quantity
  if (ImGui::BeginMenu("Per-Element Transparency")) {

    if (ImGui::MenuItem("none", nullptr, transparencyQuantityName == "")) clearTransparencyQuantity();
    ImGui::Separator();

    for (auto& q : quantities) {
      SurfaceScalarQuantity* scalarQ = dynamic_cast<SurfaceScalarQuantity*>(q.second.get());
      if (scalarQ != nullptr) {
        if (scalarQ->definedOn == "vertex" || scalarQ->definedOn == "face" || scalarQ->definedOn == "corner") {

          if (ImGui::MenuItem(scalarQ->name.c_str(), nullptr, transparencyQuantityName == scalarQ->name))
            setTransparencyQuantity(scalarQ);
        }
      }
    }
    ImGui::EndMenu();
  }

  // Selection mode
  if (ImGui::BeginMenu("Selection Mode")) {
    if (ImGui::MenuItem("auto", NULL, selectionMode.get() == MeshSelectionMode::Auto))
      setSelectionMode(MeshSelectionMode::Auto);
    if (ImGui::MenuItem("vertices only", NULL, selectionMode.get() == MeshSelectionMode::VerticesOnly))
      setSelectionMode(MeshSelectionMode::VerticesOnly);
    if (ImGui::MenuItem("faces only", NULL, selectionMode.get() == MeshSelectionMode::FacesOnly))
      setSelectionMode(MeshSelectionMode::FacesOnly);

    ImGui::Separator();


    if (ImGui::BeginMenu("Add to auto")) {

      std::string edgeMsg = "edges";
      bool edgeSelectionAllowed = !edgePerm.empty();
      if (!edgeSelectionAllowed) {
        edgeMsg += " [must set edge indices]";
      }
      if (ImGui::MenuItem(edgeMsg.c_str(), NULL, edgesHaveBeenUsed, edgeSelectionAllowed)) {
        markEdgesAsUsed();
      }
      if (ImGui::MenuItem("halfedges", NULL, halfedgesHaveBeenUsed)) {
        markHalfedgesAsUsed();
      }
      if (ImGui::MenuItem("corners", NULL, cornersHaveBeenUsed)) {
        markCornersAsUsed();
      }

      ImGui::EndMenu();
    }

    ImGui::EndMenu();
  }
}

void SurfaceMesh::refresh() {
  program.reset();
  pickProgram.reset();
  requestRedraw();
  Structure::refresh(); // call base class version, which refreshes quantities
}

void SurfaceMesh::updateObjectSpaceBounds() {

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

std::string SurfaceMesh::typeName() { return structureTypeName; }

SurfaceMeshPickResult SurfaceMesh::interpretPickResult(const PickResult& rawResult) {

  if (rawResult.structure != this) {
    // caller must ensure that the PickResult belongs to this structure
    // by checking the structure pointer or name
    exception("called interpretPickResult(), but the pick result is not from this structure");
  }

  SurfaceMeshPickResult result;

  if (rawResult.localIndex < facePickIndStart) {
    // Vertex pick
    result.elementType = MeshElement::VERTEX;
    result.index = rawResult.localIndex;
  } else if (rawResult.localIndex < edgePickIndStart) {
    // Face pick
    result.elementType = MeshElement::FACE;
    result.index = rawResult.localIndex - facePickIndStart;

    // TODO barycoords
    faceIndsStart.ensureHostBufferPopulated();
    size_t iStart = faceIndsStart.getHostValue(result.index);
    size_t D = faceIndsStart.getHostValue(result.index + 1) - iStart;
    if (D == 3) {

      // gather values and project onto plane
      faceIndsEntries.ensureHostBufferPopulated();
      uint32_t vA = faceIndsEntries.getHostValue(iStart);
      uint32_t vB = faceIndsEntries.getHostValue(iStart + 1);
      uint32_t vC = faceIndsEntries.getHostValue(iStart + 2);
      glm::vec3 pA = vertexPositions.getValue(vA);
      glm::vec3 pB = vertexPositions.getValue(vB);
      glm::vec3 pC = vertexPositions.getValue(vC);
      glm::vec3 normal = glm::normalize(glm::cross(pB - pA, pC - pA));
      glm::vec3 x = projectToPlane(worldToObjectPosition(rawResult.position), normal, pA);

      // compute barycentric coordinates as ratio of signed areas
      float areaABC = signedTriangleArea(normal, pA, pB, pC);
      float areaXBC = signedTriangleArea(normal, x, pB, pC);
      float areaXCA = signedTriangleArea(normal, x, pC, pA);
      float areaXAB = signedTriangleArea(normal, x, pA, pB);
      glm::vec3 barycoord{areaXBC / areaABC, areaXCA / areaABC, areaXAB / areaABC};
      result.baryCoords = barycoord;
    }

  } else if (rawResult.localIndex < halfedgePickIndStart) {
    // Edge pick
    result.elementType = MeshElement::EDGE;
    result.index = rawResult.localIndex - edgePickIndStart;


  } else if (rawResult.localIndex < cornerPickIndStart) {
    // Halfedge pick
    result.elementType = MeshElement::HALFEDGE;
    result.index = rawResult.localIndex - halfedgePickIndStart;

  } else if (rawResult.localIndex < cornerPickIndEnd) {
    // Corner pick
    result.elementType = MeshElement::CORNER;
    result.index = rawResult.localIndex - cornerPickIndStart;
  } else {
    exception("Bad pick index in surface mesh");
  }

  return result;
}

long long int SurfaceMesh::selectVertex() {

  // Make sure we can see edges
  float oldEdgeWidth = getEdgeWidth();
  setEdgeWidth(1.);

  // Make sure we can see the mesh
  this->setEnabled(true);

  // Allow picking vertices only
  MeshSelectionMode oldSelectionMode = getSelectionMode();
  setSelectionMode(MeshSelectionMode::VerticesOnly);

  long long int returnVertInd = -1;

  // ImGui internally swaps cmd/ctrl on macOS
#ifdef __APPLE__
  std::string selectMessage = "Hold cmd and left-click on the mesh to select a vertex";
#else
  std::string selectMessage = "Hold ctrl and left-click on the mesh to select a vertex";
#endif

  // Register the callback which creates the UI and does the hard work
  auto focusedPopupUI = [&]() {
    { // Create a window with instruction and a close button.
      static bool showWindow = true;
      ImGui::SetNextWindowSize(ImVec2(400, 0), ImGuiCond_Once);
      ImGui::Begin("Select vertex", &showWindow);

      ImGui::PushItemWidth(300 * options::uiScale);
      ImGui::TextUnformatted(selectMessage.c_str());
      ImGui::NewLine();

      // Choose by number
      ImGui::PushItemWidth(100 * options::uiScale);
      ImGui::TextUnformatted("Or, select by index");
      static int iV = -1;
      ImGui::InputInt("vertex index", &iV, 0);
      if (ImGui::Button("Select")) {
        if (iV >= 0 && (size_t)iV < nVertices()) {
          returnVertInd = iV;
          popContext();
        }
      }
      ImGui::PopItemWidth();

      ImGui::NewLine();
      if (ImGui::Button("Abort")) {
        popContext();
      }

      ImGui::End();
    }

    ImGuiIO& io = ImGui::GetIO();
    if (io.KeyCtrl && !io.WantCaptureMouse && ImGui::IsMouseClicked(0)) {

      ImVec2 p = ImGui::GetMousePos();
      PickResult pickResult = pickAtScreenCoords(glm::vec2{p.x, p.y});

      if (pickResult.structure == this) {

        SurfaceMeshPickResult surfacePickResult = interpretPickResult(pickResult);

        if (surfacePickResult.elementType == MeshElement::VERTEX) {
          returnVertInd = surfacePickResult.index;
          popContext();
        }
      }
    }
  };

  // Pass control to the context we just created
  pushContext(focusedPopupUI);

  // Restore the old settings
  setEdgeWidth(oldEdgeWidth);
  setSelectionMode(oldSelectionMode);

  return returnVertInd;
}

void SurfaceMesh::setTransparencyQuantity(SurfaceScalarQuantity* quantity) { setTransparencyQuantity(quantity->name); }

void SurfaceMesh::setTransparencyQuantity(std::string name) {
  transparencyQuantityName = name;
  resolveTransparencyQuantity(); // do it once, just so we fail fast if it doesn't exist

  // if transparency is disabled, enable it
  if (options::transparencyMode == TransparencyMode::None) {
    options::transparencyMode = TransparencyMode::Pretty;
  }

  refresh();
}

void SurfaceMesh::clearTransparencyQuantity() {
  transparencyQuantityName = "";
  refresh();
}

SurfaceScalarQuantity& SurfaceMesh::resolveTransparencyQuantity() {
  SurfaceScalarQuantity* transparencyScalarQ = nullptr;
  SurfaceMeshQuantity* anyQ = getStructureQuantity<SurfaceMeshQuantity>(transparencyQuantityName);
  if (anyQ != nullptr) {
    transparencyScalarQ = dynamic_cast<SurfaceScalarQuantity*>(anyQ);
    if (transparencyScalarQ == nullptr) {
      exception("Cannot populate per-element transparency from quantity [" + name + "], it is not a scalar quantity");
    }

    if (!(transparencyScalarQ->definedOn == "vertex" || transparencyScalarQ->definedOn == "face" ||
          transparencyScalarQ->definedOn == "corner")) {
      exception("Cannot populate per-element transparency from quantity [" + name +
                "], only vertex, face, and corner quantities are supported");
    }

  } else {
    exception("Cannot populate per-element transparency from quantity [" + name + "], it does not exist");
  }

  return *transparencyScalarQ;
}

void SurfaceMesh::markEdgesAsUsed() {
  if (edgesHaveBeenUsed) return;
  // immediately compute edge-related connectivity info, and also repopulate the pick buffer so edges can be picked
  computeTriangleAllEdgeInds(); // may throw, so only set the flag once it has succeeded
  edgesHaveBeenUsed = true;
  pickProgram.reset();
}

void SurfaceMesh::markHalfedgesAsUsed() {
  if (halfedgesHaveBeenUsed) return;
  halfedgesHaveBeenUsed = true;
  // repopulate the pick buffer so halfedges can be picked
  pickProgram.reset();
}

void SurfaceMesh::markCornersAsUsed() {
  if (cornersHaveBeenUsed) return;
  cornersHaveBeenUsed = true;
  // repopulate the pick buffer so corners can be picked
  pickProgram.reset();
}

// === Option getters and setters

// DEPRECATED!
SurfaceMesh* SurfaceMesh::setSmoothShade(bool isSmooth) {
  if (isSmooth) {
    return setShadeStyle(MeshShadeStyle::Smooth);
  } else {
    return setShadeStyle(MeshShadeStyle::Flat);
  }
}
// DEPRECATED!
bool SurfaceMesh::isSmoothShade() { return getShadeStyle() == MeshShadeStyle::Smooth; }

SurfaceMesh* SurfaceMesh::setBackFaceColor(glm::vec3 val) {
  backFaceColor.set(val);
  requestRedraw();
  return this;
}

glm::vec3 SurfaceMesh::getBackFaceColor() { return backFaceColor.get(); }

SurfaceMesh* SurfaceMesh::setSurfaceColor(glm::vec3 val) {
  surfaceColor = val;
  requestRedraw();
  return this;
}
glm::vec3 SurfaceMesh::getSurfaceColor() { return surfaceColor.get(); }

SurfaceMesh* SurfaceMesh::setEdgeColor(glm::vec3 val) {
  edgeColor = val;
  requestRedraw();
  return this;
}
glm::vec3 SurfaceMesh::getEdgeColor() { return edgeColor.get(); }

SurfaceMesh* SurfaceMesh::setMaterial(std::string m) {
  material = m;
  refresh(); // (serves the purpose of re-initializing everything, though this is a bit overkill)
  requestRedraw();
  return this;
}
std::string SurfaceMesh::getMaterial() { return material.get(); }

SurfaceMesh* SurfaceMesh::setEdgeWidth(double newVal) {
  edgeWidth = newVal;
  refresh();
  requestRedraw();
  return this;
}
double SurfaceMesh::getEdgeWidth() { return edgeWidth.get(); }

SurfaceMesh* SurfaceMesh::setBackFacePolicy(BackFacePolicy newPolicy) {
  backFacePolicy = newPolicy;
  refresh();
  requestRedraw();
  return this;
}
BackFacePolicy SurfaceMesh::getBackFacePolicy() { return backFacePolicy.get(); }

SurfaceMesh* SurfaceMesh::setShadeStyle(MeshShadeStyle newStyle) {
  shadeStyle = newStyle;
  refresh();
  requestRedraw();
  return this;
}
MeshShadeStyle SurfaceMesh::getShadeStyle() { return shadeStyle.get(); }

SurfaceMesh* SurfaceMesh::setSelectionMode(MeshSelectionMode newMode) {
  selectionMode = newMode;
  refresh();
  requestRedraw();
  return this;
}
MeshSelectionMode SurfaceMesh::getSelectionMode() { return selectionMode.get(); }

// === Quantity adders


SurfaceVertexColorQuantity* SurfaceMesh::addVertexColorQuantityImpl(std::string name,
                                                                    const std::vector<glm::vec3>& colors) {
  checkForQuantityWithNameAndDeleteOrError(name);
  SurfaceVertexColorQuantity* q = new SurfaceVertexColorQuantity(name, *this, colors);
  addQuantity(q);
  return q;
}

SurfaceFaceColorQuantity* SurfaceMesh::addFaceColorQuantityImpl(std::string name,
                                                                const std::vector<glm::vec3>& colors) {
  checkForQuantityWithNameAndDeleteOrError(name);
  SurfaceFaceColorQuantity* q = new SurfaceFaceColorQuantity(name, *this, colors);
  addQuantity(q);
  return q;
}

SurfaceTextureColorQuantity*
SurfaceMesh::addTextureColorQuantityImpl(std::string name, SurfaceParameterizationQuantity& param, size_t dimX,
                                         size_t dimY, const std::vector<glm::vec3>& colors, ImageOrigin imageOrigin) {
  checkForQuantityWithNameAndDeleteOrError(name);
  SurfaceTextureColorQuantity* q = new SurfaceTextureColorQuantity(name, *this, param, dimX, dimY, colors, imageOrigin);
  addQuantity(q);
  return q;
}

SurfaceVertexScalarQuantity* SurfaceMesh::addVertexDistanceQuantityImpl(std::string name,
                                                                        const std::vector<float>& data) {
  checkForQuantityWithNameAndDeleteOrError(name);
  SurfaceVertexScalarQuantity* q = new SurfaceVertexScalarQuantity(name, data, *this, DataType::MAGNITUDE);

  q->setIsolinesEnabled(true);
  q->setIsolineWidth(0.02, true);

  addQuantity(q);
  return q;
}

SurfaceVertexScalarQuantity* SurfaceMesh::addVertexSignedDistanceQuantityImpl(std::string name,
                                                                              const std::vector<float>& data) {
  checkForQuantityWithNameAndDeleteOrError(name);
  SurfaceVertexScalarQuantity* q = new SurfaceVertexScalarQuantity(name, data, *this, DataType::SYMMETRIC);

  q->setIsolinesEnabled(true);
  q->setIsolineWidth(0.02, true);

  addQuantity(q);
  return q;
}

SurfaceCornerParameterizationQuantity*
SurfaceMesh::addParameterizationQuantityImpl(std::string name, const std::vector<glm::vec2>& coords,
                                             ParamCoordsType type) {
  checkForQuantityWithNameAndDeleteOrError(name);
  SurfaceCornerParameterizationQuantity* q =
      new SurfaceCornerParameterizationQuantity(name, *this, coords, type, ParamVizStyle::CHECKER);
  addQuantity(q);
  markCornersAsUsed();
  return q;
}

SurfaceVertexParameterizationQuantity*
SurfaceMesh::addVertexParameterizationQuantityImpl(std::string name, const std::vector<glm::vec2>& coords,
                                                   ParamCoordsType type) {
  checkForQuantityWithNameAndDeleteOrError(name);
  SurfaceVertexParameterizationQuantity* q =
      new SurfaceVertexParameterizationQuantity(name, *this, coords, type, ParamVizStyle::CHECKER);
  addQuantity(q);

  return q;
}

SurfaceVertexParameterizationQuantity*
SurfaceMesh::addLocalParameterizationQuantityImpl(std::string name, const std::vector<glm::vec2>& coords,
                                                  ParamCoordsType type) {
  checkForQuantityWithNameAndDeleteOrError(name);
  SurfaceVertexParameterizationQuantity* q =
      new SurfaceVertexParameterizationQuantity(name, *this, coords, type, ParamVizStyle::LOCAL_CHECK);
  addQuantity(q);

  return q;
}

SurfaceVertexScalarQuantity* SurfaceMesh::addVertexScalarQuantityImpl(std::string name, const std::vector<float>& data,
                                                                      DataType type) {
  checkForQuantityWithNameAndDeleteOrError(name);
  SurfaceVertexScalarQuantity* q = new SurfaceVertexScalarQuantity(name, data, *this, type);
  addQuantity(q);
  return q;
}

SurfaceFaceScalarQuantity* SurfaceMesh::addFaceScalarQuantityImpl(std::string name, const std::vector<float>& data,
                                                                  DataType type) {
  checkForQuantityWithNameAndDeleteOrError(name);
  SurfaceFaceScalarQuantity* q = new SurfaceFaceScalarQuantity(name, data, *this, type);
  addQuantity(q);
  return q;
}


SurfaceEdgeScalarQuantity* SurfaceMesh::addEdgeScalarQuantityImpl(std::string name, const std::vector<float>& data,
                                                                  DataType type) {
  checkForQuantityWithNameAndDeleteOrError(name);
  SurfaceEdgeScalarQuantity* q = new SurfaceEdgeScalarQuantity(name, data, *this, type);
  addQuantity(q);
  markEdgesAsUsed();
  return q;
}

SurfaceHalfedgeScalarQuantity*
SurfaceMesh::addHalfedgeScalarQuantityImpl(std::string name, const std::vector<float>& data, DataType type) {
  checkForQuantityWithNameAndDeleteOrError(name);
  SurfaceHalfedgeScalarQuantity* q = new SurfaceHalfedgeScalarQuantity(name, data, *this, type);
  addQuantity(q);
  markHalfedgesAsUsed();
  return q;
}

SurfaceCornerScalarQuantity* SurfaceMesh::addCornerScalarQuantityImpl(std::string name, const std::vector<float>& data,
                                                                      DataType type) {
  checkForQuantityWithNameAndDeleteOrError(name);
  SurfaceCornerScalarQuantity* q = new SurfaceCornerScalarQuantity(name, data, *this, type);
  addQuantity(q);
  markCornersAsUsed();
  return q;
}


SurfaceTextureScalarQuantity* SurfaceMesh::addTextureScalarQuantityImpl(std::string name,
                                                                        SurfaceParameterizationQuantity& param,
                                                                        size_t dimX, size_t dimY,
                                                                        const std::vector<float>& data,
                                                                        ImageOrigin imageOrigin, DataType type) {
  checkForQuantityWithNameAndDeleteOrError(name);
  SurfaceTextureScalarQuantity* q =
      new SurfaceTextureScalarQuantity(name, *this, param, dimX, dimY, data, imageOrigin, type);
  addQuantity(q);
  return q;
}

SurfaceVertexVectorQuantity* SurfaceMesh::addVertexVectorQuantityImpl(std::string name,
                                                                      const std::vector<glm::vec3>& vectors,
                                                                      VectorType vectorType) {
  checkForQuantityWithNameAndDeleteOrError(name);
  SurfaceVertexVectorQuantity* q = new SurfaceVertexVectorQuantity(name, vectors, *this, vectorType);
  addQuantity(q);
  return q;
}

SurfaceFaceVectorQuantity*
SurfaceMesh::addFaceVectorQuantityImpl(std::string name, const std::vector<glm::vec3>& vectors, VectorType vectorType) {

  checkForQuantityWithNameAndDeleteOrError(name);
  SurfaceFaceVectorQuantity* q = new SurfaceFaceVectorQuantity(name, vectors, *this, vectorType);
  addQuantity(q);
  return q;
}

SurfaceFaceTangentVectorQuantity* SurfaceMesh::addFaceTangentVectorQuantityImpl(std::string name,
                                                                                const std::vector<glm::vec2>& vectors,
                                                                                const std::vector<glm::vec3>& basisX,
                                                                                const std::vector<glm::vec3>& basisY,
                                                                                int nSym, VectorType vectorType) {

  checkForQuantityWithNameAndDeleteOrError(name);
  SurfaceFaceTangentVectorQuantity* q =
      new SurfaceFaceTangentVectorQuantity(name, vectors, basisX, basisY, *this, nSym, vectorType);
  addQuantity(q);
  return q;
}


SurfaceVertexTangentVectorQuantity*
SurfaceMesh::addVertexTangentVectorQuantityImpl(std::string name, const std::vector<glm::vec2>& vectors,
                                                const std::vector<glm::vec3>& basisX,
                                                const std::vector<glm::vec3>& basisY, int nSym, VectorType vectorType) {
  checkForQuantityWithNameAndDeleteOrError(name);
  SurfaceVertexTangentVectorQuantity* q =
      new SurfaceVertexTangentVectorQuantity(name, vectors, basisX, basisY, *this, nSym, vectorType);
  addQuantity(q);
  return q;
}

// Orientations is `true` if the canonical orientation of the edge points from the lower-indexed vertex to the
// higher-indexed vertex, and `false` otherwise.
SurfaceOneFormTangentVectorQuantity*
SurfaceMesh::addOneFormTangentVectorQuantityImpl(std::string name, const std::vector<float>& data,
                                                 const std::vector<char>& orientations) {
  checkForQuantityWithNameAndDeleteOrError(name);
  SurfaceOneFormTangentVectorQuantity* q = new SurfaceOneFormTangentVectorQuantity(name, data, orientations, *this);
  addQuantity(q);
  markEdgesAsUsed();
  return q;
}

SurfaceParameterizationQuantity* SurfaceMesh::getParameterization(std::string name) {
  Quantity* newQ = this->getQuantity(name);
  SurfaceParameterizationQuantity* param = dynamic_cast<SurfaceParameterizationQuantity*>(newQ);
  if (param == nullptr) {
    exception("No parameterization quantity named " + name + " found on surface mesh " + this->getName());
  }
  return param;
}


SurfaceMeshQuantity::SurfaceMeshQuantity(std::string name, SurfaceMesh& parentStructure, bool dominates)
    : Quantity(name, parentStructure, dominates), parent(parentStructure) {}
void SurfaceMeshQuantity::buildVertexInfoGUI(size_t vInd) {}
void SurfaceMeshQuantity::buildFaceInfoGUI(size_t fInd) {}
void SurfaceMeshQuantity::buildEdgeInfoGUI(size_t eInd) {}
void SurfaceMeshQuantity::buildHalfedgeInfoGUI(size_t heInd) {}
void SurfaceMeshQuantity::buildCornerInfoGUI(size_t cInd) {}

} // namespace polyscope
