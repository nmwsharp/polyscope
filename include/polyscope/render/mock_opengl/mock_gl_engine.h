// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run

#pragma once

#include "polyscope/options.h"
#include "polyscope/render/engine.h"
#include "polyscope/utilities.h"

#include <unordered_map>

// A fake version of the opengl engine, with all of the actual gl calls stubbed out. Useful for testing.

namespace polyscope {
namespace render {
namespace backend_openGL_mock {

class GLAttributeBuffer : public AttributeBuffer {
public:
  GLAttributeBuffer(RenderDataType dataType_, int arrayCount_);
  virtual ~GLAttributeBuffer();

  void bind();

  void setData(const std::vector<glm::vec2>& data, size_t offset = 0,
               size_t count = std::numeric_limits<size_t>::max()) override;
  void setData(const std::vector<glm::vec3>& data, size_t offset = 0,
               size_t count = std::numeric_limits<size_t>::max()) override;
  void setData(const std::vector<glm::vec4>& data, size_t offset = 0,
               size_t count = std::numeric_limits<size_t>::max()) override;
  void setData(const std::vector<float>& data, size_t offset = 0,
               size_t count = std::numeric_limits<size_t>::max()) override;
  void setData(const std::vector<double>& data, size_t offset = 0,
               size_t count = std::numeric_limits<size_t>::max()) override;
  void setData(const std::vector<int32_t>& data, size_t offset = 0,
               size_t count = std::numeric_limits<size_t>::max()) override;
  void setData(const std::vector<glm::ivec2>& data, size_t offset = 0,
               size_t count = std::numeric_limits<size_t>::max()) override;
  void setData(const std::vector<glm::ivec3>& data, size_t offset = 0,
               size_t count = std::numeric_limits<size_t>::max()) override;
  void setData(const std::vector<glm::ivec4>& data, size_t offset = 0,
               size_t count = std::numeric_limits<size_t>::max()) override;
  void setData(const std::vector<uint32_t>& data, size_t offset = 0,
               size_t count = std::numeric_limits<size_t>::max()) override;
  void setData(const std::vector<glm::uvec2>& data, size_t offset = 0,
               size_t count = std::numeric_limits<size_t>::max()) override;
  void setData(const std::vector<glm::uvec3>& data, size_t offset = 0,
               size_t count = std::numeric_limits<size_t>::max()) override;
  void setData(const std::vector<glm::uvec4>& data, size_t offset = 0,
               size_t count = std::numeric_limits<size_t>::max()) override;

  // Array-valued attributes
  // (adding these lazily as we need them)
  // (sadly we cannot template the virtual function)
  void setData(const std::vector<std::array<glm::vec3, 2>>& data, size_t offset = 0,
               size_t count = std::numeric_limits<size_t>::max()) override;
  void setData(const std::vector<std::array<glm::vec3, 3>>& data, size_t offset = 0,
               size_t count = std::numeric_limits<size_t>::max()) override;
  void setData(const std::vector<std::array<glm::vec3, 4>>& data, size_t offset = 0,
               size_t count = std::numeric_limits<size_t>::max()) override;

  // get data at a single index from the buffer
  float getData_float(size_t ind) override;
  double getData_double(size_t ind) override;
  glm::vec2 getData_vec2(size_t ind) override;
  glm::vec3 getData_vec3(size_t ind) override;
  glm::vec4 getData_vec4(size_t ind) override;
  int getData_int(size_t ind) override;
  glm::ivec2 getData_ivec2(size_t ind) override;
  glm::ivec3 getData_ivec3(size_t ind) override;
  glm::ivec4 getData_ivec4(size_t ind) override;
  uint32_t getData_uint32(size_t ind) override;
  glm::uvec2 getData_uvec2(size_t ind) override;
  glm::uvec3 getData_uvec3(size_t ind) override;
  glm::uvec4 getData_uvec4(size_t ind) override;

