// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run

#include "polyscope/text_label.h"

#include "polyscope/messages.h"
#include "polyscope/options.h"
#include "polyscope/polyscope.h"
#include "polyscope/render/engine.h"
#include "polyscope/view.h"

#include "imgui.h"

#include <algorithm>
#include <limits>

namespace polyscope {

// === Text label

const std::string TextLabel::annotationTypeName = "Text Label";

TextLabel::TextLabel(std::string name_, std::string text_, glm::vec2 position_)
    : Annotation(name_), text(text_), position(position_) {}

std::string TextLabel::typeName() { return annotationTypeName; }

void TextLabel::draw(ImDrawList* drawList, glm::vec2 windowSize) {
  if (text.empty()) return;

  ImFont* font = render::engine->regularFont;
  float fontSize = font->LegacySize * options::uiScale * size;
  auto measureText = [&](float fs) {
    return font->CalcTextSizeA(fs, std::numeric_limits<float>::max(), 0.f, text.c_str());
  };

  // Phase 1: the rectangle which the position is relative to
  glm::vec2 rectOrigin{0.f, 0.f};
  glm::vec2 rectSize = windowSize;
  switch (space) {
  case AnnotationSpace::Screen:
    break;
  case AnnotationSpace::Viewport: {
    if (viewportIndex < 0 || viewportIndex >= view::getNumViewports()) return; // the viewport is gone
    glm::vec4 rect = view::getViewportImGuiRect(viewportIndex);
    rectOrigin = glm::vec2(rect.x, rect.y);
    rectSize = glm::vec2(rect.z, rect.w);
    break;
  }
  }

  // Phase 2: fit the text size to the rectangle
  ImVec2 textSize = measureText(fontSize);
  switch (space) {
  case AnnotationSpace::Screen:
    break;
  case AnnotationSpace::Viewport: {
    // shrink labels which are too wide for the viewport, down to half size (the width includes background padding)
    float widthPerFontSize = textSize.x / fontSize + 0.5f;
    float maxFontSize = 0.98f * rectSize.x / widthPerFontSize;
    if (maxFontSize < fontSize) {
      fontSize = std::max(maxFontSize, 0.5f * fontSize);
      textSize = measureText(fontSize);
    }
    break;
  }
  }

  // Phase 3: the position of the top-left of the text
  glm::vec2 pos = rectOrigin + position * rectSize - anchor * glm::vec2(textSize.x, textSize.y);

  // Phase 4: clip to the rectangle, if it is not the whole window
  bool clipped = false;
  switch (space) {
  case AnnotationSpace::Screen:
    break;
  case AnnotationSpace::Viewport:
    clipped = true;
    drawList->PushClipRect(ImVec2(rectOrigin.x, rectOrigin.y),
                           ImVec2(rectOrigin.x + rectSize.x, rectOrigin.y + rectSize.y), true);
    break;
  }

  // Phase 5: draw
  if (backgroundColor.a > 0.f) {
    float pad = 0.25f * fontSize;
    drawList->AddRectFilled(ImVec2(pos.x - pad, pos.y - pad),
                            ImVec2(pos.x + textSize.x + pad, pos.y + textSize.y + pad),
                            annotationDrawColor(backgroundColor), 0.5f * pad);
  }
  drawList->AddText(font, fontSize, ImVec2(pos.x, pos.y), annotationDrawColor(color), text.c_str());

  // Phase 6: undo the clipping
  if (clipped) drawList->PopClipRect();
}

TextLabel* TextLabel::setText(std::string newText) {
  text = newText;
  requestRedraw();
  return this;
}
const std::string& TextLabel::getText() const { return text; }

TextLabel* TextLabel::setPosition(glm::vec2 newPosition, AnnotationSpace newSpace) {
  position = newPosition;
  space = newSpace;
  requestRedraw();
  return this;
}
TextLabel* TextLabel::setViewportIndex(int newViewportIndex) {
  viewportIndex = newViewportIndex;
  requestRedraw();
  return this;
}
int TextLabel::getViewportIndex() const { return viewportIndex; }
glm::vec2 TextLabel::getPosition() const { return position; }
AnnotationSpace TextLabel::getSpace() const { return space; }

TextLabel* TextLabel::setAnchor(glm::vec2 newAnchor) {
  anchor = newAnchor;
  requestRedraw();
  return this;
}
glm::vec2 TextLabel::getAnchor() const { return anchor; }

TextLabel* TextLabel::setColor(glm::vec4 newColor) {
  color = newColor;
  requestRedraw();
  return this;
}
glm::vec4 TextLabel::getColor() const { return color; }

TextLabel* TextLabel::setSize(float newSize) {
  size = newSize;
  requestRedraw();
  return this;
}
float TextLabel::getSize() const { return size; }

TextLabel* TextLabel::setBackgroundColor(glm::vec4 newColor) {
  backgroundColor = newColor;
  requestRedraw();
  return this;
}
glm::vec4 TextLabel::getBackgroundColor() const { return backgroundColor; }


// === Registry

TextLabel* addTextLabel(std::string text, glm::vec2 position, AnnotationSpace space) {
  checkInitialized();
  return addTextLabel(generateAnnotationName(TextLabel::annotationTypeName), text, position, space);
}

TextLabel* addTextLabel(std::string name, std::string text, glm::vec2 position, AnnotationSpace space) {
  checkInitialized();

  std::map<std::string, std::unique_ptr<Annotation>>& typeMap = state::annotations[TextLabel::annotationTypeName];
  if (typeMap.find(name) != typeMap.end()) {
    exception("Attempted to add text label with name " + name + ", but a text label with that name already exists");
    return nullptr;
  }

  TextLabel* label = new TextLabel(name, text, position);
  label->setPosition(position, space);
  typeMap[name] = std::unique_ptr<Annotation>(label);
  requestRedraw();
  return label;
}

std::vector<TextLabel*> addViewportLabels(std::vector<std::string> texts, ScreenLocation location, float size,
                                          glm::vec4 color, glm::vec4 backgroundColor) {
  checkInitialized();

  if (static_cast<int>(texts.size()) != view::getNumViewports()) {
    exception("Cannot add viewport labels, got " + std::to_string(texts.size()) + " texts but there are " +
              std::to_string(view::getNumViewports()) + " viewports");
    return {};
  }

  bool top = (location == ScreenLocation::Top);

  std::vector<TextLabel*> labels;
  for (size_t i = 0; i < texts.size(); i++) {
    std::string name = "__viewport label " + std::to_string(i);
    removeTextLabel(name);

    labels.push_back(addTextLabel(name, texts[i], {.5f, top ? .015f : .985f}, AnnotationSpace::Viewport)
                         ->setViewportIndex(static_cast<int>(i))
                         ->setAnchor({.5f, top ? 0.f : 1.f})
                         ->setSize(size)
                         ->setColor(color)
                         ->setBackgroundColor(backgroundColor));
  }
  return labels;
}

namespace {
// Does not create the map for text labels if it does not exist yet
TextLabel* findTextLabel(const std::string& name) {
  auto typeIt = state::annotations.find(TextLabel::annotationTypeName);
  if (typeIt == state::annotations.end()) return nullptr;
  auto it = typeIt->second.find(name);
  return it == typeIt->second.end() ? nullptr : static_cast<TextLabel*>(it->second.get());
}
} // namespace

TextLabel* getTextLabel(std::string name) {
  TextLabel* label = findTextLabel(name);
  if (label == nullptr) exception("No text label with name " + name + " exists");
  return label;
}

bool hasTextLabel(std::string name) { return findTextLabel(name) != nullptr; }

void removeTextLabel(std::string name, bool errorIfAbsent) {
  if (!hasTextLabel(name)) {
    if (errorIfAbsent) exception("No text label with name " + name + " registered");
    return;
  }
  state::annotations.at(TextLabel::annotationTypeName).erase(name);
  requestRedraw();
}

} // namespace polyscope
