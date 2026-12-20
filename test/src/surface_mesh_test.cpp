// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run

#include "polyscope_test.h"

// ============================================================
// =============== Surface mesh tests
// ============================================================


TEST_F(PolyscopeTest, ShowSurfaceMesh) {
  auto psMesh = registerTriangleMesh();
  EXPECT_TRUE(polyscope::hasSurfaceMesh("test1"));

  // Make sure we actually added the mesh
  polyscope::show(3);
  EXPECT_TRUE(polyscope::hasSurfaceMesh("test1"));
  EXPECT_FALSE(polyscope::hasSurfaceMesh("test2"));

  // render with viewports
  polyscope::view::createViewportGrid(2, 1);
  polyscope::show(3);
  polyscope::view::createViewportGrid(1, 1);

  polyscope::removeAllStructures();
  EXPECT_FALSE(polyscope::hasSurfaceMesh("test1"));
}

TEST_F(PolyscopeTest, SurfaceMesh2D) {
  // test meshes with 2D vertex positions

  std::vector<glm::vec2> points;
  std::vector<std::vector<size_t>> faces;

  // clang-format off
  points = {
    {1, 0},
    {0, 1},
    {0, 0},
    {0, 0},
  };

  faces = {
    {1, 3, 2},
    {3, 1, 0},
    {2, 0, 1},
    {0, 2, 3}
   };
  // clang-format on

  polyscope::registerSurfaceMesh2D("mesh2d", points, faces);

  // Make sure we actually added the mesh
  polyscope::show(3);
  EXPECT_TRUE(polyscope::hasSurfaceMesh("mesh2d"));

  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, SurfaceMeshPolygon) {
  // meshes with polygonal (greater-than-triangular) faces
  std::vector<glm::vec2> points;
  std::vector<std::vector<size_t>> faces;

  // clang-format off
  points = {
    {1, 0},
    {0, 1},
    {0, 0},
    {0, 0},
  };

  faces = {
    {1, 3, 2, 0},
    {3, 1, 0},
    {2, 0, 1, 3},
    {0, 2, 3}
   };
  // clang-format on

  polyscope::registerSurfaceMesh2D("mesh poly", points, faces);

  // Make sure we actually added the mesh
  polyscope::show(3);
  EXPECT_TRUE(polyscope::hasSurfaceMesh("mesh poly"));

  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, SurfaceMeshAppearance) {
  auto psMesh = registerTriangleMesh();

  // Both shading types
  psMesh->setSmoothShade(true);
  EXPECT_TRUE(psMesh->isSmoothShade());
  polyscope::show(3);

  psMesh->setSmoothShade(false);
  EXPECT_FALSE(psMesh->isSmoothShade());
  polyscope::show(3);

  psMesh->setShadeStyle(polyscope::MeshShadeStyle::Flat);
  polyscope::show(3);

  // Wireframe
  psMesh->setEdgeWidth(1.);
  EXPECT_EQ(psMesh->getEdgeWidth(), 1.);
  polyscope::show(3);

  // Material
  psMesh->setMaterial("wax");
  EXPECT_EQ(psMesh->getMaterial(), "wax");
  polyscope::show(3);

  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, SurfaceMeshPick) {
  auto psMesh = registerTriangleMesh();

  // Don't bother trying to actually click on anything, but make sure this doesn't crash
  polyscope::pickAtBufferInds(glm::ivec2(77, 88));

  // Do it again with edges enabled
  psMesh->setEdgeWidth(1.0);
  polyscope::pickAtBufferInds(glm::ivec2(77, 88));

  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, SurfaceMeshMark) {
  auto psMesh = registerTriangleMesh();

  // edges
  size_t nEdges = 6;
  std::vector<size_t> ePerm = {5, 3, 1, 2, 4, 0};
  psMesh->setEdgePermutation(ePerm);
  psMesh->markEdgesAsUsed();
  polyscope::show(3);

  // halfedges
  std::vector<size_t> hePerm;
  for (size_t i = 0; i < psMesh->nCorners(); i++) {
    hePerm.push_back(5 + i);
  }
  psMesh->setHalfedgePermutation(hePerm);
  psMesh->markHalfedgesAsUsed();
  polyscope::show(3);

  // corners
  // (permutation is not required for this one)
  psMesh->markCornersAsUsed();
  polyscope::show(3);

  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, SurfaceMeshBackface) {
  auto psMesh = registerTriangleMesh();

  // Same appearance
  psMesh->setBackFacePolicy(polyscope::BackFacePolicy::Identical);
  EXPECT_EQ(psMesh->getBackFacePolicy(), polyscope::BackFacePolicy::Identical);
  polyscope::show(3);

  // Different appearance
  psMesh->setBackFacePolicy(polyscope::BackFacePolicy::Different);
  EXPECT_EQ(psMesh->getBackFacePolicy(), polyscope::BackFacePolicy::Different);
  psMesh->setBackFaceColor(glm::vec3(1.f, 0.f, 0.f));
  EXPECT_EQ(psMesh->getBackFaceColor(), glm::vec3(1.f, 0.f, 0.f));
  polyscope::show(3);

  // Cull backfacing
  psMesh->setBackFacePolicy(polyscope::BackFacePolicy::Cull);
  EXPECT_EQ(psMesh->getBackFacePolicy(), polyscope::BackFacePolicy::Cull);
  polyscope::show(3);

  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, SurfaceMeshColorVertex) {
  auto psMesh = registerTriangleMesh();
  std::vector<glm::vec3> vColors(psMesh->nVertices(), glm::vec3{.2, .3, .4});
  auto q1 = psMesh->addVertexColorQuantity("vcolor", vColors);
  q1->setEnabled(true);
  polyscope::show(3);
  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, SurfaceMeshColorFace) {
  auto psMesh = registerTriangleMesh();
  std::vector<glm::vec3> fColors(psMesh->nFaces(), glm::vec3{.2, .3, .4});
  auto q2 = psMesh->addFaceColorQuantity("fColor", fColors);
  q2->setEnabled(true);
  polyscope::show(3);
  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, SurfaceMeshColorTexture) {
  auto psMesh = registerTriangleMesh();

  std::vector<glm::vec2> vals(psMesh->nCorners(), {1., 2.});
  auto qParam = psMesh->addParameterizationQuantity("param", vals);

  size_t dimX = 10;
  size_t dimY = 15;
  std::vector<glm::vec3> colorsTex(dimX * dimY, glm::vec3{.2, .3, .4});
  polyscope::SurfaceTextureColorQuantity* qColor =
      psMesh->addTextureColorQuantity("tColor", *qParam, dimX, dimY, colorsTex, polyscope::ImageOrigin::UpperLeft);
  qColor->setEnabled(true);

  polyscope::show(3);

  // test options
  qColor->setFilterMode(polyscope::FilterMode::Nearest);
  polyscope::show(3);

  // make sure the by-name adder also works
  polyscope::SurfaceTextureColorQuantity* qColor2 =
      psMesh->addTextureColorQuantity("tColor2", "param", dimX, dimY, colorsTex, polyscope::ImageOrigin::UpperLeft);

  polyscope::show(3);
  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, SurfaceMeshScalarVertex) {
  auto psMesh = registerTriangleMesh();
  std::vector<double> vScalar(psMesh->nVertices(), 7.);
  auto q1 = psMesh->addVertexScalarQuantity("vScalar", vScalar);
  q1->setEnabled(true);
  polyscope::show(3);

  // try some options
  q1->setIsolinesEnabled(true);
  polyscope::show(3);
  q1->setIsolineStyle(polyscope::IsolineStyle::Contour);
  polyscope::show(3);

  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, SurfaceMeshScalarCategoricalVertex) {
  auto psMesh = registerTriangleMesh();
  std::vector<double> vScalar(psMesh->nVertices(), 7.);
  auto q1 = psMesh->addVertexScalarQuantity("vScalar", vScalar, polyscope::DataType::CATEGORICAL);
  q1->setEnabled(true);
  polyscope::show(3);
  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, SurfaceMeshScalarFace) {
  auto psMesh = registerTriangleMesh();
  std::vector<double> fScalar(psMesh->nFaces(), 8.);
  auto q2 = psMesh->addFaceScalarQuantity("fScalar", fScalar);
  q2->setEnabled(true);
  polyscope::show(3);
  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, SurfaceMeshScalarCategoricalFace) {
  auto psMesh = registerTriangleMesh();
  std::vector<double> fScalar(psMesh->nFaces(), 8.);
  auto q2 = psMesh->addFaceScalarQuantity("fScalar", fScalar, polyscope::DataType::CATEGORICAL);
  q2->setEnabled(true);
  polyscope::show(3);
  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, SurfaceMeshScalarEdge) {
  auto psMesh = registerTriangleMesh();
  size_t nEdges = 6;
  std::vector<double> eScalar(nEdges, 9.);
  std::vector<size_t> ePerm = {5, 3, 1, 2, 4, 0};
  psMesh->setEdgePermutation(ePerm);
  auto q3 = psMesh->addEdgeScalarQuantity("eScalar", eScalar);
  q3->setEnabled(true);
  polyscope::show(3);
  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, SurfaceMeshScalarCategoricalEdge) {
  auto psMesh = registerTriangleMesh();
  size_t nEdges = 6;
  std::vector<double> eScalar(nEdges, 9.);
  std::vector<size_t> ePerm = {5, 3, 1, 2, 4, 0};
  psMesh->setEdgePermutation(ePerm);
  auto q3 = psMesh->addEdgeScalarQuantity("eScalar", eScalar, polyscope::DataType::CATEGORICAL);
  q3->setEnabled(true);
  polyscope::show(3);
  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, SurfaceMeshScalarHalfedge) {
  auto psMesh = registerTriangleMesh();
  std::vector<double> heScalar(psMesh->nHalfedges(), 10.);
  auto q4 = psMesh->addHalfedgeScalarQuantity("heScalar", heScalar);
  q4->setEnabled(true);
  polyscope::show(3);
  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, SurfaceMeshScalarCategoricalHalfedge) {
  auto psMesh = registerTriangleMesh();
  std::vector<double> heScalar(psMesh->nHalfedges(), 10.);
  auto q4 = psMesh->addHalfedgeScalarQuantity("heScalar", heScalar, polyscope::DataType::CATEGORICAL);
  q4->setEnabled(true);
  polyscope::show(3);
  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, SurfaceMeshScalarHalfedgePerm) {
  auto psMesh = registerTriangleMesh();
  std::vector<double> heScalar(5 + psMesh->nHalfedges(), 10.);
  std::vector<size_t> hePerm;
  for (size_t i = 0; i < psMesh->nCorners(); i++) {
    hePerm.push_back(5 + i);
  }
  psMesh->setHalfedgePermutation(hePerm);
  auto q4 = psMesh->addHalfedgeScalarQuantity("heScalar", heScalar);
  q4->setEnabled(true);
  polyscope::show(3);
  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, SurfaceMeshScalarCorner) {
  auto psMesh = registerTriangleMesh();
  std::vector<double> cornerScalar(psMesh->nCorners(), 10.);
  auto q4 = psMesh->addCornerScalarQuantity("cornerScalar", cornerScalar);
  q4->setEnabled(true);
  polyscope::show(3);
  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, SurfaceMeshScalarCategoricalCorner) {
  auto psMesh = registerTriangleMesh();
  std::vector<double> cornerScalar(psMesh->nCorners(), 10.);
  auto q4 = psMesh->addCornerScalarQuantity("cornerScalar", cornerScalar, polyscope::DataType::CATEGORICAL);
  q4->setEnabled(true);
  polyscope::show(3);
  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, SurfaceMeshScalarCornerPerm) {
  auto psMesh = registerTriangleMesh();
  std::vector<double> cornerScalar(5 + psMesh->nCorners(), 10.);
  std::vector<size_t> cPerm;
  for (size_t i = 0; i < psMesh->nCorners(); i++) {
    cPerm.push_back(5 + i);
  }
  psMesh->setCornerPermutation(cPerm);
  auto q4 = psMesh->addCornerScalarQuantity("cornerScalar", cornerScalar);
  q4->setEnabled(true);
  polyscope::show(3);
  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, SurfaceMeshScalarTexture) {
  auto psMesh = registerTriangleMesh();

  std::vector<glm::vec2> vals(psMesh->nCorners(), {1., 2.});
  auto qParam = psMesh->addParameterizationQuantity("param", vals);

  size_t dimX = 10;
  size_t dimY = 15;
  std::vector<float> valuesTex(dimX * dimY, 0.77);
  polyscope::SurfaceTextureScalarQuantity* qScalar =
      psMesh->addTextureScalarQuantity("tScalar", *qParam, dimX, dimY, valuesTex, polyscope::ImageOrigin::UpperLeft);
  qScalar->setEnabled(true);
  polyscope::show(3);

  // test options
  qScalar->setFilterMode(polyscope::FilterMode::Nearest);
  polyscope::show(3);

  // make sure the by-name adder also works
  polyscope::SurfaceTextureScalarQuantity* qScalar2 =
      psMesh->addTextureScalarQuantity("tScalar2", "param", dimX, dimY, valuesTex, polyscope::ImageOrigin::UpperLeft);

  polyscope::show(3);
  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, SurfaceMeshScalarCategoricalTexture) {
  auto psMesh = registerTriangleMesh();

  std::vector<glm::vec2> vals(psMesh->nCorners(), {1., 2.});
  auto qParam = psMesh->addParameterizationQuantity("param", vals);

  size_t dimX = 10;
  size_t dimY = 15;
  std::vector<float> valuesTex(dimX * dimY, 0.77);
  polyscope::SurfaceTextureScalarQuantity* qScalar = psMesh->addTextureScalarQuantity(
      "tScalar", *qParam, dimX, dimY, valuesTex, polyscope::ImageOrigin::UpperLeft, polyscope::DataType::CATEGORICAL);
  qScalar->setEnabled(true);
  polyscope::show(3);

  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, SurfaceMeshScalarTransparency) {

  auto psMesh = registerTriangleMesh();

  { // vertex quantity
    std::vector<double> vScalar(psMesh->nVertices(), 7.);
    auto qVert = psMesh->addVertexScalarQuantity("vScalar", vScalar);
    psMesh->setTransparencyQuantity(qVert);
    polyscope::show(3);
  }

  // make sure clear works
  psMesh->clearTransparencyQuantity();
  polyscope::show(3);

  { // face quantity
    std::vector<double> fScalar(psMesh->nFaces(), 8.);
    auto qFace = psMesh->addFaceScalarQuantity("fScalar", fScalar);
    psMesh->setTransparencyQuantity(qFace);
    polyscope::show(3);
  }

  { // corner quantity
    std::vector<double> cornerScalar(psMesh->nCorners(), 10.);
    auto qCorner = psMesh->addCornerScalarQuantity("cornerScalar", cornerScalar);
    psMesh->setTransparencyQuantity(qCorner);
    polyscope::show(3);
  }

  // edges, halfedges, and textures are currently not supported

  // Change transparency settings
  polyscope::options::transparencyMode = polyscope::TransparencyMode::Simple;
  polyscope::show(3);
  polyscope::options::transparencyMode = polyscope::TransparencyMode::None;
  polyscope::show(3);

  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, SurfaceMeshDistance) {
  auto psMesh = registerTriangleMesh();
  std::vector<double> vScalar(psMesh->nVertices(), 7.);
  auto q1 = psMesh->addVertexDistanceQuantity("distance", vScalar);
  q1->setEnabled(true);
  polyscope::show(3);
  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, SurfaceMeshSignedDistance) {
  auto psMesh = registerTriangleMesh();
  std::vector<double> vScalar(psMesh->nVertices(), 7.);
  auto q1 = psMesh->addVertexSignedDistanceQuantity("distance", vScalar);
  q1->setEnabled(true);
  polyscope::show(3);
  polyscope::removeAllStructures();
}