  // get data at a range of indices from the buffer
  std::vector<float> getDataRange_float(size_t ind, size_t count) override;
  std::vector<double> getDataRange_double(size_t ind, size_t count) override;
  std::vector<glm::vec2> getDataRange_vec2(size_t ind, size_t count) override;
  std::vector<glm::vec3> getDataRange_vec3(size_t ind, size_t count) override;
  std::vector<glm::vec4> getDataRange_vec4(size_t ind, size_t count) override;
  std::vector<int> getDataRange_int(size_t ind, size_t count) override;
  std::vector<glm::ivec2> getDataRange_ivec2(size_t ind, size_t count) override;
  std::vector<glm::ivec3> getDataRange_ivec3(size_t ind, size_t count) override;
  std::vector<glm::ivec4> getDataRange_ivec4(size_t ind, size_t count) override;
  std::vector<uint32_t> getDataRange_uint32(size_t ind, size_t count) override;
  std::vector<glm::uvec2> getDataRange_uvec2(size_t ind, size_t count) override;
  std::vector<glm::uvec3> getDataRange_uvec3(size_t ind, size_t count) override;
  std::vector<glm::uvec4> getDataRange_uvec4(size_t ind, size_t count) override;

  uint32_t getNativeBufferID() override;
  void setBufferSize(size_t n) override;

protected:
private:
  void checkType(RenderDataType targetType);
  void checkArray(int arrayCount);

  // internal implementation helpers
  template <typename T>
  void setData_helper(const std::vector<T>& data, size_t offset, size_t count);

  template <typename T>
  T getData_helper(size_t ind);

  template <typename T>
  std::vector<T> getDataRange_helper(size_t start, size_t count);
};

class GLTextureBuffer : public TextureBuffer {
public:
  // create a 1D texture from data
  GLTextureBuffer(TextureFormat format, unsigned int size1D, const unsigned char* data = nullptr);
  GLTextureBuffer(TextureFormat format, unsigned int size1D, const float* data);

  // create a 2D texture from data
  GLTextureBuffer(TextureFormat format, unsigned int sizeX_, unsigned int sizeY_, const unsigned char* data = nullptr);
  GLTextureBuffer(TextureFormat format, unsigned int sizeX_, unsigned int sizeY_, const float* data);

  // create a 3D texture from data
  GLTextureBuffer(TextureFormat format, unsigned int sizeX_, unsigned int sizeY_, unsigned int sizeZ_,
                  const unsigned char* data = nullptr);
  GLTextureBuffer(TextureFormat format, unsigned int sizeX_, unsigned int sizeY_, unsigned int sizeZ_,
                  const float* data);

  ~GLTextureBuffer() override;


  // Resize the underlying buffer (contents are lost)
  void resize(unsigned int newLen) override;
  void resize(unsigned int newX, unsigned int newY) override;
  void resize(unsigned int newX, unsigned int newY, unsigned int newZ) override;

  // Fill with data
  // NOTE: some of these are not implemented yet
  void setData(const std::vector<glm::vec2>& data, size_t offset = 0,
               size_t count = std::numeric_limits<size_t>::max()) override;
  void setData(const std::vector<glm::vec3>& data, size_t offset = 0,
               size_t count = std::numeric_limits<size_t>::max()) override;
  void setData(const std::vector<glm::vec4>& data, size_t offset = 0,
               size_t count = std::numeric_limits<size_t>::max()) override;
  void setData(const std::vector<float>& data, size_t offset = 0,
               size_t count = std::numeric_limits<size_t>::max()) override;
  void setData(const std::vector<double>& data, size_t offset = 0,
               size_t count = std::numeric_limits<size_t>::max()) override;
  void setData(const std::vector<int32_t>& data, size_t offset = 0,
               size_t count = std::numeric_limits<size_t>::max()) override;
  void setData(const std::vector<glm::ivec2>& data, size_t offset = 0,
               size_t count = std::numeric_limits<size_t>::max()) override;
  void setData(const std::vector<glm::ivec3>& data, size_t offset = 0,
               size_t count = std::numeric_limits<size_t>::max()) override;
  void setData(const std::vector<glm::ivec4>& data, size_t offset = 0,
               size_t count = std::numeric_limits<size_t>::max()) override;
  void setData(const std::vector<uint32_t>& data, size_t offset = 0,
               size_t count = std::numeric_limits<size_t>::max()) override;
  void setData(const std::vector<glm::uvec2>& data, size_t offset = 0,
               size_t count = std::numeric_limits<size_t>::max()) override;
  void setData(const std::vector<glm::uvec3>& data, size_t offset = 0,
               size_t count = std::numeric_limits<size_t>::max()) override;
  void setData(const std::vector<glm::uvec4>& data, size_t offset = 0,
               size_t count = std::numeric_limits<size_t>::max()) override;

