// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run

#pragma once

#include "polyscope/annotation.h"
#include "polyscope/types.h"

#include <glm/glm.hpp>

#include <string>
#include <vector>

namespace polyscope {

// A single line of text at a position on the screen
class TextLabel : public Annotation {
public:
  TextLabel(std::string name, std::string text, glm::vec2 position);

  void draw(ImDrawList* drawList, glm::vec2 windowSize) override;
  std::string typeName() override;
  static const std::string annotationTypeName;

  // Text. Multiple lines are OK.
  TextLabel* setText(std::string newText);
  const std::string& getText() const;

  // Position of the label, interpreted according to the space. See `anchor` for which part of the text is placed there.
  TextLabel* setPosition(glm::vec2 newPosition, AnnotationSpace newSpace = AnnotationSpace::Screen);
  glm::vec2 getPosition() const;
  AnnotationSpace getSpace() const;

  // For the Viewport space, which viewport the position is relative to. (Nothing is drawn if there is no such
  // viewport.)
  TextLabel* setViewportIndex(int newViewportIndex);
  int getViewportIndex() const;

  // Which part of the text sits at the position: (0,0) is the top-left of the text, (.5,.5) centers it, and (1,1) is
  // the bottom-right.
  TextLabel* setAnchor(glm::vec2 newAnchor);
  glm::vec2 getAnchor() const;

  // RGBA text color
  TextLabel* setColor(glm::vec4 newColor);
  glm::vec4 getColor() const;

  // Text size, as a multiplier on the default UI font size
  TextLabel* setSize(float newSize);
  float getSize() const;

  // Optional semi-transparent background behind the text, which helps readability. Alpha 0 disables it.
  TextLabel* setBackgroundColor(glm::vec4 newColor);
  glm::vec4 getBackgroundColor() const;

private:
  std::string text;
  glm::vec2 position;
  AnnotationSpace space = AnnotationSpace::Screen;
  int viewportIndex = 0;
  glm::vec2 anchor{0.f, 0.f};
  glm::vec4 color{0.f, 0.f, 0.f, 1.f};
  glm::vec4 backgroundColor{1.f, 1.f, 1.f, 0.f};
  float size = 1.f;
};


// Add a new text label. The returned pointer is owned by Polyscope, and can be used to modify or remove the label, but
// don't call delete on it. The label is registered under a name, which is generated if not given. If a name is given it
// must be unique among text labels, and can be used to look the label up later, like with getTextLabel().
TextLabel* addTextLabel(std::string text, glm::vec2 position, AnnotationSpace space = AnnotationSpace::Screen);
TextLabel* addTextLabel(std::string name, std::string text, glm::vec2 position,
                        AnnotationSpace space = AnnotationSpace::Screen);

// Add a title label to every viewport (see view::createViewportGrid() and friends), at the top-center (or
// bottom-center) of each. There must be exactly one text per current viewport. They are positioned relative to
// their viewports, so they follow the viewports if rearranged. The returned labels can be restyled further like any
// other. Calling this function again will replace the old labels with new ones.
std::vector<TextLabel*> addViewportLabels(std::vector<std::string> texts, ScreenLocation location = ScreenLocation::Top,
                                          float size = 1.3f, glm::vec4 color = {0.f, 0.f, 0.f, 1.f},
                                          glm::vec4 backgroundColor = {1.f, 1.f, 1.f, .7f});

// Get a text label by name. It is an error if there is no text label of that name.
// Note that this is the "name" of the text label (which is optional when creating the label), not the displayed label
// text itself.
TextLabel* getTextLabel(std::string name);

// True if there is a text label with the given name
bool hasTextLabel(std::string name);

// Remove the text label with the given name. Does nothing if there is none, unless errorIfAbsent is set.
void removeTextLabel(std::string name, bool errorIfAbsent = false);

} // namespace polyscope
