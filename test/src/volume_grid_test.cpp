// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run

#include "polyscope/slice_plane.h"
#include "polyscope_test.h"


// ============================================================
// =============== Volume grid tests
// ============================================================

TEST_F(PolyscopeTest, ShowVolumeGrid) {
  uint32_t dimX = 8;
  uint32_t dimY = 10;
  uint32_t dimZ = 12;
  glm::vec3 bound_low{-3., -3., -3.};
  glm::vec3 bound_high{3., 3., 3.};

  polyscope::VolumeGrid* psGrid = polyscope::registerVolumeGrid("test grid", {dimX, dimY, dimZ}, bound_low, bound_high);

  polyscope::show(3);

  EXPECT_TRUE(polyscope::hasVolumeGrid("test grid"));
  EXPECT_FALSE(polyscope::hasVolumeGrid("other grid"));
  polyscope::removeAllStructures();
  EXPECT_FALSE(polyscope::hasVolumeGrid("test grid"));
}


TEST_F(PolyscopeTest, VolumeGridBasicOptions) {

  // these are node dim
  uint32_t dimX = 8;
  uint32_t dimY = 10;
  uint32_t dimZ = 12;
  glm::vec3 bound_low{-3., -3., -3.};
  glm::vec3 bound_high{3., 3., 3.};

  polyscope::VolumeGrid* psGrid = polyscope::registerVolumeGrid("test grid", {dimX, dimY, dimZ}, bound_low, bound_high);

  EXPECT_EQ(psGrid->nNodes(), dimX * dimY * dimZ);
  EXPECT_EQ(psGrid->nCells(), (dimX - 1) * (dimY - 1) * (dimZ - 1));

  // Material
  psGrid->setMaterial("flat");
  EXPECT_EQ(psGrid->getMaterial(), "flat");
  polyscope::show(3);

  // Edge width
  psGrid->setEdgeWidth(0.5);
  polyscope::show(3);

  // Grid size factor
  psGrid->setCubeSizeFactor(0.5);
  polyscope::show(3);

  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, VolumeGridOrthographicRendering) {
  uint32_t dimX = 8;
  uint32_t dimY = 10;
  uint32_t dimZ = 12;
  glm::vec3 bound_low{-3., -3., -3.};
  glm::vec3 bound_high{3., 3., 3.};

  polyscope::VolumeGrid* psGrid = polyscope::registerVolumeGrid("test grid", {dimX, dimY, dimZ}, bound_low, bound_high);

  // try orthographic rendering
  polyscope::view::setProjectionMode(polyscope::ProjectionMode::Orthographic);
  polyscope::show(3);
  polyscope::view::setProjectionMode(polyscope::ProjectionMode::Perspective);
  polyscope::show(3);
}