TEST_F(PolyscopeTest, SurfaceMeshCornerParam) {
  auto psMesh = registerTriangleMesh();
  std::vector<glm::vec2> vals(psMesh->nCorners(), {1., 2.});
  auto q1 = psMesh->addParameterizationQuantity("param", vals);
  q1->setEnabled(true);
  polyscope::show(3);

  // try the various render options
  q1->setStyle(polyscope::ParamVizStyle::CHECKER);
  polyscope::show(3);
  q1->setStyle(polyscope::ParamVizStyle::GRID);
  polyscope::show(3);
  q1->setStyle(polyscope::ParamVizStyle::LOCAL_CHECK);
  polyscope::show(3);
  q1->setStyle(polyscope::ParamVizStyle::LOCAL_RAD);
  polyscope::show(3);

  // set islands
  std::vector<int32_t> islandLabels(psMesh->nFaces(), 0);
  q1->setIslandLabels(islandLabels);
  q1->setStyle(polyscope::ParamVizStyle::CHECKER_ISLANDS);
  polyscope::show(3);


  // create the curve network
  q1->createCurveNetworkFromSeams();
  polyscope::show(3);

  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, SurfaceMeshCustomPermutation) {
  // A mish-mash of checks to exercise some (but not all) custom permutation logic

  // Bisected quad with boundary (4 verts, 2 faces, 5 edges, 6 interior halfedges/corners),
  // using sparse Geometry Central-style permutations where dataSize > nElements().
  std::vector<glm::vec3> verts = {{0.f, 0.f, 0.f}, {1.f, 0.f, 0.f}, {1.f, 1.f, 0.f}, {0.f, 1.f, 0.f}};
  std::vector<std::vector<size_t>> faces = {{0, 1, 2}, {0, 2, 3}};

  // Canonical edge order from faces: (0,1)->0, (1,2)->1, (2,0)->2, (2,3)->3, (3,0)->4
  std::vector<size_t> edgePerm = {6, 2, 0, 7, 4};        // size 5, user index space [0, 8)
  std::vector<size_t> halfedgePerm = {0, 2, 4, 6, 8, 1}; // size 6, user index space [0, 10)
  std::vector<size_t> cornerPerm = {0, 2, 4, 6, 8, 1};   // size 6, user index space [0, 10)
  size_t edgeDataSize = 8;
  size_t halfedgeDataSize = 10;
  size_t cornerDataSize = 10;

  std::array<std::pair<std::vector<size_t>, size_t>, 3> perms = {{
      {edgePerm, edgeDataSize},
      {halfedgePerm, halfedgeDataSize},
      {cornerPerm, cornerDataSize},
  }};

  auto psMesh = polyscope::registerSurfaceMesh("quad_custom_perm", verts, faces, perms);
  EXPECT_EQ(psMesh->edgeDataSize, edgeDataSize);
  EXPECT_EQ(psMesh->halfedgeDataSize, halfedgeDataSize);
  EXPECT_EQ(psMesh->cornerDataSize, cornerDataSize);

  // Verify triangleCornerInds and triangleAllCornerInds apply cornerPerm
  psMesh->triangleCornerInds.ensureHostBufferPopulated();
  ASSERT_EQ(psMesh->triangleCornerInds.size(), cornerPerm.size());
  for (size_t i = 0; i < cornerPerm.size(); i++) {
    EXPECT_EQ(psMesh->triangleCornerInds.getHostValue(i), cornerPerm[i]);
  }
  psMesh->triangleAllCornerInds.ensureHostBufferPopulated();
  for (size_t iF = 0; iF < 2; iF++) {
    for (size_t k = 0; k < 3; k++) {
      EXPECT_EQ(psMesh->triangleAllCornerInds.getHostValue(9 * iF + 3 * k + 0), cornerPerm[3 * iF + 0]);
      EXPECT_EQ(psMesh->triangleAllCornerInds.getHostValue(9 * iF + 3 * k + 1), cornerPerm[3 * iF + 1]);
      EXPECT_EQ(psMesh->triangleAllCornerInds.getHostValue(9 * iF + 3 * k + 2), cornerPerm[3 * iF + 2]);
    }
  }

  // Corner parameterization: UVs match vertex XY positions in GC corner index space
  // Polyscope corners: f0={v0,v1,v2} -> GC {0,2,4}; f1={v0,v2,v3} -> GC {6,8,1}
  std::vector<glm::vec2> uvCoords(cornerDataSize, glm::vec2{-99.f, -99.f});
  uvCoords[0] = {0.f, 0.f}; // f0, v0
  uvCoords[2] = {1.f, 0.f}; // f0, v1
  uvCoords[4] = {1.f, 1.f}; // f0, v2
  uvCoords[6] = {0.f, 0.f}; // f1, v0
  uvCoords[8] = {1.f, 1.f}; // f1, v2
  uvCoords[1] = {0.f, 1.f}; // f1, v3

  auto qParam = psMesh->addParameterizationQuantity("param", uvCoords);
  qParam->setEnabled(true);

  std::vector<glm::vec2> expandedUVs = qParam->coords.getIndexedDataCopy(psMesh->triangleCornerInds);
  ASSERT_EQ(expandedUVs.size(), 6u);
  for (size_t i = 0; i < 6; i++) {
    EXPECT_EQ(expandedUVs[i], uvCoords[cornerPerm[i]]);
  }

  // Seam curve network should handle permuted corner indices (and sparse cornerDataSize > nCorners()) cleanly
  auto seamCurves = qParam->createCurveNetworkFromSeams("quad_seams");
  EXPECT_EQ(seamCurves->nEdges(), 4u); // 4 boundary edges; interior diagonal has matching UVs

  // Add scalar quantities on edges, halfedges, and corners (both standard and categorical)
  std::vector<float> eVals(edgeDataSize, 1.f);
  std::vector<float> heVals(halfedgeDataSize, 2.f);
  std::vector<float> cVals(cornerDataSize, 3.f);
  auto qE = psMesh->addEdgeScalarQuantity("eScalar", eVals);
  auto qHE = psMesh->addHalfedgeScalarQuantity("heScalar", heVals);
  auto qC = psMesh->addCornerScalarQuantity("cScalar", cVals);
  auto qCCat = psMesh->addCornerScalarQuantity("cScalarCat", cVals, polyscope::DataType::CATEGORICAL);
  qE->setEnabled(true);
  polyscope::show(1);
  qHE->setEnabled(true);
  polyscope::show(1);
  qC->setEnabled(true);
  polyscope::show(1);
  qCCat->setEnabled(true);
  polyscope::show(1);

  // Trigger pick buffer setup
  polyscope::pickAtBufferInds(glm::ivec2(10, 10));

  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, SurfaceMeshVertexParam) {
  auto psMesh = registerTriangleMesh();
  std::vector<glm::vec2> vals(psMesh->nVertices(), {1., 2.});
  auto q1 = psMesh->addVertexParameterizationQuantity("param", vals);
  q1->setEnabled(true);
  polyscope::show(3);

  // try the various render options
  q1->setStyle(polyscope::ParamVizStyle::CHECKER);
  polyscope::show(3);
  q1->setStyle(polyscope::ParamVizStyle::GRID);
  polyscope::show(3);
  q1->setStyle(polyscope::ParamVizStyle::LOCAL_CHECK);
  polyscope::show(3);
  q1->setStyle(polyscope::ParamVizStyle::LOCAL_RAD);
  polyscope::show(3);

  // create the curve network
  q1->createCurveNetworkFromSeams();
  polyscope::show(3);

  polyscope::removeAllStructures();
}


