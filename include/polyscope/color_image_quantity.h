// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run

#pragma once

#include "polyscope/image_quantity_base.h"
#include "polyscope/persistent_value.h"

#include <vector>

namespace polyscope {

class ColorImageQuantityBase : public ImageQuantity {

public:
  ColorImageQuantityBase(Structure& parent_, std::string name, size_t dimX, size_t dimY, ImageOrigin imageOrigin);

  virtual void buildCustomUI() override;

  virtual void refresh() override;

protected:
  // rendering internals
  std::shared_ptr<render::ShaderProgram> fullscreenProgram, billboardProgram;
  void prepareFullscreen();
  void prepareBillboard();

  virtual bool isPremultipliedAlpha();
  virtual void bindColorTexture(render::ShaderProgram& program) = 0;
  virtual std::shared_ptr<render::TextureBuffer> getColorTextureBuffer() = 0;

  virtual void showFullscreen() override;
  virtual void showInImGuiWindow() override;
  virtual void showInBillboard(glm::vec3 center, glm::vec3 upVec, glm::vec3 rightVec) override;
};


class ColorImageQuantity : public ColorImageQuantityBase {

  // TODO this should probably inherit from ColorQuantity

public:
  ColorImageQuantity(Structure& parent_, std::string name, size_t dimX, size_t dimY, const std::vector<glm::vec3>& data,
                     ImageOrigin imageOrigin);

  virtual std::string niceName() override;

  render::ManagedBuffer<glm::vec3> colors;

  template <class T>
  void updateData(const T& values_rgb);

protected:
  virtual void bindColorTexture(render::ShaderProgram& program) override;
  virtual std::shared_ptr<render::TextureBuffer> getColorTextureBuffer() override;
};


class ColorAlphaImageQuantity : public ColorImageQuantityBase {

  // TODO this should probably inherit from ColorQuantity

public:
  ColorAlphaImageQuantity(Structure& parent_, std::string name, size_t dimX, size_t dimY,
                          const std::vector<glm::vec4>& data, ImageOrigin imageOrigin);

  virtual std::string niceName() override;

  render::ManagedBuffer<glm::vec4> colors;

  template <class T>
  void updateData(const T& values_rgba);

  // == Setters and getters

  ColorAlphaImageQuantity* setIsPremultiplied(bool val);
  bool getIsPremultiplied();

protected:
  PersistentValue<bool> isPremultiplied;

  virtual bool isPremultipliedAlpha() override;
  virtual void bindColorTexture(render::ShaderProgram& program) override;
  virtual std::shared_ptr<render::TextureBuffer> getColorTextureBuffer() override;
};


} // namespace polyscope

#include "polyscope/color_image_quantity.ipp"
