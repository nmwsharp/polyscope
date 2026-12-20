// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run

#include "polyscope_test.h"

#include "polyscope/curve_network.h"
#include "polyscope/floating_quantities.h"
#include "polyscope/simple_triangle_mesh.h"
#include "polyscope/sparse_volume_grid.h"
#include "polyscope/surface_mesh.h"
#include "polyscope/volume_mesh.h"

// ============================================================
// =============== Floating image
// ============================================================

// Add floating images

TEST_F(PolyscopeTest, FloatingImageTest) {


  size_t dimX = 300;
  size_t dimY = 200;

  { // ScalarImageQuantity
    std::vector<float> vals(dimX * dimY, 0.44);
    polyscope::ScalarImageQuantity* im =
        polyscope::addScalarImageQuantity("im scalar", dimX, dimY, vals, polyscope::ImageOrigin::UpperLeft);
    polyscope::show(3);
    im->setShowFullscreen(true);
    polyscope::show(3);

    // try some options
    im->setIsolinesEnabled(true);
    polyscope::show(3);
    im->setIsolineStyle(polyscope::IsolineStyle::Contour);
    polyscope::show(3);
    im->updateData(std::vector<float>(dimX * dimY, 0.88f));
    EXPECT_FLOAT_EQ(im->values.getValue(0), 0.88f);
    polyscope::show(2);

    // categorical
    polyscope::ScalarImageQuantity* im2 = polyscope::addScalarImageQuantity(
        "im scalar cat", dimX, dimY, vals, polyscope::ImageOrigin::UpperLeft, polyscope::DataType::CATEGORICAL);
    polyscope::show(3);
    im2->setShowFullscreen(true);
    polyscope::show(3);

    // try orthographic rendering
    // (I think there are some bugs related to raycasting and depth projection, but at least make sure it doen't crash
    polyscope::view::setProjectionMode(polyscope::ProjectionMode::Orthographic);
    polyscope::show(3);
    polyscope::view::setProjectionMode(polyscope::ProjectionMode::Perspective);
  }

  { // ColorImageQuantity
    std::vector<std::array<float, 3>> valsRGB(dimX * dimY, std::array<float, 3>{0.44, 0.55, 0.66});
    polyscope::ColorImageQuantity* im =
        polyscope::addColorImageQuantity("im color", dimX, dimY, valsRGB, polyscope::ImageOrigin::UpperLeft);
    polyscope::show(3);
    im->setShowFullscreen(true);
    im->updateData(std::vector<std::array<float, 3>>(dimX * dimY, std::array<float, 3>{0.1f, 0.2f, 0.3f}));
    EXPECT_FLOAT_EQ(im->colors.getValue(0).b, 0.3f);
    polyscope::show(3);
  }

  { // ColorImageQuantity lower left
    std::vector<std::array<float, 3>> valsRGB(dimX * dimY, std::array<float, 3>{0.44, 0.55, 0.66});
    polyscope::ColorImageQuantity* im =
        polyscope::addColorImageQuantity("im color lower left", dimX, dimY, valsRGB, polyscope::ImageOrigin::LowerLeft);
    polyscope::show(3);
    im->setShowFullscreen(true);
    polyscope::show(3);
  }

  { // ColorAlphaImageQuantity
    std::vector<std::array<float, 4>> valsRGBA(dimX * dimY, std::array<float, 4>{0.44, 0.55, 0.66, 0.77});
    polyscope::ColorAlphaImageQuantity* im = polyscope::addColorAlphaImageQuantity(
        "im color alpha", dimX, dimY, valsRGBA, polyscope::ImageOrigin::UpperLeft);
    polyscope::show(3);
    im->setShowFullscreen(true);
    polyscope::show(3);

    im->setIsPremultiplied(true);
    im->updateData(std::vector<std::array<float, 4>>(dimX * dimY, std::array<float, 4>{0.2f, 0.3f, 0.4f, 0.5f}));
    EXPECT_FLOAT_EQ(im->colors.getValue(0).a, 0.5f);
    polyscope::show(3);
  }

  // make sure it doesn't blow up with transparancy
  polyscope::options::transparencyMode = polyscope::TransparencyMode::Simple;
  polyscope::show(3);

  polyscope::options::transparencyMode = polyscope::TransparencyMode::Pretty;
  polyscope::show(3);

  polyscope::options::transparencyMode = polyscope::TransparencyMode::None;

  // make sure removing works
  polyscope::removeFloatingQuantity("im color", true);
  polyscope::show(3);

  polyscope::removeAllStructures();
}