TEST_F(PolyscopeTest, VolumeGridSlicePlane) {

  // these are node dim
  uint32_t dimX = 8;
  uint32_t dimY = 10;
  uint32_t dimZ = 12;
  glm::vec3 bound_low{-3., -3., -3.};
  glm::vec3 bound_high{3., 3., 3.};

  polyscope::VolumeGrid* psGrid = polyscope::registerVolumeGrid("test grid", {dimX, dimY, dimZ}, bound_low, bound_high);

  // plain old inspecting
  polyscope::SlicePlane* p = polyscope::addSceneSlicePlane();
  psGrid->setCullWholeElements(true);
  polyscope::show(3);

  // cull whole elements
  // we don't actually support rendering like this yet, so right now this is 'handled' by automatically unsetting it
  // internally
  psGrid->setCullWholeElements(false);
  polyscope::show(3);

  polyscope::removeLastSceneSlicePlane();
  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, VolumeGridScalar) {

  // these are node dim
  uint32_t dimX = 8;
  uint32_t dimY = 10;
  uint32_t dimZ = 12;
  glm::vec3 bound_low{-3., -3., -3.};
  glm::vec3 bound_high{3., 3., 3.};

  polyscope::VolumeGrid* psGrid = polyscope::registerVolumeGrid("test grid", {dimX, dimY, dimZ}, bound_low, bound_high);

  // callable, for callable variants below
  auto torusSDF = [](glm::vec3 p) {
    float scale = 0.5;
    p /= scale;
    p += glm::vec3{1., 0., 1.};
    glm::vec2 t{1., 0.3};
    glm::vec2 pxz{p.x, p.z};
    glm::vec2 q = glm::vec2(glm::length(pxz) - t.x, p.y);
    return (glm::length(q) - t.y) * scale;
  };

  { // node scalar from array
    std::vector<double> nodeScalar(psGrid->nNodes(), 3.0f);
    psGrid->addNodeScalarQuantity("node scalar1", nodeScalar)->setEnabled(true);
    polyscope::show(3);
  }

  { // node scalar from callable
    // internally this bootstraps off the batch version, so we're kinda testing it too
    psGrid->addNodeScalarQuantityFromCallable("node scalar2", torusSDF)->setEnabled(true);
    polyscope::show(3);
  }

  { // cell scalar from array
    std::vector<double> cellScalar(psGrid->nCells(), 3.0f);
    psGrid->addCellScalarQuantity("cell scalar1", cellScalar)->setEnabled(true);
    polyscope::show(3);
  }

  { // cell scalar from callable
    // internally this bootstraps off the batch version, so we're kinda testing it too
    psGrid->addCellScalarQuantityFromCallable("cell scalar2", torusSDF)->setEnabled(true);
    polyscope::show(3);
  }

  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, VolumeGridScalarIsosurfaceAndOpts) {

  // these are node dim
  uint32_t dimX = 8;
  uint32_t dimY = 10;
  uint32_t dimZ = 12;
  glm::vec3 bound_low{-3., -3., -3.};
  glm::vec3 bound_high{3., 3., 3.};

  polyscope::VolumeGrid* psGrid = polyscope::registerVolumeGrid("test grid", {dimX, dimY, dimZ}, bound_low, bound_high);

  // callable, for callable variants below
  auto torusSDF = [](glm::vec3 p) {
    float scale = 0.5;
    p /= scale;
    p += glm::vec3{1., 0., 1.};
    glm::vec2 t{1., 0.3};
    glm::vec2 pxz{p.x, p.z};
    glm::vec2 q = glm::vec2(glm::length(pxz) - t.x, p.y);
    return (glm::length(q) - t.y) * scale;
  };

  // node scalar from callable
  // internally this bootstraps off the batch version, so we're kinda testing it too
  polyscope::VolumeGridNodeScalarQuantity* q = psGrid->addNodeScalarQuantityFromCallable("node scalar2", torusSDF);
  q->setEnabled(true);

  q->setGridcubeVizEnabled(false);
  polyscope::show(3);

  q->setIsosurfaceVizEnabled(true); // extracts the isosurface
  polyscope::show(3);

  polyscope::SlicePlane* p = polyscope::addSceneSlicePlane();
  polyscope::show(3);

  q->setSlicePlanesAffectIsosurface(true);
  polyscope::show(3);

  q->registerIsosurfaceAsMesh();

  // this setting should mean we get no isosurface, make sure nothing crashes
  q->setIsosurfaceLevel(10000.);
  polyscope::show(3);
  q->registerIsosurfaceAsMesh();
  polyscope::show(3);

  polyscope::removeLastSceneSlicePlane();
  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, VolumeGridScalarIsosurfaceIndexing) {

  std::vector<std::array<int32_t, 3>> perms{{0, 1, 2}, {0, 2, 1}, {1, 0, 2}, {1, 2, 0}, {2, 0, 1}, {2, 1, 0}};

  std::array<uint32_t, 3> dims = {5, 8, 20};

  // these are node dim
  glm::vec3 bound_low{-10., -2., -5.};
  glm::vec3 bound_high{20., 3., 6.};

  for (auto& perm : perms) {
    uint32_t dimX = dims[perm[0]];
    uint32_t dimY = dims[perm[1]];
    uint32_t dimZ = dims[perm[2]];

    polyscope::VolumeGrid* psGrid =
        polyscope::registerVolumeGrid("test grid", {dimX, dimY, dimZ}, bound_low, bound_high);

    std::vector<float> vals(dimX * dimY * dimZ, 0.f);
    for (uint32_t iX = 0; iX < dimX; iX++) {
      for (uint32_t iY = 0; iY < dimY; iY++) {
        for (uint32_t iZ = 0; iZ < dimZ; iZ++) {
          vals[iX * (dimY * dimZ) + iY * dimZ + iZ] = ((iX + iY + iZ) % 2) - 0.5; // checkerboard function
        }
      }
    }

    polyscope::VolumeGridNodeScalarQuantity* q = psGrid->addNodeScalarQuantity("node scalar", vals);
    q->setIsosurfaceVizEnabled(true); // extracts the isosurface
    q->registerIsosurfaceAsMesh("iso test");

    // get the vertices from the is surface
    polyscope::SurfaceMesh* isoTest = polyscope::getSurfaceMesh("iso test");
    isoTest->vertexPositions.ensureHostBufferPopulated();
    std::vector<glm::vec3> isoverts(isoTest->vertexPositions.begin(), isoTest->vertexPositions.end());

    // test that all vertices are within the bounds
    float EPS = 0.0001;
    for (glm::vec3 p : isoverts) {
      for (int i = 0; i < 3; i++) {
        EXPECT_GE(p[i], bound_low[i] - EPS);
        EXPECT_LT(p[i], bound_high[i] + EPS);
      }
    }

    polyscope::removeAllStructures();
  }
}

TEST_F(PolyscopeTest, VolumeGridScalarUpdate) {
  uint32_t dimX = 4, dimY = 5, dimZ = 6;
  polyscope::VolumeGrid* psGrid =
      polyscope::registerVolumeGrid("test grid", {dimX, dimY, dimZ}, {-1.f, -1.f, -1.f}, {1.f, 1.f, 1.f});

  std::vector<float> nodeVals(psGrid->nNodes(), 1.f);
  auto* qNode = psGrid->addNodeScalarQuantity("node scalar", nodeVals);
  qNode->setEnabled(true);
  qNode->setIsosurfaceVizEnabled(true);
  polyscope::show(2);

  // Update node values so the 0-level isosurface changes
  std::vector<float> newNodeVals(psGrid->nNodes(), 1.f);
  newNodeVals[psGrid->flattenNodeIndex({1, 2, 3})] = -1.f;
  qNode->updateData(newNodeVals);
  polyscope::show(2);
  EXPECT_FLOAT_EQ(qNode->values.getValue(psGrid->flattenNodeIndex({1, 2, 3})), -1.f);
  EXPECT_POLYSCOPE_THROW(qNode->updateData(std::vector<float>(psGrid->nNodes() + 1, 0.f)), std::exception);

  std::vector<float> cellVals(psGrid->nCells(), 0.5f);
  auto* qCell = psGrid->addCellScalarQuantity("cell scalar", cellVals);
  qCell->setEnabled(true);
  polyscope::show(2);

  std::vector<float> newCellVals(psGrid->nCells(), 2.5f);
  qCell->updateData(newCellVals);
  polyscope::show(2);
  EXPECT_FLOAT_EQ(qCell->values.getValue(0), 2.5f);
  EXPECT_POLYSCOPE_THROW(qCell->updateData(std::vector<float>(psGrid->nCells() + 1, 0.f)), std::exception);

  polyscope::removeAllStructures();
}