  // Array-valued
  // NOTE: some of these are not implemented yet
  // (adding these lazily as we need them)
  // (sadly we cannot template the virtual function)
  void setData(const std::vector<std::array<glm::vec3, 2>>& data, size_t offset = 0,
               size_t count = std::numeric_limits<size_t>::max()) override;
  void setData(const std::vector<std::array<glm::vec3, 3>>& data, size_t offset = 0,
               size_t count = std::numeric_limits<size_t>::max()) override;
  void setData(const std::vector<std::array<glm::vec3, 4>>& data, size_t offset = 0,
               size_t count = std::numeric_limits<size_t>::max()) override;

  void setFilterMode(FilterMode newMode) override;
  void* getNativeHandle() override;
  uint32_t getNativeBufferID() override;

  std::vector<float> getDataScalar() override;
  std::vector<glm::vec2> getDataVector2() override;
  std::vector<glm::vec3> getDataVector3() override;
  std::vector<glm::vec4> getDataVector4() override;

  void bind();

protected:
};

class GLRenderBuffer : public RenderBuffer {
public:
  GLRenderBuffer(RenderBufferType type, unsigned int sizeX_, unsigned int sizeY_);
  ~GLRenderBuffer() override;

  void resize(unsigned int newX, unsigned int newY) override;

  void bind();

protected:
};


class GLFrameBuffer : public FrameBuffer {

public:
  GLFrameBuffer(unsigned int sizeX_, unsigned int sizeY_, bool isDefault = false);
  ~GLFrameBuffer() override;

  void bind() override;

  // Bind to this framebuffer so subsequent draw calls will go to it
  // If return is false, binding failed and the framebuffer should not be used.
  bool bindForRendering() override;

  // Clear to redraw
  void clear() override;

  // Bind to textures/renderbuffers for output
  void addColorBuffer(std::shared_ptr<RenderBuffer> renderBuffer) override;
  void addColorBuffer(std::shared_ptr<TextureBuffer> textureBuffer) override;
  void addDepthBuffer(std::shared_ptr<RenderBuffer> renderBuffer) override;
  void addDepthBuffer(std::shared_ptr<TextureBuffer> textureBuffer) override;

  void setDrawBuffers() override;

  // Query pixels
  std::vector<unsigned char> readBuffer() override;
  std::array<float, 4> readFloat4(int xPos, int yPos) override;
  float readDepth(int xPos, int yPos) override;
  void blitTo(FrameBuffer* other, int targetPosX = 0, int targetPosY = 0) override;

  // Getters
  uint32_t getNativeBufferID() override;

protected:
};

// Classes to keep track of attributes and uniforms
struct GLShaderUniform {
  std::string name;
  RenderDataType type;
  bool isSet; // has a value been assigned to this uniform?
};

struct GLShaderAttribute {
  std::string name;
  RenderDataType type;
  int arrayCount;
  std::shared_ptr<GLAttributeBuffer> buff; // the buffer that we will actually use
  ManagedBufferBase* sourceManagedBuffer;  // might be empty if not from a managed buffer. for indexed views, it's the
                                           // original data source
};

struct GLShaderTexture {
  std::string name;
  ShaderTextureType type;
  uint32_t index;
  bool isSet;
  GLTextureBuffer*
      textureBuffer; // NOTE: very confusing name, unrelated to the OpenGL "TextureBuffer" concept as used below
  std::shared_ptr<GLTextureBuffer> textureBufferOwned; // might be empty, if texture isn't owned
  ManagedBufferBase* sourceManagedBuffer; // might be empty if not from a managed buffer. for indexed views, it's the
                                          // original data source

