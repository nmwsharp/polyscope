// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run

#include "polyscope/types.h"
#include "polyscope_test.h"

#include "polyscope/curve_network.h"
#include "polyscope/pick.h"
#include "polyscope/point_cloud.h"
#include "polyscope/polyscope.h"
#include "polyscope/surface_mesh.h"
#include "polyscope/volume_mesh.h"

#include "gtest/gtest.h"

#include <array>
#include <iostream>
#include <list>
#include <string>
#include <vector>

#include "polyscope_test.h"

// ============================================================
// =============== Point cloud tests
// ============================================================

TEST_F(PolyscopeTest, ShowPointCloud) {
  auto psPoints = registerPointCloud();

  polyscope::show(3);
  EXPECT_TRUE(polyscope::hasPointCloud("test1"));
  EXPECT_FALSE(polyscope::hasPointCloud("test2"));

  // render with viewports
  polyscope::view::createViewportGrid(2, 1);
  polyscope::show(3);
  polyscope::view::createViewportGrid(1, 1);

  polyscope::removeAllStructures();
  EXPECT_FALSE(polyscope::hasPointCloud("test1"));
}

TEST_F(PolyscopeTest, PointCloudUpdateGeometry) {
  auto psPoints = registerPointCloud();
  polyscope::show(3);

  psPoints->updatePointPositions(getPoints());
  polyscope::show(3);

  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, PointCloudAppearance) {
  auto psPoints = registerPointCloud();

  // Radius
  psPoints->setPointRadius(0.02);
  polyscope::show(3);

  // Material
  psPoints->setMaterial("wax");
  EXPECT_EQ(psPoints->getMaterial(), "wax");
  polyscope::show(3);

  psPoints->setPointRenderMode(polyscope::PointRenderMode::Quad);
  polyscope::show(3);

  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, PointCloudSphereOrthographicRendering) {
  auto psPoints = registerPointCloud();

  polyscope::view::setProjectionMode(polyscope::ProjectionMode::Orthographic);
  polyscope::show(3);

  psPoints->setPointRenderMode(polyscope::PointRenderMode::Quad);
  polyscope::show(3);

  polyscope::view::setProjectionMode(polyscope::ProjectionMode::Perspective);

  polyscope::removeAllStructures();
}


TEST_F(PolyscopeTest, PointCloudPick) {
  auto psPoints = registerPointCloud();

  // Don't bother trying to actually click on anything, but make sure this doesn't crash
  polyscope::pickAtBufferInds(glm::ivec2(77, 88));

  psPoints->setPointRenderMode(polyscope::PointRenderMode::Quad);
  polyscope::pickAtBufferInds(glm::ivec2(77, 88));

  // make sure it works in orthographic mode
  polyscope::view::setProjectionMode(polyscope::ProjectionMode::Orthographic);
  polyscope::pickAtBufferInds(glm::ivec2(77, 88));
  polyscope::view::setProjectionMode(polyscope::ProjectionMode::Perspective);

  // pick with viewports
  polyscope::view::createViewportGrid(2, 1);
  polyscope::show(3);
  polyscope::pickAtBufferIndsViewport(glm::ivec2(10, 10), 0);
  polyscope::pickAtBufferIndsViewport(glm::ivec2(10, 10), 1);
  polyscope::view::createViewportGrid(1, 1);

  polyscope::removeAllStructures();
}


TEST_F(PolyscopeTest, PointCloudColor) {
  auto psPoints = registerPointCloud();
  std::vector<glm::vec3> vColors(psPoints->nPoints(), glm::vec3{.2, .3, .4});
  auto q1 = psPoints->addColorQuantity("vcolor", vColors);
  q1->setEnabled(true);
  polyscope::show(3);

  psPoints->setPointRenderMode(polyscope::PointRenderMode::Quad);
  polyscope::show(3);

  q1->updateData(vColors);
  polyscope::show(3);

  polyscope::show(3);

  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, PointCloudScalar) {
  auto psPoints = registerPointCloud();

  std::vector<double> vScalar(psPoints->nPoints(), 7.);
  auto q1 = psPoints->addScalarQuantity("vScalar", vScalar);
  q1->setEnabled(true);
  polyscope::show(3);

  psPoints->setPointRenderMode(polyscope::PointRenderMode::Quad);
  polyscope::show(3);

  q1->setIsolinesEnabled(true);
  polyscope::show(3);

  q1->setIsolineStyle(polyscope::IsolineStyle::Contour);
  polyscope::show(3);

  q1->updateData(vScalar);
  polyscope::show(3);

  polyscope::show(3);

  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, PointCloudScalarCategorical) {
  auto psPoints = registerPointCloud();

  std::vector<double> vScalar(psPoints->nPoints(), 7.);
  auto q1 = psPoints->addScalarQuantity("vScalar", vScalar, polyscope::DataType::CATEGORICAL);
  q1->setEnabled(true);
  polyscope::show(3);

  psPoints->setPointRenderMode(polyscope::PointRenderMode::Quad);
  polyscope::show(3);

  q1->updateData(vScalar);
  polyscope::show(3);

  polyscope::show(3);

  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, PointCloudVector) {
  auto psPoints = registerPointCloud();

  std::vector<glm::vec3> vals(psPoints->nPoints(), {1., 2., 3.});
  auto q1 = psPoints->addVectorQuantity("vals", vals);
  q1->setEnabled(true);
  polyscope::show(3);

  q1->updateData(vals);
  polyscope::show(3);

  // make sure vectors work in orthographic mode
  polyscope::view::setProjectionMode(polyscope::ProjectionMode::Orthographic);
  polyscope::show(3);
  polyscope::view::setProjectionMode(polyscope::ProjectionMode::Perspective);


  polyscope::removeAllStructures();
}


