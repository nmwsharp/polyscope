// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run

#include "polyscope/transformation_gizmo.h"

#include "polyscope/polyscope.h"
#include "polyscope/structure.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/transform.hpp>

#include "ImGuizmo.h"

#include <cmath>

namespace polyscope {

TransformationGizmo::TransformationGizmo(std::string name_, glm::mat4* externalTptr, PersistentValue<glm::mat4>* Tpers_,
                                         Structure* owningStructure_)
    : name(name_), Tref(externalTptr ? *externalTptr : Towned), Tpers(Tpers_), owningStructure(owningStructure_),
      // clang-format off
    enabled(name + "#enabled", false),
    allowTranslation(name + "#allowTranslation", true),
    allowRotation(name + "#allowRotation", true),
    allowScaling(name + "#allowScaling", false),
    allowNonUniformScaling(name + "#allowNonUniformScaling", false),
    interactInLocalSpace(name + "#interactInLocalSpace", false),
    showUIWindow(name + "#showUIWindow", false),
    gizmoSize(name + "#gizmoSize", 1.0)
// clang-format on
{}


std::string TransformationGizmo::uniquePrefix() { return "#widget#TransformationGizmo#" + name; }

void TransformationGizmo::markUpdated() {
  if (Tpers != nullptr) {
    Tpers->manuallyChanged();
  }
  requestRedraw();
}

void TransformationGizmo::draw() {
  lastInteractResult = false;
  if (!enabled.get()) return;
  if (owningStructure != nullptr && !owningStructure->isEnabled()) return;

  ImGuizmo::Style& style = ImGuizmo::GetStyle();
  style.HatchedAxisLineThickness = 0.; // disable the hatching affect along the negative axis
  // setting these causes some weird clipping behaviors in the gizmo, let's not mess with it
  // style.TranslationLineThickness = 3.0f * options::uiScale;
  // style.TranslationLineArrowSize = 6.0f * options::uiScale;
  // style.RotationLineThickness = 2.0f * options::uiScale;
  // style.RotationOuterLineThickness = 3.0f * options::uiScale;
  // style.ScaleLineThickness = 3.0f * options::uiScale;

  int gizmoOpModeInt = 0;
  if (allowTranslation.get()) gizmoOpModeInt |= ImGuizmo::TRANSLATE;
  if (allowRotation.get()) gizmoOpModeInt |= ImGuizmo::ROTATE;
  if (allowScaling.get()) {
    gizmoOpModeInt |= ImGuizmo::SCALEU;
  }
  ImGuizmo::SetAllowNonUniformScaling(allowNonUniformScaling.get());
  ImGuizmo::OPERATION gizmoOpMode = static_cast<ImGuizmo::OPERATION>(gizmoOpModeInt);

  ImGuizmo::MODE gizmoCoordSpace = interactInLocalSpace.get() ? ImGuizmo::LOCAL : ImGuizmo::WORLD;

  int prevViewport = view::getActiveViewportIndex();
  int numViewports = view::getNumViewports();
  float fullArea = (float)view::windowWidth * (float)view::windowHeight;
  bool interacted = false;

  for (int vpInd = 0; vpInd < numViewports; vpInd++) {
    if (owningStructure != nullptr && !owningStructure->getViewportVisibility(vpInd)) continue;

    glm::vec4 svRect = view::getViewportImGuiRect(vpInd);
    if (svRect.z <= 0.f || svRect.w <= 0.f) continue;

    if (view::getActiveViewportIndex() != vpInd) {
      view::activateViewport(vpInd);
    }

    std::string vpId = uniquePrefix() + "#vp" + std::to_string(vpInd);
    ImGuizmo::PushID(vpId.c_str());

    ImGuizmo::SetRect(svRect.x, svRect.y, svRect.z, svRect.w);

    // Scale up to compensate for the viewport being smaller than the full window.
    // ImGuizmo maps clip-space size independently by viewport width and height, so a single scalar
    // can't match both axes when the viewport aspect ratio differs from the full window. The geometric
    // mean minimizes the asymmetry between X and Y.
    float svArea = svRect.z * svRect.w;
    float sizeScale = std::sqrt(fullArea / svArea);
    ImGuizmo::SetGizmoSizeClipSpace(gizmoSize.get() * 0.08f * options::uiScale * sizeScale);

    glm::mat4 cameraView = view::getCameraViewMatrix();
    glm::mat4 cameraProjection = view::getCameraPerspectiveMatrix();
    ImGuizmo::SetOrthographic(view::getProjectionMode() == ProjectionMode::Orthographic);

    // draw/process the actual widget
    // TODO: when dragging the camera view around, if the mouse passes over the gizmo the view drag stops for a frame
    // (ImGuizmo reacts to an already-held mouse drag / captures mouse); camera drags started outside the gizmo should
    // ignore it.
    bool vpManipulated = ImGuizmo::Manipulate(glm::value_ptr(cameraView), glm::value_ptr(cameraProjection),
                                              gizmoOpMode, gizmoCoordSpace, glm::value_ptr(Tref));
    if (vpManipulated) {
      markUpdated();
    }
    if (vpManipulated || ImGuizmo::IsUsing()) {
      interacted = true;
    }

    ImGuizmo::PopID();
  }

  if (view::getActiveViewportIndex() != prevViewport) {
    view::activateViewport(prevViewport);
  }

  lastInteractResult = interacted;
}


void TransformationGizmo::buildMenuItems() {
  if (ImGui::MenuItem("Show Gizmo", NULL, &enabled.get())) enabled.manuallyChanged();
  ImGui::MenuItem("Show Transform Window", NULL, &showUIWindow.get());
  ImGui::MenuItem("Allow Translation", NULL, &allowTranslation.get());
  ImGui::MenuItem("Allow Rotation", NULL, &allowRotation.get());
  ImGui::MenuItem("Allow Scaling", NULL, &allowScaling.get());
  ImGui::MenuItem("Allow Non-Uniform Scaling", NULL, &allowNonUniformScaling.get());
}

bool TransformationGizmo::interact() {
  if (!enabled.get()) return false;

  // it might might be slightly more correct to invoke the ImGuizmo::Manipulate() or do a ImGuizmo::IsUsing() check
  // here. But it seems mostly fine to just re-return the last value, and that is much simpler. Let's do this until we
  // have a reason to change it.

  return lastInteractResult;
}


void TransformationGizmo::buildUI() {
  if (!showUIWindow.get()) return;

  bool showUIWindowBefore = showUIWindow.get();
  if (ImGui::Begin(name.c_str(), &showUIWindow.get())) {
    buildInlineTransformUI();
  }
  ImGui::End();

  if (showUIWindowBefore != showUIWindow.get()) {
    showUIWindow.manuallyChanged();
  }
}

void TransformationGizmo::buildInlineTransformUI() {

  ImGui::PushID(uniquePrefix().c_str());

  ImGui::Checkbox("Gizmo Enabled", &enabled.get());

  ImGui::Checkbox("Translation", &allowTranslation.get());
  ImGui::SameLine();
  ImGui::Checkbox("Rotation", &allowRotation.get());
  ImGui::SameLine();
  ImGui::Checkbox("Scaling", &allowScaling.get());

  if (allowScaling.get()) {
    ImGui::Checkbox("Allow Non-Uniform Scaling", &allowNonUniformScaling.get());
  }

  float matrixTranslation[3], matrixRotation[3], matrixScale[3];
  ImGuizmo::DecomposeMatrixToComponents(glm::value_ptr(Tref), matrixTranslation, matrixRotation, matrixScale);
  ImGui::InputFloat3("Tr", matrixTranslation);
  ImGui::InputFloat3("Rt", matrixRotation);
  ImGui::InputFloat3("Sc", matrixScale);
  ImGuizmo::RecomposeMatrixFromComponents(matrixTranslation, matrixRotation, matrixScale, glm::value_ptr(Tref));

  if (ImGui::RadioButton("Local", interactInLocalSpace.get())) interactInLocalSpace = true;
  ImGui::SameLine();
  if (ImGui::RadioButton("World", !interactInLocalSpace.get())) interactInLocalSpace = false;

  ImGui::PopID();
}

void TransformationGizmo::remove() { removeTransformationGizmo(this); }

glm::mat4 TransformationGizmo::getTransform() { return Tref; }
void TransformationGizmo::setTransform(glm::mat4 newT) {
  Tref = newT;
  markUpdated();
};

glm::vec3 TransformationGizmo::getPosition() { return glm::vec3(Tref[3]); }
void TransformationGizmo::setPosition(glm::vec3 newPos) {
  Tref[3] = glm::vec4(newPos, 1.0);
  markUpdated();
}

bool TransformationGizmo::getEnabled() { return enabled.get(); }
void TransformationGizmo::setEnabled(bool newVal) { enabled = newVal; }

bool TransformationGizmo::getAllowTranslation() { return allowTranslation.get(); }
void TransformationGizmo::setAllowTranslation(bool newVal) { allowTranslation = newVal; }

bool TransformationGizmo::getAllowRotation() { return allowRotation.get(); }
void TransformationGizmo::setAllowRotation(bool newVal) { allowRotation = newVal; }

bool TransformationGizmo::getAllowScaling() { return allowScaling.get(); }
void TransformationGizmo::setAllowScaling(bool newVal) { allowScaling = newVal; }

bool TransformationGizmo::getAllowNonUniformScaling() { return allowNonUniformScaling.get(); }
void TransformationGizmo::setAllowNonUniformScaling(bool newVal) { allowNonUniformScaling = newVal; }

bool TransformationGizmo::getInteractInLocalSpace() { return interactInLocalSpace.get(); }
void TransformationGizmo::setInteractInLocalSpace(bool newVal) { interactInLocalSpace = newVal; }

float TransformationGizmo::getGizmoSize() { return gizmoSize.get(); }
void TransformationGizmo::setGizmoSize(float newVal) { gizmoSize = newVal; }

TransformationGizmo* addTransformationGizmo(std::string name, glm::mat4* transformToWrap) {

  std::vector<std::unique_ptr<TransformationGizmo>>& gizmoList = state::globalContext.createdTransformationGizmos;

  // If auto-naming, assign a unique name
  if (name == "") {
    // assign a name like transformation_gizmo_7
    int iName = 0;
    bool taken = true;
    name = "transformation_gizmo_" + std::to_string(iName);
    while (taken) {
      taken = false;
      for (auto& gizmo : gizmoList) {
        if (gizmo->name == name) {
          taken = true;
          break;
        }
      }
      if (taken) {
        iName++;
        name = "transformation_gizmo_" + std::to_string(iName);
      }
    }
  }

  // Check that the name is unique
  for (auto& gizmo : gizmoList) {
    if (gizmo->name == name) {
      error("Transformation Gizmo already exists with name " + name);
      return nullptr;
    }
  }

  // create the gizmo
  gizmoList.emplace_back(std::unique_ptr<TransformationGizmo>(new TransformationGizmo(name, transformToWrap)));

  TransformationGizmo* newGizmo = gizmoList.back().get();
  newGizmo->setEnabled(true);

  return newGizmo;
}

TransformationGizmo* getTransformationGizmo(std::string name) {
  std::vector<std::unique_ptr<TransformationGizmo>>& gizmoList = state::globalContext.createdTransformationGizmos;

  for (auto& gizmo : gizmoList) {
    if (gizmo->name == name) {
      return gizmo.get();
    }
  }

  error("No Transformation Gizmo exists with name " + name);
  return nullptr;
}

void removeTransformationGizmo(TransformationGizmo* gizmo) {
  std::vector<std::unique_ptr<TransformationGizmo>>& gizmoList = state::globalContext.createdTransformationGizmos;

  // erase-remove the gizmo matching the pointer (assuming there is one)
  gizmoList.erase(std::remove_if(gizmoList.begin(), gizmoList.end(),
                                 [gizmo](const std::unique_ptr<TransformationGizmo>& g) { return g.get() == gizmo; }),
                  gizmoList.end());
}

void removeTransformationGizmo(std::string name) {
  std::vector<std::unique_ptr<TransformationGizmo>>& gizmoList = state::globalContext.createdTransformationGizmos;

  // find the gizmo with the matching name and remove it
  for (auto& gizmo : gizmoList) {
    if (gizmo->name == name) {
      removeTransformationGizmo(gizmo.get());
      return;
    }
  }
}

void removeAllTransformationGizmos() {
  std::vector<std::unique_ptr<TransformationGizmo>>& gizmoList = state::globalContext.createdTransformationGizmos;
  gizmoList.clear();
}

} // namespace polyscope
