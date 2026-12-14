// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run

#include "polyscope/simple_triangle_mesh.h"

#include "polyscope/integer_label_quantity.h"
#include "polyscope/pick.h"
#include "polyscope/polyscope.h"
#include "polyscope/render/engine.h"
#include "polyscope/simple_triangle_mesh_color_quantity.h"
#include "polyscope/simple_triangle_mesh_scalar_quantity.h"
#include "polyscope/view.h"

#include "imgui.h"

#include <fstream>
#include <iostream>

namespace polyscope {

// Initialize statics
const std::string SimpleTriangleMesh::structureTypeName = "Simple Triangle Mesh";

// Constructor
SimpleTriangleMesh::SimpleTriangleMesh(std::string name, std::vector<glm::vec3> vertices_,
                                       std::vector<glm::uvec3> faces_)
    : // clang-format off
      Structure(name, structureTypeName),
      vertices(this, uniquePrefix() + "vertices", std::move(vertices_)),
      faces(this, uniquePrefix() + "faces", std::move(faces_)),
      surfaceColor(uniquePrefix() + "surfaceColor", getNextUniqueColor()),
      edgeColor(uniquePrefix() + "edgeColor", glm::vec3{0., 0., 0.}),
      material(uniquePrefix() + "material", "clay"),
      edgeWidth(uniquePrefix() + "edgeWidth", 0.),
      backFacePolicy(uniquePrefix() + "backFacePolicy", BackFacePolicy::Different),
      backFaceColor(uniquePrefix() + "backFaceColor", glm::vec3(1.f - surfaceColor.get().r, 1.f - surfaceColor.get().g, 1.f - surfaceColor.get().b)),
      selectionMode(uniquePrefix() + "selectionMode", MeshSelectionMode::Auto)
// clang-format on
{
  vertices.setAllowResize(true);
  faces.setAllowResize(true);
  vertices.addDataChangedCallback([this](bool sizeChanged) {
    if (sizeChanged) resetSelectionIfStructure(this);
  });
  faces.addDataChangedCallback([this](bool sizeChanged) {
    if (sizeChanged) resetSelectionIfStructure(this);
  });
  cullWholeElements.setPassive(false);
  updateObjectSpaceBounds();
}

void SimpleTriangleMesh::buildCustomUI() {

  // Print stats
  long long int nVertsL = static_cast<long long int>(vertices.size());
  long long int nFacesL = static_cast<long long int>(faces.size());
  ImGui::Text("#verts: %lld  #faces: %lld", nVertsL, nFacesL);

  { // Colors
    if (ImGui::ColorEdit3("Color", &surfaceColor.get()[0], ImGuiColorEditFlags_NoInputs))
      setSurfaceColor(surfaceColor.get());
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


IndexLabelQuantity* SimpleTriangleMesh::addVertexIndexLabels(std::string name) {
  IndexLabelQuantity* q = addIndexLabelQuantity(name, vertices);
  q->setEnabled(true);
  return q;
}

void SimpleTriangleMesh::buildCustomOptionsUI() {
  if (ImGui::BeginMenu("Index Labels")) {
    buildIndexLabelsMenuItem(*this, "Vertices", "vertex index labels", [&]() { addVertexIndexLabels(); });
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

  // Selection mode
  if (ImGui::BeginMenu("Selection Mode")) {
    if (ImGui::MenuItem("auto", NULL, selectionMode.get() == MeshSelectionMode::Auto))
      setSelectionMode(MeshSelectionMode::Auto);
    if (ImGui::MenuItem("vertices only", NULL, selectionMode.get() == MeshSelectionMode::VerticesOnly))
      setSelectionMode(MeshSelectionMode::VerticesOnly);
    if (ImGui::MenuItem("faces only", NULL, selectionMode.get() == MeshSelectionMode::FacesOnly))
      setSelectionMode(MeshSelectionMode::FacesOnly);
    ImGui::EndMenu();
  }
}


void SimpleTriangleMesh::checkAllQuantitySizesMatch() {
  for (auto& x : quantities) {
    static_cast<SimpleTriangleMeshQuantity*>(x.second.get())->checkQuantitySizeMatchesParentStructure();
  }
}

void SimpleTriangleMesh::draw() {
  if (!isEnabled()) {
    return;
  }

  checkAllQuantitySizesMatch();

  if (getCullWholeElements()) setCullWholeElements(false); // whole elements not supported
  render::engine->setBackfaceCull(backFacePolicy.get() == BackFacePolicy::Cull);

  // If there is no dominant quantity, then this class is responsible for drawing the surface
  if (dominantQuantity == nullptr) {

    // Ensure we have prepared buffers
    ensureRenderProgramPrepared();

    // Set program uniforms
    setStructureUniforms(*program);
    setSimpleTriangleMeshUniforms(*program);
    render::engine->setMaterialUniforms(*program, material.get());
    program->setUniform("u_baseColor", surfaceColor.get());

    program->draw();
  }

  // Draw the quantities
  for (auto& x : quantities) {
    x.second->draw();
  }
  for (auto& x : floatingQuantities) {
    x.second->draw();
  }
}

void SimpleTriangleMesh::drawDelayed() {
  if (!isEnabled()) {
    return;
  }

  for (auto& x : quantities) {
    x.second->drawDelayed();
  }
  for (auto& x : floatingQuantities) {
    x.second->drawDelayed();
  }
}

void SimpleTriangleMesh::drawPick() {
  if (!isEnabled()) {
    return;
  }

  checkAllQuantitySizesMatch();

  // Ensure we have prepared buffers
  ensurePickProgramPrepared();

  if (getCullWholeElements()) setCullWholeElements(false); // whole elements not supported
  render::engine->setBackfaceCull(backFacePolicy.get() == BackFacePolicy::Cull);

  // Set uniforms
  setStructureUniforms(*pickProgram);
  setSimpleTriangleMeshUniforms(*pickProgram, false);
  setPickUniforms(*pickProgram);

  pickProgram->draw();

  for (auto& x : quantities) {
    x.second->drawPick();
  }
  for (auto& x : floatingQuantities) {
    x.second->drawPick();
  }
}

void SimpleTriangleMesh::drawPickDelayed() {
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

void SimpleTriangleMesh::setSimpleTriangleMeshUniforms(render::ShaderProgram& p, bool withSurfaceShade) {

  if (withSurfaceShade) {

    if (getEdgeWidth() > 0) {
      p.setUniform("u_edgeWidth", getEdgeWidth() * render::engine->getCurrentPixelScaling());
      p.setUniform("u_edgeColor", getEdgeColor());
    }

    if (backFacePolicy.get() == BackFacePolicy::Custom) {
      p.setUniform("u_backfaceColor", getBackFaceColor());
    }
  }

  p.setDrawCount(static_cast<uint32_t>(faces.size())); // this is indexed draw, so no x3 needed
}

void SimpleTriangleMesh::ensureRenderProgramPrepared() {
  // If already prepared, do nothing
  if (program) return;

  // clang-format off
  program = render::engine->requestShader("SIMPLE_MESH", 
    render::engine->addMaterialRules(getMaterial(),
      addSimpleTriangleMeshRules(
        {
          "SHADE_BASECOLOR"
        }
      )
    )
  );
  // clang-format on

  setSimpleTriangleMeshProgramGeometryAttributes(*program);

  render::engine->setMaterial(*program, getMaterial());
}

void SimpleTriangleMesh::ensurePickProgramPrepared() {

  if (!pickProgram) {
    // clang-format off
    pickProgram = render::engine->requestShader("SIMPLE_MESH",
      addSimpleTriangleMeshRules({"SIMPLE_MESH_PROPAGATE_FACE_PICK"}, false),
      render::ShaderReplacementDefaults::Pick);
    // clang-format on

    setSimpleTriangleMeshProgramGeometryAttributes(*pickProgram);
  }

  // Ensure pick index range covers all faces (allocate for capacity so amortized doubling avoids frequent reallocs)
  if (nFaces() > pickRangeSize) {
    pickRangeSize = faces.capacity();
    pickStart = pick::requestPickBufferRange(this, pickRangeSize);
  }
}

void SimpleTriangleMesh::setPickUniforms(render::ShaderProgram& p) {
  // Encode pickStart as two uint uniforms for the shader's 64-bit index arithmetic.
  // NOTE: must stay in sync with SIMPLE_MESH_PROPAGATE_FACE_PICK in surface_mesh_shaders.cpp
  // and with pick::indToVec() / pick::bitsForPickPacking in pick.ipp.
  p.setUniform("u_pickStartLow", static_cast<uint32_t>(pickStart & 0xFFFFFFFFull));
  p.setUniform("u_pickStartHigh", static_cast<uint32_t>(pickStart >> 32));
}

std::vector<std::string> SimpleTriangleMesh::addSimpleTriangleMeshRules(std::vector<std::string> initRules,
                                                                        bool withSurfaceShade) {

  initRules = addStructureRules(initRules);
  initRules = swapRule(initRules, "GENERATE_VIEW_POS", "MESH_PROPAGATE_VIEW_POS");

  if (withSurfaceShade) {
    if (!hasRule(initRules, "MESH_PROPAGATE_VIEW_POS")) {
      initRules.push_back("MESH_PROPAGATE_VIEW_POS");
    }
    initRules.push_back("MESH_COMPUTE_SHADE_NORMAL_FROM_VIEW_POS");

    // rules that only get used when we're shading the surface of the mesh
    if (getEdgeWidth() > 0) {
      initRules.push_back("SIMPLE_MESH_WIREFRAME_FROM_BUFFERS");
      initRules.push_back("MESH_WIREFRAME");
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

  return initRules;
}

void SimpleTriangleMesh::setSimpleTriangleMeshProgramGeometryAttributes(render::ShaderProgram& p) {
  p.setAttribute("a_vertexPositions", vertices);
  p.setIndex(faces);
  if (p.hasTexture("t_vertices")) p.setTextureFromAttributeBuffer("t_vertices", vertices);
  if (p.hasTexture("t_faces")) p.setTextureFromAttributeBuffer("t_faces", faces);
}


void SimpleTriangleMesh::refresh() {
  program.reset();
  pickProgram.reset();
  requestRedraw();
  Structure::refresh(); // call base class version, which refreshes quantities
}

void SimpleTriangleMesh::updateObjectSpaceBounds() {

  vertices.ensureHostBufferPopulated();

  // bounding box
  glm::vec3 min = glm::vec3{1, 1, 1} * std::numeric_limits<float>::infinity();
  glm::vec3 max = -glm::vec3{1, 1, 1} * std::numeric_limits<float>::infinity();
  for (const glm::vec3& p : vertices) {
    min = componentwiseMin(min, p);
    max = componentwiseMax(max, p);
  }
  objectSpaceBoundingBox = std::make_tuple(min, max);

  // length scale, as twice the radius from the center of the bounding box
  glm::vec3 center = 0.5f * (min + max);
  float lengthScale = 0.0;
  for (const glm::vec3& p : vertices) {
    lengthScale = std::max(lengthScale, glm::length2(p - center));
  }
  objectSpaceLengthScale = 2 * std::sqrt(lengthScale);
}

void SimpleTriangleMesh::reserveMeshCapacity(size_t nVerts, size_t nFaces) {
  vertices.setCapacity(nVerts);
  faces.setCapacity(nFaces);
}

SimpleTriangleMeshPickResult SimpleTriangleMesh::interpretPickResult(const PickResult& rawResult) {

  if (rawResult.structure != this) {
    exception("called interpretPickResult(), but the pick result is not from this structure");
  }

  SimpleTriangleMeshPickResult result;

  size_t localInd = rawResult.localIndex;
  if (localInd >= nFaces()) {
    // Shouldn't happen, but guard against stale pick data
    return result;
  }

  // Recover the 3 vertex positions of the clicked face
  glm::uvec3 triInds = faces.getValue(localInd);
  glm::vec3 pA = vertices.getValue(triInds[0]);
  glm::vec3 pB = vertices.getValue(triInds[1]);
  glm::vec3 pC = vertices.getValue(triInds[2]);

  // Compute barycentric coordinates of the pick via sub-triangle areas.
  // Each lambda_i is the area of the sub-triangle formed by the other two vertices and the click point P,
  // divided by the total.  Clamp each area to be nonneg and finite, then normalise. If the total is zero, fall back to
  // (1/3, 1/3, 1/3).
  glm::vec3 P = worldToObjectPosition(rawResult.position);

  auto subArea = [](glm::vec3 u, glm::vec3 v, glm::vec3 w) -> float {
    float a = glm::length(glm::cross(v - u, w - u));
    return (std::isfinite(a) && a >= 0.f) ? a : 0.f;
  };

  float aA = subArea(P, pB, pC);
  float aB = subArea(pA, P, pC);
  float aC = subArea(pA, pB, P);
  float total = aA + aB + aC;

  float lambdaA, lambdaB, lambdaC;
  if (total == 0.f) {
    lambdaA = lambdaB = lambdaC = 1.f / 3.f;
  } else {
    lambdaA = aA / total;
    lambdaB = aB / total;
    lambdaC = aC / total;
  }

  // Find the dominant vertex
  size_t nearestLocalIdx = 0;
  float maxLambda = lambdaA;
  if (lambdaB > maxLambda) {
    maxLambda = lambdaB;
    nearestLocalIdx = 1;
  }
  if (lambdaC > maxLambda) {
    maxLambda = lambdaC;
    nearestLocalIdx = 2;
  }
  size_t nearestVertexIdx = triInds[nearestLocalIdx];

  // Threshold: lambda must exceed this to count as a vertex click.
  // Matches SurfaceMesh: Auto uses 1 - 0.2 = 0.8, VerticesOnly always picks vertex, FacesOnly never does.
  float vertexPickThreshold;
  switch (selectionMode.get()) {
  case MeshSelectionMode::Auto:
    vertexPickThreshold = 0.8f;
    break;
  case MeshSelectionMode::VerticesOnly:
    vertexPickThreshold = 0.0f;
    break;
  case MeshSelectionMode::FacesOnly:
    vertexPickThreshold = 2.0f;
    break;
  default:
    vertexPickThreshold = 0.8f;
    break;
  }

  if (maxLambda > vertexPickThreshold) {
    result.elementType = MeshElement::VERTEX;
    result.index = static_cast<int64_t>(nearestVertexIdx);
  } else {
    result.elementType = MeshElement::FACE;
    result.index = static_cast<int64_t>(localInd);
  }

  return result;
}

void SimpleTriangleMesh::buildPickUI(const PickResult& rawResult) {
  SimpleTriangleMeshPickResult result = interpretPickResult(rawResult);

  if (result.index < 0) {
    resetSelectionIfStructure(this);
    return;
  }

  if (result.elementType == MeshElement::VERTEX) {
    ImGui::TextUnformatted(("Vertex #" + std::to_string(result.index)).c_str());

    ImGui::Spacing();
    ImGui::Indent(20.f);
    ImGui::Columns(2);
    ImGui::SetColumnWidth(0, ImGui::GetWindowWidth() / 3);
    for (auto& x : quantities) {
      SimpleTriangleMeshQuantity* q = static_cast<SimpleTriangleMeshQuantity*>(x.second.get());
      q->buildVertexInfoGUI(static_cast<size_t>(result.index));
    }
    ImGui::Columns(1);
    ImGui::Indent(-20.f);
  } else {
    ImGui::TextUnformatted(("Face #" + std::to_string(result.index)).c_str());

    ImGui::Spacing();
    ImGui::Indent(20.f);
    ImGui::Columns(2);
    ImGui::SetColumnWidth(0, ImGui::GetWindowWidth() / 3);
    for (auto& x : quantities) {
      SimpleTriangleMeshQuantity* q = static_cast<SimpleTriangleMeshQuantity*>(x.second.get());
      q->buildFaceInfoGUI(static_cast<size_t>(result.index));
    }
    ImGui::Columns(1);
    ImGui::Indent(-20.f);
  }
}


std::string SimpleTriangleMesh::typeName() { return structureTypeName; }

// === Option getters and setters


SimpleTriangleMesh* SimpleTriangleMesh::setSurfaceColor(glm::vec3 val) {
  surfaceColor = val;
  requestRedraw();
  return this;
}
glm::vec3 SimpleTriangleMesh::getSurfaceColor() { return surfaceColor.get(); }

SimpleTriangleMesh* SimpleTriangleMesh::setEdgeColor(glm::vec3 val) {
  edgeColor = val;
  requestRedraw();
  return this;
}
glm::vec3 SimpleTriangleMesh::getEdgeColor() { return edgeColor.get(); }

SimpleTriangleMesh* SimpleTriangleMesh::setEdgeWidth(double newVal) {
  bool toggled = (edgeWidth.get() == 0.) != (newVal == 0.);
  edgeWidth = newVal;
  if (toggled) refresh();
  requestRedraw();
  return this;
}
double SimpleTriangleMesh::getEdgeWidth() { return edgeWidth.get(); }

SimpleTriangleMesh* SimpleTriangleMesh::setMaterial(std::string m) {
  material = m;
  refresh();
  requestRedraw();
  return this;
}
std::string SimpleTriangleMesh::getMaterial() { return material.get(); }

SimpleTriangleMesh* SimpleTriangleMesh::setBackFacePolicy(BackFacePolicy newPolicy) {
  backFacePolicy = newPolicy;
  refresh();
  requestRedraw();
  return this;
}
BackFacePolicy SimpleTriangleMesh::getBackFacePolicy() { return backFacePolicy.get(); }

SimpleTriangleMesh* SimpleTriangleMesh::setBackFaceColor(glm::vec3 val) {
  backFaceColor = val;
  requestRedraw();
  return this;
}

glm::vec3 SimpleTriangleMesh::getBackFaceColor() { return backFaceColor.get(); }

SimpleTriangleMesh* SimpleTriangleMesh::setSelectionMode(MeshSelectionMode newMode) {
  selectionMode = newMode;
  requestRedraw();
  return this;
}
MeshSelectionMode SimpleTriangleMesh::getSelectionMode() { return selectionMode.get(); }


// === Quantity adder implementations

SimpleTriangleMeshVertexScalarQuantity*
SimpleTriangleMesh::addVertexScalarQuantityImpl(std::string name, const std::vector<float>& data, DataType type) {
  checkForQuantityWithNameAndDeleteOrError(name);
  SimpleTriangleMeshVertexScalarQuantity* q = new SimpleTriangleMeshVertexScalarQuantity(name, data, *this, type);
  addQuantity(q);
  return q;
}

SimpleTriangleMeshFaceScalarQuantity*
SimpleTriangleMesh::addFaceScalarQuantityImpl(std::string name, const std::vector<float>& data, DataType type) {
  checkForQuantityWithNameAndDeleteOrError(name);
  SimpleTriangleMeshFaceScalarQuantity* q = new SimpleTriangleMeshFaceScalarQuantity(name, data, *this, type);
  addQuantity(q);
  return q;
}

SimpleTriangleMeshVertexColorQuantity*
SimpleTriangleMesh::addVertexColorQuantityImpl(std::string name, const std::vector<glm::vec3>& colors) {
  checkForQuantityWithNameAndDeleteOrError(name);
  SimpleTriangleMeshVertexColorQuantity* q = new SimpleTriangleMeshVertexColorQuantity(name, colors, *this);
  addQuantity(q);
  return q;
}

SimpleTriangleMeshFaceColorQuantity*
SimpleTriangleMesh::addFaceColorQuantityImpl(std::string name, const std::vector<glm::vec3>& colors) {
  checkForQuantityWithNameAndDeleteOrError(name);
  SimpleTriangleMeshFaceColorQuantity* q = new SimpleTriangleMeshFaceColorQuantity(name, colors, *this);
  addQuantity(q);
  return q;
}


} // namespace polyscope
