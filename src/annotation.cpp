// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run

#include "polyscope/annotation.h"

#include "polyscope/messages.h"
#include "polyscope/options.h"
#include "polyscope/polyscope.h"
#include "polyscope/render/engine.h"
#include "polyscope/view.h"

#include <algorithm>
#include <cmath>

#include "imgui.h"
#include "imgui_internal.h"

namespace polyscope {

// === Annotation base

Annotation::Annotation(std::string name_) : name(name_) {}

void Annotation::setEnabled(bool newEnabled) {
  enabled = newEnabled;
  requestRedraw();
}
bool Annotation::isEnabled() const { return enabled; }

void Annotation::remove() {
  std::string nameCopy = name; // erasing destroys this object
  state::annotations.at(typeName()).erase(nameCopy);
  requestRedraw();
}


// === Helpers

// Same math as the INVERSE_TONEMAP shader rule in lighting_shaders.cpp, update both together
uint32_t annotationDrawColor(glm::vec4 c) {
  render::Engine* e = render::engine;

  glm::vec3 rgb = glm::pow(glm::clamp(glm::vec3(c), 0.f, 1.f), glm::vec3(e->gamma)); // undo gamma
  float lum = glm::dot(rgb, glm::vec3(0.2126f, 0.7152f, 0.0722f));
  if (lum > 1e-8f) {
    // undo extended Reinhard, by solving  lum = L (1 + L/W^2) / (1 + L)  for L
    float a = -1.f / (e->whiteLevel * e->whiteLevel);
    float b = lum - 1.f;
    float origLum = (-b - std::sqrt(std::max(b * b - 4.f * a * lum, 0.f))) / (2.f * a);
    rgb *= origLum / lum;
  }
  rgb /= e->exposure;

  return ImGui::ColorConvertFloat4ToU32(ImVec4(rgb.r, rgb.g, rgb.b, c.a));
}

// === Registry


std::string generateAnnotationName(std::string typeName) {
  static int counter = 0;
  auto typeIt = state::annotations.find(typeName);
  std::string name;
  do {
    counter++;
    name = typeName + " " + std::to_string(counter);
  } while (typeIt != state::annotations.end() && typeIt->second.find(name) != typeIt->second.end());
  return name;
}

void removeAllAnnotations() {
  state::annotations.clear();
  requestRedraw();
}


// === Drawing

void drawAnnotations() {
  bool anyAnnotations = false;
  for (auto& typeMap : state::annotations) anyAnnotations |= !typeMap.second.empty();
  if (!anyAnnotations) return;

  // Uses a standalone draw list, not the ImGui frame, so it works even when no UI frame is being built
  ImVec2 windowSize(view::windowWidth, view::windowHeight);
  int ssaaFactor = render::engine->getSSAAFactor();
  ImVec2 fbScale(static_cast<float>(ssaaFactor * view::bufferWidth) / view::windowWidth,
                 static_cast<float>(ssaaFactor * view::bufferHeight) / view::windowHeight);

  ImDrawList drawList(ImGui::GetDrawListSharedData());
  drawList._ResetForNewFrame();
  drawList.PushTexture(ImGui::GetIO().Fonts->TexRef);
  drawList.PushClipRect(ImVec2(0, 0), windowSize);

  for (auto& typeMap : state::annotations) {
    for (auto& entry : typeMap.second) {
      if (entry.second->isEnabled()) entry.second->draw(&drawList, glm::vec2(windowSize.x, windowSize.y));
    }
  }

  ImDrawData drawData;
  drawData.Valid = true;
  drawData.DisplayPos = ImVec2(0, 0);
  drawData.DisplaySize = windowSize;
  drawData.FramebufferScale = fbScale;
  // Not the usual list from ImGui::GetPlatformIO(): drawing text may grow the font atlas, and the new texture only
  // reaches the platform list on the next ImGui frame.
  drawData.Textures = &ImGui::GetIO().Fonts->TexList;
  drawData.AddDrawList(&drawList);

  render::engine->ImGuiRenderDrawData(&drawData);
}

} // namespace polyscope