TEST_F(PolyscopeTest, SurfaceMeshVertexLocalParam) {
  auto psMesh = registerTriangleMesh();
  std::vector<glm::vec2> vals(psMesh->nVertices(), {1., 2.});
  auto q1 = psMesh->addLocalParameterizationQuantity("param", vals);
  q1->setEnabled(true);
  polyscope::show(3);
  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, SurfaceMeshVertexVector) {
  auto psMesh = registerTriangleMesh();
  std::vector<glm::vec3> vals(psMesh->nVertices(), {1., 2., 3.});
  auto q1 = psMesh->addVertexVectorQuantity("vecs", vals);
  q1->setEnabled(true);
  polyscope::show(3);
  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, SurfaceMeshFaceVector) {
  auto psMesh = registerTriangleMesh();
  std::vector<glm::vec3> vals(psMesh->nFaces(), {1., 2., 3.});
  auto q1 = psMesh->addFaceVectorQuantity("vecs", vals);
  q1->setEnabled(true);
  // symmetric case
  polyscope::show(3);
  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, SurfaceMeshVertexTangent) {
  auto psMesh = registerTriangleMesh();
  std::vector<glm::vec3> basisX(psMesh->nVertices(), {1., 2., 3.});
  std::vector<glm::vec3> basisY(psMesh->nVertices(), {1., 2., 3.});
  std::vector<glm::vec2> vals(psMesh->nVertices(), {1., 2.});
  auto q1 = psMesh->addVertexTangentVectorQuantity("vecs", vals, basisX, basisY);
  q1->setEnabled(true);
  polyscope::show(3);
  // symmetric case
  auto q2 = psMesh->addVertexTangentVectorQuantity("sym vecs", vals, basisX, basisY, 4);
  q2->setEnabled(true);
  polyscope::show(3);
  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, SurfaceMeshFaceTangent) {
  auto psMesh = registerTriangleMesh();
  std::vector<glm::vec3> basisX(psMesh->nFaces(), {1., 2., 3.});
  std::vector<glm::vec3> basisY(psMesh->nFaces(), {1., 2., 3.});
  std::vector<glm::vec2> vals(psMesh->nFaces(), {1., 2.});
  auto q1 = psMesh->addFaceTangentVectorQuantity("vecs", vals, basisX, basisY);
  q1->setEnabled(true);
  polyscope::show(3);
  // symmetric case
  auto q2 = psMesh->addFaceTangentVectorQuantity("sym vecs", vals, basisX, basisY, 4);
  q2->setEnabled(true);
  polyscope::show(3);
  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, SurfaceMeshOneForm) {
  auto psMesh = registerTriangleMesh();
  size_t nEdges = 6;
  std::vector<double> vals(nEdges, 3.);
  std::vector<char> orients(nEdges, true);
  std::vector<size_t> ePerm = {5, 3, 1, 2, 4, 0};
  psMesh->setEdgePermutation(ePerm);
  auto q1 = psMesh->addOneFormTangentVectorQuantity("one form vecs", vals, orients);
  q1->setEnabled(true);
  polyscope::show(3);

  std::vector<double> vals2(nEdges, 5.);
  std::vector<char> orients2(nEdges, false);
  q1->updateData(vals2);
  q1->updateData(vals2, orients2);
  EXPECT_POLYSCOPE_THROW(q1->updateData(std::vector<double>(nEdges + 1, 1.)), std::runtime_error);
  polyscope::show(3);
  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, SurfaceMeshUpdates) {
  auto psMesh = registerTriangleMesh();
  size_t nV = psMesh->nVertices();
  size_t nF = psMesh->nFaces();
  auto vsq = psMesh->addVertexScalarQuantity("vs", std::vector<float>(nV, 0.f));
  auto vcq = psMesh->addVertexColorQuantity("vc", std::vector<glm::vec3>(nV, {0.1f, 0.2f, 0.3f}));
  auto pq = psMesh->addVertexParameterizationQuantity("uv", std::vector<glm::vec2>(nV, {0.f, 0.f}));
  auto tsq =
      psMesh->addTextureScalarQuantity("ts", *pq, 4, 6, std::vector<float>(24, 0.f), polyscope::ImageOrigin::UpperLeft);
  auto tcq = psMesh->addTextureColorQuantity("tc", *pq, 4, 6, std::vector<glm::vec3>(24, {0.f, 0.f, 0.f}),
                                             polyscope::ImageOrigin::UpperLeft);
  auto vvq = psMesh->addVertexVectorQuantity("vv", std::vector<glm::vec3>(nV, {0.f, 1.f, 0.f}));
  std::vector<glm::vec3> bx(nF, {1.f, 0.f, 0.f}), by(nF, {0.f, 1.f, 0.f});
  auto ftq = psMesh->addFaceTangentVectorQuantity("ft", std::vector<glm::vec2>(nF, {1.f, 0.f}), bx, by);
  vsq->setEnabled(true);
  polyscope::show(2);

  psMesh->updateVertexPositions(std::vector<glm::vec3>(nV, {0.5f, 0.5f, 0.5f}));
  vsq->updateData(std::vector<float>(nV, 1.f));
  vcq->updateData(std::vector<glm::vec3>(nV, {0.8f, 0.1f, 0.2f}));
  pq->updateCoords(std::vector<glm::vec2>(nV, {0.5f, 0.5f}));
  tsq->updateData(std::vector<float>(24, 2.f));
  tcq->updateData(std::vector<glm::vec3>(24, {0.2f, 0.8f, 0.4f}));
  vvq->updateData(std::vector<glm::vec3>(nV, {1.f, 0.f, 0.f}));
  ftq->updateData(std::vector<glm::vec2>(nF, {0.f, 1.f}));
  ftq->updateTangentBasis(std::vector<glm::vec3>(nF, {0.f, 1.f, 0.f}), std::vector<glm::vec3>(nF, {0.f, 0.f, 1.f}));
  polyscope::show(2);

  EXPECT_POLYSCOPE_THROW(psMesh->updateVertexPositions(std::vector<glm::vec3>(nV + 1)), std::runtime_error);
  EXPECT_POLYSCOPE_THROW(ftq->updateTangentBasis(std::vector<glm::vec3>(nF + 1), by), std::runtime_error);
  polyscope::removeAllStructures();
}


