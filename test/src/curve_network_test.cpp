// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run

#include "polyscope_test.h"

// ============================================================
// =============== Curve network tests
// ============================================================


TEST_F(PolyscopeTest, ShowCurveNetwork) {
  auto psCurve = registerCurveNetwork();

  // Make sure we actually added the mesh
  polyscope::show(3);
  EXPECT_TRUE(polyscope::hasCurveNetwork("test1"));
  EXPECT_FALSE(polyscope::hasCurveNetwork("test2"));
  polyscope::removeAllStructures();
  EXPECT_FALSE(polyscope::hasCurveNetwork("test1"));
}

TEST_F(PolyscopeTest, EmptyCurveNetwork) {
  std::vector<glm::vec3> points;
  std::vector<std::array<size_t, 2>> edges;
  polyscope::registerCurveNetwork("empty", points, edges);
  polyscope::show(3);
  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, CurveNetworkAppearance) {
  auto psCurve = registerCurveNetwork();

  // Material
  psCurve->setMaterial("wax");
  EXPECT_EQ(psCurve->getMaterial(), "wax");
  polyscope::show(3);

  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, CurveNetworkOrthographicRendering) {
  auto psCurve = registerCurveNetwork();

  polyscope::view::setProjectionMode(polyscope::ProjectionMode::Orthographic);
  polyscope::show(3);
  polyscope::view::setProjectionMode(polyscope::ProjectionMode::Perspective);

  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, CurveNetworkPick) {
  auto psCurve = registerCurveNetwork();

  // Don't bother trying to actually click on anything, but make sure this doesn't crash
  polyscope::pickAtBufferInds(glm::ivec2(77, 88));

  // make sure it works in orthographic mode
  polyscope::view::setProjectionMode(polyscope::ProjectionMode::Orthographic);
  polyscope::pickAtBufferInds(glm::ivec2(77, 88));
  polyscope::view::setProjectionMode(polyscope::ProjectionMode::Perspective);

  polyscope::removeAllStructures();
}


