// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run

#pragma once

#include "polyscope/render/color_maps.h"
#include "polyscope/scalar_quantity.h"
#include "polyscope/sparse_volume_grid.h"
#include "polyscope/sparse_volume_grid_quantity.h"

#include <vector>

namespace polyscope {

class SparseVolumeGridScalarQuantity : public SparseVolumeGridQuantity,
                                       public ScalarQuantity<SparseVolumeGridScalarQuantity> {
public:
  SparseVolumeGridScalarQuantity(std::string name, SparseVolumeGrid& grid, const std::string& definedOn_,
                                 const std::vector<float>& values_, DataType dataType_);

  virtual void draw() override;
  virtual void buildCustomUI() override;
  virtual void refresh() override;

  virtual std::string niceName() override;

protected:
  const std::string definedOn;
  std::shared_ptr<render::ShaderProgram> program;
  virtual void createProgram() = 0;
};

// ========================================================
// ==========            Cell Scalar             ==========
// ========================================================

class SparseVolumeGridCellScalarQuantity : public SparseVolumeGridScalarQuantity {
public:
  SparseVolumeGridCellScalarQuantity(std::string name, SparseVolumeGrid& grid, const std::vector<float>& cellValues,
                                     DataType dataType);

  virtual void createProgram() override;
  virtual void buildCellInfoGUI(size_t cellInd) override;
  virtual void checkQuantitySizeMatchesParentStructure() override;
};


// ========================================================
// ==========            Node Scalar             ==========
// ========================================================

class SparseVolumeGridNodeScalarQuantity : public SparseVolumeGridScalarQuantity {
public:
  SparseVolumeGridNodeScalarQuantity(std::string name, SparseVolumeGrid& grid,
                                     const std::vector<glm::ivec3>& nodeIndices, const std::vector<float>& nodeValues,
                                     DataType dataType);

  virtual void createProgram() override;
  virtual void buildNodeInfoGUI(size_t nodeInd) override;
  virtual void checkQuantitySizeMatchesParentStructure() override;
  bool getNodeIndicesAreCanonical() const { return nodeIndicesAreCanonical; }

  // 1-arg updateData(values) expects values in canonical node order; 2-arg updateData(nodeIndices, values)
  // canonicalizes arbitrary-order node data on host.
  using ScalarQuantity<SparseVolumeGridScalarQuantity>::updateData;
  template <class TI, class TV>
  void updateData(const TI& nodeIndices, const TV& nodeValues);

protected:
  void updateDataImpl(const std::vector<glm::ivec3>& nodeIndices, const std::vector<float>& nodeValues);
  bool nodeIndicesAreCanonical; // true if user-provided indices matched canonical order exactly (set by constructor)

  // Transient gathered buffers for rendering (one per cube corner)
  std::array<std::unique_ptr<render::ManagedBuffer<float>>, 8> cornerValues;
};

} // namespace polyscope

#include "polyscope/sparse_volume_grid_scalar_quantity.ipp"