  // used only for ShaderTextureType::TextureBuffer
  std::shared_ptr<GLAttributeBuffer> attrBuffer;
};

// A thin wrapper around a program handle.
// This class takes ownership and handles program deletion in its destructor
class GLCompiledProgram {
public:
  GLCompiledProgram(const std::vector<ShaderStageSpecification>& stages, DrawMode dm);
  ~GLCompiledProgram();

  DrawMode getDrawMode() const { return drawMode; }
  std::vector<GLShaderUniform> getUniforms() const { return uniforms; }
  std::vector<GLShaderAttribute> getAttributes() const { return attributes; }
  std::vector<GLShaderTexture> getTextures() const { return textures; }

private:
  DrawMode drawMode;
  std::vector<GLShaderUniform> uniforms;
  std::vector<GLShaderAttribute> attributes;
  std::vector<GLShaderTexture> textures;

  void compileGLProgram(const std::vector<ShaderStageSpecification>& stages);
  void setDataLocations();

  void addUniqueAttribute(ShaderSpecAttribute attribute);
  void addUniqueUniform(ShaderSpecUniform uniform);
  void addUniqueTexture(ShaderSpecTexture texture);
};

class GLShaderProgram : public ShaderProgram {

public:
  GLShaderProgram(const std::shared_ptr<GLCompiledProgram>& compiledProgram);
  ~GLShaderProgram() override;

  // === Store data
  // If update is set to "true", data is updated rather than allocated (must be allocated first)

  // Uniforms
  bool hasUniform(std::string name) override;
  void setUniform(std::string name, int val) override;
  void setUniform(std::string name, unsigned int val) override;
  void setUniform(std::string name, float val) override;
  void setUniform(std::string name, double val) override; // WARNING casts down to float
  void setUniform(std::string name, float* val) override;
  void setUniform(std::string name, glm::vec2 val) override;
  void setUniform(std::string name, glm::vec3 val) override;
  void setUniform(std::string name, glm::vec4 val) override;
  void setUniform(std::string name, std::array<float, 3> val) override;
  void setUniform(std::string name, float x, float y, float z, float w) override;
  void setUniform(std::string name, glm::ivec2 val) override;
  void setUniform(std::string name, glm::ivec3 val) override;
  void setUniform(std::string name, glm::ivec4 val) override;
  void setUniform(std::string name, glm::uvec2 val) override;
  void setUniform(std::string name, glm::uvec3 val) override;
  void setUniform(std::string name, glm::uvec4 val) override;

  // = Attributes
  // clang-format off
  bool hasAttribute(std::string name) override;
  bool attributeIsSet(std::string name) override;
  std::shared_ptr<AttributeBuffer> getAttributeBuffer(std::string name) override;
  void setAttribute(std::string name, std::shared_ptr<AttributeBuffer> externalBuffer, ManagedBufferBase* source = nullptr) override;
  void setAttribute(std::string name, const std::vector<glm::vec2>& data) override;
  void setAttribute(std::string name, const std::vector<glm::vec3>& data) override;
  void setAttribute(std::string name, const std::vector<glm::vec4>& data) override;
  void setAttribute(std::string name, const std::vector<float>& data) override;
  void setAttribute(std::string name, const std::vector<double>& data) override;
  void setAttribute(std::string name, const std::vector<int32_t>& data) override; 
  void setAttribute(std::string name, const std::vector<uint32_t>& data) override;

  void setAttribute(std::string name, const std::vector<std::array<glm::vec3, 2>>& data) override;
  void setAttribute(std::string name, const std::vector<std::array<glm::vec3, 3>>& data) override;
  void setAttribute(std::string name, const std::vector<std::array<glm::vec3, 4>>& data) override;
  // clang-format on

  // Indices
  void setIndex(std::shared_ptr<AttributeBuffer> externalBuffer) override;
  void setPrimitiveRestartIndex(unsigned int restartIndex) override;

  // Indices
  void setInstanceCount(uint32_t instanceCount) override;