// An enabled image shown in its ImGui window renders to an intermediate buffer while the UI is being built
TEST_F(PolyscopeTest, FloatingScalarImageImGuiWindowTest) {
  std::vector<float> vals(300 * 200, 0.44);
  polyscope::ScalarImageQuantity* im =
      polyscope::addScalarImageQuantity("im scalar window", 300, 200, vals, polyscope::ImageOrigin::UpperLeft);
  im->setEnabled(true);
  im->setShowInImGuiWindow(true);
  polyscope::show(3);
  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, FloatingRenderImageTest) {


  size_t dimX = 300;
  size_t dimY = 200;

  std::vector<float> depthVals(dimX * dimY, 0.44);
  std::vector<std::array<float, 3>> normalVals(dimX * dimY, std::array<float, 3>{0.44, 0.55, 0.66});
  std::vector<std::array<float, 3>> normalValsEmpty;
  std::vector<std::array<float, 3>> colorVals(dimX * dimY, std::array<float, 3>{0.44, 0.55, 0.66});
  std::vector<std::array<float, 4>> colorAlphaVals(dimX * dimY, std::array<float, 4>{0.44, 0.55, 0.66, 0.77});
  std::vector<float> scalarVals(dimX * dimY, 0.44);

  { // DepthRenderImageQuantity
    polyscope::DepthRenderImageQuantity* im = polyscope::addDepthRenderImageQuantity(
        "render im depth", dimX, dimY, depthVals, normalVals, polyscope::ImageOrigin::UpperLeft);
    im->updateBuffers(depthVals, normalVals);
    im->setEnabled(true);
    polyscope::show(3);
    polyscope::pickAtScreenCoords(glm::vec2(0.3, 0.8));

    // add a slice plane
    polyscope::addSlicePlane();
    polyscope::show(3);
    polyscope::pickAtScreenCoords(glm::vec2(0.3, 0.8));
    polyscope::removeLastSceneSlicePlane();
  }
  { // with no normals
    polyscope::DepthRenderImageQuantity* im = polyscope::addDepthRenderImageQuantity(
        "render im depth no normal", dimX, dimY, depthVals, normalValsEmpty, polyscope::ImageOrigin::UpperLeft);
    im->updateBuffers(depthVals, normalValsEmpty);
    EXPECT_POLYSCOPE_THROW(im->updateBuffers(depthVals, normalVals), std::runtime_error);
    im->setEnabled(true);
    polyscope::show(3);
    polyscope::pickAtScreenCoords(glm::vec2(0.3, 0.8));

    // add a slice plane
    polyscope::addSlicePlane();
    polyscope::show(3);
    polyscope::pickAtScreenCoords(glm::vec2(0.3, 0.8));
    polyscope::removeLastSceneSlicePlane();
  }

  { // ColorImageQuantity
    polyscope::ColorRenderImageQuantity* im = polyscope::addColorRenderImageQuantity(
        "render im color", dimX, dimY, depthVals, normalVals, colorVals, polyscope::ImageOrigin::UpperLeft);
    im->updateBuffers(depthVals, normalVals, colorVals);
    im->setEnabled(true);
    polyscope::show(3);
    polyscope::pickAtScreenCoords(glm::vec2(0.3, 0.8));

    // add a slice plane
    polyscope::addSlicePlane();
    polyscope::show(3);
    polyscope::pickAtScreenCoords(glm::vec2(0.3, 0.8));
    polyscope::removeLastSceneSlicePlane();
  }
  { // with no normals
    polyscope::ColorRenderImageQuantity* im = polyscope::addColorRenderImageQuantity(
        "render im color", dimX, dimY, depthVals, normalValsEmpty, colorVals, polyscope::ImageOrigin::UpperLeft);
    im->updateBuffers(depthVals, normalValsEmpty, colorVals);
    im->setEnabled(true);
    polyscope::show(3);
    polyscope::pickAtScreenCoords(glm::vec2(0.3, 0.8));

    // add a slice plane
    polyscope::addSlicePlane();
    polyscope::show(3);
    polyscope::pickAtScreenCoords(glm::vec2(0.3, 0.8));
    polyscope::removeLastSceneSlicePlane();
  }

  { // ScalarRenderImageQuantity
    polyscope::ScalarRenderImageQuantity* im = polyscope::addScalarRenderImageQuantity(
        "render im scalar", dimX, dimY, depthVals, normalVals, scalarVals, polyscope::ImageOrigin::UpperLeft);
    im->updateBuffers(depthVals, normalVals, scalarVals);
    im->setEnabled(true);
    polyscope::show(3);
    polyscope::pickAtScreenCoords(glm::vec2(0.3, 0.8));

    // add a slice plane
    polyscope::addSlicePlane();
    polyscope::show(3);
    polyscope::pickAtScreenCoords(glm::vec2(0.3, 0.8));
    polyscope::removeLastSceneSlicePlane();
  }
  { // with no normals
    polyscope::ScalarRenderImageQuantity* im = polyscope::addScalarRenderImageQuantity(
        "render im scalar", dimX, dimY, depthVals, normalValsEmpty, scalarVals, polyscope::ImageOrigin::UpperLeft);
    im->updateBuffers(depthVals, normalValsEmpty, scalarVals);
    im->setEnabled(true);
    polyscope::show(3);
    polyscope::pickAtScreenCoords(glm::vec2(0.3, 0.8));

    // add a slice plane
    polyscope::addSlicePlane();
    polyscope::show(3);
    polyscope::pickAtScreenCoords(glm::vec2(0.3, 0.8));
    polyscope::removeLastSceneSlicePlane();
  }

  { // categorical
    polyscope::ScalarRenderImageQuantity* im =
        polyscope::addScalarRenderImageQuantity("render im scalar", dimX, dimY, depthVals, normalVals, scalarVals,
                                                polyscope::ImageOrigin::UpperLeft, polyscope::DataType::CATEGORICAL);
    im->updateBuffers(depthVals, normalVals, scalarVals);
    im->setEnabled(true);
    polyscope::show(3);
    polyscope::pickAtScreenCoords(glm::vec2(0.3, 0.8));

    // add a slice plane
    polyscope::addSlicePlane();
    polyscope::show(3);
    polyscope::pickAtScreenCoords(glm::vec2(0.3, 0.8));
    polyscope::removeLastSceneSlicePlane();
  }

  { // RawColorImageQuantity
    polyscope::RawColorRenderImageQuantity* im = polyscope::addRawColorRenderImageQuantity(
        "render im raw color", dimX, dimY, depthVals, colorVals, polyscope::ImageOrigin::UpperLeft);
    im->updateBuffers(depthVals, colorVals);
    im->setEnabled(true);
    polyscope::show(3);
    polyscope::pickAtScreenCoords(glm::vec2(0.3, 0.8));

    // add a slice plane
    polyscope::addSlicePlane();
    polyscope::show(3);
    polyscope::pickAtScreenCoords(glm::vec2(0.3, 0.8));
    polyscope::removeLastSceneSlicePlane();
  }

  { // RawColorAlphaImageQuantity
    polyscope::RawColorAlphaRenderImageQuantity* im = polyscope::addRawColorAlphaRenderImageQuantity(
        "render im raw color alpha", dimX, dimY, depthVals, colorAlphaVals, polyscope::ImageOrigin::UpperLeft);
    im->updateBuffers(depthVals, colorAlphaVals);
    im->setEnabled(true);
    polyscope::show(3);
    im->setIsPremultiplied(true);
    polyscope::show(3);
    polyscope::pickAtScreenCoords(glm::vec2(0.3, 0.8));

    // add a slice plane
    polyscope::addSlicePlane();
    polyscope::show(3);
    polyscope::pickAtScreenCoords(glm::vec2(0.3, 0.8));

    // make sure it doesn't blow up with transparancy
    polyscope::options::transparencyMode = polyscope::TransparencyMode::Simple;
    polyscope::show(3);

    polyscope::options::transparencyMode = polyscope::TransparencyMode::Pretty;
    polyscope::show(3);

    polyscope::options::transparencyMode = polyscope::TransparencyMode::None;

    polyscope::removeLastSceneSlicePlane();
  }

  // make sure removing works
  polyscope::removeFloatingQuantity("render im depth", true);
  polyscope::show(3);

  // render and pick with viewports
  polyscope::view::createViewportGrid(2, 1);
  polyscope::show(3);
  polyscope::pickAtScreenCoordsViewport(glm::vec2(0.3, 0.8), 0);
  polyscope::pickAtScreenCoordsViewport(glm::vec2(0.3, 0.8), 1);
  polyscope::options::transparencyMode = polyscope::TransparencyMode::Pretty;
  polyscope::show(3);
  polyscope::options::transparencyMode = polyscope::TransparencyMode::None;
  polyscope::view::createViewportGrid(1, 1);

  polyscope::removeAllStructures();
}