// ============================================================
// =============== Simple Surface Mesh
// ============================================================


TEST_F(PolyscopeTest, ShowSimpleTriangleMesh) {
  auto psMesh = registerSimpleTriangleMesh();
  EXPECT_TRUE(polyscope::hasSimpleTriangleMesh("test1"));

  // Make sure we actually added the mesh
  polyscope::show(3);
  EXPECT_TRUE(polyscope::hasSimpleTriangleMesh("test1"));
  EXPECT_FALSE(polyscope::hasSimpleTriangleMesh("test2"));
  polyscope::removeAllStructures();
  EXPECT_FALSE(polyscope::hasSimpleTriangleMesh("test1"));
}

TEST_F(PolyscopeTest, SimpleTriangleMeshAppearance) {
  auto psMesh = registerSimpleTriangleMesh();

  // Material
  psMesh->setMaterial("wax");
  EXPECT_EQ(psMesh->getMaterial(), "wax");
  polyscope::show(3);

  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, SimpleTriangleMeshPick) {
  auto psMesh = registerSimpleTriangleMesh();

  // Don't bother trying to actually click on anything, but make sure this doesn't crash
  polyscope::pickAtBufferInds(glm::ivec2(77, 88));

  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, SimpleTriangleMeshBackface) {
  auto psMesh = registerSimpleTriangleMesh();

  // Same appearance
  psMesh->setBackFacePolicy(polyscope::BackFacePolicy::Identical);
  EXPECT_EQ(psMesh->getBackFacePolicy(), polyscope::BackFacePolicy::Identical);
  polyscope::show(3);

  // Different appearance
  psMesh->setBackFacePolicy(polyscope::BackFacePolicy::Different);
  EXPECT_EQ(psMesh->getBackFacePolicy(), polyscope::BackFacePolicy::Different);
  psMesh->setBackFaceColor(glm::vec3(1.f, 0.f, 0.f));
  EXPECT_EQ(psMesh->getBackFaceColor(), glm::vec3(1.f, 0.f, 0.f));
  polyscope::show(3);

  // Cull backfacing
  psMesh->setBackFacePolicy(polyscope::BackFacePolicy::Cull);
  EXPECT_EQ(psMesh->getBackFacePolicy(), polyscope::BackFacePolicy::Cull);
  polyscope::show(3);

  polyscope::removeAllStructures();
}