  // Textures
  bool hasTexture(std::string name) override;
  bool textureIsSet(std::string name) override;
  void setTexture1D(std::string name, unsigned char* texData, unsigned int length) override;
  void setTexture2D(std::string name, unsigned char* texData, unsigned int width, unsigned int height,
                    bool withAlpha = true, bool useMipMap = false, bool repeat = false) override;
  void setTextureFromColormap(std::string name, const std::string& colorMap, bool allowUpdate = false) override;
  void setTextureFromBuffer(std::string name, TextureBuffer* textureBuffer,
                            ManagedBufferBase* source = nullptr) override;
  void setTextureFromAttributeBuffer(std::string name, std::shared_ptr<AttributeBuffer> externalBuffer,
                                     ManagedBufferBase* source = nullptr) override;

  // Transform feedback outputs
  bool hasTransformFeedback(std::string name) override;
  void setTransformFeedbackBuffer(std::string name, std::shared_ptr<AttributeBuffer> externalBuffer) override;

  // ManagedBuffer source registration

  // Draw!
  void draw() override;
  void validateData() override;
  void ensureDeviceBuffersPopulated();

protected:
  // Lists of attributes and uniforms that need to be set
  std::vector<GLShaderUniform> uniforms;
  std::vector<GLShaderAttribute> attributes;
  std::vector<GLShaderTexture> textures;

private:
  // Setup routines
  void compileGLProgram(const std::vector<ShaderStageSpecification>& stages);
  void setDataLocations();
  void bindVAO();
  void createBuffers();
  void ensureBufferExists(GLShaderAttribute& a);
  void createBuffer(GLShaderAttribute& a);
  void assignBufferToVAO(GLShaderAttribute& a);

  // Drawing related
  void activateTextures();

  std::shared_ptr<GLCompiledProgram> compiledProgram;
};


class MockGLEngine : public Engine {
public:
  MockGLEngine();

  // High-level control
  void initialize();
  virtual void shutdown() override;
  void checkError(bool fatal = false) override;

  // mock backend is always headless
  virtual bool isHeadless() override { return true; }

  void swapDisplayBuffers() override;
  std::vector<unsigned char> readDisplayBuffer() override;

  // Manage render state
  void setDepthMode(DepthMode newMode) override;
  void setBlendMode(BlendMode newMode) override;
  void setColorMask(std::array<bool, 4> mask = {true, true, true, true}) override;
  void setBackfaceCull(bool newVal) override;

  // === Windowing and framework things
  void makeContextCurrent() override;
  void focusWindow() override;
  void showWindow() override;
  void hideWindow() override;
  void updateWindowSize(bool force = false) override;
  void applyWindowSize() override;
  void setWindowResizable(bool newVal) override;
  bool getWindowResizable() override;
  std::tuple<int, int> getWindowPos() override;
  bool windowRequestsClose() override;
  void pollEvents() override;
  bool isKeyPressed(char c) override; // for lowercase a-z and 0-9 only
  std::string getClipboardText() override;
  void setClipboardText(std::string text) override;

  // ImGui
  void createNewImGuiContext() override;
  void updateImGuiContext(ImGuiContext* oldContext, ImGuiIO* oldIO, ImGuiContext* newContext, ImGuiIO* newIO) override;
  void configureImGui() override;
  void shutdownImGui() override;
  void ImGuiNewFrame() override;
  void ImGuiRender() override;
  void ImGuiRenderDrawData(ImDrawData* drawData) override;

  // === Factory methods

  // create attribute buffers
  std::shared_ptr<AttributeBuffer> generateAttributeBuffer(RenderDataType dataType_, int arrayCount_) override;

  // create textures
  std::shared_ptr<TextureBuffer> generateTextureBuffer(TextureFormat format, unsigned int size1D,
                                                       const unsigned char* data = nullptr) override; // 1d
  std::shared_ptr<TextureBuffer> generateTextureBuffer(TextureFormat format, unsigned int size1D,
                                                       const float* data) override; // 1d
  std::shared_ptr<TextureBuffer> generateTextureBuffer(TextureFormat format, unsigned int sizeX_, unsigned int sizeY_,
                                                       const unsigned char* data = nullptr) override; // 2d
  std::shared_ptr<TextureBuffer> generateTextureBuffer(TextureFormat format, unsigned int sizeX_, unsigned int sizeY_,
                                                       const float* data) override; // 2d
  std::shared_ptr<TextureBuffer> generateTextureBuffer(TextureFormat format, unsigned int sizeX_, unsigned int sizeY_,
                                                       unsigned int sizeZ_,
                                                       const unsigned char* data = nullptr) override; // 3d
  std::shared_ptr<TextureBuffer> generateTextureBuffer(TextureFormat format, unsigned int sizeX_, unsigned int sizeY_,
                                                       unsigned int sizeZ_,
                                                       const float* data) override; // 3d