// ============================================================
// =============== Implicit tests
// ============================================================

// These also end up testing the image & render image functionality

TEST_F(PolyscopeTest, ImplicitSurfaceRenderImageQuantityTest) {

  // disable for this test
  polyscope::options::warnForInvalidValues = false;

  // sample sdf & color functions
  auto torusSDF = [](glm::vec3 p) {
    float scale = 0.5;
    p /= scale;
    p += glm::vec3{1., 0., 1.};
    glm::vec2 t{1., 0.3};
    glm::vec2 pxz{p.x, p.z};
    glm::vec2 q = glm::vec2(glm::length(pxz) - t.x, p.y);
    return (glm::length(q) - t.y) * scale;
  };
  auto colorFunc = [](glm::vec3 p) {
    glm::vec3 color{0., 0., 0.};
    if (p.x > 0) {
      color += glm::vec3{1.0, 0.0, 0.0};
    }
    if (p.y > 0) {
      color += glm::vec3{0.0, 1.0, 0.0};
    }
    if (p.z > 0) {
      color += glm::vec3{0.0, 0.0, 1.0};
    }
    return color;
  };

  auto scalarFunc = [](glm::vec3 p) { return p.x; };

  polyscope::ImplicitRenderOpts opts;
  polyscope::ImplicitRenderMode mode = polyscope::ImplicitRenderMode::SphereMarch;
  opts.subsampleFactor = 16; // real small, don't want to use much compute

  // plain depth-only implicit surface
  polyscope::DepthRenderImageQuantity* img = polyscope::renderImplicitSurface("torus sdf", torusSDF, mode, opts);
  polyscope::show(3);

  // colored implicit surface
  polyscope::ColorRenderImageQuantity* imgColor =
      polyscope::renderImplicitSurfaceColor("torus sdf color", torusSDF, colorFunc, mode, opts);
  polyscope::show(3);

  // scalar value implicit surface
  polyscope::ScalarRenderImageQuantity* imgScalar =
      polyscope::renderImplicitSurfaceScalar("torus sdf scalar", torusSDF, scalarFunc, mode, opts);
  polyscope::show(3);


  // make sure it doesn't blow up with transparancy
  polyscope::options::transparencyMode = polyscope::TransparencyMode::Simple;
  polyscope::show(3);

  polyscope::options::transparencyMode = polyscope::TransparencyMode::Pretty;
  polyscope::show(3);

  polyscope::options::transparencyMode = polyscope::TransparencyMode::None;

  polyscope::removeAllStructures();
  polyscope::options::warnForInvalidValues = true;
}


