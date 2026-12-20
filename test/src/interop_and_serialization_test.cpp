// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run

#include "polyscope_test.h"


// ============================================================
// =============== Managed Buffer Access
// ============================================================

TEST_F(PolyscopeTest, ManagedBufferAccess) {

  // register point cloud
  auto psPoints = registerPointCloud("test_cloud1");
  std::vector<double> vScalar(psPoints->nPoints(), 7.);
  auto q2 = psPoints->addScalarQuantity("vScalar", vScalar);
  q2->setEnabled(true);


  // make sure we can get its buffers
  polyscope::render::ManagedBuffer<glm::vec3>& bufferPos = psPoints->getManagedBuffer<glm::vec3>("points");
  polyscope::render::ManagedBuffer<float>& bufferScalar = q2->getManagedBuffer<float>("values");


  size_t dimX = 300;
  size_t dimY = 200;
  // register an image quantity
  std::vector<std::array<float, 3>> valsRGB(dimX * dimY, std::array<float, 3>{0.44, 0.55, 0.66});
  polyscope::ColorImageQuantity* im =
      polyscope::addColorImageQuantity("im color", dimX, dimY, valsRGB, polyscope::ImageOrigin::UpperLeft);
  polyscope::render::ManagedBuffer<glm::vec3>& bufferColor = im->getManagedBuffer<glm::vec3>("colors");
  (void)bufferColor;

  std::vector<std::array<float, 4>> valsRGBA(dimX * dimY, std::array<float, 4>{0.44, 0.55, 0.66, 0.77});
  polyscope::ColorAlphaImageQuantity* imAlpha =
      polyscope::addColorAlphaImageQuantity("im color alpha", dimX, dimY, valsRGBA, polyscope::ImageOrigin::UpperLeft);
  polyscope::render::ManagedBuffer<glm::vec4>& bufferColorAlpha = imAlpha->getManagedBuffer<glm::vec4>("colors");
  (void)bufferColorAlpha;

  polyscope::removeAllStructures();
}

TEST_F(PolyscopeTest, ManagedBufferCapacity) {
  polyscope::render::ManagedBuffer<float> mb(nullptr, "cap_test", std::vector<float>{1.f, 2.f, 3.f, 4.f});
  EXPECT_POLYSCOPE_THROW(mb.setCapacity(10), std::exception);
  EXPECT_POLYSCOPE_THROW(mb.resize(6), std::exception);
  mb.setAllowResize(true);
  EXPECT_EQ(mb.size(), 4u);
  EXPECT_EQ(mb.capacity(), 4u);
  EXPECT_EQ(mb.getDataCopy(), (std::vector<float>{1.f, 2.f, 3.f, 4.f}));

  // Explicit capacity growth preserves size and data; shrinking below size throws
  mb.setCapacity(10);
  EXPECT_EQ(mb.size(), 4u);
  EXPECT_EQ(mb.capacity(), 10u);
  EXPECT_EQ(mb.getDataCopy(), (std::vector<float>{1.f, 2.f, 3.f, 4.f}));
  EXPECT_POLYSCOPE_THROW(mb.setCapacity(2), std::exception);

  // Within-capacity resize does not reallocate; out-of-bounds respects size(), not capacity()
  EXPECT_FALSE(mb.resize(6));
  EXPECT_EQ(mb.size(), 6u);
  EXPECT_EQ(mb.capacity(), 10u);
  mb.setDataHost({10.f, 20.f, 30.f, 40.f, 50.f, 60.f});
  EXPECT_FALSE(mb.resize(3));
  EXPECT_EQ(mb.getDataCopy(), (std::vector<float>{10.f, 20.f, 30.f}));
  EXPECT_POLYSCOPE_THROW(mb.getValue(3), std::exception);
  EXPECT_POLYSCOPE_THROW(mb.setDataHost(std::vector<float>(11, 0.f)), std::exception);

  // GPU buffer stays allocated at capacity across within-capacity resizes and reallocates in-place on growth
  auto gpuBuf = mb.getRenderAttributeBuffer();
  EXPECT_EQ(gpuBuf->getBufferSize(), mb.capacity());

  EXPECT_FALSE(mb.resize(5));
  mb.ensureDeviceBufferPopulated();
  EXPECT_EQ(mb.getRenderAttributeBuffer(), gpuBuf);
  EXPECT_EQ(gpuBuf->getBufferSize(), 10u);

  // Growth beyond capacity triggers amortized doubling and in-place GPU reallocation
  EXPECT_TRUE(mb.resize(12));
  EXPECT_EQ(mb.size(), 12u);
  EXPECT_GE(mb.capacity(), 20u);
  EXPECT_EQ(mb.getValue(0), 10.f);
  EXPECT_EQ(mb.getValue(2), 30.f);
  mb.ensureDeviceBufferPopulated();
  EXPECT_EQ(mb.getRenderAttributeBuffer(), gpuBuf);
  EXPECT_EQ(gpuBuf->getBufferSize(), mb.capacity());

  // Shrinking capacity also resizes the underlying GPU buffer to match
  mb.setCapacity(12);
  EXPECT_EQ(mb.capacity(), 12u);
  EXPECT_EQ(gpuBuf->getBufferSize(), 12u);
}