  // create render buffers
  std::shared_ptr<RenderBuffer> generateRenderBuffer(RenderBufferType type, unsigned int sizeX_,
                                                     unsigned int sizeY_) override;
  // create frame buffers
  std::shared_ptr<FrameBuffer> generateFrameBuffer(unsigned int sizeX_, unsigned int sizeY_) override;

  // general flexible interface
  std::shared_ptr<ShaderProgram>
  requestShader(const std::string& programName, const std::vector<std::string>& customRules,
                ShaderReplacementDefaults defaults = ShaderReplacementDefaults::SceneObject) override;

  // === Implementation details

  // Add a shader programs/rules so that they can be requested above
  void registerShaderProgram(const std::string& name, const std::vector<ShaderStageSpecification>& spec,
                             const DrawMode& dm);
  void registerShaderRule(const std::string& name, const ShaderReplacementRule& rule);

  // Transparency
  virtual void applyTransparencySettings() override;

  virtual void setFrontFaceCCW(bool newVal) override;

  // === On-device compute helpers
  void gatherIndexedAttributeBuffer(std::shared_ptr<AttributeBuffer> src, std::shared_ptr<AttributeBuffer> indices,
                                    std::shared_ptr<AttributeBuffer> dst, size_t nIndices, uint32_t indexStride = 1,
                                    uint32_t indexOffset = 0) override;

  void computePolygonNormalsCSR(std::shared_ptr<AttributeBuffer> positions, std::shared_ptr<AttributeBuffer> starts,
                                std::shared_ptr<AttributeBuffer> entries, std::shared_ptr<AttributeBuffer> dstNormals,
                                size_t count) override;

  void averageIndexedCSRVec3(std::shared_ptr<AttributeBuffer> src, std::shared_ptr<AttributeBuffer> starts,
                             std::shared_ptr<AttributeBuffer> entries, std::shared_ptr<AttributeBuffer> dst,
                             size_t count) override;

  void averageIndexedPairsVec3(std::shared_ptr<AttributeBuffer> src, std::shared_ptr<AttributeBuffer> indexPairs,
                               std::shared_ptr<AttributeBuffer> dst, size_t count) override;

  void fillLinearUVec2(std::shared_ptr<AttributeBuffer> dst, size_t count, glm::uvec2 start,
                       glm::uvec2 step = glm::uvec2{1, 1}, glm::uvec2 mod = glm::uvec2{0, 0}) override;

  void affineIVec3ToVec3(std::shared_ptr<AttributeBuffer> src, std::shared_ptr<AttributeBuffer> dst, size_t count,
                         glm::vec3 scale, glm::vec3 offset) override;

protected:
  // Helpers
  virtual void freeAllOwnedResources() override;
  virtual void createSlicePlaneFliterRule(std::string name) override;

  // Shader program & rule caches
  std::unordered_map<std::string, std::pair<std::vector<ShaderStageSpecification>, DrawMode>> registeredShaderPrograms;
  std::unordered_map<std::string, ShaderReplacementRule> registeredShaderRules;
  void populateDefaultShadersAndRules();

  std::unordered_map<std::string, std::shared_ptr<GLCompiledProgram>> compiledProgamCache;
  std::string programKeyFromRules(const std::string& programName, const std::vector<std::string>& rules,
                                  ShaderReplacementDefaults defaults);
  std::shared_ptr<GLCompiledProgram> getCompiledProgram(const std::string& programName,
                                                        const std::vector<std::string>& customRules,
                                                        ShaderReplacementDefaults defaults);
};

} // namespace backend_openGL_mock
} // namespace render
} // namespace polyscope