TEST_F(PolyscopeTest, CurveNetworkColorNode) {
  auto psCurve = registerCurveNetwork();
  std::vector<glm::vec3> vColors(psCurve->nNodes(), glm::vec3{.2, .3, .4});
  auto q1 = psCurve->addNodeColorQuantity("vcolor", vColors);
  q1->setEnabled(true);
  polyscope::show(3);
  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, CurveNetworkColorFace) {
  auto psCurve = registerCurveNetwork();
  std::vector<glm::vec3> eColors(psCurve->nEdges(), glm::vec3{.2, .3, .4});
  auto q2 = psCurve->addEdgeColorQuantity("eColor", eColors);
  q2->setEnabled(true);
  polyscope::show(3);
  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, CurveNetworkScalarNode) {
  auto psCurve = registerCurveNetwork();
  std::vector<double> vScalar(psCurve->nNodes(), 7.);
  auto q1 = psCurve->addNodeScalarQuantity("vScalar", vScalar);
  q1->setEnabled(true);
  polyscope::show(3);
  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, CurveNetworkScalarCategoricalNode) {
  auto psCurve = registerCurveNetwork();
  std::vector<double> vScalar(psCurve->nNodes(), 7.);
  auto q1 = psCurve->addNodeScalarQuantity("vScalar", vScalar, polyscope::DataType::CATEGORICAL);
  q1->setEnabled(true);
  polyscope::show(3);
  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, CurveNetworkScalarEdge) {
  auto psCurve = registerCurveNetwork();
  std::vector<double> eScalar(psCurve->nEdges(), 9.);
  auto q3 = psCurve->addEdgeScalarQuantity("eScalar", eScalar);
  q3->setEnabled(true);
  polyscope::show(3);
  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, CurveNetworkScalarCategoricalEdge) {
  auto psCurve = registerCurveNetwork();
  std::vector<double> eScalar(psCurve->nEdges(), 9.);
  auto q3 = psCurve->addEdgeScalarQuantity("eScalar", eScalar, polyscope::DataType::CATEGORICAL);
  q3->setEnabled(true);
  polyscope::show(3);
  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, CurveNetworkNodeScalarRadius) {
  auto psCurve = registerCurveNetwork();

  std::mt19937 gen(12345);
  std::uniform_int_distribution<> dis(1, 10);

  std::vector<double> vScalar(psCurve->nNodes(), 0.1);
  std::vector<double> vScalar2(psCurve->nNodes(), 0.1);
  std::generate(vScalar.begin(), vScalar.end(), [&]() { return dis(gen); });
  std::generate(vScalar2.begin(), vScalar2.end(), [&]() { return dis(gen); });

  auto q1 = psCurve->addNodeScalarQuantity("vScalar", vScalar);
  auto q2 = psCurve->addNodeScalarQuantity("vScalar2", vScalar2);
  q1->setEnabled(true);

  psCurve->setNodeRadiusQuantity(q1);
  polyscope::show(3);

  psCurve->setNodeRadiusQuantity("vScalar2");
  polyscope::show(3);

  psCurve->setNodeRadiusQuantity("vScalar2", false); // no autoscaling
  polyscope::show(3);

  psCurve->clearNodeRadiusQuantity();
  polyscope::show(3);

  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, CurveNetworkEdgeScalarRadius) {
  auto psCurve = registerCurveNetwork();

  std::mt19937 gen(12345);
  std::uniform_int_distribution<> dis(1, 10);

  std::vector<double> eScalar(psCurve->nEdges(), 0.1);
  std::vector<double> eScalar2(psCurve->nEdges(), 0.1);
  std::generate(eScalar.begin(), eScalar.end(), [&]() { return dis(gen); });
  std::generate(eScalar2.begin(), eScalar2.end(), [&]() { return dis(gen); });

  auto q1 = psCurve->addEdgeScalarQuantity("eScalar", eScalar);
  auto q2 = psCurve->addEdgeScalarQuantity("eScalar2", eScalar2);
  q1->setEnabled(true);

  psCurve->setEdgeRadiusQuantity(q1);
  polyscope::show(3);

  psCurve->setEdgeRadiusQuantity("eScalar2");
  polyscope::show(3);

  psCurve->setEdgeRadiusQuantity("eScalar2", false); // no autoscaling
  polyscope::show(3);

  psCurve->clearEdgeRadiusQuantity();
  polyscope::show(3);

  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, CurveNetworkNodeAndEdgeScalarRadius) {
  auto psCurve = registerCurveNetwork();

  std::mt19937 gen(12345);
  std::uniform_int_distribution<> dis(1, 10);

  std::vector<double> vScalar(psCurve->nNodes(), 0.1);
  std::generate(vScalar.begin(), vScalar.end(), [&]() { return dis(gen); });
  auto q1v = psCurve->addNodeScalarQuantity("vScalar", vScalar);
  q1v->setEnabled(true);

  std::vector<double> eScalar(psCurve->nEdges(), 0.1);
  std::generate(eScalar.begin(), eScalar.end(), [&]() { return dis(gen); });
  auto q1e = psCurve->addEdgeScalarQuantity("eScalar", eScalar);
  q1e->setEnabled(true);

  psCurve->setNodeRadiusQuantity(q1v);
  psCurve->setEdgeRadiusQuantity(q1e);
  polyscope::show(3);

  psCurve->clearNodeRadiusQuantity();
  polyscope::show(3);

  psCurve->setNodeRadiusQuantity(q1v, true);
  psCurve->setEdgeRadiusQuantity(q1e, true);
  polyscope::show(3);

  psCurve->setNodeRadiusQuantity(q1v);
  psCurve->setEdgeRadiusQuantity(q1e, true);
  polyscope::show(3);

  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, CurveNetworkVertexVector) {
  auto psCurve = registerCurveNetwork();
  std::vector<glm::vec3> vals(psCurve->nNodes(), {1., 2., 3.});
  auto q1 = psCurve->addNodeVectorQuantity("vals", vals);
  q1->setEnabled(true);
  polyscope::show(3);
  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, CurveNetworkFaceVector) {
  auto psCurve = registerCurveNetwork();
  std::vector<glm::vec3> vals(psCurve->nEdges(), {1., 2., 3.});
  auto q1 = psCurve->addEdgeVectorQuantity("vals", vals);
  q1->setEnabled(true);
  polyscope::show(3);
  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, CurveNetworkDynamicResize) {
  std::vector<glm::vec3> nodes0 = {{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}};
  std::vector<std::array<size_t, 2>> edges0 = {{0, 1}, {1, 2}, {2, 3}};
  auto psCurve = polyscope::registerCurveNetwork("dynamic_cn", nodes0, edges0);
  psCurve->reserveCurveNetworkCapacity(16, 16);
  auto nsq = psCurve->addNodeScalarQuantity("ns", std::vector<float>(4, 1.f));
  auto esq = psCurve->addEdgeScalarQuantity("es", std::vector<float>(3, 1.f));
  auto ncq = psCurve->addNodeColorQuantity("nc", std::vector<glm::vec3>(4, {0.2f, 0.4f, 0.6f}));
  auto ecq = psCurve->addEdgeColorQuantity("ec", std::vector<glm::vec3>(3, {0.6f, 0.2f, 0.4f}));
  auto nvq = psCurve->addNodeVectorQuantity("nv", std::vector<glm::vec3>(4, {0, 1, 0}));
  auto evq = psCurve->addEdgeVectorQuantity("ev", std::vector<glm::vec3>(3, {1, 0, 0}));
  nsq->setEnabled(true);
  polyscope::show(2);

  // updateNodePositions rejects size change; updateCurveNetwork grows past capacity
  std::vector<glm::vec3> nodes1(20, {0.5f, 0.5f, 0.5f});
  std::vector<std::array<size_t, 2>> edges1;
  for (size_t i = 0; i + 1 < nodes1.size(); i++) edges1.push_back({i, i + 1});
  EXPECT_POLYSCOPE_THROW(psCurve->updateNodePositions(nodes1), std::runtime_error);
  psCurve->updateCurveNetwork(nodes1, edges1);
  EXPECT_EQ(psCurve->nNodes(), 20u);
  EXPECT_EQ(psCurve->nEdges(), 19u);
  EXPECT_POLYSCOPE_THROW(polyscope::show(1), std::runtime_error); // stale quantity sizes

  nsq->updateData(std::vector<float>(20, 2.f));
  esq->updateData(std::vector<float>(19, 2.f));
  ncq->updateData(std::vector<glm::vec3>(20, {0.8f, 0.1f, 0.2f}));
  ecq->updateData(std::vector<glm::vec3>(19, {0.1f, 0.8f, 0.2f}));
  nvq->updateData(std::vector<glm::vec3>(20, {1, 0, 0}));
  evq->updateData(std::vector<glm::vec3>(19, {0, 0, 1}));
  polyscope::show(2);
  polyscope::pickAtBufferInds(glm::ivec2(50, 50));

  // Shrink to empty
  psCurve->updateCurveNetwork(std::vector<glm::vec3>{}, std::vector<std::array<size_t, 2>>{});
  nsq->updateData(std::vector<float>{});
  esq->updateData(std::vector<float>{});
  ncq->updateData(std::vector<glm::vec3>{});
  ecq->updateData(std::vector<glm::vec3>{});
  nvq->updateData(std::vector<glm::vec3>{});
  evq->updateData(std::vector<glm::vec3>{});
  polyscope::show(2);

  // Implicit edge presets (line / loop / segments)
  psCurve->removeAllQuantities();
  psCurve->updateCurveNetworkLine(nodes0);
  EXPECT_EQ(psCurve->nEdges(), 3u);
  psCurve->updateCurveNetworkLoop(nodes0);
  EXPECT_EQ(psCurve->nEdges(), 4u);
  psCurve->updateCurveNetworkSegments(nodes0);
  EXPECT_EQ(psCurve->nEdges(), 2u);
  polyscope::show(2);

  polyscope::removeAllStructures();
}