TEST_F(PolyscopeTest, ManagedBufferDeviceSync) {
  polyscope::render::ManagedBuffer<float> mb(nullptr, "sync_test", std::vector<float>{1.f, 2.f, 3.f, 4.f});
  mb.setAllowResize(true);
  mb.setCapacity(8);
  auto gpuBuf = mb.getRenderAttributeBuffer();

  // Simulate external GPU write (e.g., CUDA-OpenGL interop)
  std::vector<float> gpuVals = {10.f, 20.f, 30.f, 40.f, 0.f, 0.f, 0.f, 0.f};
  gpuBuf->setData(gpuVals);
  mb.markDeviceBufferUpdated();

  // Single-element and full readback
  float v2 = mb.getValue(2);
  std::vector<float> hostCopy = mb.getDataCopy();
  EXPECT_EQ(hostCopy.size(), 4u);
  if (testBackend != "openGL_mock") {
    EXPECT_FLOAT_EQ(v2, 30.f);
    EXPECT_EQ(hostCopy, (std::vector<float>{10.f, 20.f, 30.f, 40.f}));
  }

  // Within-capacity resize while device-canonical should not clobber GPU data
  gpuBuf->setData(std::vector<float>{77.f, 88.f}, /*offset=*/1, /*count=*/2);
  mb.markDeviceBufferUpdated();
  EXPECT_FALSE(mb.resize(3));
  EXPECT_EQ(mb.size(), 3u);
  if (testBackend != "openGL_mock") {
    EXPECT_FLOAT_EQ(mb.getValue(0), 10.f);
    EXPECT_FLOAT_EQ(mb.getValue(1), 77.f);
    EXPECT_FLOAT_EQ(mb.getValue(2), 88.f);
  }
  EXPECT_FALSE(mb.resize(4));

  // Growing while device-canonical should read back valid elements before reallocating
  gpuVals[0] = 99.f;
  gpuBuf->setData(gpuVals);
  mb.markDeviceBufferUpdated();
  EXPECT_TRUE(mb.resize(12));
  EXPECT_EQ(mb.size(), 12u);
  EXPECT_GE(mb.capacity(), 16u);
  if (testBackend != "openGL_mock") {
    EXPECT_FLOAT_EQ(mb.getValue(0), 99.f);
    EXPECT_FLOAT_EQ(mb.getValue(3), 40.f);
  }
}

TEST_F(PolyscopeTest, ManagedBufferLazyCompute) {
  int computeCount = 0;
  std::unique_ptr<polyscope::render::ManagedBuffer<float>> mbPtr;
  mbPtr = std::make_unique<polyscope::render::ManagedBuffer<float>>(nullptr, "lazy_test", [&]() {
    computeCount++;
    mbPtr->resize(3);
    mbPtr->setDataHost({static_cast<float>(computeCount), 2.f, 3.f});
  });
  auto& mb = *mbPtr;

  // Should not compute before first access, even after pre-reserving capacity
  mb.setCapacity(8);
  mb.recomputeIfPopulated();
  EXPECT_EQ(computeCount, 0);

  // First access triggers computation once
  EXPECT_FLOAT_EQ(mb.getValue(0), 1.f);
  EXPECT_FLOAT_EQ(mb.getValue(2), 3.f);
  EXPECT_EQ(computeCount, 1);

  // Recompute now runs since buffer is populated
  mb.recomputeIfPopulated();
  EXPECT_EQ(computeCount, 2);
  EXPECT_FLOAT_EQ(mb.getValue(0), 2.f);

  // Pull-based transitive dependency tracking (src -> mid -> leaf)
  int midCount = 0, leafCount = 0;
  polyscope::render::ManagedBuffer<float> depSrc(nullptr, "dep_src", std::vector<float>{1.f, 2.f});
  polyscope::render::ManagedBuffer<float> depMid(nullptr, "dep_mid",
                                                 [&]() {
                                                   midCount++;
                                                   depSrc.ensureHostBufferPopulated();
                                                   depMid.resize(2);
                                                   depMid.setDataHost(
                                                       {depSrc.getHostValue(0) * 10.f, depSrc.getHostValue(1) * 10.f});
                                                 },
                                                 {&depSrc});
  polyscope::render::ManagedBuffer<float> depLeaf(nullptr, "dep_leaf",
                                                  [&]() {
                                                    leafCount++;
                                                    depMid.ensureHostBufferPopulated();
                                                    depLeaf.resize(2);
                                                    depLeaf.setDataHost(
                                                        {depMid.getHostValue(0) + 1.f, depMid.getHostValue(1) + 1.f});
                                                  },
                                                  {&depMid});

  // Stays lazy when upstream changes before any access
  depSrc.setDataHost({3.f, 4.f});
  EXPECT_EQ(midCount, 0);
  EXPECT_EQ(leafCount, 0);

  // Pull triggers transitive compute once, then caches
  EXPECT_FLOAT_EQ(depLeaf.getValue(0), 31.f);
  EXPECT_FLOAT_EQ(depLeaf.getValue(1), 41.f);
  EXPECT_EQ(midCount, 1);
  EXPECT_EQ(leafCount, 1);

  // Upstream update invalidates both mid and leaf lazily on next pull
  depSrc.setDataHost({5.f, 6.f});
  EXPECT_EQ(midCount, 1);
  EXPECT_EQ(leafCount, 1);
  EXPECT_FLOAT_EQ(depLeaf.getValue(0), 51.f);
  EXPECT_EQ(midCount, 2);
  EXPECT_EQ(leafCount, 2);
}