TEST_F(PolyscopeTest, PointCloudParam) {
  auto psPoints = registerPointCloud();
  std::vector<glm::vec2> param(psPoints->nPoints(), glm::vec2{.2, .3});

  auto q1 = psPoints->addParameterizationQuantity("param", param);
  q1->setEnabled(true);
  polyscope::show(3);

  psPoints->setPointRenderMode(polyscope::PointRenderMode::Quad);
  polyscope::show(3);

  auto q2 = psPoints->addLocalParameterizationQuantity("local param", param);
  psPoints->setPointRenderMode(polyscope::PointRenderMode::Sphere);
  q2->setEnabled(true);
  polyscope::show(3);

  psPoints->setPointRenderMode(polyscope::PointRenderMode::Quad);
  polyscope::show(3);

  q1->updateCoords(param);
  polyscope::show(3);

  polyscope::removeAllStructures();
}


TEST_F(PolyscopeTest, PointCloudScalarRadius) {
  auto psPoints = registerPointCloud();
  std::vector<double> vScalar(psPoints->nPoints(), 7.);
  std::vector<double> vScalar2(psPoints->nPoints(), 7.);
  auto q1 = psPoints->addScalarQuantity("vScalar", vScalar);
  auto q2 = psPoints->addScalarQuantity("vScalar2", vScalar2);
  q1->setEnabled(true);

  psPoints->setPointRadiusQuantity(q1);
  polyscope::show(3);

  psPoints->setPointRenderMode(polyscope::PointRenderMode::Quad);
  polyscope::show(3);

  psPoints->setPointRadiusQuantity("vScalar2");
  polyscope::show(3);

  psPoints->setPointRadiusQuantity("vScalar2", false); // no autoscaling
  polyscope::show(3);

  q2->updateData(vScalar2);
  polyscope::show(3);

  psPoints->clearPointRadiusQuantity();
  polyscope::show(3);

  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, PointCloudScalarTransparency) {
  auto psPoints = registerPointCloud();
  std::vector<double> vScalar(psPoints->nPoints(), 7.);
  std::vector<double> vScalar2(psPoints->nPoints(), 7.);
  auto q1 = psPoints->addScalarQuantity("vScalar", vScalar);
  auto q2 = psPoints->addScalarQuantity("vScalar2", vScalar2);
  q1->setEnabled(true);

  psPoints->setTransparencyQuantity(q1);
  polyscope::show(3);

  psPoints->setPointRenderMode(polyscope::PointRenderMode::Quad);
  polyscope::show(3);

  psPoints->setTransparencyQuantity("vScalar2");
  polyscope::show(3);

  // Change transparency settings
  polyscope::options::transparencyMode = polyscope::TransparencyMode::Simple;
  polyscope::show(3);

  q2->updateData(vScalar2);
  polyscope::show(3);

  polyscope::options::transparencyMode = polyscope::TransparencyMode::None;
  polyscope::show(3);
  polyscope::options::transparencyMode = polyscope::TransparencyMode::Pretty;

  psPoints->clearPointRadiusQuantity();
  polyscope::show(3);

  polyscope::options::transparencyMode = polyscope::TransparencyMode::None;
  polyscope::show(3);

  // render transparency with viewports
  polyscope::view::createViewportGrid(2, 1);
  polyscope::options::transparencyMode = polyscope::TransparencyMode::Pretty;
  polyscope::show(3);
  polyscope::options::transparencyMode = polyscope::TransparencyMode::None;
  polyscope::view::createViewportGrid(1, 1);

  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, PointCloudDynamicResize) {
  auto psPoints = polyscope::registerPointCloud("dynamic_pc", std::vector<glm::vec3>(4, {0, 0, 0}));
  psPoints->reservePointCapacity(16);
  auto sq = psPoints->addScalarQuantity("s", std::vector<float>(4, 1.f));
  auto cq = psPoints->addColorQuantity("c", std::vector<glm::vec3>(4, {0.2f, 0.4f, 0.6f}));
  auto vq = psPoints->addVectorQuantity("v", std::vector<glm::vec3>(4, {0.f, 1.f, 0.f}));
  auto pq = psPoints->addParameterizationQuantity("uv", std::vector<glm::vec2>(4, {0.5f, 0.5f}));
  sq->setEnabled(true);
  polyscope::show(2);

  // updatePointPositions rejects size change; updatePoints grows past capacity
  std::vector<glm::vec3> pts(24, {0.5f, 0.5f, 0.5f});
  EXPECT_POLYSCOPE_THROW(psPoints->updatePointPositions(pts), std::runtime_error);
  psPoints->updatePoints(pts);
  EXPECT_EQ(psPoints->nPoints(), 24u);
  EXPECT_POLYSCOPE_THROW(polyscope::show(1), std::runtime_error); // stale quantity sizes

  sq->updateData(std::vector<float>(24, 2.f));
  cq->updateData(std::vector<glm::vec3>(24, {0.8f, 0.1f, 0.2f}));
  vq->updateData(std::vector<glm::vec3>(24, {1.f, 0.f, 0.f}));
  pq->updateCoords(std::vector<glm::vec2>(24, {0.1f, 0.9f}));
  polyscope::show(2);
  polyscope::pickAtBufferInds(glm::ivec2(50, 50));

  // Shrink to empty
  psPoints->updatePoints(std::vector<glm::vec3>{});
  sq->updateData(std::vector<float>{});
  cq->updateData(std::vector<glm::vec3>{});
  vq->updateData(std::vector<glm::vec3>{});
  pq->updateCoords(std::vector<glm::vec2>{});
  polyscope::show(2);

  polyscope::removeAllStructures();
}
