// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run

#pragma once

#include "polyscope/color_quantity.h"
#include "polyscope/sparse_volume_grid.h"
#include "polyscope/sparse_volume_grid_quantity.h"

#include <vector>

namespace polyscope {

class SparseVolumeGridColorQuantity : public SparseVolumeGridQuantity,
                                      public ColorQuantity<SparseVolumeGridColorQuantity> {
public:
  // Node color constructor
  SparseVolumeGridColorQuantity(std::string name, SparseVolumeGrid& grid, const std::string& definedOn_,
                                const std::vector<glm::vec3>& colors_);

  virtual void draw() override;
  virtual void refresh() override;

  virtual std::string niceName() override;

protected:
  const std::string definedOn;
  std::shared_ptr<render::ShaderProgram> program;
  virtual void createProgram() = 0;
};

// ========================================================
// ==========            Cell Color              ==========
// ========================================================

class SparseVolumeGridCellColorQuantity : public SparseVolumeGridColorQuantity {
public:
  SparseVolumeGridCellColorQuantity(std::string name, SparseVolumeGrid& grid, const std::vector<glm::vec3>& cellColors);

  virtual void createProgram() override;
  virtual void buildCellInfoGUI(size_t cellInd) override;
  virtual void checkQuantitySizeMatchesParentStructure() override;
};


// ========================================================
// ==========            Node Color              ==========
// ========================================================

class SparseVolumeGridNodeColorQuantity : public SparseVolumeGridColorQuantity {
public:
  SparseVolumeGridNodeColorQuantity(std::string name, SparseVolumeGrid& grid,
                                    const std::vector<glm::ivec3>& nodeIndices,
                                    const std::vector<glm::vec3>& nodeColors);

  virtual void createProgram() override;
  virtual void buildNodeInfoGUI(size_t nodeInd) override;
  virtual void checkQuantitySizeMatchesParentStructure() override;
  bool getNodeIndicesAreCanonical() const { return nodeIndicesAreCanonical; }

  // 1-arg updateData(colors) expects colors in canonical node order; 2-arg updateData(nodeIndices, colors)
  // canonicalizes arbitrary-order node data on host.
  using ColorQuantity<SparseVolumeGridColorQuantity>::updateData;
  template <class TI, class TC>
  void updateData(const TI& nodeIndices, const TC& nodeColors);

protected:
  void updateDataImpl(const std::vector<glm::ivec3>& nodeIndices, const std::vector<glm::vec3>& nodeColors);
  bool nodeIndicesAreCanonical; // true if user-provided indices matched canonical order exactly (set by constructor)

  // Transient gathered buffers for rendering (one per cube corner)
  std::array<std::unique_ptr<render::ManagedBuffer<glm::vec3>>, 8> cornerColors;
};

} // namespace polyscope

#include "polyscope/sparse_volume_grid_color_quantity.ipp"