TEST_F(PolyscopeTest, ManagedBufferIndexedViews) {

  // NOTE: this also exercises the openGL vertex transform feedback functionality

  polyscope::render::ManagedBuffer<float> src(nullptr, "idx_src", std::vector<float>{10.f, 20.f, 30.f, 40.f});
  polyscope::render::ManagedBuffer<uint32_t> indices(nullptr, "idx_ind", std::vector<uint32_t>{3, 1, 0, 1});
  indices.setAllowResize(true);

  EXPECT_EQ(src.getIndexedDataCopy(indices), (std::vector<float>{40.f, 20.f, 10.f, 20.f}));

  // Indexed view is a lazy GPU-gathered ManagedBuffer with pull dependencies on src and indices
  polyscope::render::ManagedBuffer<float> view(nullptr, "idx_view", polyscope::render::gatherFrom(src, indices));
  std::shared_ptr<polyscope::render::AttributeBuffer> viewBuf = view.getRenderAttributeBuffer();
  if (testBackend != "openGL_mock") {
    EXPECT_EQ(viewBuf->getDataRange_float(0, 4), (std::vector<float>{40.f, 20.f, 10.f, 20.f}));
  }

  // Host source update -> GPU gather on view sync
  src.setDataHost({1.f, 2.f, 3.f, 4.f});
  view.ensureDeviceBufferPopulated();
  EXPECT_EQ(src.getIndexedDataCopy(indices), (std::vector<float>{4.f, 2.f, 1.f, 2.f}));
  if (testBackend != "openGL_mock") {
    EXPECT_EQ(viewBuf->getDataRange_float(0, 4), (std::vector<float>{4.f, 2.f, 1.f, 2.f}));
  }

  // Index buffer update -> also triggers GPU gather on view sync
  indices.setDataHost({0, 1, 2, 3});
  view.ensureDeviceBufferPopulated();
  if (testBackend != "openGL_mock") {
    EXPECT_EQ(viewBuf->getDataRange_float(0, 4), (std::vector<float>{1.f, 2.f, 3.f, 4.f}));
  }

  // Shrinking indices within capacity should only gather up to indices.size()
  EXPECT_FALSE(indices.resize(2));
  view.ensureDeviceBufferPopulated();
  EXPECT_EQ(view.size(), 2u);
  EXPECT_EQ(view.capacity(), 4u);
  EXPECT_EQ(src.getIndexedDataCopy(indices), (std::vector<float>{1.f, 2.f}));

  // Growing indices beyond capacity uses amortized doubling and keeps VBO size == capacity()
  EXPECT_TRUE(indices.resize(5));
  indices.setDataHost({0, 1, 2, 3, 2});
  view.ensureDeviceBufferPopulated();
  EXPECT_EQ(view.size(), 5u);
  EXPECT_EQ(view.capacity(), 8u);
  EXPECT_EQ(viewBuf->getBufferSize(), 8u);
  if (testBackend != "openGL_mock") {
    EXPECT_EQ(viewBuf->getDataRange_float(0, 5), (std::vector<float>{1.f, 2.f, 3.f, 4.f, 3.f}));
  }

  // setCapacity() on a pre-reserved or stale gatherFrom buffer keeps VBO size == capacity()
  polyscope::render::ManagedBuffer<float> reservedView(nullptr, "idx_reserved_view",
                                                       polyscope::render::gatherFrom(src, indices));
  reservedView.setCapacity(16);
  std::shared_ptr<polyscope::render::AttributeBuffer> reservedBuf = reservedView.getRenderAttributeBuffer();
  EXPECT_EQ(reservedView.size(), 5u);
  EXPECT_EQ(reservedView.capacity(), 16u);
  EXPECT_EQ(reservedBuf->getBufferSize(), 16u);
  src.setDataHost({10.f, 20.f, 30.f, 40.f});
  reservedView.setCapacity(24);
  EXPECT_EQ(reservedView.capacity(), 24u);
  EXPECT_EQ(reservedBuf->getBufferSize(), 24u);
  reservedView.ensureDeviceBufferPopulated();
  if (testBackend != "openGL_mock") {
    EXPECT_EQ(reservedBuf->getDataRange_float(0, 5), (std::vector<float>{10.f, 20.f, 30.f, 40.f, 30.f}));
  }

  // Multi-word type (vec3), device-only update (no CPU readback), and empty index buffer
  polyscope::render::ManagedBuffer<glm::vec3> vecSrc(
      nullptr, "idx_vec3_src", std::vector<glm::vec3>{{1.f, 2.f, 3.f}, {4.f, 5.f, 6.f}, {7.f, 8.f, 9.f}});
  polyscope::render::ManagedBuffer<uint32_t> vecInds(nullptr, "idx_vec3_ind", std::vector<uint32_t>{2, 0, 1});
  polyscope::render::ManagedBuffer<glm::vec3> vecView(nullptr, "idx_vec3_view",
                                                      polyscope::render::gatherFrom(vecSrc, vecInds));
  std::shared_ptr<polyscope::render::AttributeBuffer> vecViewBuf = vecView.getRenderAttributeBuffer();
  if (testBackend != "openGL_mock") {
    EXPECT_EQ(vecViewBuf->getDataRange_vec3(0, 3),
              (std::vector<glm::vec3>{{7.f, 8.f, 9.f}, {1.f, 2.f, 3.f}, {4.f, 5.f, 6.f}}));

    vecSrc.getRenderAttributeBuffer()->setData(
        std::vector<glm::vec3>{{10.f, 11.f, 12.f}, {13.f, 14.f, 15.f}, {16.f, 17.f, 18.f}});
    vecSrc.markDeviceBufferUpdated();
    vecView.ensureDeviceBufferPopulated();
    EXPECT_NE(vecSrc.summaryString().find("hostValid: F"), std::string::npos);
    EXPECT_EQ(vecViewBuf->getDataRange_vec3(0, 3),
              (std::vector<glm::vec3>{{16.f, 17.f, 18.f}, {10.f, 11.f, 12.f}, {13.f, 14.f, 15.f}}));
  }
  polyscope::render::ManagedBuffer<uint32_t> emptyInds(nullptr, "idx_empty_ind", std::vector<uint32_t>{});
  polyscope::render::ManagedBuffer<glm::vec3> emptyView(nullptr, "idx_empty_view",
                                                        polyscope::render::gatherFrom(vecSrc, emptyInds));
  EXPECT_NO_THROW(emptyView.getRenderAttributeBuffer());
}