// ============================================================
// =============== Integer labels
// ============================================================

TEST_F(PolyscopeTest, IntegerLabelTest) {
  std::vector<glm::vec3> positions = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}};
  std::vector<int> values = {7, -42, 2147483647};

  // labels with explicit positions and values
  polyscope::IntegerLabelQuantity* labels = polyscope::addIntegerLabelQuantity("labels", positions, values);
  labels->setEnabled(true);
  labels->setColor({1.f, 0.f, 0.f})->setBackgroundColor({0.f, 0.f, 0.f, .5f})->setSize(2.f);
  polyscope::show(3);
  EXPECT_POLYSCOPE_THROW(polyscope::addIntegerLabelQuantity("bad labels", positions, std::vector<int>{1, 2}), std::runtime_error);

  // same-size and dynamic-size updates
  labels->reserveCapacity(8);
  labels->updatePositions(std::vector<glm::vec3>{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}});
  labels->updateValues(std::vector<int>{10, 20, 30});
  EXPECT_POLYSCOPE_THROW(labels->updatePositions(std::vector<glm::vec3>(5)), std::runtime_error);
  EXPECT_POLYSCOPE_THROW(labels->updateValues(std::vector<int>(5)), std::runtime_error);
  labels->updateData(std::vector<glm::vec3>(12, {0.5f, 0.5f, 0.5f}), std::vector<int>(12, 42));
  EXPECT_EQ(labels->nLabels(), 12u);
  polyscope::show(2);
  labels->updateData(std::vector<glm::vec3>{}, std::vector<int>{});
  EXPECT_EQ(labels->nLabels(), 0u);
  polyscope::show(2);

  // index labels, which share the point positions and follow updates to them
  polyscope::PointCloud* psCloud = registerPointCloud();
  psCloud->addIndexLabels();
  psCloud->updatePointPositions(std::vector<glm::vec3>(psCloud->nPoints(), glm::vec3{.1f, .2f, .3f}));
  polyscope::show(3);

  // labels and slice planes together (with each kind of transparency)
  polyscope::addSceneSlicePlane(true);
  polyscope::show(3);
  polyscope::options::transparencyMode = polyscope::TransparencyMode::Pretty;
  polyscope::show(3);
  polyscope::options::transparencyMode = polyscope::TransparencyMode::None;
  polyscope::removeLastSceneSlicePlane();

  polyscope::removeAllStructures();
}