TEST_F(PolyscopeTest, SimpleTriangleMesUpdate) {
  auto psMesh = registerSimpleTriangleMesh();
  polyscope::show(3); // make sure everything is populated

  // update just the locations
  psMesh->updateVertexPositions(std::vector<glm::vec3>(4));
  polyscope::show(3);

  // update the locations and faces
  psMesh->updateMesh(std::vector<glm::vec3>(4), std::vector<glm::uvec3>(4, glm::uvec3(0, 1, 2)));
  polyscope::show(3);

  // do a bunch of resizing
  psMesh->updateMesh(std::vector<glm::vec3>(12), std::vector<glm::uvec3>(4, glm::uvec3(0, 1, 2)));
  polyscope::show(3);

  psMesh->updateMesh(std::vector<glm::vec3>(3), std::vector<glm::uvec3>(4, glm::uvec3(0, 1, 2)));
  polyscope::show(3);

  psMesh->updateMesh(std::vector<glm::vec3>(3), std::vector<glm::uvec3>(14, glm::uvec3(0, 1, 2)));
  polyscope::show(3);

  psMesh->updateMesh(std::vector<glm::vec3>(3), std::vector<glm::uvec3>(1, glm::uvec3(0, 1, 2)));
  polyscope::show(3);

  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, SimpleTriangleMeshVertexScalar) {
  auto psMesh = registerSimpleTriangleMesh();
  std::vector<double> vScalar(psMesh->nVertices(), 7.);
  auto q1 = psMesh->addVertexScalarQuantity("vScalar", vScalar);
  q1->setEnabled(true);
  polyscope::show(3);

  q1->updateData(vScalar);
  polyscope::show(3);

  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, SimpleTriangleMeshVertexScalarCategorical) {
  auto psMesh = registerSimpleTriangleMesh();
  std::vector<double> vScalar(psMesh->nVertices(), 2.);
  auto q1 = psMesh->addVertexScalarQuantity("vScalar", vScalar, polyscope::DataType::CATEGORICAL);
  q1->setEnabled(true);
  polyscope::show(3);

  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, SimpleTriangleMeshVertexColor) {
  auto psMesh = registerSimpleTriangleMesh();
  std::vector<glm::vec3> vColors(psMesh->nVertices(), glm::vec3{.2, .3, .4});
  auto q1 = psMesh->addVertexColorQuantity("vColor", vColors);
  q1->setEnabled(true);
  polyscope::show(3);

  q1->updateData(vColors);
  polyscope::show(3);

  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, SimpleTriangleMeshFaceScalar) {
  auto psMesh = registerSimpleTriangleMesh();
  std::vector<double> fScalar(psMesh->nFaces(), 7.);
  auto q1 = psMesh->addFaceScalarQuantity("fScalar", fScalar);
  q1->setEnabled(true);
  polyscope::show(3);

  q1->updateData(fScalar);
  polyscope::show(3);

  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, SimpleTriangleMeshFaceColor) {
  auto psMesh = registerSimpleTriangleMesh();
  std::vector<glm::vec3> fColors(psMesh->nFaces(), glm::vec3{.2, .3, .4});
  auto q1 = psMesh->addFaceColorQuantity("fColor", fColors);
  q1->setEnabled(true);
  polyscope::show(3);

  q1->updateData(fColors);
  polyscope::show(3);

  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, SimpleTriangleMeshUpdateFunctions) {
  auto psMesh = registerSimpleTriangleMesh();
  size_t nV = psMesh->nVertices();
  size_t nF = psMesh->nFaces();

  // updateVertexPositions: same count, renders fine
  psMesh->updateVertexPositions(std::vector<glm::vec3>(nV, glm::vec3{0.f, 0.f, 0.f}));
  EXPECT_EQ(psMesh->nVertices(), nV);
  EXPECT_EQ(psMesh->nFaces(), nF);
  polyscope::show(3);

  // updateMesh: shrink
  psMesh->updateMesh(std::vector<glm::vec3>{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}}, std::vector<glm::uvec3>{{0, 1, 2}});
  EXPECT_EQ(psMesh->nVertices(), 3u);
  EXPECT_EQ(psMesh->nFaces(), 1u);
  polyscope::show(3);

  // updateMesh: grow beyond original size
  std::vector<glm::vec3> bigVerts = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {1, 1, 0}};
  std::vector<glm::uvec3> bigFaces = {{0, 1, 2}, {1, 3, 4}, {2, 3, 0}};
  psMesh->updateMesh(bigVerts, bigFaces);
  EXPECT_EQ(psMesh->nVertices(), 5u);
  EXPECT_EQ(psMesh->nFaces(), 3u);
  polyscope::show(3);

  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, SimpleTriangleMeshQuantityUpdateAfterResize) {
  auto psMesh = registerSimpleTriangleMesh();

  // Add quantities at original size and enable them
  auto qVS = psMesh->addVertexScalarQuantity("vScalar", std::vector<float>(psMesh->nVertices(), 1.f));
  auto qFS = psMesh->addFaceScalarQuantity("fScalar", std::vector<float>(psMesh->nFaces(), 2.f));
  auto qVC = psMesh->addVertexColorQuantity("vColor", std::vector<glm::vec3>(psMesh->nVertices(), glm::vec3{1, 0, 0}));
  auto qFC = psMesh->addFaceColorQuantity("fColor", std::vector<glm::vec3>(psMesh->nFaces(), glm::vec3{0, 1, 0}));
  qVS->setEnabled(true);
  polyscope::show(3);

  // Resize the mesh
  std::vector<glm::vec3> newVerts = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {1, 1, 0}};
  std::vector<glm::uvec3> newFaces = {{0, 1, 2}, {1, 3, 4}, {2, 3, 0}};
  psMesh->updateMesh(newVerts, newFaces);

  // Update all quantities to match new counts
  qVS->updateData(std::vector<float>(psMesh->nVertices(), 3.f));
  qFS->updateData(std::vector<float>(psMesh->nFaces(), 4.f));
  qVC->updateData(std::vector<glm::vec3>(psMesh->nVertices(), glm::vec3{0, 0, 1}));
  qFC->updateData(std::vector<glm::vec3>(psMesh->nFaces(), glm::vec3{1, 1, 0}));

  EXPECT_EQ(qVS->values.size(), psMesh->nVertices());
  EXPECT_EQ(qFS->values.size(), psMesh->nFaces());
  EXPECT_EQ(qVC->colors.size(), psMesh->nVertices());
  EXPECT_EQ(qFC->colors.size(), psMesh->nFaces());

  qFS->setEnabled(true);
  polyscope::show(3);

  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, SimpleTriangleMeshLargeFaceQuantities) {

  // This primarily serves to test the GL Texture Buffers and using attributes to set texture buffers within the
  // ManagedBuffer and Engine classes. Currently, SimpleTriangleMesh face quantities are the only users of this, and
  // there's a fair bit of special-purpose code just to support that.

  // Exceeds typical 16k/32k GL_MAX_TEXTURE_SIZE for 1D textures; verifies TBO-backed face quantities
  // render the expected data at high gl_PrimitiveID across initial upload, updateData(), and growth via updateMesh().
  std::vector<glm::vec3> verts = {{-2.f, -2.f, 0.f}, {2.f, -2.f, 0.f}, {0.f, 2.f, 0.f}};
  // Only the final face is non-degenerate, so center-pixel rendering directly tests gl_PrimitiveID == nFaces - 1.
  std::vector<glm::uvec3> faces(40000, glm::uvec3{0, 0, 0});
  faces.back() = glm::uvec3{0, 1, 2};
  auto psMesh = polyscope::registerSimpleTriangleMesh("large_stm", verts, faces);
  psMesh->setMaterial("flat");
  polyscope::view::lookAt(glm::vec3{0.f, 0.f, 2.f}, glm::vec3{0.f, 0.f, 0.f});

  auto sampleCenterPixel = []() -> std::array<unsigned char, 3> {
    std::vector<unsigned char> buf = polyscope::screenshotToBuffer(false);
    size_t cx = static_cast<size_t>(polyscope::view::bufferWidth / 2);
    size_t cy = static_cast<size_t>(polyscope::view::bufferHeight / 2);
    size_t idx = 4 * (cy * static_cast<size_t>(polyscope::view::bufferWidth) + cx);
    return {buf[idx], buf[idx + 1], buf[idx + 2]};
  };

  std::vector<float> scalarInit(faces.size(), 0.f);
  scalarInit.back() = 0.f;
  std::vector<glm::vec3> colorInit(faces.size(), glm::vec3{0.f, 0.f, 1.f});
  colorInit.back() = glm::vec3{1.f, 0.f, 0.f};

  auto qFS = psMesh->addFaceScalarQuantity("fScalar", scalarInit);
  qFS->setMapRange({0., 1.});
  auto qFC = psMesh->addFaceColorQuantity("fColor", colorInit);

  qFS->setEnabled(true);
  polyscope::show(3);
  auto scalarLowPx = sampleCenterPixel();

  qFC->setEnabled(true);
  polyscope::show(3);
  auto colorInitPx = sampleCenterPixel();
  if (testBackend != "openGL_mock") {
    EXPECT_GT(colorInitPx[0], 200);
    EXPECT_LT(colorInitPx[1], 30);
    EXPECT_LT(colorInitPx[2], 30);
  }

  // Grow beyond initial capacity so VBO reallocates in-place and TBO re-attaches
  std::vector<glm::uvec3> biggerFaces(50000, glm::uvec3{0, 0, 0});
  biggerFaces.back() = glm::uvec3{0, 1, 2};
  psMesh->updateMesh(verts, biggerFaces);

  std::vector<float> scalarGrown(biggerFaces.size(), 0.f);
  scalarGrown.back() = 1.f;
  std::vector<glm::vec3> colorGrown(biggerFaces.size(), glm::vec3{0.f, 0.f, 1.f});
  colorGrown.back() = glm::vec3{0.f, 1.f, 0.f};
  qFS->updateData(scalarGrown);
  qFC->updateData(colorGrown);

  qFS->setEnabled(true);
  polyscope::show(3);
  auto scalarHighPx = sampleCenterPixel();
  if (testBackend != "openGL_mock") {
    int diff = std::abs(int(scalarHighPx[0]) - int(scalarLowPx[0])) +
               std::abs(int(scalarHighPx[1]) - int(scalarLowPx[1])) +
               std::abs(int(scalarHighPx[2]) - int(scalarLowPx[2]));
    EXPECT_GT(diff, 150);
  }

  qFC->setEnabled(true);
  polyscope::show(3);
  auto colorGrownPx = sampleCenterPixel();
  if (testBackend != "openGL_mock") {
    EXPECT_LT(colorGrownPx[0], 30);
    EXPECT_GT(colorGrownPx[1], 200);
    EXPECT_LT(colorGrownPx[2], 30);
  }

  polyscope::removeAllStructures();
  polyscope::view::resetCameraToHomeView();
}