TEST_F(PolyscopeTest, ManagedBufferTextures) {
  // 1D texture: capacity growth after GPU buffer allocation
  polyscope::render::ManagedBuffer<float> tex1d(nullptr, "tex1d_test");
  tex1d.setAsType(polyscope::DeviceBufferType::Texture1d);
  tex1d.setAllowResize(true);
  tex1d.setCapacity(4);
  tex1d.setDataHost({1.f, 2.f, 3.f, 4.f});
  EXPECT_EQ(tex1d.getTextureSize()[0], 4u);
  auto gpuTex1d = tex1d.getRenderTextureBuffer();
  EXPECT_TRUE(tex1d.resize(8));
  tex1d.setDataHost(std::vector<float>(8, 5.f));
  EXPECT_NO_THROW(tex1d.ensureDeviceBufferPopulated());
  EXPECT_EQ(tex1d.getRenderTextureBuffer(), gpuTex1d);

  // 2D texture: empty construction -> setTextureSize -> populate -> resize
  polyscope::render::ManagedBuffer<float> tex2d(nullptr, "tex2d_test");
  tex2d.setAsType(polyscope::DeviceBufferType::Texture2d);
  tex2d.setTextureSize(2, 3);
  EXPECT_POLYSCOPE_THROW(tex2d.setDataHost(std::vector<float>(3, 1.f)), std::exception);
  tex2d.setDataHost(std::vector<float>(6, 1.f));
  auto gpuTex2d = tex2d.getRenderTextureBuffer();
  tex2d.setTextureSize(4, 2);
  tex2d.setDataHost(std::vector<float>(8, 2.f));
  EXPECT_NO_THROW(tex2d.ensureDeviceBufferPopulated());
  EXPECT_EQ(tex2d.getRenderTextureBuffer(), gpuTex2d);
}
