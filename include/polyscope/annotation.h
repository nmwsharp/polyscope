// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run

#pragma once

#include "polyscope/types.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <map>
#include <memory>
#include <string>

struct ImDrawList;

namespace polyscope {

// Annotations are purely visual things drawn on top of the viewport, such as text labels. They are separate from the
// ImGui UI, and are always drawn, including in screenshots with or without the UI.
//
// Annotations are registered by type and name, like structures. Each kind of annotation (see TextLabel in text_label.h)
// is a subclass which draws itself.

class Annotation {
public:
  Annotation(std::string name);
  virtual ~Annotation() {}

  // No copy constructor/assignment
  Annotation(const Annotation&) = delete;
  Annotation& operator=(const Annotation&) = delete;

  const std::string name;

  // Draw to the given draw list, called on every scene render while enabled. windowSize is the window size in the same
  // units as the draw list coordinates. Use annotationDrawColor() to convert colors.
  virtual void draw(ImDrawList* drawList, glm::vec2 windowSize) = 0;

  virtual std::string typeName() = 0;

  // Annotations which are not enabled are skipped, but stay registered.
  void setEnabled(bool newEnabled);
  bool isEnabled() const;

  // Remove this annotation. It is destroyed, so the pointer is no longer valid.
  void remove();

private:
  bool enabled = true;
};


// == Registering and managing annotations

void removeAllAnnotations();

// Returns a name which is not used by any registered annotation of the given type, like "Text Label 3".
std::string generateAnnotationName(std::string typeName);

// Draw all enabled annotations to the currently bound render target. Called at the end of rendering the scene.
void drawAnnotations();


// == Helpers and utilities

// Converts an RGBA color to the packed color for the ImDrawList. Annotations are drawn into the scene, which is
// tonemapped for display, so this applies the inverse tonemapping to get the requested color.
uint32_t annotationDrawColor(glm::vec4 color);

} // namespace polyscope