TEST_F(PolyscopeTest, SimpleTriangleMeshWireframe) {
  auto psMesh = registerSimpleTriangleMesh();

  psMesh->setEdgeWidth(1.5);
  EXPECT_DOUBLE_EQ(psMesh->getEdgeWidth(), 1.5);
  psMesh->setEdgeColor(glm::vec3(1.f, 0.f, 0.f));
  EXPECT_EQ(psMesh->getEdgeColor(), glm::vec3(1.f, 0.f, 0.f));
  polyscope::show(3);

  // With vertex and face quantities enabled
  auto qVS = psMesh->addVertexScalarQuantity("vScalar", std::vector<float>(psMesh->nVertices(), 1.f));
  qVS->setEnabled(true);
  polyscope::show(3);

  auto qFS = psMesh->addFaceScalarQuantity("fScalar", std::vector<float>(psMesh->nFaces(), 1.f));
  qFS->setEnabled(true);
  polyscope::show(3);

  auto qFC = psMesh->addFaceColorQuantity("fColor", std::vector<glm::vec3>(psMesh->nFaces(), glm::vec3{0.f, 1.f, 0.f}));
  qFC->setEnabled(true);
  polyscope::show(3);

  // After resizing the mesh while wireframe is enabled
  psMesh->updateMesh(std::vector<glm::vec3>(20), std::vector<glm::uvec3>(20, glm::uvec3{0, 1, 2}));
  qVS->updateData(std::vector<float>(20, 1.f));
  qFS->updateData(std::vector<float>(20, 1.f));
  qFC->updateData(std::vector<glm::vec3>(20, glm::vec3{0.f, 1.f, 0.f}));
  polyscope::show(3);

  psMesh->setEdgeWidth(0.);
  EXPECT_DOUBLE_EQ(psMesh->getEdgeWidth(), 0.);
  polyscope::show(3);

  polyscope::removeAllStructures();
}
