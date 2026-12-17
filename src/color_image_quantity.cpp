// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run


#include "polyscope/polyscope.h"

#include "polyscope/color_image_quantity.h"

#include "imgui.h"
#include "polyscope/render/engine.h"

namespace polyscope {

// ========================================================
// ==========        ColorImageQuantityBase      ==========
// ========================================================

ColorImageQuantityBase::ColorImageQuantityBase(Structure& parent_, std::string name, size_t dimX, size_t dimY,
                                               ImageOrigin imageOrigin_)
    : ImageQuantity(parent_, name, dimX, dimY, imageOrigin_) {}

void ColorImageQuantityBase::buildCustomUI() {
  ImGui::SameLine();

  // == Options popup
  if (ImGui::Button("Options")) {
    ImGui::OpenPopup("OptionsPopup");
  }
  if (ImGui::BeginPopup("OptionsPopup")) {

    buildImageOptionsUI();

    ImGui::EndPopup();
  }

  buildImageUI();
}

bool ColorImageQuantityBase::isPremultipliedAlpha() { return false; }

void ColorImageQuantityBase::prepareFullscreen() {

  // Create the sourceProgram
  // clang-format off
  fullscreenProgram =
      render::engine->requestShader("TEXTURE_DRAW_PLAIN",
                                    {
                                      getImageOriginRule(imageOrigin),
                                      isPremultipliedAlpha() ? "TEXTURE_SET_TRANSPARENCY_PREMULTIPLIED" : "TEXTURE_SET_TRANSPARENCY",
                                      "INVERSE_TONEMAP",
                                      isPremultipliedAlpha() ? "" : "TEXTURE_PREMULTIPLY_OUT"
                                    },
                                    render::ShaderReplacementDefaults::Process);
  // clang-format on
  fullscreenProgram->setAttribute("a_position", render::engine->screenTrianglesCoords());
  fullscreenProgram->setDrawCount(render::engine->screenTrianglesCoords().size());
  // TODO throughout polyscope we discard the shared pointer when adding textures/attributes to programs... should we
  // just track the shared pointer?
  bindColorTexture(*fullscreenProgram);
}

void ColorImageQuantityBase::prepareBillboard() {

  // Create the sourceProgram
  // clang-format off
  billboardProgram =
    render::engine->requestShader("TEXTURE_DRAW_PLAIN",
                                  {
                                    getImageOriginRule(imageOrigin),
                                    isPremultipliedAlpha() ? "TEXTURE_SET_TRANSPARENCY_PREMULTIPLIED" : "TEXTURE_SET_TRANSPARENCY",
                                    "TEXTURE_BILLBOARD_FROM_UNIFORMS",
                                    "INVERSE_TONEMAP",
                                    isPremultipliedAlpha() ? "" : "TEXTURE_PREMULTIPLY_OUT"
                                  },
                                 render::ShaderReplacementDefaults::Process);
  // clang-format on
  billboardProgram->setAttribute("a_position", render::engine->screenTrianglesCoords());
  billboardProgram->setDrawCount(render::engine->screenTrianglesCoords().size());
  bindColorTexture(*billboardProgram);
}

void ColorImageQuantityBase::showFullscreen() {

  if (!fullscreenProgram) {
    prepareFullscreen();
  }

  render::engine->setBlendMode(
      BlendMode::AlphaOver); // WARNING: I never really thought through this, may cause problems

  // Set uniforms
  fullscreenProgram->setUniform("u_textureTransparency", getTransparency());
  render::engine->setTonemapUniforms(*fullscreenProgram);

  fullscreenProgram->draw();

  render::engine->applyTransparencySettings();
}


void ColorImageQuantityBase::showInImGuiWindow() {

  ImGui::Begin(name.c_str(), nullptr, ImGuiWindowFlags_NoScrollbar);

  float w = ImGui::GetWindowWidth();
  float h = w * dimY / dimX;

  ImGui::Text("Dimensions: %zux%zu", dimX, dimY);

  std::shared_ptr<render::TextureBuffer> texBuf = getColorTextureBuffer();

  // since we are showing directly from the user's texture, we need to respect the upper left ordering
  if (imageOrigin == ImageOrigin::LowerLeft) {
    ImGui::Image((ImTextureID)(intptr_t)texBuf->getNativeHandle(), ImVec2(w, h), ImVec2(0, 1), ImVec2(1, 0));
  } else if (imageOrigin == ImageOrigin::UpperLeft) {
    ImGui::Image((ImTextureID)(intptr_t)texBuf->getNativeHandle(), ImVec2(w, h));
  }
  render::engine->preserveResourceUntilImguiFrameCompletes(texBuf);

  ImGui::End();
}

void ColorImageQuantityBase::showInBillboard(glm::vec3 center, glm::vec3 upVec, glm::vec3 rightVec) {

  if (!billboardProgram) {
    prepareBillboard();
  }

  // ensure the scale of rightVec matches the aspect ratio of the image
  rightVec = glm::normalize(rightVec) * glm::length(upVec) * ((float)dimX / dimY);

  // set uniforms
  parent.setStructureUniforms(*billboardProgram);
  billboardProgram->setUniform("u_textureTransparency", getTransparency());
  billboardProgram->setUniform("u_billboardCenter", center);
  billboardProgram->setUniform("u_billboardUp", upVec);
  billboardProgram->setUniform("u_billboardRight", rightVec);
  render::engine->setTonemapUniforms(*billboardProgram);

  render::engine->setBackfaceCull(false);
  render::engine->setBlendMode(
      BlendMode::AlphaOver); // WARNING: I never really thought through this, may cause problems
  billboardProgram->draw();
  render::engine->setBackfaceCull(); // return to default setting
  render::engine->applyTransparencySettings();
}


void ColorImageQuantityBase::refresh() {
  fullscreenProgram.reset();
  billboardProgram.reset();
  Quantity::refresh();
}


// ========================================================
// ==========          ColorImageQuantity        ==========
// ========================================================

ColorImageQuantity::ColorImageQuantity(Structure& parent_, std::string name, size_t dimX, size_t dimY,
                                       const std::vector<glm::vec3>& data_, ImageOrigin imageOrigin_)
    : ColorImageQuantityBase(parent_, name, dimX, dimY, imageOrigin_),
      colors(this, uniquePrefix() + "colors", std::vector<glm::vec3>(data_)) {
  colors.setAsType(DeviceBufferType::Texture2d);
  colors.setTextureSize(dimX, dimY);
}

std::string ColorImageQuantity::niceName() { return name + " (color image)"; }

void ColorImageQuantity::bindColorTexture(render::ShaderProgram& program) {
  program.setTextureFromBuffer("t_image", colors);
}

std::shared_ptr<render::TextureBuffer> ColorImageQuantity::getColorTextureBuffer() {
  return colors.getRenderTextureBuffer();
}

// Instantiate a construction helper which is used to avoid header dependencies. See forward declaration and note in
// structure.ipp.
ColorImageQuantity* createColorImageQuantity(Structure& parent, std::string name, size_t dimX, size_t dimY,
                                             const std::vector<glm::vec3>& data, ImageOrigin imageOrigin) {
  return new ColorImageQuantity(parent, name, dimX, dimY, data, imageOrigin);
}


// ========================================================
// ==========       ColorAlphaImageQuantity      ==========
// ========================================================

ColorAlphaImageQuantity::ColorAlphaImageQuantity(Structure& parent_, std::string name, size_t dimX, size_t dimY,
                                                 const std::vector<glm::vec4>& data_, ImageOrigin imageOrigin_)
    : ColorImageQuantityBase(parent_, name, dimX, dimY, imageOrigin_),
      colors(this, uniquePrefix() + "colors", std::vector<glm::vec4>(data_)),
      isPremultiplied(uniquePrefix() + "isPremultiplied", false) {
  colors.setAsType(DeviceBufferType::Texture2d);
  colors.setTextureSize(dimX, dimY);
}

std::string ColorAlphaImageQuantity::niceName() { return name + " (color alpha image)"; }

bool ColorAlphaImageQuantity::isPremultipliedAlpha() { return isPremultiplied.get(); }

void ColorAlphaImageQuantity::bindColorTexture(render::ShaderProgram& program) {
  program.setTextureFromBuffer("t_image", colors);
}

std::shared_ptr<render::TextureBuffer> ColorAlphaImageQuantity::getColorTextureBuffer() {
  return colors.getRenderTextureBuffer();
}

ColorAlphaImageQuantity* ColorAlphaImageQuantity::setIsPremultiplied(bool val) {
  isPremultiplied = val;
  refresh();
  return this;
}

bool ColorAlphaImageQuantity::getIsPremultiplied() { return isPremultiplied.get(); }

// Instantiate a construction helper which is used to avoid header dependencies. See forward declaration and note in
// structure.ipp.
ColorAlphaImageQuantity* createColorAlphaImageQuantity(Structure& parent, std::string name, size_t dimX, size_t dimY,
                                                       const std::vector<glm::vec4>& data, ImageOrigin imageOrigin) {
  return new ColorAlphaImageQuantity(parent, name, dimX, dimY, data, imageOrigin);
}


} // namespace polyscope