TEST_F(PolyscopeTest, IndexLabelsOnStructuresTest) {

  // (a unique name, since settings like visibility are remembered by name, and other tests might have changed them)
  polyscope::SurfaceMesh* psMesh = registerTriangleMesh("index labels test mesh");
  psMesh->addVertexIndexLabels();
  polyscope::IndexLabelQuantity* faceLabels = psMesh->addFaceIndexLabels();

  registerSimpleTriangleMesh()->addVertexIndexLabels();

  polyscope::CurveNetwork* psCurve = registerCurveNetwork();
  psCurve->addNodeIndexLabels();
  psCurve->addEdgeIndexLabels();

  std::vector<glm::vec3> volumeVerts;
  std::vector<std::array<int, 8>> volumeCells;
  std::tie(volumeVerts, volumeCells) = getVolumeMeshData();
  polyscope::VolumeMesh* psVolumeMesh = polyscope::registerVolumeMesh("test volume mesh", volumeVerts, volumeCells);
  psVolumeMesh->addVertexIndexLabels();
  psVolumeMesh->addCellIndexLabels();

  std::vector<glm::ivec3> gridCells = {{0, 0, 0}, {1, 0, 0}, {1, 1, 0}};
  polyscope::registerSparseVolumeGrid("test sparse grid", glm::vec3{0.f, 0.f, 0.f}, glm::vec3{1.f, 1.f, 1.f}, gridCells)
      ->addCellIndexLabels();

  polyscope::show(3);
  EXPECT_EQ(faceLabels->positions.size(), psMesh->nFaces()); // (face centers are lazily computed, populated by drawing)

  // removing labels needs a redraw to take effect
  polyscope::show(3);
  ASSERT_FALSE(polyscope::redrawRequested()); // (nothing is pending, so the check below is meaningful)
  psMesh->removeQuantity("face index labels");
  EXPECT_TRUE(polyscope::redrawRequested());

  polyscope::removeAllStructures();
}
