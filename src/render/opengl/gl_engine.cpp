// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run

#include "polyscope/render/engine.h"

#ifdef POLYSCOPE_BACKEND_OPENGL3_ENABLED
#include "polyscope/render/managed_buffer.h"
#include "polyscope/render/opengl/gl_engine.h"

#include "polyscope/messages.h"
#include "polyscope/options.h"
#include "polyscope/polyscope.h"
#include "polyscope/utilities.h"

#include "polyscope/render/shader_builder.h"

// all the shaders
#include "polyscope/render/opengl/shaders/common.h"
#include "polyscope/render/opengl/shaders/compute_shaders.h"
#include "polyscope/render/opengl/shaders/cylinder_shaders.h"
#include "polyscope/render/opengl/shaders/gizmo_shaders.h"
#include "polyscope/render/opengl/shaders/grid_shaders.h"
#include "polyscope/render/opengl/shaders/ground_plane_shaders.h"
#include "polyscope/render/opengl/shaders/histogram_shaders.h"
#include "polyscope/render/opengl/shaders/label_shaders.h"
#include "polyscope/render/opengl/shaders/lighting_shaders.h"
#include "polyscope/render/opengl/shaders/ribbon_shaders.h"
#include "polyscope/render/opengl/shaders/rules.h"
#include "polyscope/render/opengl/shaders/sphere_shaders.h"
#include "polyscope/render/opengl/shaders/surface_mesh_shaders.h"
#include "polyscope/render/opengl/shaders/texture_draw_shaders.h"
#include "polyscope/render/opengl/shaders/vector_shaders.h"
#include "polyscope/render/opengl/shaders/volume_mesh_shaders.h"

#include "stb_image.h"

#include <algorithm>
#include <set>

namespace polyscope {
namespace render {

namespace backend_openGL3 {

// == Map enums to native values

// clang-format off

inline GLenum internalFormat(const TextureFormat& x) {
  switch (x) {
    case TextureFormat::RGB8:       return GL_RGB8;
    case TextureFormat::RGBA8:      return GL_RGBA8;
    case TextureFormat::RG16F:      return GL_RG16F;
    case TextureFormat::RGB16F:     return GL_RGB16F;
    case TextureFormat::RGBA16F:    return GL_RGBA16F;
    case TextureFormat::R32F:       return GL_R32F;
    case TextureFormat::R16F:       return GL_R16F;
    case TextureFormat::RGB32F:     return GL_RGBA32F;
    case TextureFormat::RGBA32F:    return GL_RGBA32F;
    case TextureFormat::DEPTH24:    return GL_DEPTH_COMPONENT24;
  }
  exception("bad enum");
  return GL_RGB8;
}

inline GLenum formatF(const TextureFormat& x) {
  switch (x) {
    case TextureFormat::RGB8:       return GL_RGB;
    case TextureFormat::RGBA8:      return GL_RGBA;
    case TextureFormat::RG16F:      return GL_RG;
    case TextureFormat::RGB16F:     return GL_RGB;
    case TextureFormat::RGBA16F:    return GL_RGBA;
    case TextureFormat::R32F:       return GL_RED;
    case TextureFormat::R16F:       return GL_RED;
    case TextureFormat::RGB32F:     return GL_RGB;
    case TextureFormat::RGBA32F:    return GL_RGBA;
    case TextureFormat::DEPTH24:    return GL_DEPTH_COMPONENT;
  }
  exception("bad enum");
  return GL_RGB;
}

inline GLenum type(const TextureFormat& x) {
  switch (x) {
    case TextureFormat::RGB8:       return GL_UNSIGNED_BYTE;
    case TextureFormat::RGBA8:      return GL_UNSIGNED_BYTE;
    case TextureFormat::RG16F:      return GL_HALF_FLOAT;
    case TextureFormat::RGB16F:     return GL_HALF_FLOAT;
    case TextureFormat::RGBA16F:    return GL_HALF_FLOAT;
    case TextureFormat::R32F:       return GL_FLOAT;
    case TextureFormat::R16F:       return GL_FLOAT;
    case TextureFormat::RGB32F:     return GL_FLOAT;
    case TextureFormat::RGBA32F:    return GL_FLOAT;
    case TextureFormat::DEPTH24:    return GL_FLOAT;
  }
  exception("bad enum");
  return GL_UNSIGNED_BYTE;
}

inline GLenum native(const ShaderStageType& x) {
  switch (x) {
    case ShaderStageType::Vertex:           return GL_VERTEX_SHADER;
    case ShaderStageType::Geometry:         return GL_GEOMETRY_SHADER;
    //case ShaderStageType::Compute:          return GL_COMPUTE_SHADER;
    case ShaderStageType::Fragment:         return GL_FRAGMENT_SHADER;
  }
  exception("bad enum");
  return GL_VERTEX_SHADER;
}

inline GLenum native(const RenderBufferType& x) {
  switch (x) {
    case RenderBufferType::ColorAlpha:      return GL_RGBA;
    case RenderBufferType::Color:           return GL_RGB;
    case RenderBufferType::Depth:           return GL_DEPTH_COMPONENT;
    case RenderBufferType::Float4:          return GL_RGBA32F;
  }
  exception("bad enum");
  return GL_RGBA;
}

inline GLenum colorAttachNum(const unsigned int i) {
  // can we just add to the 0 one? couldn't find documentation saying yes for sure.
  switch (i) {
    case 0:     return GL_COLOR_ATTACHMENT0;
    case 1:     return GL_COLOR_ATTACHMENT1;
    case 2:     return GL_COLOR_ATTACHMENT2;
    case 3:     return GL_COLOR_ATTACHMENT3;
    case 4:     return GL_COLOR_ATTACHMENT4;
    case 5:     return GL_COLOR_ATTACHMENT5;
    case 6:     return GL_COLOR_ATTACHMENT6;
    case 7:     return GL_COLOR_ATTACHMENT7;
    default:          exception("tried to use too many color attachments");
  }
  exception("bad enum");
  return GL_COLOR_ATTACHMENT0;
}

// clang-format on


// Stateful error checker
void checkGLError(bool fatal = true) {

  if (!options::enableRenderErrorChecks) {
    return;
  }

  // Map the GL error enums to strings
  GLenum err = GL_NO_ERROR;
  while ((err = glGetError()) != GL_NO_ERROR) {
    std::string errText;
    switch (err) {
    case GL_NO_ERROR:
      errText = "No error";
      break;
    case GL_INVALID_ENUM:
      errText = "Invalid enum";
      break;
    case GL_INVALID_VALUE:
      errText = "Invalid value";
      break;
    case GL_INVALID_OPERATION:
      errText = "Invalid operation";
      break;
    case GL_INVALID_FRAMEBUFFER_OPERATION:
      errText = "Invalid framebuffer operation";
      break;
    case GL_OUT_OF_MEMORY:
      errText = "Out of memory";
      break;
    // case GL_STACK_OVERFLOW:    std::cerr << "Stack overflow"; break;
    // case GL_STACK_UNDERFLOW:   std::cerr << "Stack underflow"; break;
    default:
      errText = "Unknown error " + std::to_string(static_cast<unsigned int>(err));
    }

    if (polyscope::options::verbosity > 0) {
      std::cout << polyscope::options::printPrefix << "Polyscope OpenGL Error!  Type: " << errText << std::endl;
    }
    if (fatal) {
      exception("OpenGl error occurred. Text: " + errText);
    }
  }
}

// Helper function to print compile logs
void printShaderInfoLog(ShaderHandle shaderHandle) {
  int logLen = 0;
  int chars = 0;
  char* log;

  glGetShaderiv(shaderHandle, GL_INFO_LOG_LENGTH, &logLen);

  if (options::verbosity > 0 && logLen > 1) { // for some reason we often get logs of length 1 with no
                                              // visible characters
    log = (char*)malloc(logLen);
    glGetShaderInfoLog(shaderHandle, logLen, &chars, log);
    printf("Shader info log:\n%s\n", log);
    free(log);

    exception("shader compile failed");
  }
}
void printProgramInfoLog(GLuint handle) {
  int logLen = 0;
  int chars = 0;
  char* log;

  glGetProgramiv(handle, GL_INFO_LOG_LENGTH, &logLen);

  if (options::verbosity > 0 && logLen > 1) { // for some reason we often get logs of length 1 with no
                                              // visible characters
    log = (char*)malloc(logLen);
    glGetProgramInfoLog(handle, logLen, &chars, log);
    printf("Program info log:\n%s\n", log);
    free(log);
  }
}

// =============================================================
// =================== Attribute buffer ========================
// =============================================================

GLAttributeBuffer::GLAttributeBuffer(RenderDataType dataType_, int arrayCount_)
    : AttributeBuffer(dataType_, arrayCount_) {
  glGenBuffers(1, &VBOLoc);
}

GLAttributeBuffer::~GLAttributeBuffer() {
  bind();
  glDeleteBuffers(1, &VBOLoc);
}

void GLAttributeBuffer::bind() { glBindBuffer(getTarget(), VBOLoc); }

void GLAttributeBuffer::checkType(RenderDataType targetType) {
  if (dataType != targetType) {
    throw std::invalid_argument("Tried to set GLAttributeBuffer with wrong type. Actual type: " +
                                renderDataTypeName(dataType) + "  Attempted type: " + renderDataTypeName(targetType));
  }
}

void GLAttributeBuffer::checkArray(int testArrayCount) {
  if (testArrayCount != arrayCount) {
    throw std::invalid_argument("Tried to set GLAttributeBuffer with wrong array count. Actual count: " +
                                std::to_string(arrayCount) + "  Attempted count: " + std::to_string(testArrayCount));
  }
}

GLenum GLAttributeBuffer::getTarget() { return GL_ARRAY_BUFFER; }

void GLAttributeBuffer::setBufferSize(size_t n) {
  if (isSet() && n == bufferSize) return;
  bind();
  glBufferData(getTarget(), n * sizeInBytes(dataType) * getArrayCount(), NULL, GL_STATIC_DRAW);
  bufferSize = static_cast<uint64_t>(n);
  setFlag = true;
  checkGLError();
}

template <typename T>
void GLAttributeBuffer::setData_helper(const std::vector<T>& data, size_t offset, size_t count) {
  size_t n = std::min(count, data.size());
  bind();

  if (offset > 0) {
    if (!isSet() || offset + n > bufferSize) {
      exception("OpenGL error: setData() with non-zero offset exceeds allocated buffer size.");
    }
  } else if (!isSet() || n > bufferSize) {
    setFlag = true;
    uint64_t newSize = static_cast<uint64_t>(n);
    glBufferData(getTarget(), newSize * sizeof(T), NULL, GL_STATIC_DRAW);
    bufferSize = newSize;
  }

  if (n > 0) {
    glBufferSubData(getTarget(), offset * sizeof(T), n * sizeof(T), data.data());
  }

  checkGLError();
}

void GLAttributeBuffer::setData(const std::vector<glm::vec2>& data, size_t offset, size_t count) {
  checkType(RenderDataType::Vector2Float);
  setData_helper(data, offset, count);
}

void GLAttributeBuffer::setData(const std::vector<glm::vec3>& data, size_t offset, size_t count) {
  checkType(RenderDataType::Vector3Float);
  setData_helper(data, offset, count);
}

void GLAttributeBuffer::setData(const std::vector<std::array<glm::vec3, 2>>& data, size_t offset, size_t count) {
  checkType(RenderDataType::Vector3Float);
  checkArray(2);
  setData_helper(data, offset, count);
}

void GLAttributeBuffer::setData(const std::vector<std::array<glm::vec3, 3>>& data, size_t offset, size_t count) {
  checkType(RenderDataType::Vector3Float);
  checkArray(3);
  setData_helper(data, offset, count);
}

void GLAttributeBuffer::setData(const std::vector<std::array<glm::vec3, 4>>& data, size_t offset, size_t count) {
  checkType(RenderDataType::Vector3Float);
  checkArray(4);
  setData_helper(data, offset, count);
}

void GLAttributeBuffer::setData(const std::vector<glm::vec4>& data, size_t offset, size_t count) {
  checkType(RenderDataType::Vector4Float);
  setData_helper(data, offset, count);
}

void GLAttributeBuffer::setData(const std::vector<float>& data, size_t offset, size_t count) {
  checkType(RenderDataType::Float);
  setData_helper(data, offset, count);
}

void GLAttributeBuffer::setData(const std::vector<double>& data, size_t offset, size_t count) {
  checkType(RenderDataType::Float);

  // Convert input data to floats
  size_t n = std::min(count, data.size());
  std::vector<float> floatData(n);
  for (size_t i = 0; i < n; i++) {
    floatData[i] = static_cast<float>(data[i]);
  }

  setData_helper(floatData, offset, n);
}

void GLAttributeBuffer::setData(const std::vector<int32_t>& data, size_t offset, size_t count) {
  checkType(RenderDataType::Int);
  setData_helper(data, offset, count);
}
void GLAttributeBuffer::setData(const std::vector<glm::ivec2>& data, size_t offset, size_t count) {
  checkType(RenderDataType::Vector2Int);
  setData_helper(data, offset, count);
}
void GLAttributeBuffer::setData(const std::vector<glm::ivec3>& data, size_t offset, size_t count) {
  checkType(RenderDataType::Vector3Int);
  setData_helper(data, offset, count);
}
void GLAttributeBuffer::setData(const std::vector<glm::ivec4>& data, size_t offset, size_t count) {
  checkType(RenderDataType::Vector4Int);
  setData_helper(data, offset, count);
}

void GLAttributeBuffer::setData(const std::vector<uint32_t>& data, size_t offset, size_t count) {
  checkType(RenderDataType::UInt);
  setData_helper(data, offset, count);
}
void GLAttributeBuffer::setData(const std::vector<glm::uvec2>& data, size_t offset, size_t count) {
  checkType(RenderDataType::Vector2UInt);
  setData_helper(data, offset, count);
}
void GLAttributeBuffer::setData(const std::vector<glm::uvec3>& data, size_t offset, size_t count) {
  checkType(RenderDataType::Vector3UInt);
  setData_helper(data, offset, count);
}
void GLAttributeBuffer::setData(const std::vector<glm::uvec4>& data, size_t offset, size_t count) {
  checkType(RenderDataType::Vector4UInt);
  setData_helper(data, offset, count);
}

// === get single data values

template <typename T>
T GLAttributeBuffer::getData_helper(size_t ind) {
  if (!isSet() || ind >= bufferSize * static_cast<uint64_t>(getArrayCount())) exception("bad getData");
  bind();
  T readValue;
  glGetBufferSubData(getTarget(), ind * sizeof(T), sizeof(T), &readValue);
  return readValue;
}

float GLAttributeBuffer::getData_float(size_t ind) {
  if (getType() != RenderDataType::Float) exception("bad getData type");
  return getData_helper<float>(ind);
}

double GLAttributeBuffer::getData_double(size_t ind) { return getData_float(ind); }

glm::vec2 GLAttributeBuffer::getData_vec2(size_t ind) {
  if (getType() != RenderDataType::Vector2Float) exception("bad getData type");
  return getData_helper<glm::vec2>(ind);
}
glm::vec3 GLAttributeBuffer::getData_vec3(size_t ind) {
  if (getType() != RenderDataType::Vector3Float) exception("bad getData type");
  return getData_helper<glm::vec3>(ind);
}
glm::vec4 GLAttributeBuffer::getData_vec4(size_t ind) {
  if (getType() != RenderDataType::Vector4Float) exception("bad getData type");
  return getData_helper<glm::vec4>(ind);
}
int GLAttributeBuffer::getData_int(size_t ind) {
  if (getType() != RenderDataType::Int) exception("bad getData type");
  return getData_helper<int>(ind);
}
glm::ivec2 GLAttributeBuffer::getData_ivec2(size_t ind) {
  if (getType() != RenderDataType::Vector2Int) exception("bad getData type");
  return getData_helper<glm::ivec2>(ind);
}
glm::ivec3 GLAttributeBuffer::getData_ivec3(size_t ind) {
  if (getType() != RenderDataType::Vector3Int) exception("bad getData type");
  return getData_helper<glm::ivec3>(ind);
}
glm::ivec4 GLAttributeBuffer::getData_ivec4(size_t ind) {
  if (getType() != RenderDataType::Vector4Int) exception("bad getData type");
  return getData_helper<glm::ivec4>(ind);
}
uint32_t GLAttributeBuffer::getData_uint32(size_t ind) {
  if (getType() != RenderDataType::UInt) exception("bad getData type");
  return getData_helper<uint32_t>(ind);
}
glm::uvec2 GLAttributeBuffer::getData_uvec2(size_t ind) {
  if (getType() != RenderDataType::Vector2UInt) exception("bad getData type");
  return getData_helper<glm::uvec2>(ind);
}
glm::uvec3 GLAttributeBuffer::getData_uvec3(size_t ind) {
  if (getType() != RenderDataType::Vector3UInt) exception("bad getData type");
  return getData_helper<glm::uvec3>(ind);
}
glm::uvec4 GLAttributeBuffer::getData_uvec4(size_t ind) {
  if (getType() != RenderDataType::Vector4UInt) exception("bad getData type");
  return getData_helper<glm::uvec4>(ind);
}

// === get ranges of values

template <typename T>
std::vector<T> GLAttributeBuffer::getDataRange_helper(size_t start, size_t count) {
  if (!isSet() || start + count > bufferSize * static_cast<uint64_t>(getArrayCount())) exception("bad getData");
  if (count == 0) return {};
  bind();
  std::vector<T> readValues(count);
  glGetBufferSubData(getTarget(), start * sizeof(T), count * sizeof(T), &readValues.front());
  return readValues;
}

std::vector<float> GLAttributeBuffer::getDataRange_float(size_t start, size_t count) {
  if (getType() != RenderDataType::Float) exception("bad getData type");
  return getDataRange_helper<float>(start, count);
}

std::vector<double> GLAttributeBuffer::getDataRange_double(size_t start, size_t count) {
  std::vector<float> floatValues = getDataRange_float(start, count);
  std::vector<double> values(count);
  for (size_t i = 0; i < count; i++) {
    values[i] = static_cast<double>(floatValues[i]);
  }
  return values;
}

std::vector<glm::vec2> GLAttributeBuffer::getDataRange_vec2(size_t start, size_t count) {
  if (getType() != RenderDataType::Vector2Float) exception("bad getData type");
  return getDataRange_helper<glm::vec2>(start, count);
}
std::vector<glm::vec3> GLAttributeBuffer::getDataRange_vec3(size_t start, size_t count) {
  if (getType() != RenderDataType::Vector3Float) exception("bad getData type");
  return getDataRange_helper<glm::vec3>(start, count);
}
std::vector<glm::vec4> GLAttributeBuffer::getDataRange_vec4(size_t start, size_t count) {
  if (getType() != RenderDataType::Vector4Float) exception("bad getData type");
  return getDataRange_helper<glm::vec4>(start, count);
}
std::vector<int> GLAttributeBuffer::getDataRange_int(size_t start, size_t count) {
  if (getType() != RenderDataType::Int) exception("bad getData type");
  return getDataRange_helper<int>(start, count);
}
std::vector<glm::ivec2> GLAttributeBuffer::getDataRange_ivec2(size_t start, size_t count) {
  if (getType() != RenderDataType::Vector2Int) exception("bad getData type");
  return getDataRange_helper<glm::ivec2>(start, count);
}
std::vector<glm::ivec3> GLAttributeBuffer::getDataRange_ivec3(size_t start, size_t count) {
  if (getType() != RenderDataType::Vector3Int) exception("bad getData type");
  return getDataRange_helper<glm::ivec3>(start, count);
}
std::vector<glm::ivec4> GLAttributeBuffer::getDataRange_ivec4(size_t start, size_t count) {
  if (getType() != RenderDataType::Vector4Int) exception("bad getData type");
  return getDataRange_helper<glm::ivec4>(start, count);
}
std::vector<uint32_t> GLAttributeBuffer::getDataRange_uint32(size_t start, size_t count) {
  if (getType() != RenderDataType::UInt) exception("bad getData type");
  return getDataRange_helper<uint32_t>(start, count);
}
std::vector<glm::uvec2> GLAttributeBuffer::getDataRange_uvec2(size_t start, size_t count) {
  if (getType() != RenderDataType::Vector2UInt) exception("bad getData type");
  return getDataRange_helper<glm::uvec2>(start, count);
}
std::vector<glm::uvec3> GLAttributeBuffer::getDataRange_uvec3(size_t start, size_t count) {
  if (getType() != RenderDataType::Vector3UInt) exception("bad getData type");
  return getDataRange_helper<glm::uvec3>(start, count);
}
std::vector<glm::uvec4> GLAttributeBuffer::getDataRange_uvec4(size_t start, size_t count) {
  if (getType() != RenderDataType::Vector4UInt) exception("bad getData type");
  return getDataRange_helper<glm::uvec4>(start, count);
}


uint32_t GLAttributeBuffer::getNativeBufferID() { return static_cast<uint32_t>(VBOLoc); }

// =============================================================
// ==================== Texture buffer =========================
// =============================================================


namespace {
void checkTextureSize1D(unsigned int sizeX) {
  GLint maxTexSize = 0;
  glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTexSize);
  if (maxTexSize > 0 && sizeX > static_cast<unsigned int>(maxTexSize)) {
    exception("OpenGL error: 1D texture size (" + std::to_string(sizeX) + ") exceeds GL_MAX_TEXTURE_SIZE (" +
              std::to_string(maxTexSize) +
              "). 1D textures cannot hold large arrays; use an AttributeBuffer / buffer texture instead.");
  }
}
void checkTextureSize2D(unsigned int sizeX, unsigned int sizeY) {
  GLint maxTexSize = 0;
  glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTexSize);
  if (maxTexSize > 0 &&
      (sizeX > static_cast<unsigned int>(maxTexSize) || sizeY > static_cast<unsigned int>(maxTexSize))) {
    exception("OpenGL error: 2D texture size (" + std::to_string(sizeX) + " x " + std::to_string(sizeY) +
              ") exceeds GL_MAX_TEXTURE_SIZE (" + std::to_string(maxTexSize) + ").");
  }
}
void checkTextureSize3D(unsigned int sizeX, unsigned int sizeY, unsigned int sizeZ) {
  GLint maxTexSize = 0;
  glGetIntegerv(GL_MAX_3D_TEXTURE_SIZE, &maxTexSize);
  if (maxTexSize > 0 &&
      (sizeX > static_cast<unsigned int>(maxTexSize) || sizeY > static_cast<unsigned int>(maxTexSize) ||
       sizeZ > static_cast<unsigned int>(maxTexSize))) {
    exception("OpenGL error: 3D texture size (" + std::to_string(sizeX) + " x " + std::to_string(sizeY) + " x " +
              std::to_string(sizeZ) + ") exceeds GL_MAX_3D_TEXTURE_SIZE (" + std::to_string(maxTexSize) + ").");
  }
}
} // namespace

// create a 1D texture from data
GLTextureBuffer::GLTextureBuffer(TextureFormat format_, unsigned int size1D, const unsigned char* data)
    : TextureBuffer(1, format_, size1D) {

  checkTextureSize1D(size1D);
  glEnable(GL_TEXTURE_1D);

  glGenTextures(1, &handle);
  glBindTexture(GL_TEXTURE_1D, handle);
  glTexImage1D(GL_TEXTURE_1D, 0, internalFormat(format), size1D, 0, formatF(format), GL_UNSIGNED_BYTE, data);
  checkGLError();

  setFilterMode(FilterMode::Nearest);
}

GLTextureBuffer::GLTextureBuffer(TextureFormat format_, unsigned int size1D, const float* data)
    : TextureBuffer(1, format_, size1D) {

  checkTextureSize1D(size1D);
  glGenTextures(1, &handle);
  glBindTexture(GL_TEXTURE_1D, handle);
  glTexImage1D(GL_TEXTURE_1D, 0, internalFormat(format), size1D, 0, formatF(format), GL_FLOAT, data);
  checkGLError();

  setFilterMode(FilterMode::Nearest);
}

// create a 2D texture from data
GLTextureBuffer::GLTextureBuffer(TextureFormat format_, unsigned int sizeX_, unsigned int sizeY_,
                                 const unsigned char* data)
    : TextureBuffer(2, format_, sizeX_, sizeY_) {

  checkTextureSize2D(sizeX, sizeY);
  glGenTextures(1, &handle);
  glBindTexture(GL_TEXTURE_2D, handle);
  glTexImage2D(GL_TEXTURE_2D, 0, internalFormat(format), sizeX, sizeY, 0, formatF(format), GL_UNSIGNED_BYTE, data);
  checkGLError();

  setFilterMode(FilterMode::Nearest);
}

GLTextureBuffer::GLTextureBuffer(TextureFormat format_, unsigned int sizeX_, unsigned int sizeY_, const float* data)
    : TextureBuffer(2, format_, sizeX_, sizeY_) {

  checkTextureSize2D(sizeX, sizeY);
  glGenTextures(1, &handle);
  glBindTexture(GL_TEXTURE_2D, handle);
  glTexImage2D(GL_TEXTURE_2D, 0, internalFormat(format), sizeX, sizeY, 0, formatF(format), GL_FLOAT, data);
  checkGLError();

  setFilterMode(FilterMode::Nearest);
}

// create a 3D texture from data
GLTextureBuffer::GLTextureBuffer(TextureFormat format_, unsigned int sizeX_, unsigned int sizeY_, unsigned int sizeZ_,
                                 const unsigned char* data)
    : TextureBuffer(3, format_, sizeX_, sizeY_, sizeZ_) {

  checkTextureSize3D(sizeX, sizeY, sizeZ);
  glGenTextures(1, &handle);
  glBindTexture(GL_TEXTURE_3D, handle);
  glTexImage3D(GL_TEXTURE_3D, 0, internalFormat(format), sizeX, sizeY, sizeZ, 0, formatF(format), GL_UNSIGNED_BYTE,
               data);
  checkGLError();

  setFilterMode(FilterMode::Nearest);
}

GLTextureBuffer::GLTextureBuffer(TextureFormat format_, unsigned int sizeX_, unsigned int sizeY_, unsigned int sizeZ_,
                                 const float* data)
    : TextureBuffer(3, format_, sizeX_, sizeY_, sizeZ_) {

  checkTextureSize3D(sizeX, sizeY, sizeZ);
  glGenTextures(1, &handle);
  glBindTexture(GL_TEXTURE_3D, handle);
  glTexImage3D(GL_TEXTURE_3D, 0, internalFormat(format), sizeX, sizeY, sizeZ, 0, formatF(format), GL_FLOAT, data);
  checkGLError();

  setFilterMode(FilterMode::Nearest);
}

GLTextureBuffer::~GLTextureBuffer() { glDeleteTextures(1, &handle); }

void GLTextureBuffer::resize(unsigned int newLen) {

  TextureBuffer::resize(newLen);

  bind();
  if (dim == 1) {
    checkTextureSize1D(sizeX);
    glTexImage1D(GL_TEXTURE_1D, 0, internalFormat(format), sizeX, 0, formatF(format), type(format), nullptr);
  } else {
    exception("OpenGL error: called 1D resize on not-1D texture");
  }
  checkGLError();
}

void GLTextureBuffer::resize(unsigned int newX, unsigned int newY) {

  TextureBuffer::resize(newX, newY);

  bind();
  if (dim == 2) {
    checkTextureSize2D(sizeX, sizeY);
    glTexImage2D(GL_TEXTURE_2D, 0, internalFormat(format), sizeX, sizeY, 0, formatF(format), type(format), nullptr);
  } else {
    exception("OpenGL error: called 2D resize on not-2D texture");
  }
  checkGLError();
}

void GLTextureBuffer::resize(unsigned int newX, unsigned int newY, unsigned int newZ) {

  TextureBuffer::resize(newX, newY, newZ);

  bind();
  if (dim == 3) {
    checkTextureSize3D(sizeX, sizeY, sizeZ);
    glTexImage3D(GL_TEXTURE_3D, 0, internalFormat(format), sizeX, sizeY, sizeZ, 0, formatF(format), type(format),
                 nullptr);
  } else {
    exception("OpenGL error: called 3D resize on not-3D texture");
  }
  checkGLError();
}

void GLTextureBuffer::setData(const std::vector<glm::vec2>& data, size_t offset, size_t count) {
  exception("not implemented");
};
void GLTextureBuffer::setData(const std::vector<glm::vec3>& data, size_t offset, size_t count) {

  size_t n = std::min(count, data.size());
  bind();

  // For 1D textures, offset + n may be <= sizeX (partial upload into a capacity-allocated texture).
  // For 2D/3D textures, offset must be 0 and capacity always equals size.
  if (dim >= 2 && offset != 0) {
    exception("OpenGL error: non-zero offset in setData() is only supported for 1D textures.");
  }
  if (offset + n > getTotalSize()) {
    exception("OpenGL error: texture buffer data is not the right size.");
  }
  if (n == 0) return;

  switch (dim) {
  case 1:
    glTexSubImage1D(GL_TEXTURE_1D, 0, static_cast<GLint>(offset), static_cast<GLsizei>(n), formatF(format),
                    type(format), &data.front().x);
    break;
  case 2:
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, sizeX, sizeY, formatF(format), type(format), &data.front().x);
    break;
  case 3:
    glTexSubImage3D(GL_TEXTURE_3D, 0, 0, 0, 0, sizeX, sizeY, sizeZ, formatF(format), type(format), &data.front().x);
    break;
  }

  checkGLError();
};

void GLTextureBuffer::setData(const std::vector<glm::vec4>& data, size_t offset, size_t count) {

  size_t n = std::min(count, data.size());
  bind();

  if (dim >= 2 && offset != 0) {
    exception("OpenGL error: non-zero offset in setData() is only supported for 1D textures.");
  }
  if (offset + n > getTotalSize()) {
    exception("OpenGL error: texture buffer data is not the right size.");
  }
  if (n == 0) return;

  switch (dim) {
  case 1:
    glTexSubImage1D(GL_TEXTURE_1D, 0, static_cast<GLint>(offset), static_cast<GLsizei>(n), formatF(format),
                    type(format), &data.front().x);
    break;
  case 2:
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, sizeX, sizeY, formatF(format), type(format), &data.front().x);
    break;
  case 3:
    glTexSubImage3D(GL_TEXTURE_3D, 0, 0, 0, 0, sizeX, sizeY, sizeZ, formatF(format), type(format), &data.front().x);
    break;
  }

  checkGLError();
};

void GLTextureBuffer::setData(const std::vector<float>& data, size_t offset, size_t count) {
  size_t n = std::min(count, data.size());
  bind();

  if (dim >= 2 && offset != 0) {
    exception("OpenGL error: non-zero offset in setData() is only supported for 1D textures.");
  }
  if (offset + n > getTotalSize()) {
    exception("OpenGL error: texture buffer data is not the right size.");
  }
  if (n == 0) return;

  switch (dim) {
  case 1:
    glTexSubImage1D(GL_TEXTURE_1D, 0, static_cast<GLint>(offset), static_cast<GLsizei>(n), formatF(format),
                    type(format), &data.front());
    break;
  case 2:
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, sizeX, sizeY, formatF(format), type(format), &data.front());
    break;
  case 3:
    glTexSubImage3D(GL_TEXTURE_3D, 0, 0, 0, 0, sizeX, sizeY, sizeZ, formatF(format), type(format), &data.front());
    break;
  }

  checkGLError();
};


void GLTextureBuffer::setData(const std::vector<double>& data, size_t offset, size_t count) {

  // Convert to float
  size_t n = std::min(count, data.size());
  std::vector<float> dataFloat(n);
  for (size_t i = 0; i < n; i++) {
    dataFloat[i] = static_cast<float>(data[i]);
  }

  bind();

  if (dim >= 2 && offset != 0) {
    exception("OpenGL error: non-zero offset in setData() is only supported for 1D textures.");
  }
  if (offset + n > getTotalSize()) {
    exception("OpenGL error: texture buffer data is not the right size.");
  }
  if (n == 0) return;

  switch (dim) {
  case 1:
    glTexSubImage1D(GL_TEXTURE_1D, 0, static_cast<GLint>(offset), static_cast<GLsizei>(n), formatF(format),
                    type(format), &dataFloat.front());
    break;
  case 2:
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, sizeX, sizeY, formatF(format), type(format), &dataFloat.front());
    break;
  case 3:
    glTexSubImage3D(GL_TEXTURE_3D, 0, 0, 0, 0, sizeX, sizeY, sizeZ, formatF(format), type(format), &dataFloat.front());
    break;
  }

  checkGLError();
};
void GLTextureBuffer::setData(const std::vector<int32_t>& data, size_t offset, size_t count) {
  exception("not implemented");
};
void GLTextureBuffer::setData(const std::vector<glm::ivec2>& data, size_t offset, size_t count) {
  exception("not implemented");
};
void GLTextureBuffer::setData(const std::vector<glm::ivec3>& data, size_t offset, size_t count) {
  exception("not implemented");
};
void GLTextureBuffer::setData(const std::vector<glm::ivec4>& data, size_t offset, size_t count) {
  exception("not implemented");
};
void GLTextureBuffer::setData(const std::vector<uint32_t>& data, size_t offset, size_t count) {
  exception("not implemented");
};
void GLTextureBuffer::setData(const std::vector<glm::uvec2>& data, size_t offset, size_t count) {
  exception("not implemented");
};
void GLTextureBuffer::setData(const std::vector<glm::uvec3>& data, size_t offset, size_t count) {
  exception("not implemented");
};
void GLTextureBuffer::setData(const std::vector<glm::uvec4>& data, size_t offset, size_t count) {
  exception("not implemented");
};
void GLTextureBuffer::setData(const std::vector<std::array<glm::vec3, 2>>& data, size_t offset, size_t count) {
  exception("not implemented");
};
void GLTextureBuffer::setData(const std::vector<std::array<glm::vec3, 3>>& data, size_t offset, size_t count) {
  exception("not implemented");
};
void GLTextureBuffer::setData(const std::vector<std::array<glm::vec3, 4>>& data, size_t offset, size_t count) {
  exception("not implemented");
};


void GLTextureBuffer::setFilterMode(FilterMode newMode) {

  bind();

  switch (newMode) {
  case FilterMode::Nearest:
    glTexParameteri(textureType(), GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(textureType(), GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    break;
  case FilterMode::Linear:
    glTexParameteri(textureType(), GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(textureType(), GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    break;
  }
  glTexParameteri(textureType(), GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  if (dim >= 2) {
    glTexParameteri(textureType(), GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  }
  if (dim >= 3) {
    glTexParameteri(textureType(), GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
  }

  checkGLError();
}

void* GLTextureBuffer::getNativeHandle() { return reinterpret_cast<void*>(static_cast<uintptr_t>(getHandle())); }

uint32_t GLTextureBuffer::getNativeBufferID() { return static_cast<uint32_t>(getHandle()); };

std::vector<float> GLTextureBuffer::getDataScalar() {
  if (dimension(format) != 1) exception("called getDataScalar on texture which does not have a 1 dimensional format");

  std::vector<float> outData(getTotalSize());
  if (outData.empty()) return outData;

  bind();
  glGetTexImage(textureType(), 0, formatF(format), GL_FLOAT, static_cast<void*>(&outData.front()));
  checkGLError();

  return outData;
}

std::vector<glm::vec2> GLTextureBuffer::getDataVector2() {
  if (dimension(format) != 2) exception("called getDataVector2 on texture which does not have a 2 dimensional format");

  std::vector<glm::vec2> outData(getTotalSize());
  if (outData.empty()) return outData;

  bind();
  glGetTexImage(textureType(), 0, formatF(format), GL_FLOAT, static_cast<void*>(&outData.front()));
  checkGLError();

  return outData;
}

std::vector<glm::vec3> GLTextureBuffer::getDataVector3() {
  if (dimension(format) != 3) exception("called getDataVector3 on texture which does not have a 3 dimensional format");

  std::vector<glm::vec3> outData(getTotalSize());
  if (outData.empty()) return outData;

  bind();
  glGetTexImage(textureType(), 0, formatF(format), GL_FLOAT, static_cast<void*>(&outData.front()));
  checkGLError();

  return outData;
}

std::vector<glm::vec4> GLTextureBuffer::getDataVector4() {
  if (dimension(format) != 4) exception("called getDataVector4 on texture which does not have a 4 dimensional format");

  std::vector<glm::vec4> outData(getTotalSize());
  if (outData.empty()) return outData;

  bind();
  glGetTexImage(textureType(), 0, formatF(format), GL_FLOAT, static_cast<void*>(&outData.front()));
  checkGLError();

  return outData;
}

GLenum GLTextureBuffer::textureType() {
  if (dim == 1) {
    return GL_TEXTURE_1D;
  } else if (dim == 2) {
    return GL_TEXTURE_2D;
  } else if (dim == 3) {
    return GL_TEXTURE_3D;
  }
  exception("bad texture type");
  return GL_TEXTURE_1D;
}

void GLTextureBuffer::bind() {
  glBindTexture(textureType(), handle);
  checkGLError();
}

// =============================================================
// ===================== Render buffer =========================
// =============================================================

GLRenderBuffer::GLRenderBuffer(RenderBufferType type_, unsigned int sizeX_, unsigned int sizeY_)
    : RenderBuffer(type_, sizeX_, sizeY_) {
  glGenRenderbuffers(1, &handle);
  checkGLError();
  resize(sizeX, sizeY);
}


GLRenderBuffer::~GLRenderBuffer() { glDeleteRenderbuffers(1, &handle); }

void GLRenderBuffer::resize(unsigned int newX, unsigned int newY) {
  RenderBuffer::resize(newX, newY);
  bind();

  glRenderbufferStorage(GL_RENDERBUFFER, native(type), sizeX, sizeY);
  checkGLError();
}

void GLRenderBuffer::bind() {
  glBindRenderbuffer(GL_RENDERBUFFER, handle);
  checkGLError();
}


// =============================================================
// ===================== Framebuffer ===========================
// =============================================================

GLFrameBuffer::GLFrameBuffer(unsigned int sizeX_, unsigned int sizeY_, bool isDefault) {
  sizeX = sizeX_;
  sizeY = sizeY_;
  if (isDefault) {
    handle = 0;
  } else {
    glGenFramebuffers(1, &handle);
  }
  checkGLError();
};

GLFrameBuffer::~GLFrameBuffer() {
  if (handle != 0) {
    glDeleteFramebuffers(1, &handle);
  }
}

// Note on binding: engine->currRenderFramebuffer is the framebuffer most recently set up by bindForRendering(), which
// is still bound; it is null if the current binding is not known. Anything else which binds a framebuffer must either
// invalidate that (bind()), or restore it afterward (ScopedFramebufferBind).
void GLFrameBuffer::bind() {
  if (render::engine && render::engine->currRenderFramebuffer != this) render::engine->currRenderFramebuffer = nullptr;
  glBindFramebuffer(GL_FRAMEBUFFER, handle);
  checkGLError();
}

namespace {

// Binds a framebuffer for a non-rendering operation (attaching buffers, reading pixels, etc), then rebinds the
// framebuffer which was bound for rendering, so that such operations don't disturb rendering.
class ScopedFramebufferBind {
public:
  ScopedFramebufferBind(GLFrameBuffer& f) : prev(render::engine->currRenderFramebuffer) { f.bind(); }
  ~ScopedFramebufferBind() {
    if (prev != nullptr && prev != render::engine->currRenderFramebuffer) {
      glBindFramebuffer(GL_FRAMEBUFFER, prev->getNativeBufferID());
      render::engine->currRenderFramebuffer = prev;
    }
  }

private:
  FrameBuffer* prev;
};

} // namespace

void GLFrameBuffer::addColorBuffer(std::shared_ptr<RenderBuffer> renderBufferIn) {

  // it _better_ be a GL buffer
  std::shared_ptr<GLRenderBuffer> renderBuffer = std::dynamic_pointer_cast<GLRenderBuffer>(renderBufferIn);
  if (!renderBuffer) exception("tried to bind to non-GL render buffer");

  renderBuffer->bind();
  ScopedFramebufferBind scopedBind(*this);

  glFramebufferRenderbuffer(GL_FRAMEBUFFER, colorAttachNum(nColorBuffers), GL_RENDERBUFFER, renderBuffer->getHandle());
  checkGLError();
  renderBuffersColor.push_back(renderBuffer);
  nColorBuffers++;
  verifiedComplete = false;
}

void GLFrameBuffer::addDepthBuffer(std::shared_ptr<RenderBuffer> renderBufferIn) {
  // it _better_ be a GL buffer
  std::shared_ptr<GLRenderBuffer> renderBuffer = std::dynamic_pointer_cast<GLRenderBuffer>(renderBufferIn);
  if (!renderBuffer) exception("tried to bind to non-GL render buffer");

  renderBuffer->bind();
  ScopedFramebufferBind scopedBind(*this);

  // Sanity checks
  // if (depthRenderBuffer != nullptr) exception("OpenGL error: already bound to render buffer");
  // if (depthTexture != nullptr) exception("OpenGL error: already bound to texture buffer");

  glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, renderBuffer->getHandle());
  checkGLError();
  renderBuffersDepth.push_back(renderBuffer);
  verifiedComplete = false;
}

void GLFrameBuffer::addColorBuffer(std::shared_ptr<TextureBuffer> textureBufferIn) {

  // it _better_ be a GL buffer
  std::shared_ptr<GLTextureBuffer> textureBuffer = std::dynamic_pointer_cast<GLTextureBuffer>(textureBufferIn);
  if (!textureBuffer) exception("tried to bind to non-GL texture buffer");

  textureBuffer->bind();
  ScopedFramebufferBind scopedBind(*this);
  checkGLError();

  glFramebufferTexture2D(GL_FRAMEBUFFER, colorAttachNum(nColorBuffers), GL_TEXTURE_2D, textureBuffer->getHandle(), 0);

  checkGLError();
  textureBuffersColor.push_back(textureBuffer);
  nColorBuffers++;
  verifiedComplete = false;
}

void GLFrameBuffer::addDepthBuffer(std::shared_ptr<TextureBuffer> textureBufferIn) {

  // it _better_ be a GL buffer
  std::shared_ptr<GLTextureBuffer> textureBuffer = std::dynamic_pointer_cast<GLTextureBuffer>(textureBufferIn);
  if (!textureBuffer) exception("tried to bind to non-GL texture buffer");

  textureBuffer->bind();
  ScopedFramebufferBind scopedBind(*this);
  checkGLError();

  // Sanity checks
  // if (depthRenderBuffer != nullptr) exception("OpenGL error: already bound to render buffer");
  // if (depthTexture != nullptr) exception("OpenGL error: already bound to texture buffer");

  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, textureBuffer->getHandle(), 0);
  checkGLError();
  textureBuffersDepth.push_back(textureBuffer);
  verifiedComplete = false;
}

void GLFrameBuffer::setDrawBuffers() {
  ScopedFramebufferBind scopedBind(*this);

  std::vector<GLenum> buffs;
  for (int i = 0; i < nColorBuffers; i++) {
    buffs.push_back(GL_COLOR_ATTACHMENT0 + i);
  }
  if (nColorBuffers > 0) {
    glDrawBuffers(nColorBuffers, &buffs.front());
  }
  verifiedComplete = false;
  checkGLError();
}

void GLFrameBuffer::resize(unsigned int newXSize, unsigned int newYSize) {
  if (newXSize == sizeX && newYSize == sizeY) return;
  FrameBuffer::resize(newXSize, newYSize);
  verifiedComplete = false;
  if (render::engine && render::engine->currRenderFramebuffer == this) {
    render::engine->currRenderFramebuffer = nullptr;
  }
}

bool GLFrameBuffer::bindForRendering() {
  verifyBufferSizes();
  bind();

  // Check if the frame buffer is okay. Cache completeness for offscreen FBOs (invalidated on resize / attachment
  // changes) to avoid synchronous driver stalls from calling glCheckFramebufferStatus() on every bind.
  if (sizeX == 0 || sizeY == 0) {
    render::engine->currRenderFramebuffer = nullptr;
    return false;
  }
  if (handle == 0 || !verifiedComplete) {
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
      // it would be nice to error out here, but it seems that on some platforms this happens even during normal flow.
      // For instance, on Windows we get an incomplete framebuffer when the application is minimized see
      // https://github.com/nmwsharp/polyscope/issues/36

      // exception("OpenGL error occurred: framebuffer not complete!");
      // std::cout << "OpenGL error occurred: framebuffer not complete!\n";
      render::engine->currRenderFramebuffer = nullptr;
      return false;
    }
    if (handle != 0) verifiedComplete = true;
  }

  render::engine->currRenderFramebuffer = this;

  // Set the viewport
  if (!viewportSet) {
    exception("OpenGL error: viewport not set for framebuffer object. Call GLFrameBuffer::setViewport()");
  }
  glViewport(viewportX, viewportY, viewportSizeX, viewportSizeY);
  render::engine->setCurrentViewport({viewportX, viewportY, viewportSizeX, viewportSizeY});
  checkGLError();

  // Enable depth testing
  glEnable(GL_DEPTH_TEST);
  glDepthFunc(GL_LESS);

  // Enable blending
  glEnable(GL_BLEND);
  glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

  checkGLError();
  return true;
}

void GLFrameBuffer::clear() {
  if (render::engine->currRenderFramebuffer != this) {
    if (!bindForRendering()) return;
  }

  glClearColor(clearColor[0], clearColor[1], clearColor[2], clearAlpha);
  glClearDepth(clearDepth);
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
}

std::array<float, 4> GLFrameBuffer::readFloat4(int xPos, int yPos) {

  // if (colorRenderBuffer == nullptr || colorRenderBuffer->getType() != RenderBufferType::Float4) {
  // exception("OpenGL error: buffer is not of right type to read float4 from");
  //}

  glFlush();
  glFinish();
  ScopedFramebufferBind scopedBind(*this);

  // Read from the buffer
  std::array<float, 4> result;
  glReadPixels(xPos, yPos, 1, 1, GL_RGBA, GL_FLOAT, &result);

  return result;
}

float GLFrameBuffer::readDepth(int xPos, int yPos) {

  // TODO does no error checking for the case where no depth buffer is attached

  glFlush();
  glFinish();
  ScopedFramebufferBind scopedBind(*this);

  // Read from the buffer
  float result = 1.;
  glReadPixels(xPos, yPos, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &result);

  return result;
}

std::vector<unsigned char> GLFrameBuffer::readBuffer() {

  glFlush();
  glFinish();

  ScopedFramebufferBind scopedBind(*this);

  int w = getSizeX();
  int h = getSizeY();

  // Read from openGL
  size_t buffSize = w * h * 4;
  std::vector<unsigned char> buff(buffSize);
  glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, &(buff.front()));

  return buff;
}

void GLFrameBuffer::blitTo(FrameBuffer* targetIn, int targetPosX, int targetPosY) {

  // it _better_ be a GL buffer
  GLFrameBuffer* target = dynamic_cast<GLFrameBuffer*>(targetIn);
  if (!target) exception("tried to blitTo() non-GL framebuffer");

  // target->bindForRendering();
  bindForRendering();
  glBindFramebuffer(GL_DRAW_FRAMEBUFFER, target->getHandle());

  glBlitFramebuffer(0, 0, getSizeX(), getSizeY(), targetPosX, targetPosY, targetPosX + getSizeX(),
                    targetPosY + getSizeY(), GL_COLOR_BUFFER_BIT, GL_NEAREST);
  checkGLError();

  // restore the draw binding to this framebuffer, which is still the one bound for rendering
  glBindFramebuffer(GL_DRAW_FRAMEBUFFER, handle);
}

uint32_t GLFrameBuffer::getNativeBufferID() { return handle; }

// =============================================================
// ==================  Shader Program  =========================
// =============================================================


void GLShaderAttribute::clear() {
  buff.reset();
  sourceManagedBuffer = nullptr;
}

void GLShaderTexture::clear() {
  isSet = false;
  textureBuffer = nullptr;
  textureBufferOwned.reset();
  sourceManagedBuffer = nullptr;
  attrBuffer.reset();
  bufferTexBoundSize = 0;
}

void GLShaderTransformFeedback::clear() { buff.reset(); }


GLCompiledProgram::GLCompiledProgram(const std::vector<ShaderStageSpecification>& stages, DrawMode dm) : drawMode(dm) {

  // Collect attributes, uniforms, textures, and transform feedback outputs from all of the shaders
  for (const ShaderStageSpecification& s : stages) {
    for (ShaderSpecUniform u : s.uniforms) {
      addUniqueUniform(u);
    }
    for (ShaderSpecAttribute a : s.attributes) {
      addUniqueAttribute(a);
    }
    for (ShaderSpecTexture t : s.textures) {
      addUniqueTexture(t);
    }
    for (ShaderSpecTransformFeedback tf : s.transformFeedbacks) {
      addUniqueTransformFeedback(tf);
    }
  }

  if (attributes.size() == 0 && transformFeedbacks.empty()) {
    throw std::invalid_argument("Uh oh... GLProgram has no attributes");
  }

  // Perform setup tasks
  compileGLProgram(stages);
  checkGLError();

  setDataLocations();
  checkGLError();
}

inline void useGLProgram(ProgramHandle h) { static_cast<GLEngine*>(render::engine)->useProgram(h); }

GLCompiledProgram::~GLCompiledProgram() {
  if (render::engine) {
    static_cast<GLEngine*>(render::engine)->invalidateBoundProgram(programHandle);
  }
  glDeleteProgram(programHandle);
}

void GLCompiledProgram::compileGLProgram(const std::vector<ShaderStageSpecification>& stages) {


  // Compile all of the shaders
  std::vector<ShaderHandle> handles;
  for (const ShaderStageSpecification& s : stages) {
    ShaderHandle h = glCreateShader(native(s.stage));
    std::array<const char*, 2> srcs = {s.src.c_str(), shaderCommonSource};
    glShaderSource(h, 2, &(srcs[0]), nullptr);
    glCompileShader(h);

    // Catch the error here, so we can print shader source before re-throwing
    try {

      GLint status;
      glGetShaderiv(h, GL_COMPILE_STATUS, &status);
      if (!status) {
        printShaderInfoLog(h);
        std::cout << "Program text:" << std::endl;
        std::cout << s.src.c_str() << std::endl;
        exception("[polyscope] GL shader compile failed");
      }

      if (options::verbosity > 2) {
        printShaderInfoLog(h);
      }
      if (options::verbosity > 200) {
        std::cout << "Program text:" << std::endl;
        std::cout << s.src.c_str() << std::endl;
      }

      checkGLError();
    } catch (...) {
      std::cout << "GLError() after shader compilation! Program text:" << std::endl;

      // process shader line-by-line to print line numbers:
      std::stringstream ss(s.src);
      std::string line;
      size_t lineNo = 1;
      while (std::getline(ss, line, '\n')) {
        std::cout << std::setw(4) << lineNo << ": " << line << std::endl;
        lineNo++;
      }
      throw;
    }

    handles.push_back(h);
  }

  // Create the program and attach the shaders
  programHandle = glCreateProgram();
  for (ShaderHandle h : handles) {
    glAttachShader(programHandle, h);
  }

  // Register any transform feedback varyings before linking
  if (!transformFeedbacks.empty()) {
    std::vector<const char*> tfVaryings;
    tfVaryings.reserve(transformFeedbacks.size());
    for (const GLShaderTransformFeedback& tf : transformFeedbacks) {
      tfVaryings.push_back(tf.name.c_str());
    }
    glTransformFeedbackVaryings(programHandle, static_cast<GLsizei>(tfVaryings.size()), tfVaryings.data(),
                                GL_SEPARATE_ATTRIBS);
  }

  // Link the program
  glLinkProgram(programHandle);
  if (options::verbosity > 2) {
    printProgramInfoLog(programHandle);
  }
  GLint status;
  glGetProgramiv(programHandle, GL_LINK_STATUS, &status);
  if (!status) {
    printProgramInfoLog(programHandle);
    exception("[polyscope] GL program compile failed");
  }

  // Delete the shaders we just compiled, they aren't used after link
  for (ShaderHandle h : handles) {
    glDeleteShader(h);
  }

  checkGLError();
}

void GLCompiledProgram::setDataLocations() {
  useGLProgram(programHandle);

  // Uniforms
  for (GLShaderUniform& u : uniforms) {
    u.location = glGetUniformLocation(programHandle, u.name.c_str());
    if (u.location == -1) {
      if (options::verbosity > 3) {
        info("failed to get location for uniform " + u.name);
      }
    }
  }

  // Attributes
  for (GLShaderAttribute& a : attributes) {
    a.location = glGetAttribLocation(programHandle, a.name.c_str());
    if (a.location == -1) {
      if (options::verbosity > 3) {
        info("failed to get location for attribute " + a.name);
      }
    }
  }

  // Textures
  for (GLShaderTexture& t : textures) {
    t.location = glGetUniformLocation(programHandle, t.name.c_str());
    if (t.location == -1) {
      if (options::verbosity > 3) {
        info("failed to get location for texture " + t.name);
      }
    }
  }

  checkGLError();
}

void GLCompiledProgram::addUniqueAttribute(ShaderSpecAttribute newAttribute) {
  for (GLShaderAttribute& a : attributes) {
    if (a.name == newAttribute.name) {

      // if it occurs twice, confirm that the occurences match
      if (a.type != newAttribute.type)
        exception("attribute " + a.name + " appears twice in program with different types");

      return;
    }
  }
  attributes.push_back(
      GLShaderAttribute{newAttribute.name, newAttribute.type, newAttribute.arrayCount, -1, nullptr, nullptr});
}

void GLCompiledProgram::addUniqueUniform(ShaderSpecUniform newUniform) {
  for (GLShaderUniform& u : uniforms) {
    if (u.name == newUniform.name) {

      // if it occurs twice, confirm that the occurences match
      if (u.type != newUniform.type) exception("uniform " + u.name + " appears twice in program with different types");

      return;
    }
  }
  uniforms.push_back(GLShaderUniform{newUniform.name, newUniform.type, false, 777});
}

void GLCompiledProgram::addUniqueTexture(ShaderSpecTexture newTexture) {
  for (GLShaderTexture& t : textures) {
    if (t.name == newTexture.name) {

      // if it occurs twice, confirm that the occurences match
      if (t.type != newTexture.type || t.rawUIntView != newTexture.rawUIntView)
        exception("texture " + t.name + " appears twice in program with different types");

      return;
    }
  }
  textures.push_back(GLShaderTexture{newTexture.name, newTexture.type, newTexture.rawUIntView, 777, false, nullptr,
                                     nullptr, 777, nullptr, nullptr, 0, 0, 0});
}

void GLCompiledProgram::addUniqueTransformFeedback(ShaderSpecTransformFeedback newTF) {
  for (GLShaderTransformFeedback& tf : transformFeedbacks) {
    if (tf.name == newTF.name) {
      if (tf.type != newTF.type || tf.allowRawBitCopy != newTF.allowRawBitCopy) {
        exception("transform feedback " + tf.name + " appears twice in program with different types");
      }
      return;
    }
  }
  transformFeedbacks.push_back(GLShaderTransformFeedback{newTF.name, newTF.type, newTF.allowRawBitCopy, 777, nullptr});
}


GLShaderProgram::GLShaderProgram(const std::shared_ptr<GLCompiledProgram>& compiledProgram_)
    : ShaderProgram(compiledProgram_->getDrawMode()), uniforms(compiledProgram_->getUniforms()),
      attributes(compiledProgram_->getAttributes()), textures(compiledProgram_->getTextures()),
      transformFeedbacks(compiledProgram_->getTransformFeedbacks()), compiledProgram(compiledProgram_) {

  // Create a VAO
  glGenVertexArrays(1, &vaoHandle);
  checkGLError();

  createBuffers(); // only handles texture & index things, attributes are lazily created
  checkGLError();
}

GLShaderProgram::~GLShaderProgram() {
  for (GLShaderTexture& t : textures) {
    if (t.bufferTexHandle != 0) {
      glDeleteTextures(1, &t.bufferTexHandle);
    }
  }
  glDeleteVertexArrays(1, &vaoHandle);
}

void GLShaderProgram::bindVAO() { glBindVertexArray(vaoHandle); }

void GLShaderProgram::createBuffers() {
  bindVAO();

  // === Generate textures

  // Verify we have enough texture units
  GLint nAvailTextureUnits;
  glGetIntegerv(GL_MAX_TEXTURE_IMAGE_UNITS, &nAvailTextureUnits);
  if ((int)textures.size() > nAvailTextureUnits) {
    throw std::invalid_argument("Attempted to load more textures than the number of available texture "
                                "units (" +
                                std::to_string(nAvailTextureUnits) + ").");
  }

  // Set indices sequentially and bind sampler locations once (they never change)
  if (!textures.empty()) {
    useGLProgram(compiledProgram->getHandle());
    uint32_t iTexture = 0;
    for (GLShaderTexture& t : textures) {
      t.index = iTexture++;
      if (t.location != -1) {
        glUniform1i(t.location, t.index);
      }
    }
  }

  // Assign sequential transform feedback binding indices
  if (!transformFeedbacks.empty()) {
    GLint maxTFBuffers = 0;
    glGetIntegerv(GL_MAX_TRANSFORM_FEEDBACK_SEPARATE_ATTRIBS, &maxTFBuffers);
    if (static_cast<int>(transformFeedbacks.size()) > maxTFBuffers) {
      throw std::invalid_argument("Attempted to use more transform feedback outputs than supported (" +
                                  std::to_string(maxTFBuffers) + ").");
    }
    uint32_t iTF = 0;
    for (GLShaderTransformFeedback& tf : transformFeedbacks) {
      tf.index = iTF++;
    }
  }

  checkGLError();
}

void GLShaderProgram::setAttribute(std::string name, std::shared_ptr<AttributeBuffer> externalBuffer,
                                   ManagedBufferBase* source) {
  bindVAO();
  checkGLError();

  for (GLShaderAttribute& a : attributes) {
    if (a.name == name) {

      if (a.location == -1) return; // attributes which were optimized out or something, do nothing

      // check that types match
      int compatCount = renderDataTypeCountCompatbility(a.type, externalBuffer->getType());
      if (compatCount == 0)
        throw std::invalid_argument("Tried to set attribute " + name + " to incompatibile type. Attribute " +
                                    renderDataTypeName(a.type) + " set with buffer of type " +
                                    renderDataTypeName(externalBuffer->getType()));

      // check multiple-set errors (duplicates in externalBuffers list?)
      if (a.buff) throw std::invalid_argument("attribute " + name + " is already set");

      // cast to the engine type (booooooo)
      std::shared_ptr<GLAttributeBuffer> engineExtBuff = std::dynamic_pointer_cast<GLAttributeBuffer>(externalBuffer);
      if (!engineExtBuff) throw std::invalid_argument("attribute " + name + " external buffer engine type cast failed");

      a.buff = engineExtBuff;
      a.sourceManagedBuffer = source;
      checkGLError();

      a.buff->bind();
      checkGLError();

      assignBufferToVAO(a);
      checkGLError();
      return;
    }
  }

  throw std::invalid_argument("Tried to set nonexistent attribute with name " + name);
}

void GLShaderProgram::assignBufferToVAO(GLShaderAttribute& a) {
  bindVAO();
  a.buff->bind();
  checkGLError();

  // Choose the correct type for the buffer
  for (int iArrInd = 0; iArrInd < a.arrayCount; iArrInd++) {

    glEnableVertexAttribArray(a.location + iArrInd);

    // (integer attributes must use the "I" variant of the pointer call, which passes the values to the shader as
    // integers. The ordinary variant converts them to floats, which an integer shader input cannot read.)
    switch (a.type) {
    case RenderDataType::Float:
      glVertexAttribPointer(a.location + iArrInd, 1, GL_FLOAT, GL_FALSE, sizeof(float) * 1 * a.arrayCount,
                            reinterpret_cast<void*>(sizeof(float) * 1 * iArrInd));
      break;
    case RenderDataType::Int:
      glVertexAttribIPointer(a.location + iArrInd, 1, GL_INT, sizeof(int) * 1 * a.arrayCount,
                             reinterpret_cast<void*>(sizeof(int) * 1 * iArrInd));
      break;
    case RenderDataType::UInt:
      glVertexAttribIPointer(a.location + iArrInd, 1, GL_UNSIGNED_INT, sizeof(uint32_t) * 1 * a.arrayCount,
                             reinterpret_cast<void*>(sizeof(uint32_t) * 1 * iArrInd));
      break;
    case RenderDataType::Vector2Float:
      glVertexAttribPointer(a.location + iArrInd, 2, GL_FLOAT, GL_FALSE, sizeof(float) * 2 * a.arrayCount,
                            reinterpret_cast<void*>(sizeof(float) * 2 * iArrInd));
      break;
    case RenderDataType::Vector3Float:
      glVertexAttribPointer(a.location + iArrInd, 3, GL_FLOAT, GL_FALSE, sizeof(float) * 3 * a.arrayCount,
                            reinterpret_cast<void*>(sizeof(float) * 3 * iArrInd));
      break;
    case RenderDataType::Vector4Float:
      glVertexAttribPointer(a.location + iArrInd, 4, GL_FLOAT, GL_FALSE, sizeof(float) * 4 * a.arrayCount,
                            reinterpret_cast<void*>(sizeof(float) * 4 * iArrInd));
      break;
    case RenderDataType::Vector2Int:
      glVertexAttribIPointer(a.location + iArrInd, 2, GL_INT, sizeof(int32_t) * 2 * a.arrayCount,
                             reinterpret_cast<void*>(sizeof(int32_t) * 2 * iArrInd));
      break;
    case RenderDataType::Vector3Int:
      glVertexAttribIPointer(a.location + iArrInd, 3, GL_INT, sizeof(int32_t) * 3 * a.arrayCount,
                             reinterpret_cast<void*>(sizeof(int32_t) * 3 * iArrInd));
      break;
    case RenderDataType::Vector4Int:
      glVertexAttribIPointer(a.location + iArrInd, 4, GL_INT, sizeof(int32_t) * 4 * a.arrayCount,
                             reinterpret_cast<void*>(sizeof(int32_t) * 4 * iArrInd));
      break;
    case RenderDataType::Vector2UInt:
      glVertexAttribIPointer(a.location + iArrInd, 2, GL_UNSIGNED_INT, sizeof(uint32_t) * 2 * a.arrayCount,
                             reinterpret_cast<void*>(sizeof(uint32_t) * 2 * iArrInd));
      break;
    case RenderDataType::Vector3UInt:
      glVertexAttribIPointer(a.location + iArrInd, 3, GL_UNSIGNED_INT, sizeof(uint32_t) * 3 * a.arrayCount,
                             reinterpret_cast<void*>(sizeof(uint32_t) * 3 * iArrInd));
      break;
    case RenderDataType::Vector4UInt:
      glVertexAttribIPointer(a.location + iArrInd, 4, GL_UNSIGNED_INT, sizeof(uint32_t) * 4 * a.arrayCount,
                             reinterpret_cast<void*>(sizeof(uint32_t) * 4 * iArrInd));
      break;
    default:
      throw std::invalid_argument("Unrecognized GLShaderAttribute type");
      break;
    }
  }

  checkGLError();
}

void GLShaderProgram::createBuffer(GLShaderAttribute& a) {
  if (a.location == -1) return;

  // generate the buffer if needed
  std::shared_ptr<AttributeBuffer> newBuff = engine->generateAttributeBuffer(a.type, a.arrayCount);
  std::shared_ptr<GLAttributeBuffer> engineNewBuff = std::dynamic_pointer_cast<GLAttributeBuffer>(newBuff);
  if (!engineNewBuff) throw std::invalid_argument("buffer type cast failed");
  a.buff = engineNewBuff;

  assignBufferToVAO(a);

  checkGLError();
}

void GLShaderProgram::ensureBufferExists(GLShaderAttribute& a) {
  if (a.location != -1 && !a.buff) {
    createBuffer(a);
  }
}

bool GLShaderProgram::hasUniform(std::string name) {
  for (GLShaderUniform& u : uniforms) {
    if (u.name == name && u.location != -1) {
      return true;
    }
  }
  return false;
}

// Set an integer
void GLShaderProgram::setUniform(std::string name, int val) {
  useGLProgram(compiledProgram->getHandle());

  for (GLShaderUniform& u : uniforms) {
    if (u.name == name) {
      if (u.location == -1) return;
      if (u.type == RenderDataType::Int) {
        glUniform1i(u.location, val);
        u.isSet = true;
      } else {
        throw std::invalid_argument("Tried to set GLShaderUniform with wrong type");
      }
      return;
    }
  }
  throw std::invalid_argument("Tried to set nonexistent uniform with name " + name);
}

// Set an unsigned integer
void GLShaderProgram::setUniform(std::string name, unsigned int val) {
  useGLProgram(compiledProgram->getHandle());

  for (GLShaderUniform& u : uniforms) {
    if (u.name == name) {
      if (u.location == -1) return;
      if (u.type == RenderDataType::UInt) {
        glUniform1ui(u.location, val);
        u.isSet = true;
      } else {
        throw std::invalid_argument("Tried to set GLShaderUniform with wrong type");
      }
      return;
    }
  }
  throw std::invalid_argument("Tried to set nonexistent uniform with name " + name);
}

// Set a float
void GLShaderProgram::setUniform(std::string name, float val) {
  useGLProgram(compiledProgram->getHandle());

  for (GLShaderUniform& u : uniforms) {
    if (u.name == name) {
      if (u.location == -1) return;
      if (u.type == RenderDataType::Float) {
        glUniform1f(u.location, val);
        u.isSet = true;
      } else {
        throw std::invalid_argument("Tried to set GLShaderUniform with wrong type");
      }
      return;
    }
  }
  throw std::invalid_argument("Tried to set nonexistent uniform with name " + name);
}

// Set a double --- WARNING casts down to float
void GLShaderProgram::setUniform(std::string name, double val) {
  useGLProgram(compiledProgram->getHandle());

  for (GLShaderUniform& u : uniforms) {
    if (u.name == name) {
      if (u.location == -1) return;
      if (u.type == RenderDataType::Float) {
        glUniform1f(u.location, static_cast<float>(val));
        u.isSet = true;
      } else {
        throw std::invalid_argument("Tried to set GLShaderUniform with wrong type");
      }
      return;
    }
  }
  throw std::invalid_argument("Tried to set nonexistent uniform with name " + name);
}

// Set a 4x4 uniform matrix
// TODO why do we use a pointer here... makes no sense
void GLShaderProgram::setUniform(std::string name, float* val) {
  useGLProgram(compiledProgram->getHandle());

  for (GLShaderUniform& u : uniforms) {
    if (u.name == name) {
      if (u.location == -1) return;
      if (u.type == RenderDataType::Matrix44Float) {
        glUniformMatrix4fv(u.location, 1, false, val);
        u.isSet = true;
      } else {
        throw std::invalid_argument("Tried to set GLShaderUniform with wrong type");
      }
      return;
    }
  }
  throw std::invalid_argument("Tried to set nonexistent uniform with name " + name);
}

// Set a vector2 uniform
void GLShaderProgram::setUniform(std::string name, glm::vec2 val) {
  useGLProgram(compiledProgram->getHandle());

  for (GLShaderUniform& u : uniforms) {
    if (u.name == name) {
      if (u.location == -1) return;
      if (u.type == RenderDataType::Vector2Float) {
        glUniform2f(u.location, val.x, val.y);
        u.isSet = true;
      } else {
        throw std::invalid_argument("Tried to set GLShaderUniform with wrong type");
      }
      return;
    }
  }
  throw std::invalid_argument("Tried to set nonexistent uniform with name " + name);
}

// Set a vector3 uniform
void GLShaderProgram::setUniform(std::string name, glm::vec3 val) {
  useGLProgram(compiledProgram->getHandle());

  for (GLShaderUniform& u : uniforms) {
    if (u.name == name) {
      if (u.location == -1) return;
      if (u.type == RenderDataType::Vector3Float) {
        glUniform3f(u.location, val.x, val.y, val.z);
        u.isSet = true;
      } else {
        throw std::invalid_argument("Tried to set GLShaderUniform with wrong type");
      }
      return;
    }
  }
  throw std::invalid_argument("Tried to set nonexistent uniform with name " + name);
}

// Set a vector4 uniform
void GLShaderProgram::setUniform(std::string name, glm::vec4 val) {
  useGLProgram(compiledProgram->getHandle());

  for (GLShaderUniform& u : uniforms) {
    if (u.name == name) {
      if (u.location == -1) return;
      if (u.type == RenderDataType::Vector4Float) {
        glUniform4f(u.location, val.x, val.y, val.z, val.w);
        u.isSet = true;
      } else {
        throw std::invalid_argument("Tried to set GLShaderUniform with wrong type");
      }
      return;
    }
  }
  throw std::invalid_argument("Tried to set nonexistent uniform with name " + name);
}

// Set a vector3 uniform from a float array
void GLShaderProgram::setUniform(std::string name, std::array<float, 3> val) {
  useGLProgram(compiledProgram->getHandle());

  for (GLShaderUniform& u : uniforms) {
    if (u.name == name) {
      if (u.location == -1) return;
      if (u.type == RenderDataType::Vector3Float) {
        glUniform3f(u.location, val[0], val[1], val[2]);
        u.isSet = true;
      } else {
        throw std::invalid_argument("Tried to set GLShaderUniform with wrong type");
      }
      return;
    }
  }
  throw std::invalid_argument("Tried to set nonexistent uniform with name " + name);
}

// Set a vec4 uniform
void GLShaderProgram::setUniform(std::string name, float x, float y, float z, float w) {
  useGLProgram(compiledProgram->getHandle());

  for (GLShaderUniform& u : uniforms) {
    if (u.name == name) {
      if (u.location == -1) return;
      if (u.type == RenderDataType::Vector4Float) {
        glUniform4f(u.location, x, y, z, w);
        u.isSet = true;
      } else {
        throw std::invalid_argument("Tried to set GLShaderUniform with wrong type");
      }
      return;
    }
  }
  throw std::invalid_argument("Tried to set nonexistent uniform with name " + name);
}

// Set a int vector2 uniform
void GLShaderProgram::setUniform(std::string name, glm::ivec2 val) {
  useGLProgram(compiledProgram->getHandle());

  for (GLShaderUniform& u : uniforms) {
    if (u.name == name) {
      if (u.location == -1) return;
      if (u.type == RenderDataType::Vector2Int) {
        glUniform2i(u.location, val.x, val.y);
        u.isSet = true;
      } else {
        throw std::invalid_argument("Tried to set GLShaderUniform with wrong type");
      }
      return;
    }
  }
  throw std::invalid_argument("Tried to set nonexistent uniform with name " + name);
}

// Set a int vector3 uniform
void GLShaderProgram::setUniform(std::string name, glm::ivec3 val) {
  useGLProgram(compiledProgram->getHandle());

  for (GLShaderUniform& u : uniforms) {
    if (u.name == name) {
      if (u.location == -1) return;
      if (u.type == RenderDataType::Vector3Int) {
        glUniform3i(u.location, val.x, val.y, val.z);
        u.isSet = true;
      } else {
        throw std::invalid_argument("Tried to set GLShaderUniform with wrong type");
      }
      return;
    }
  }
  throw std::invalid_argument("Tried to set nonexistent uniform with name " + name);
}

// Set a int vector4 uniform
void GLShaderProgram::setUniform(std::string name, glm::ivec4 val) {
  useGLProgram(compiledProgram->getHandle());

  for (GLShaderUniform& u : uniforms) {
    if (u.name == name) {
      if (u.location == -1) return;
      if (u.type == RenderDataType::Vector4Int) {
        glUniform4i(u.location, val.x, val.y, val.z, val.w);
        u.isSet = true;
      } else {
        throw std::invalid_argument("Tried to set GLShaderUniform with wrong type");
      }
      return;
    }
  }
  throw std::invalid_argument("Tried to set nonexistent uniform with name " + name);
}

// Set a uint vector2 uniform
void GLShaderProgram::setUniform(std::string name, glm::uvec2 val) {
  useGLProgram(compiledProgram->getHandle());

  for (GLShaderUniform& u : uniforms) {
    if (u.name == name) {
      if (u.location == -1) return;
      if (u.type == RenderDataType::Vector2UInt) {
        glUniform2ui(u.location, val.x, val.y);
        u.isSet = true;
      } else {
        throw std::invalid_argument("Tried to set GLShaderUniform with wrong type");
      }
      return;
    }
  }
  throw std::invalid_argument("Tried to set nonexistent uniform with name " + name);
}

// Set a uint vector3 uniform
void GLShaderProgram::setUniform(std::string name, glm::uvec3 val) {
  useGLProgram(compiledProgram->getHandle());

  for (GLShaderUniform& u : uniforms) {
    if (u.name == name) {
      if (u.location == -1) return;
      if (u.type == RenderDataType::Vector3UInt) {
        glUniform3ui(u.location, val.x, val.y, val.z);
        u.isSet = true;
      } else {
        throw std::invalid_argument("Tried to set GLShaderUniform with wrong type");
      }
      return;
    }
  }
  throw std::invalid_argument("Tried to set nonexistent uniform with name " + name);
}

// Set a uint vector4 uniform
void GLShaderProgram::setUniform(std::string name, glm::uvec4 val) {
  useGLProgram(compiledProgram->getHandle());

  for (GLShaderUniform& u : uniforms) {
    if (u.name == name) {
      if (u.location == -1) return;
      if (u.type == RenderDataType::Vector4UInt) {
        glUniform4ui(u.location, val.x, val.y, val.z, val.w);
        u.isSet = true;
      } else {
        throw std::invalid_argument("Tried to set GLShaderUniform with wrong type");
      }
      return;
    }
  }
  throw std::invalid_argument("Tried to set nonexistent uniform with name " + name);
}

bool GLShaderProgram::hasAttribute(std::string name) {
  for (GLShaderAttribute& a : attributes) {
    if (a.name == name && a.location != -1) {
      return true;
    }
  }
  return false;
}

bool GLShaderProgram::attributeIsSet(std::string name) {
  for (GLShaderAttribute& a : attributes) {
    if (a.name == name && a.location != -1) {
      return a.buff->isSet();
    }
  }
  return false;
}

std::shared_ptr<AttributeBuffer> GLShaderProgram::getAttributeBuffer(std::string name) {
  // WARNING: may be null if the attribute was optimized out
  for (GLShaderAttribute& a : attributes) {
    if (a.name == name) {
      return a.buff;
    }
  }
  throw std::invalid_argument("No attribute with name " + name);
  return nullptr;
};


void GLShaderProgram::setAttribute(std::string name, const std::vector<glm::vec2>& data) {
  glBindVertexArray(vaoHandle);

  // pass-through to the buffer
  for (GLShaderAttribute& a : attributes) {
    if (a.name == name && a.location != -1) {
      ensureBufferExists(a);
      a.buff->setData(data);
      return;
    }
  }

  throw std::invalid_argument("Tried to set nonexistent attribute with name " + name);
}

void GLShaderProgram::setAttribute(std::string name, const std::vector<glm::vec3>& data) {
  glBindVertexArray(vaoHandle); // TODO remove these?

  // pass-through to the buffer
  for (GLShaderAttribute& a : attributes) {
    if (a.name == name && a.location != -1) {
      ensureBufferExists(a);
      a.buff->setData(data);
      return;
    }
  }

  throw std::invalid_argument("Tried to set nonexistent attribute with name " + name);
}

void GLShaderProgram::setAttribute(std::string name, const std::vector<glm::vec4>& data) {
  glBindVertexArray(vaoHandle);

  // pass-through to the buffer
  for (GLShaderAttribute& a : attributes) {
    if (a.name == name && a.location != -1) {
      ensureBufferExists(a);
      a.buff->setData(data);
      return;
    }
  }

  throw std::invalid_argument("Tried to set nonexistent attribute with name " + name);
}

void GLShaderProgram::setAttribute(std::string name, const std::vector<float>& data) {
  glBindVertexArray(vaoHandle);

  // pass-through to the buffer
  for (GLShaderAttribute& a : attributes) {
    if (a.name == name && a.location != -1) {
      ensureBufferExists(a);
      a.buff->setData(data);
      return;
    }
  }

  throw std::invalid_argument("Tried to set nonexistent attribute with name " + name);
}

void GLShaderProgram::setAttribute(std::string name, const std::vector<double>& data) {
  glBindVertexArray(vaoHandle);

  // pass-through to the buffer
  for (GLShaderAttribute& a : attributes) {
    if (a.name == name && a.location != -1) {
      ensureBufferExists(a);
      a.buff->setData(data);
      return;
    }
  }

  throw std::invalid_argument("Tried to set nonexistent attribute with name " + name);
}

void GLShaderProgram::setAttribute(std::string name, const std::vector<int32_t>& data) {
  glBindVertexArray(vaoHandle);

  // pass-through to the buffer
  for (GLShaderAttribute& a : attributes) {
    if (a.name == name && a.location != -1) {
      ensureBufferExists(a);
      a.buff->setData(data);
      return;
    }
  }

  throw std::invalid_argument("Tried to set nonexistent attribute with name " + name);
}

void GLShaderProgram::setAttribute(std::string name, const std::vector<uint32_t>& data) {
  glBindVertexArray(vaoHandle);

  // pass-through to the buffer
  for (GLShaderAttribute& a : attributes) {
    if (a.name == name && a.location != -1) {
      ensureBufferExists(a);
      a.buff->setData(data);
      return;
    }
  }

  throw std::invalid_argument("Tried to set nonexistent attribute with name " + name);
}

void GLShaderProgram::setAttribute(std::string name, const std::vector<std::array<glm::vec3, 2>>& data) {
  glBindVertexArray(vaoHandle);

  // pass-through to the buffer
  for (GLShaderAttribute& a : attributes) {
    if (a.name == name && a.location != -1) {
      if (a.arrayCount != 2) throw std::invalid_argument("Tried to set attribute " + name + " with wrong array count");
      ensureBufferExists(a);
      a.buff->setData(data);
      return;
    }
  }

  throw std::invalid_argument("Tried to set nonexistent attribute with name " + name);
}

void GLShaderProgram::setAttribute(std::string name, const std::vector<std::array<glm::vec3, 3>>& data) {
  glBindVertexArray(vaoHandle);

  // pass-through to the buffer
  for (GLShaderAttribute& a : attributes) {
    if (a.name == name && a.location != -1) {
      if (a.arrayCount != 3) throw std::invalid_argument("Tried to set attribute " + name + " with wrong array count");
      ensureBufferExists(a);
      a.buff->setData(data);
      return;
    }
  }

  throw std::invalid_argument("Tried to set nonexistent attribute with name " + name);
}

void GLShaderProgram::setAttribute(std::string name, const std::vector<std::array<glm::vec3, 4>>& data) {
  glBindVertexArray(vaoHandle);

  // pass-through to the buffer
  for (GLShaderAttribute& a : attributes) {
    if (a.name == name && a.location != -1) {
      if (a.arrayCount != 4) throw std::invalid_argument("Tried to set attribute " + name + " with wrong array count");
      ensureBufferExists(a);
      a.buff->setData(data);
      return;
    }
  }

  throw std::invalid_argument("Tried to set nonexistent attribute with name " + name);
}

bool GLShaderProgram::hasTexture(std::string name) {
  for (GLShaderTexture& t : textures) {
    if (t.name == name && t.location != -1) {
      return true;
    }
  }
  return false;
}

bool GLShaderProgram::textureIsSet(std::string name) {
  for (GLShaderTexture& t : textures) {
    if (t.name == name && t.location != -1) {
      return t.isSet;
    }
  }
  return false;
}

void GLShaderProgram::setTexture1D(std::string name, unsigned char* texData, unsigned int length) {
  throw std::invalid_argument("This code hasn't been testded yet.");

  // Find the right texture
  for (GLShaderTexture& t : textures) {
    if (t.name != name || t.location == -1) continue;

    if (t.isSet) {
      throw std::invalid_argument("Attempted to set texture twice");
    }

    if (t.type != ShaderTextureType::Texture1D) {
      throw std::invalid_argument("Tried to use texture " + name + " with mismatched type " +
                                  shaderTextureTypeName(t.type) + " (expected Texture1D)");
    }

    // Create a new texture object
    t.textureBufferOwned.reset(new GLTextureBuffer(TextureFormat::RGB8, length, texData));
    t.textureBuffer = t.textureBufferOwned.get();


    // Set policies
    // glTexParameteri(GL_TEXTURE_1D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    // glTexParameteri(GL_TEXTURE_1D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    // glTexParameteri(GL_TEXTURE_1D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);

    t.isSet = true;
    return;
  }

  throw std::invalid_argument("No texture with name " + name);
}

void GLShaderProgram::setTexture2D(std::string name, unsigned char* texData, unsigned int width, unsigned int height,
                                   bool withAlpha, bool useMipMap, bool repeat) {
  // Find the right texture
  for (GLShaderTexture& t : textures) {
    if (t.name != name || t.location == -1) continue;

    if (t.isSet) {
      throw std::invalid_argument("Attempted to set texture twice");
    }

    if (t.type != ShaderTextureType::Texture2D) {
      throw std::invalid_argument("Tried to use texture " + name + " with mismatched type " +
                                  shaderTextureTypeName(t.type) + " (expected Texture2D)");
    }

    if (withAlpha) {
      t.textureBufferOwned.reset(new GLTextureBuffer(TextureFormat::RGBA8, width, height, texData));
    } else {
      t.textureBufferOwned.reset(new GLTextureBuffer(TextureFormat::RGB8, width, height, texData));
    }
    t.textureBuffer = t.textureBufferOwned.get();


    // Set policies
    if (repeat) {
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    } else {
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

    // Use mip maps
    if (useMipMap) {
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
      glGenerateMipmap(GL_TEXTURE_2D);
    } else {
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    }

    t.isSet = true;
    return;
  }

  throw std::invalid_argument("No texture with name " + name);
}

void GLShaderProgram::setTextureFromBuffer(std::string name, TextureBuffer* textureBuffer, ManagedBufferBase* source) {

  // Find the right texture
  for (GLShaderTexture& t : textures) {
    if (t.name != name || t.location == -1) continue;

    unsigned int bufDim = textureBuffer->getDimension();
    bool typeMatches = (bufDim == 1 && t.type == ShaderTextureType::Texture1D) ||
                       (bufDim == 2 && t.type == ShaderTextureType::Texture2D) ||
                       (bufDim == 3 && t.type == ShaderTextureType::Texture3D);
    if (!typeMatches) {
      throw std::invalid_argument("Tried to use texture " + name + " with mismatched type " +
                                  shaderTextureTypeName(t.type) + " for " + std::to_string(bufDim) +
                                  "D texture buffer");
    }

    t.textureBuffer = dynamic_cast<GLTextureBuffer*>(textureBuffer);
    if (!t.textureBuffer) {
      throw std::invalid_argument("Bad texture in setTextureFromBuffer()");
    }

    t.sourceManagedBuffer = source;
    t.isSet = true;
    return;
  }

  throw std::invalid_argument("No texture with name " + name);
}

void GLShaderProgram::setTextureFromAttributeBuffer(std::string name, std::shared_ptr<AttributeBuffer> externalBuffer,
                                                    ManagedBufferBase* source) {
  useGLProgram(compiledProgram->getHandle());

  std::shared_ptr<GLAttributeBuffer> engineExtBuff = std::dynamic_pointer_cast<GLAttributeBuffer>(externalBuffer);
  if (!engineExtBuff) {
    throw std::invalid_argument("Bad attribute buffer in setTextureFromAttributeBuffer()");
  }

  for (GLShaderTexture& t : textures) {
    if (t.name != name || t.location == -1) continue;

    if (t.type != ShaderTextureType::TextureBuffer) {
      throw std::invalid_argument("Tried to bind attribute buffer to texture " + name + " of type " +
                                  shaderTextureTypeName(t.type) + " (expected TextureBuffer)");
    }

    // Use 1-component 32-bit formats (strictly OpenGL 3.3 core everywhere, GL_RGB32F TBOs require GL 4.0).
    GLenum texFormat = 0;
    if (t.rawUIntView) {
      // Raw 32-bit word view (usamplerBuffer): always bind as GL_R32UI regardless of the buffer's element type.
      texFormat = GL_R32UI;
    } else {
      switch (engineExtBuff->getType()) {
      case RenderDataType::Float:
      case RenderDataType::Vector2Float:
      case RenderDataType::Vector3Float:
      case RenderDataType::Vector4Float:
      case RenderDataType::Matrix44Float:
        texFormat = GL_R32F;
        break;
      case RenderDataType::Int:
      case RenderDataType::Vector2Int:
      case RenderDataType::Vector3Int:
      case RenderDataType::Vector4Int:
        texFormat = GL_R32I;
        break;
      case RenderDataType::UInt:
      case RenderDataType::Vector2UInt:
      case RenderDataType::Vector3UInt:
      case RenderDataType::Vector4UInt:
        texFormat = GL_R32UI;
        break;
      }
    }

    if (t.bufferTexHandle == 0) {
      glGenTextures(1, &t.bufferTexHandle);
    }
    glBindTexture(GL_TEXTURE_BUFFER, t.bufferTexHandle);
    glTexBuffer(GL_TEXTURE_BUFFER, texFormat, engineExtBuff->getHandle());
    glBindTexture(GL_TEXTURE_BUFFER, 0);
    checkGLError();

    t.attrBuffer = engineExtBuff;
    t.bufferTexFormat = texFormat;
    t.bufferTexBoundSize = engineExtBuff->getBufferSize();
    t.sourceManagedBuffer = source;
    t.isSet = true;
    return;
  }

  throw std::invalid_argument("No texture with name " + name);
}

void GLShaderProgram::setTextureFromColormap(std::string name, const std::string& colormapName, bool allowUpdate) {
  const ValueColorMap& colormap = render::engine->getColorMap(colormapName);

  // TODO switch to global shared buffers from colormap

  // Find the right texture
  for (GLShaderTexture& t : textures) {
    if (t.name != name || t.location == -1) continue;

    if (t.isSet && !allowUpdate) {
      throw std::invalid_argument("Attempted to set texture twice");
    }

    if (t.type != ShaderTextureType::Texture1D) {
      throw std::invalid_argument("Tried to use texture " + name + " with mismatched type " +
                                  shaderTextureTypeName(t.type) + " (expected Texture1D)");
    }

    // Fill a buffer with the data
    unsigned int dataLength = colormap.values.size() * 3;
    std::vector<float> colorBuffer(dataLength);
    for (unsigned int i = 0; i < colormap.values.size(); i++) {
      colorBuffer[3 * i + 0] = static_cast<float>(colormap.values[i][0]);
      colorBuffer[3 * i + 1] = static_cast<float>(colormap.values[i][1]);
      colorBuffer[3 * i + 2] = static_cast<float>(colormap.values[i][2]);
    }

    // glTexImage1D(GL_TEXTURE_1D, 0, GL_RGB, colormap.values.size(), 0, GL_RGB, GL_FLOAT, &(colorBuffer[0]));
    t.textureBufferOwned = std::dynamic_pointer_cast<GLTextureBuffer>(
        engine->generateTextureBuffer(TextureFormat::RGB32F, colormap.values.size(), &(colorBuffer[0])));
    t.textureBufferOwned->setFilterMode(FilterMode::Linear);
    t.textureBuffer = t.textureBufferOwned.get();


    t.isSet = true;
    return;
  }

  throw std::invalid_argument("No texture with name " + name);
}

bool GLShaderProgram::hasTransformFeedback(std::string name) {
  for (const GLShaderTransformFeedback& tf : transformFeedbacks) {
    if (tf.name == name) return true;
  }
  return false;
}

void GLShaderProgram::setTransformFeedbackBuffer(std::string name, std::shared_ptr<AttributeBuffer> externalBuffer) {
  std::shared_ptr<GLAttributeBuffer> engineExtBuff = std::dynamic_pointer_cast<GLAttributeBuffer>(externalBuffer);
  if (!engineExtBuff) {
    throw std::invalid_argument("Bad attribute buffer in setTransformFeedbackBuffer()");
  }

  for (GLShaderTransformFeedback& tf : transformFeedbacks) {
    if (tf.name != name) continue;

    if (!tf.allowRawBitCopy && (engineExtBuff->getType() != tf.type || engineExtBuff->getArrayCount() != 1)) {
      throw std::invalid_argument("Tried to bind attribute buffer of type " +
                                  renderDataTypeName(engineExtBuff->getType()) + " to transform feedback output " +
                                  name + " (expected " + renderDataTypeName(tf.type) + ")");
    }

    tf.buff = engineExtBuff;
    return;
  }

  throw std::invalid_argument("No transform feedback output with name " + name);
}

void GLShaderProgram::clearBindings() {
  for (GLShaderAttribute& a : attributes) {
    a.clear();
  }
  for (GLShaderTexture& t : textures) {
    t.clear();
  }
  for (GLShaderTransformFeedback& tf : transformFeedbacks) {
    tf.clear();
  }
  indexBuffer.reset();
  indexSourceManagedBuffer = nullptr;
}

void GLShaderProgram::setIndex(std::shared_ptr<AttributeBuffer> externalBuffer) {
  if (!useIndex) {
    throw std::invalid_argument("Tried to setIndex() when program drawMode does not use indexed "
                                "drawing");
  }

  // cast to the engine type (booooooo)
  std::shared_ptr<GLAttributeBuffer> engineExtBuff = std::dynamic_pointer_cast<GLAttributeBuffer>(externalBuffer);
  if (!engineExtBuff) throw std::invalid_argument("index attribute external buffer engine type cast failed");

  switch (engineExtBuff->getType()) {
  case RenderDataType::Int:
    // NOTE: the render pass expects these to be unsigned.... but negative
    // values don't make sense anyway, so I think it's okay to just let it slide
    indexSizeMult = 1;
    break;
  case RenderDataType::Vector2Int:
    indexSizeMult = 2;
    break;
  case RenderDataType::Vector3Int:
    indexSizeMult = 3;
    break;
  case RenderDataType::Vector4Int:
    indexSizeMult = 4;
    break;
  case RenderDataType::UInt:
    indexSizeMult = 1;
    break;
  case RenderDataType::Vector2UInt:
    indexSizeMult = 2;
    break;
  case RenderDataType::Vector3UInt:
    indexSizeMult = 3;
    break;
  case RenderDataType::Vector4UInt:
    indexSizeMult = 4;
    break;
  case RenderDataType::Float:
  case RenderDataType::Vector2Float:
  case RenderDataType::Vector3Float:
  case RenderDataType::Vector4Float:
  case RenderDataType::Matrix44Float:
    throw std::invalid_argument("index buffer should be integer type");
    break;
  }

  indexBuffer = engineExtBuff;

  // bind it as the VAOs index buffer
  bindVAO();
  glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, engineExtBuff->getHandle());

  checkGLError();
}

// Check that uniforms and attributes are all set and of consistent size
void GLShaderProgram::validateData() {

  // WARNING: this function is poorly named, it doesn't just do sanity checks, it also sets important values

  // Check uniforms
  for (GLShaderUniform& u : uniforms) {
    if (u.location == -1) continue;
    if (!u.isSet) {
      throw std::invalid_argument("Uniform " + u.name + " has not been set");
    }
  }

  // Check attributes
  for (const GLShaderAttribute& a : attributes) {
    if (a.location == -1) continue;
    if (!a.buff) {
      throw std::invalid_argument("Attribute " + a.name + " has no buffer attached");
    }
    if (!a.buff->isSet()) {
      throw std::invalid_argument("Attribute " + a.name + " has not been set");
    }
  }

  // Check textures
  for (const GLShaderTexture& t : textures) {
    if (t.location == -1) continue;
    if (!t.isSet) {
      throw std::invalid_argument("Texture " + t.name + " has not been set");
    }
    if (t.type == ShaderTextureType::TextureBuffer && (!t.attrBuffer || !t.attrBuffer->isSet())) {
      throw std::invalid_argument("Buffer texture " + t.name + " has no data set");
    }
  }

  // Check transform feedback outputs
  for (const GLShaderTransformFeedback& tf : transformFeedbacks) {
    if (!tf.buff) {
      throw std::invalid_argument("Transform feedback output " + tf.name + " has no buffer attached");
    }
    if (!tf.buff->isSet()) {
      throw std::invalid_argument("Transform feedback output " + tf.name + " buffer has not been allocated");
    }
    size_t requiredBytes = static_cast<size_t>(drawCount) * static_cast<size_t>(sizeInBytes(tf.type));
    size_t availableBytes = static_cast<size_t>(tf.buff->getBufferSize()) *
                            static_cast<size_t>(sizeInBytes(tf.buff->getType())) *
                            static_cast<size_t>(tf.buff->getArrayCount());
    if (drawCount != INVALID_IND_32 && availableBytes < requiredBytes) {
      throw std::invalid_argument("Transform feedback output " + tf.name + " buffer is too small (" +
                                  std::to_string(availableBytes) + " bytes < " + std::to_string(requiredBytes) +
                                  " required bytes)");
    }
  }

  // Check index (if applicable)
  if (useIndex && !indexBuffer) {
    throw std::invalid_argument("Index buffer has not been filled");
  }

  // Validate drawCount.
  if (drawCount == INVALID_IND_32) {
    throw std::invalid_argument("drawCount has not been set; call setDrawCount() before drawing");
  }
  if (useIndex) {
    if (indexBuffer->getBufferSize() < static_cast<uint64_t>(drawCount))
      throw std::invalid_argument("Index buffer has fewer entries (" + std::to_string(indexBuffer->getBufferSize()) +
                                  ") than drawCount (" + std::to_string(drawCount) + ")");
  } else {
    for (const GLShaderAttribute& a : attributes) {
      if (a.location == -1) continue;
      int compatCount = renderDataTypeCountCompatbility(a.type, a.buff->getType());
      if (a.buff->getBufferSize() / static_cast<uint64_t>(compatCount) < static_cast<uint64_t>(drawCount))
        throw std::invalid_argument(
            "Attribute " + a.name + " buffer has fewer entries (" + std::to_string(a.buff->getBufferSize()) +
            ") than drawCount (" + std::to_string(drawCount) + ") [size ratio is " + std::to_string(compatCount) + "]");
    }
  }

  // Check instanced (if applicable)
  if (drawMode == DrawMode::TrianglesInstanced || drawMode == DrawMode::TriangleStripInstanced) {
    if (instanceCount == INVALID_IND_32) {
      throw std::invalid_argument("Must set instance count to use instanced drawing");
    }
  }
}

void GLShaderProgram::setPrimitiveRestartIndex(unsigned int restartIndex_) {
  if (!usePrimitiveRestart) {
    exception("setPrimitiveRestartIndex() called, but draw mode does not support restart indices.");
  }
  restartIndex = restartIndex_;
  primitiveRestartIndexSet = true;
}

void GLShaderProgram::setInstanceCount(uint32_t instanceCount_) { instanceCount = instanceCount_; }

void GLShaderProgram::activateTextures() {
  for (GLShaderTexture& t : textures) {
    if (t.location == -1) continue;

    glActiveTexture(GL_TEXTURE0 + t.index);
    if (t.type == ShaderTextureType::TextureBuffer) {
      glBindTexture(GL_TEXTURE_BUFFER, t.bufferTexHandle);
      // Re-attach if the underlying VBO was reallocated (guards against driver quirks where
      // glTexBuffer caches the old backing storage across glBufferData).
      if (t.attrBuffer->getBufferSize() != t.bufferTexBoundSize) {
        glTexBuffer(GL_TEXTURE_BUFFER, t.bufferTexFormat, t.attrBuffer->getHandle());
        t.bufferTexBoundSize = t.attrBuffer->getBufferSize();
      }
    } else {
      t.textureBuffer->bind();
    }
  }
}

void GLShaderProgram::ensureDeviceBuffersPopulated() {
  for (auto& attr : attributes) {
    if (attr.sourceManagedBuffer) attr.sourceManagedBuffer->ensureDeviceBufferPopulated();
  }
  for (auto& tex : textures) {
    if (tex.sourceManagedBuffer) tex.sourceManagedBuffer->ensureDeviceBufferPopulated();
  }
  if (indexSourceManagedBuffer) indexSourceManagedBuffer->ensureDeviceBufferPopulated();
}

void GLShaderProgram::draw() {
  ensureDeviceBuffersPopulated();
  validateData();

  useGLProgram(compiledProgram->getHandle());
  glBindVertexArray(vaoHandle);

  if (usePrimitiveRestart) {
    glEnable(GL_PRIMITIVE_RESTART);
    glPrimitiveRestartIndex(restartIndex);
  }

  activateTextures();

  bool useTF = !transformFeedbacks.empty();
  if (useTF) {
    if (drawCount == 0) {
      return;
    }
    GLenum tfPrimMode = GL_POINTS;
    switch (drawMode) {
    case DrawMode::Points:
      tfPrimMode = GL_POINTS;
      break;
    case DrawMode::Lines:
      tfPrimMode = GL_LINES;
      break;
    case DrawMode::Triangles:
      tfPrimMode = GL_TRIANGLES;
      break;
    default:
      exception("Transform feedback is only supported for Points, Lines, or Triangles draw modes");
    }

    for (const GLShaderTransformFeedback& tf : transformFeedbacks) {
      size_t rangeBytes = static_cast<size_t>(drawCount) * static_cast<size_t>(sizeInBytes(tf.type));
      glBindBufferRange(GL_TRANSFORM_FEEDBACK_BUFFER, tf.index, tf.buff->getHandle(), 0, rangeBytes);
    }
    glEnable(GL_RASTERIZER_DISCARD);
    glBeginTransformFeedback(tfPrimMode);
  }

  switch (drawMode) {
  case DrawMode::Points:
    glDrawArrays(GL_POINTS, 0, drawCount);
    break;
  case DrawMode::Triangles:
    glDrawArrays(GL_TRIANGLES, 0, drawCount);
    break;
  case DrawMode::Lines:
    glDrawArrays(GL_LINES, 0, drawCount);
    break;
  case DrawMode::TrianglesAdjacency:
    glDrawArrays(GL_TRIANGLES_ADJACENCY, 0, drawCount);
    break;
  case DrawMode::LinesAdjacency:
    glDrawArrays(GL_LINES_ADJACENCY, 0, drawCount);
    break;
  case DrawMode::IndexedLines:
    glDrawElements(GL_LINES, indexSizeMult * drawCount, GL_UNSIGNED_INT, 0);
    break;
  case DrawMode::IndexedLineStrip:
    glDrawElements(GL_LINE_STRIP, indexSizeMult * drawCount, GL_UNSIGNED_INT, 0);
    break;
  case DrawMode::IndexedLinesAdjacency:
    glDrawElements(GL_LINES_ADJACENCY, indexSizeMult * drawCount, GL_UNSIGNED_INT, 0);
    break;
  case DrawMode::IndexedLineStripAdjacency:
    glDrawElements(GL_LINE_STRIP_ADJACENCY, indexSizeMult * drawCount, GL_UNSIGNED_INT, 0);
    break;
  case DrawMode::IndexedTriangles:
    glDrawElements(GL_TRIANGLES, indexSizeMult * drawCount, GL_UNSIGNED_INT, 0);
    break;
  case DrawMode::TrianglesInstanced:
    glDrawArraysInstanced(GL_TRIANGLES, 0, drawCount, instanceCount);
    break;
  case DrawMode::TriangleStripInstanced:
    glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, drawCount, instanceCount);
    break;
  }

  if (useTF) {
    glEndTransformFeedback();
    glDisable(GL_RASTERIZER_DISCARD);

    // Unbind TF outputs and buffer textures so subsequent draws cannot alias them
    for (const GLShaderTransformFeedback& tf : transformFeedbacks) {
      glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, tf.index, 0);
    }
    for (const GLShaderTexture& t : textures) {
      if (t.location == -1 || t.type != ShaderTextureType::TextureBuffer) continue;
      glActiveTexture(GL_TEXTURE0 + t.index);
      glBindTexture(GL_TEXTURE_BUFFER, 0);
    }
    glBindVertexArray(0);
  }

  if (usePrimitiveRestart) {
    glDisable(GL_PRIMITIVE_RESTART);
  }

  checkGLError();
}

GLEngine::GLEngine() {}
GLEngine::~GLEngine() {}

void GLEngine::checkError(bool fatal) { checkGLError(fatal); }

std::vector<unsigned char> GLEngine::readDisplayBuffer() {
  // TODO do we need to bind here?

  glFlush();
  glFinish();

  // Get buffer size
  GLint viewport[4];
  glGetIntegerv(GL_VIEWPORT, viewport);
  int w = viewport[2];
  int h = viewport[3];

  // Read from openGL
  size_t buffSize = w * h * 4;
  std::vector<unsigned char> buff(buffSize);
  glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, &(buff.front()));

  return buff;
}


void GLEngine::useProgram(ProgramHandle h) {
  if (boundProgramHandle != h) {
    glUseProgram(h);
    boundProgramHandle = h;
  }
}

void GLEngine::invalidateBoundProgram(ProgramHandle h) {
  if (h == 0 || boundProgramHandle == h) {
    boundProgramHandle = 0;
  }
}

void GLEngine::setScissor(int startX, int startY, unsigned int sizeX, unsigned int sizeY) {
  glEnable(GL_SCISSOR_TEST);
  glScissor(startX, startY, sizeX, sizeY);
  Engine::setScissor(startX, startY, sizeX, sizeY);
  checkGLError();
}

void GLEngine::setViewportAndScissor(int startX, int startY, unsigned int sizeX, unsigned int sizeY) {
  glViewport(startX, startY, sizeX, sizeY);
  setCurrentViewport({startX, startY, sizeX, sizeY});
  setScissor(startX, startY, sizeX, sizeY);
}

void GLEngine::disableScissor() {
  if (scissorEnabled) {
    glDisable(GL_SCISSOR_TEST);
    Engine::disableScissor();
    checkGLError();
  }
}

void GLEngine::setDepthMode(DepthMode newMode) {
  switch (newMode) {
  case DepthMode::Less:
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    break;
  case DepthMode::LEqual:
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    break;
  case DepthMode::LEqualReadOnly:
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_FALSE);
    break;
  case DepthMode::PassReadOnly:
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_ALWAYS);
    glDepthMask(GL_FALSE);
    break;
  case DepthMode::Greater:
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_GREATER);
    glDepthMask(GL_TRUE);
    break;
  case DepthMode::Disable:
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE); // doesn't actually matter
    break;
  }
}

void GLEngine::setBlendMode(BlendMode newMode) {
  switch (newMode) {
  case BlendMode::AlphaOver:
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA); // for premultiplied alpha
    break;
  case BlendMode::OverNoWrite:
    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
    break;
  case BlendMode::AlphaUnder:
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE_MINUS_DST_ALPHA, GL_ONE); // for premultiplied alpha
    break;
  case BlendMode::Zero:
    glEnable(GL_BLEND);
    glBlendFunc(GL_ZERO, GL_ZERO);
    break;
  case BlendMode::WeightedAdd:
    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE, GL_ONE, GL_ONE);
    break;
  case BlendMode::Add:
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    break;
  case BlendMode::Source:
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ZERO);
    break;
  case BlendMode::Disable:
    glDisable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); // doesn't actually matter
    break;
  }
}

void GLEngine::setColorMask(std::array<bool, 4> mask) { glColorMask(mask[0], mask[1], mask[2], mask[3]); }

void GLEngine::setBackfaceCull(bool newVal) {
  if (newVal) {
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
  } else {
    glDisable(GL_CULL_FACE);
  }
}

void GLEngine::applyTransparencySettings() {
  // Remove any old transparency-related rules
  switch (transparencyMode) {
  case TransparencyMode::None: {
    setBlendMode(BlendMode::AlphaOver);
    setDepthMode(DepthMode::Less);
    break;
  }
  case TransparencyMode::Simple: {
    setBlendMode(BlendMode::Add);
    setDepthMode(DepthMode::Disable);
    break;
  }
  case TransparencyMode::Pretty: {
    setBlendMode(BlendMode::Disable);
    setDepthMode(DepthMode::Less);
    break;
  }
  }
}

void GLEngine::setFrontFaceCCW(bool newVal) {
  if (newVal == frontFaceCCW) return;
  frontFaceCCW = newVal;
  if (frontFaceCCW) {
    glFrontFace(GL_CCW);
  } else {
    glFrontFace(GL_CW);
  }
}

// == Factories


std::shared_ptr<AttributeBuffer> GLEngine::generateAttributeBuffer(RenderDataType dataType_, int arrayCount_) {
  GLAttributeBuffer* newA = new GLAttributeBuffer(dataType_, arrayCount_);
  return std::shared_ptr<AttributeBuffer>(newA);
}

std::shared_ptr<TextureBuffer> GLEngine::generateTextureBuffer(TextureFormat format, unsigned int size1D,
                                                               const unsigned char* data) {
  GLTextureBuffer* newT = new GLTextureBuffer(format, size1D, data);
  return std::shared_ptr<TextureBuffer>(newT);
}

std::shared_ptr<TextureBuffer> GLEngine::generateTextureBuffer(TextureFormat format, unsigned int size1D,
                                                               const float* data) {
  GLTextureBuffer* newT = new GLTextureBuffer(format, size1D, data);
  return std::shared_ptr<TextureBuffer>(newT);
}
std::shared_ptr<TextureBuffer> GLEngine::generateTextureBuffer(TextureFormat format, unsigned int sizeX_,
                                                               unsigned int sizeY_, const unsigned char* data) {
  GLTextureBuffer* newT = new GLTextureBuffer(format, sizeX_, sizeY_, data);
  return std::shared_ptr<TextureBuffer>(newT);
}
std::shared_ptr<TextureBuffer> GLEngine::generateTextureBuffer(TextureFormat format, unsigned int sizeX_,
                                                               unsigned int sizeY_, const float* data) {
  GLTextureBuffer* newT = new GLTextureBuffer(format, sizeX_, sizeY_, data);
  return std::shared_ptr<TextureBuffer>(newT);
}

std::shared_ptr<TextureBuffer> GLEngine::generateTextureBuffer(TextureFormat format, unsigned int sizeX_,
                                                               unsigned int sizeY_, unsigned int sizeZ_,
                                                               const unsigned char* data) {
  GLTextureBuffer* newT = new GLTextureBuffer(format, sizeX_, sizeY_, sizeZ_, data);
  return std::shared_ptr<TextureBuffer>(newT);
}
std::shared_ptr<TextureBuffer> GLEngine::generateTextureBuffer(TextureFormat format, unsigned int sizeX_,
                                                               unsigned int sizeY_, unsigned int sizeZ_,
                                                               const float* data) {
  GLTextureBuffer* newT = new GLTextureBuffer(format, sizeX_, sizeY_, sizeZ_, data);
  return std::shared_ptr<TextureBuffer>(newT);
}

std::shared_ptr<RenderBuffer> GLEngine::generateRenderBuffer(RenderBufferType type, unsigned int sizeX_,
                                                             unsigned int sizeY_) {
  GLRenderBuffer* newR = new GLRenderBuffer(type, sizeX_, sizeY_);
  return std::shared_ptr<RenderBuffer>(newR);
}

std::shared_ptr<FrameBuffer> GLEngine::generateFrameBuffer(unsigned int sizeX_, unsigned int sizeY_) {
  GLFrameBuffer* newF = new GLFrameBuffer(sizeX_, sizeY_);
  return std::shared_ptr<FrameBuffer>(newF);
}

std::string GLEngine::programKeyFromRules(const std::string& programName, const std::vector<std::string>& rules,
                                          ShaderReplacementDefaults defaults) {

  std::stringstream builder;

  // program name comes first
  builder << "$PROGRAMNAME: ";
  builder << programName << "#";

  // then rules
  builder << "  $RULES: ";
  for (const std::string& s : rules) builder << s << "# ";

  // then rules from the defaults
  builder << "  $DEFAULTS: ";
  switch (defaults) {
  case ShaderReplacementDefaults::SceneObject: {
    for (const std::string& s : defaultRules_sceneObject) builder << s << "# ";
    break;
  }
  case ShaderReplacementDefaults::SceneObjectNoSlice: {
    for (const std::string& s : defaultRules_sceneObject) {
      if (s.rfind("SLICE_PLANE_", 0) != 0) {
        builder << s << "# ";
      }
    }
    break;
  }
  case ShaderReplacementDefaults::Pick: {
    for (const std::string& s : defaultRules_pick) builder << s << "# ";
    break;
  }
  case ShaderReplacementDefaults::Process: {
    for (const std::string& s : defaultRules_process) builder << s << "# ";
    break;
  }
  case ShaderReplacementDefaults::Compute: {
    for (const std::string& s : defaultRules_compute) builder << s << "# ";
    break;
  }
  case ShaderReplacementDefaults::None: {
    break;
  }
  }

  return builder.str();
}

std::shared_ptr<GLCompiledProgram> GLEngine::getCompiledProgram(const std::string& programName,
                                                                const std::vector<std::string>& customRules,
                                                                ShaderReplacementDefaults defaults) {

  // Build a cache key for the program
  std::string progKey = programKeyFromRules(programName, customRules, defaults);


  // If the cache doesn't already contain the program, create it and add to cache
  if (compiledProgamCache.find(progKey) == compiledProgamCache.end()) {

    if (polyscope::options::verbosity > 3) polyscope::info("compiling shader program " + progKey);

    // == Compile the program

    // Get the list of shaders comprising the program from the global cache
    if (registeredShaderPrograms.find(programName) == registeredShaderPrograms.end()) {
      exception("No shader program with name [" + programName + "] registered.");
    }
    const std::vector<ShaderStageSpecification>& stages = registeredShaderPrograms[programName].first;
    DrawMode dm = registeredShaderPrograms[programName].second;

    // Add in the default rules
    std::vector<std::string> fullCustomRules = customRules;
    switch (defaults) {
    case ShaderReplacementDefaults::SceneObject: {
      fullCustomRules.insert(fullCustomRules.end(), defaultRules_sceneObject.begin(), defaultRules_sceneObject.end());
      break;
    }
    case ShaderReplacementDefaults::SceneObjectNoSlice: {
      for (const std::string& rule : defaultRules_sceneObject) {
        if (rule.rfind("SLICE_PLANE_", 0) != 0) {
          fullCustomRules.insert(fullCustomRules.end(), rule);
        }
      }
      break;
    }
    case ShaderReplacementDefaults::Pick: {
      fullCustomRules.insert(fullCustomRules.end(), defaultRules_pick.begin(), defaultRules_pick.end());
      break;
    }
    case ShaderReplacementDefaults::Process: {
      fullCustomRules.insert(fullCustomRules.end(), defaultRules_process.begin(), defaultRules_process.end());
      break;
    }
    case ShaderReplacementDefaults::Compute: {
      fullCustomRules.insert(fullCustomRules.end(), defaultRules_compute.begin(), defaultRules_compute.end());
      break;
    }
    case ShaderReplacementDefaults::None: {
      break;
    }
    }

    // Prepare rule substitutions
    std::vector<ShaderReplacementRule> rules;
    for (auto it = fullCustomRules.begin(); it < fullCustomRules.end(); it++) {
      std::string& ruleName = *it;

      // Empty rule is a no-op
      if (ruleName == "") {
        continue;
      }

      // Only process each rule the first time it is seen
      if (std::find(fullCustomRules.begin(), it, ruleName) != it) {
        continue;
      }

      if (registeredShaderRules.find(ruleName) == registeredShaderRules.end()) {
        exception("No shader replacement rule with name [" + ruleName + "] registered.");
      }
      ShaderReplacementRule& thisRule = registeredShaderRules[ruleName];
      rules.push_back(thisRule);
    }

    // Actually apply rule substitutions
    std::vector<ShaderStageSpecification> updatedStages = applyShaderReplacements(stages, rules);

    // Create a new compiled program (GL work happens in the constructor)
    compiledProgamCache[progKey] = std::shared_ptr<GLCompiledProgram>(new GLCompiledProgram(updatedStages, dm));
  }

  // Now that the cache must contain the compiled program, just return it
  return compiledProgamCache[progKey];
}

std::shared_ptr<ShaderProgram> GLEngine::requestShader(const std::string& programName,
                                                       const std::vector<std::string>& customRules,
                                                       ShaderReplacementDefaults defaults) {
  GLShaderProgram* newP = new GLShaderProgram(getCompiledProgram(programName, customRules, defaults));
  return std::shared_ptr<ShaderProgram>(newP);
}


void GLEngine::registerShaderProgram(const std::string& name, const std::vector<ShaderStageSpecification>& spec,
                                     const DrawMode& dm) {
  registeredShaderPrograms.insert({name, {spec, dm}});
}

void GLEngine::registerShaderRule(const std::string& name, const ShaderReplacementRule& rule) {
  registeredShaderRules.insert({name, rule});
}

void GLEngine::populateDefaultShadersAndRules() {
  // clang-format off

  // == Load general base shaders
  registerShaderProgram("MESH", {FLEX_MESH_VERT_SHADER, FLEX_MESH_FRAG_SHADER}, DrawMode::Triangles);
  registerShaderProgram("INDEXED_MESH", {FLEX_MESH_VERT_SHADER, FLEX_MESH_FRAG_SHADER}, DrawMode::IndexedTriangles);
  registerShaderProgram("SIMPLE_MESH", {SIMPLE_MESH_VERT_SHADER, SIMPLE_MESH_FRAG_SHADER}, DrawMode::IndexedTriangles);
  registerShaderProgram("SLICE_TETS", {SLICE_TETS_VERT_SHADER, SLICE_TETS_GEOM_SHADER, SLICE_TETS_FRAG_SHADER}, DrawMode::Points);
  registerShaderProgram("RAYCAST_SPHERE", {FLEX_SPHERE_VERT_SHADER, FLEX_SPHERE_GEOM_SHADER, FLEX_SPHERE_FRAG_SHADER}, DrawMode::Points);
  registerShaderProgram("POINT_QUAD", {FLEX_POINTQUAD_VERT_SHADER, FLEX_POINTQUAD_GEOM_SHADER, FLEX_POINTQUAD_FRAG_SHADER}, DrawMode::Points);
  registerShaderProgram("INTEGER_LABEL", {INTEGER_LABEL_VERT_SHADER, INTEGER_LABEL_GEOM_SHADER, INTEGER_LABEL_FRAG_SHADER}, DrawMode::Points);
  registerShaderProgram("GRIDCUBE", {FLEX_GRIDCUBE_VERT_SHADER, FLEX_GRIDCUBE_GEOM_SHADER, FLEX_GRIDCUBE_FRAG_SHADER}, DrawMode::Points);
  registerShaderProgram("GRIDCUBE_PLANE", {FLEX_GRIDCUBE_PLANE_VERT_SHADER, FLEX_GRIDCUBE_PLANE_FRAG_SHADER}, DrawMode::Triangles);
  registerShaderProgram("RAYCAST_VECTOR", {FLEX_VECTOR_VERT_SHADER, FLEX_VECTOR_GEOM_SHADER, FLEX_VECTOR_FRAG_SHADER}, DrawMode::Points);
  registerShaderProgram("RAYCAST_TANGENT_VECTOR", {FLEX_TANGENT_VECTOR_VERT_SHADER, FLEX_VECTOR_GEOM_SHADER, FLEX_VECTOR_FRAG_SHADER}, DrawMode::Points);
  registerShaderProgram("RAYCAST_CYLINDER", {FLEX_CYLINDER_VERT_SHADER, FLEX_CYLINDER_GEOM_SHADER, FLEX_CYLINDER_FRAG_SHADER}, DrawMode::Points);
  registerShaderProgram("HISTOGRAM", {HISTOGRAM_VERT_SHADER, HISTOGRAM_FRAG_SHADER}, DrawMode::Triangles);
  registerShaderProgram("HISTOGRAM_CATEGORICAL", {HISTOGRAM_VERT_SHADER, HISTOGRAM_CATEGORICAL_FRAG_SHADER}, DrawMode::Triangles);
  registerShaderProgram("GROUND_PLANE_TILE", {GROUND_PLANE_VERT_SHADER, GROUND_PLANE_TILE_FRAG_SHADER}, DrawMode::Triangles);
  registerShaderProgram("GROUND_PLANE_TILE_REFLECT", {GROUND_PLANE_VERT_SHADER, GROUND_PLANE_TILE_REFLECT_FRAG_SHADER}, DrawMode::Triangles);
  registerShaderProgram("GROUND_PLANE_SHADOW", {GROUND_PLANE_VERT_SHADER, GROUND_PLANE_SHADOW_FRAG_SHADER}, DrawMode::Triangles);
  registerShaderProgram("MAP_LIGHT", {TEXTURE_DRAW_VERT_SHADER, MAP_LIGHT_FRAG_SHADER}, DrawMode::Triangles);
  registerShaderProgram("RIBBON", {RIBBON_VERT_SHADER, RIBBON_GEOM_SHADER, RIBBON_FRAG_SHADER}, DrawMode::IndexedLineStripAdjacency);
  registerShaderProgram("SLICE_PLANE", {SLICE_PLANE_VERT_SHADER, SLICE_PLANE_FRAG_SHADER}, DrawMode::Triangles);

  registerShaderProgram("TEXTURE_DRAW_PLAIN", {TEXTURE_DRAW_VERT_SHADER, PLAIN_TEXTURE_DRAW_FRAG_SHADER}, DrawMode::Triangles);
  registerShaderProgram("TEXTURE_DRAW_DOT3", {TEXTURE_DRAW_VERT_SHADER, DOT3_TEXTURE_DRAW_FRAG_SHADER}, DrawMode::Triangles);
  registerShaderProgram("TEXTURE_DRAW_MAP3", {TEXTURE_DRAW_VERT_SHADER, MAP3_TEXTURE_DRAW_FRAG_SHADER}, DrawMode::Triangles);
  registerShaderProgram("TEXTURE_DRAW_SPHEREBG", {SPHEREBG_DRAW_VERT_SHADER, SPHEREBG_DRAW_FRAG_SHADER}, DrawMode::Triangles);
  registerShaderProgram("TEXTURE_DRAW_RENDERIMAGE_PLAIN", {TEXTURE_DRAW_VERT_SHADER, PLAIN_RENDERIMAGE_TEXTURE_DRAW_FRAG_SHADER}, DrawMode::Triangles);
  registerShaderProgram("TEXTURE_DRAW_RAW_RENDERIMAGE_PLAIN", {TEXTURE_DRAW_VERT_SHADER, PLAIN_RAW_RENDERIMAGE_TEXTURE_DRAW_FRAG_SHADER}, DrawMode::Triangles);
  registerShaderProgram("COMPOSITE_PEEL", {TEXTURE_DRAW_VERT_SHADER, COMPOSITE_PEEL}, DrawMode::Triangles);
  registerShaderProgram("DEPTH_COPY", {TEXTURE_DRAW_VERT_SHADER, DEPTH_COPY}, DrawMode::Triangles);
  registerShaderProgram("DEPTH_TO_MASK", {TEXTURE_DRAW_VERT_SHADER, DEPTH_TO_MASK}, DrawMode::Triangles);
  registerShaderProgram("SCALAR_TEXTURE_COLORMAP", {TEXTURE_DRAW_VERT_SHADER, SCALAR_TEXTURE_COLORMAP}, DrawMode::Triangles);
  registerShaderProgram("BLUR_RGB", {TEXTURE_DRAW_VERT_SHADER, BLUR_RGB}, DrawMode::Triangles);
  registerShaderProgram("GATHER_INDEXED_BUFFER", {GATHER_INDEXED_BUFFER_VERT_SHADER}, DrawMode::Points);
  registerShaderProgram("COMPUTE_POLYGON_NORMALS_CSR", {COMPUTE_POLYGON_NORMALS_CSR_VERT_SHADER}, DrawMode::Points);
  registerShaderProgram("AVERAGE_INDEXED_CSR_VEC3", {AVERAGE_INDEXED_CSR_VEC3_VERT_SHADER}, DrawMode::Points);
  registerShaderProgram("AVERAGE_INDEXED_PAIRS_VEC3", {AVERAGE_INDEXED_PAIRS_VEC3_VERT_SHADER}, DrawMode::Points);
  registerShaderProgram("FILL_LINEAR_UVEC2", {FILL_LINEAR_UVEC2_VERT_SHADER}, DrawMode::Points);
  registerShaderProgram("AFFINE_IVEC3_TO_VEC3", {AFFINE_IVEC3_TO_VEC3_VERT_SHADER}, DrawMode::Points);
  registerShaderProgram("TRANSFORMATION_GIZMO_ROT", {TRANSFORMATION_GIZMO_ROT_VERT, TRANSFORMATION_GIZMO_ROT_FRAG}, DrawMode::Triangles);

  // === Load rules

  // Utility rules
  registerShaderRule("GLSL_VERSION", GLSL_VERSION);
  registerShaderRule("GLOBAL_FRAGMENT_FILTER", GLOBAL_FRAGMENT_FILTER);
  registerShaderRule("DOWNSAMPLE_RESOLVE_1", DOWNSAMPLE_RESOLVE_1);
  registerShaderRule("DOWNSAMPLE_RESOLVE_2", DOWNSAMPLE_RESOLVE_2);
  registerShaderRule("DOWNSAMPLE_RESOLVE_3", DOWNSAMPLE_RESOLVE_3);
  registerShaderRule("DOWNSAMPLE_RESOLVE_4", DOWNSAMPLE_RESOLVE_4);

  registerShaderRule("TRANSPARENCY_STRUCTURE", TRANSPARENCY_STRUCTURE);
  registerShaderRule("TRANSPARENCY_RESOLVE_SIMPLE", TRANSPARENCY_RESOLVE_SIMPLE);
  registerShaderRule("TRANSPARENCY_PEEL_STRUCTURE", TRANSPARENCY_PEEL_STRUCTURE);
  registerShaderRule("TRANSPARENCY_PEEL_GROUND", TRANSPARENCY_PEEL_GROUND);

  registerShaderRule("GENERATE_VIEW_POS", GENERATE_VIEW_POS);
  registerShaderRule("GENERATE_VIEW_POS_FROM_PHIT", GENERATE_VIEW_POS_FROM_PHIT);
  registerShaderRule("MESH_PROPAGATE_VIEW_POS", MESH_PROPAGATE_VIEW_POS);
  registerShaderRule("MESH_COMPUTE_SHADE_NORMAL_FROM_VIEW_POS", MESH_COMPUTE_SHADE_NORMAL_FROM_VIEW_POS);
  registerShaderRule("PREMULTIPLY_LIT_COLOR", PREMULTIPLY_LIT_COLOR);
  registerShaderRule("CULL_POS_FROM_VIEW", CULL_POS_FROM_VIEW);
  registerShaderRule("BUILD_RAY_FOR_FRAGMENT_DYNAMIC", BUILD_RAY_FOR_FRAGMENT_DYNAMIC);

  // Lighting and shading things
  registerShaderRule("LIGHT_MATCAP", LIGHT_MATCAP);
  registerShaderRule("LIGHT_PASSTHRU", LIGHT_PASSTHRU);
  registerShaderRule("SHADE_BASECOLOR", SHADE_BASECOLOR);
  registerShaderRule("SHADE_COLOR", SHADE_COLOR);
  registerShaderRule("SHADE_CATEGORICAL_COLORMAP", SHADE_CATEGORICAL_COLORMAP);
  registerShaderRule("SHADECOLOR_FROM_UNIFORM", SHADECOLOR_FROM_UNIFORM);
  registerShaderRule("SHADE_COLORMAP_VALUE", SHADE_COLORMAP_VALUE);
  registerShaderRule("SHADE_COLORMAP_ANGULAR2", SHADE_COLORMAP_ANGULAR2);
  registerShaderRule("SHADE_GRID_VALUE2", SHADE_GRID_VALUE2);
  registerShaderRule("SHADE_CHECKER_VALUE2", SHADE_CHECKER_VALUE2);
  registerShaderRule("SHADE_CHECKER_CATEGORY", SHADE_CHECKER_CATEGORY);
  registerShaderRule("SHADEVALUE_MAG_VALUE2", SHADEVALUE_MAG_VALUE2);
  registerShaderRule("ISOLINE_STRIPE_VALUECOLOR", ISOLINE_STRIPE_VALUECOLOR);
  registerShaderRule("CONTOUR_VALUECOLOR", CONTOUR_VALUECOLOR);
  registerShaderRule("CHECKER_VALUE2COLOR", CHECKER_VALUE2COLOR);
  registerShaderRule("INVERSE_TONEMAP", INVERSE_TONEMAP);
  registerShaderRule("INTEGER_LABEL_VALUE_FROM_BUFFER", INTEGER_LABEL_VALUE_FROM_BUFFER);
  registerShaderRule("INTEGER_LABEL_VALUE_FROM_VERTEX_ID", INTEGER_LABEL_VALUE_FROM_VERTEX_ID);
  registerShaderRule("INTEGER_LABEL_CULLPOS", INTEGER_LABEL_CULLPOS);

  // Texture and image things
  registerShaderRule("TEXTURE_ORIGIN_UPPERLEFT", TEXTURE_ORIGIN_UPPERLEFT);
  registerShaderRule("TEXTURE_ORIGIN_LOWERLEFT", TEXTURE_ORIGIN_LOWERLEFT);
  registerShaderRule("TEXTURE_SET_TRANSPARENCY", TEXTURE_SET_TRANSPARENCY);
  registerShaderRule("TEXTURE_SET_TRANSPARENCY_PREMULTIPLIED", TEXTURE_SET_TRANSPARENCY_PREMULTIPLIED);
  registerShaderRule("TEXTURE_PREMULTIPLY_OUT", TEXTURE_PREMULTIPLY_OUT);
  registerShaderRule("TEXTURE_SHADE_COLOR", TEXTURE_SHADE_COLOR);
  registerShaderRule("TEXTURE_SHADE_COLORALPHA", TEXTURE_SHADE_COLORALPHA);
  registerShaderRule("TEXTURE_PROPAGATE_VALUE", TEXTURE_PROPAGATE_VALUE);
  registerShaderRule("TEXTURE_PROPAGATE_COLOR", TEXTURE_PROPAGATE_COLOR);
  registerShaderRule("TEXTURE_BILLBOARD_FROM_UNIFORMS", TEXTURE_BILLBOARD_FROM_UNIFORMS);
  registerShaderRule("SHADE_NORMAL_FROM_TEXTURE", SHADE_NORMAL_FROM_TEXTURE);
  registerShaderRule("SHADE_NORMAL_FROM_VIEWPOS_VAR", SHADE_NORMAL_FROM_VIEWPOS_VAR);

  // mesh things
  registerShaderRule("MESH_WIREFRAME_FROM_BARY", MESH_WIREFRAME_FROM_BARY);
  registerShaderRule("MESH_WIREFRAME", MESH_WIREFRAME);
  registerShaderRule("MESH_WIREFRAME_ONLY", MESH_WIREFRAME_ONLY);
  registerShaderRule("MESH_BACKFACE_NORMAL_FLIP", MESH_BACKFACE_NORMAL_FLIP);
  registerShaderRule("MESH_BACKFACE_DIFFERENT", MESH_BACKFACE_DIFFERENT);
  registerShaderRule("MESH_BACKFACE_DARKEN", MESH_BACKFACE_DARKEN);
  registerShaderRule("MESH_PROPAGATE_VALUE", MESH_PROPAGATE_VALUE);
  registerShaderRule("MESH_PROPAGATE_VALUEALPHA", MESH_PROPAGATE_VALUEALPHA);
  registerShaderRule("MESH_PROPAGATE_FLAT_VALUE", MESH_PROPAGATE_FLAT_VALUE);
  registerShaderRule("MESH_PROPAGATE_VALUE_CORNER_NEAREST", MESH_PROPAGATE_VALUE_CORNER_NEAREST);
  registerShaderRule("MESH_PROPAGATE_VALUE2", MESH_PROPAGATE_VALUE2);
  registerShaderRule("MESH_PROPAGATE_TCOORD", MESH_PROPAGATE_TCOORD);
  registerShaderRule("MESH_PROPAGATE_COLOR", MESH_PROPAGATE_COLOR);
  registerShaderRule("MESH_PROPAGATE_HALFEDGE_VALUE", MESH_PROPAGATE_HALFEDGE_VALUE);
  registerShaderRule("MESH_PROPAGATE_CULLPOS", MESH_PROPAGATE_CULLPOS);
  registerShaderRule("MESH_PROPAGATE_TYPE_AND_BASECOLOR2_SHADE", MESH_PROPAGATE_TYPE_AND_BASECOLOR2_SHADE);
  registerShaderRule("MESH_PROPAGATE_PICK", MESH_PROPAGATE_PICK);
  registerShaderRule("MESH_PROPAGATE_PICK_SIMPLE", MESH_PROPAGATE_PICK_SIMPLE);
  registerShaderRule("SIMPLE_MESH_PROPAGATE_FACE_VALUE", SIMPLE_MESH_PROPAGATE_FACE_VALUE);
  registerShaderRule("SIMPLE_MESH_PROPAGATE_FACE_COLOR", SIMPLE_MESH_PROPAGATE_FACE_COLOR);
  registerShaderRule("SIMPLE_MESH_PROPAGATE_FACE_PICK", SIMPLE_MESH_PROPAGATE_FACE_PICK);
  registerShaderRule("SIMPLE_MESH_WIREFRAME_FROM_BUFFERS", SIMPLE_MESH_WIREFRAME_FROM_BUFFERS);

  // volume gridcube things
  registerShaderRule("GRIDCUBE_PROPAGATE_NODE_VALUE", GRIDCUBE_PROPAGATE_NODE_VALUE);
  registerShaderRule("GRIDCUBE_PROPAGATE_CELL_VALUE", GRIDCUBE_PROPAGATE_CELL_VALUE);
  registerShaderRule("GRIDCUBE_WIREFRAME", GRIDCUBE_WIREFRAME);
  registerShaderRule("GRIDCUBE_PLANE_WIREFRAME", GRIDCUBE_PLANE_WIREFRAME);
  registerShaderRule("GRIDCUBE_CONSTANT_PICK", GRIDCUBE_CONSTANT_PICK);
  registerShaderRule("GRIDCUBE_CULLPOS_FROM_CENTER", GRIDCUBE_CULLPOS_FROM_CENTER);
  registerShaderRule("GRIDCUBE_PLANE_CULLPOS_FROM_CENTER", GRIDCUBE_PLANE_CULLPOS_FROM_CENTER);
  registerShaderRule("GRIDCUBE_PROPAGATE_ATTR_CELL_SCALAR", GRIDCUBE_PROPAGATE_ATTR_CELL_SCALAR);
  registerShaderRule("GRIDCUBE_PROPAGATE_ATTR_CELL_COLOR", GRIDCUBE_PROPAGATE_ATTR_CELL_COLOR);
  registerShaderRule("GRIDCUBE_PROPAGATE_ATTR_NODE_SCALAR", GRIDCUBE_PROPAGATE_ATTR_NODE_SCALAR);
  registerShaderRule("GRIDCUBE_PROPAGATE_ATTR_NODE_COLOR", GRIDCUBE_PROPAGATE_ATTR_NODE_COLOR);

  // sphere things
  registerShaderRule("SPHERE_PROPAGATE_VALUE", SPHERE_PROPAGATE_VALUE);
  registerShaderRule("SPHERE_PROPAGATE_VALUEALPHA", SPHERE_PROPAGATE_VALUEALPHA);
  registerShaderRule("SPHERE_PROPAGATE_VALUE2", SPHERE_PROPAGATE_VALUE2);
  registerShaderRule("SPHERE_PROPAGATE_COLOR", SPHERE_PROPAGATE_COLOR);
  registerShaderRule("SPHERE_PROPAGATE_PICK", SPHERE_PROPAGATE_PICK);
  registerShaderRule("SPHERE_CULLPOS_FROM_CENTER", SPHERE_CULLPOS_FROM_CENTER);
  registerShaderRule("SPHERE_CULLPOS_FROM_CENTER_QUAD", SPHERE_CULLPOS_FROM_CENTER_QUAD);
  registerShaderRule("SPHERE_VARIABLE_SIZE", SPHERE_VARIABLE_SIZE);

  // vector things
  registerShaderRule("VECTOR_PROPAGATE_COLOR", VECTOR_PROPAGATE_COLOR);
  registerShaderRule("VECTOR_CULLPOS_FROM_TAIL", VECTOR_CULLPOS_FROM_TAIL);
  registerShaderRule("TRANSFORMATION_GIZMO_VEC", TRANSFORMATION_GIZMO_VEC);

  // cylinder things
  registerShaderRule("CYLINDER_PROPAGATE_VALUE", CYLINDER_PROPAGATE_VALUE);
  registerShaderRule("CYLINDER_PROPAGATE_BLEND_VALUE", CYLINDER_PROPAGATE_BLEND_VALUE);
  registerShaderRule("CYLINDER_PROPAGATE_NEAREST_VALUE", CYLINDER_PROPAGATE_NEAREST_VALUE);
  registerShaderRule("CYLINDER_PROPAGATE_COLOR", CYLINDER_PROPAGATE_COLOR);
  registerShaderRule("CYLINDER_PROPAGATE_BLEND_COLOR", CYLINDER_PROPAGATE_BLEND_COLOR);
  registerShaderRule("CYLINDER_PROPAGATE_PICK", CYLINDER_PROPAGATE_PICK);
  registerShaderRule("CYLINDER_CULLPOS_FROM_MID", CYLINDER_CULLPOS_FROM_MID);
  registerShaderRule("CYLINDER_VARIABLE_SIZE", CYLINDER_VARIABLE_SIZE);

  // marching tets things
  registerShaderRule("SLICE_TETS_BASECOLOR_SHADE", SLICE_TETS_BASECOLOR_SHADE);
  registerShaderRule("SLICE_TETS_PROPAGATE_VALUE", SLICE_TETS_PROPAGATE_VALUE);
  registerShaderRule("SLICE_TETS_PROPAGATE_VECTOR", SLICE_TETS_PROPAGATE_VECTOR);
  registerShaderRule("SLICE_TETS_VECTOR_COLOR", SLICE_TETS_VECTOR_COLOR);
  registerShaderRule("SLICE_TETS_MESH_WIREFRAME", SLICE_TETS_MESH_WIREFRAME);

  // clang-format on
};


// === On-device compute helpers

void GLEngine::runTransformFeedbackCompute(
    const std::string& shaderName, const std::vector<std::pair<std::string, std::shared_ptr<AttributeBuffer>>>& inputs,
    const std::string& outputName, std::shared_ptr<AttributeBuffer> dst, size_t dstMinElems, size_t drawCount,
    const std::function<void(GLShaderProgram&)>& setUniforms) {
  if (!dst) {
    exception(shaderName + ": null output buffer");
  }
  for (const auto& inp : inputs) {
    if (!inp.second) {
      exception(shaderName + ": null input buffer " + inp.first);
    }
  }
  if (!dst->isSet() || dst->getBufferSize() < dstMinElems) {
    dst->setBufferSize(dstMinElems);
  }
  if (dstMinElems == 0 || drawCount == 0) {
    return;
  }
  for (const auto& inp : inputs) {
    if (!inp.second->isSet()) {
      exception(shaderName + ": input buffer " + inp.first + " must be populated");
    }
  }

  std::shared_ptr<GLShaderProgram>& prog = computePrograms[shaderName];
  if (!prog) {
    prog =
        std::dynamic_pointer_cast<GLShaderProgram>(requestShader(shaderName, {}, ShaderReplacementDefaults::Compute));
  }

  if (setUniforms) setUniforms(*prog);
  for (const auto& inp : inputs) {
    prog->setTextureFromAttributeBuffer(inp.first, inp.second);
  }
  prog->setTransformFeedbackBuffer(outputName, dst);
  prog->setDrawCount(static_cast<uint32_t>(drawCount));
  prog->draw();
  prog->clearBindings();
}

void GLEngine::gatherIndexedAttributeBuffer(std::shared_ptr<AttributeBuffer> src,
                                            std::shared_ptr<AttributeBuffer> indices,
                                            std::shared_ptr<AttributeBuffer> dst, size_t nIndices, uint32_t indexStride,
                                            uint32_t indexOffset) {
  if (!src || !indices || !dst) {
    exception("gatherIndexedAttributeBuffer(): null buffer");
  }
  if (src->getType() != dst->getType() || src->getArrayCount() != dst->getArrayCount()) {
    exception("gatherIndexedAttributeBuffer(): src and dst attribute buffers must have matching type and array count");
  }
  uint32_t indexComps = 0;
  switch (indices->getType()) {
  case RenderDataType::UInt:
    indexComps = 1;
    break;
  case RenderDataType::Vector2UInt:
    indexComps = 2;
    break;
  case RenderDataType::Vector3UInt:
    indexComps = 3;
    break;
  case RenderDataType::Vector4UInt:
    indexComps = 4;
    break;
  default:
    break;
  }
  if (indexComps == 0 || indices->getArrayCount() != 1 || indexStride != indexComps || indexOffset >= indexStride) {
    exception("gatherIndexedAttributeBuffer(): incompatible index buffer type or stride/offset");
  }
  if (nIndices > 0 && indices->isSet() && indices->getBufferSize() < nIndices) {
    exception("gatherIndexedAttributeBuffer(): index buffer is smaller than nIndices");
  }

  size_t elemBytes = static_cast<size_t>(sizeInBytes(src->getType())) * static_cast<size_t>(src->getArrayCount());
  int wordsPerElem = static_cast<int>(elemBytes / 4);
  size_t totalWords = nIndices * static_cast<size_t>(wordsPerElem);

  runTransformFeedbackCompute("GATHER_INDEXED_BUFFER", {{"t_source", src}, {"t_indices", indices}}, "outWord", dst,
                              nIndices, totalWords, [wordsPerElem, indexStride, indexOffset](GLShaderProgram& p) {
                                p.setUniform("u_wordsPerElem", wordsPerElem);
                                p.setUniform("u_indexStride", static_cast<int>(indexStride));
                                p.setUniform("u_indexOffset", static_cast<int>(indexOffset));
                              });
}

void GLEngine::computePolygonNormalsCSR(std::shared_ptr<AttributeBuffer> positions,
                                        std::shared_ptr<AttributeBuffer> starts,
                                        std::shared_ptr<AttributeBuffer> entries,
                                        std::shared_ptr<AttributeBuffer> dstNormals, size_t count) {
  runTransformFeedbackCompute("COMPUTE_POLYGON_NORMALS_CSR",
                              {{"t_positions", positions}, {"t_starts", starts}, {"t_entries", entries}}, "outNormal",
                              dstNormals, count, count);
}

void GLEngine::averageIndexedCSRVec3(std::shared_ptr<AttributeBuffer> src, std::shared_ptr<AttributeBuffer> starts,
                                     std::shared_ptr<AttributeBuffer> entries, std::shared_ptr<AttributeBuffer> dst,
                                     size_t count) {
  runTransformFeedbackCompute("AVERAGE_INDEXED_CSR_VEC3",
                              {{"t_source", src}, {"t_starts", starts}, {"t_entries", entries}}, "outAvg", dst, count,
                              count);
}

void GLEngine::averageIndexedPairsVec3(std::shared_ptr<AttributeBuffer> src,
                                       std::shared_ptr<AttributeBuffer> indexPairs,
                                       std::shared_ptr<AttributeBuffer> dst, size_t count) {
  runTransformFeedbackCompute("AVERAGE_INDEXED_PAIRS_VEC3", {{"t_source", src}, {"t_indexPairs", indexPairs}}, "outAvg",
                              dst, count, count);
}

void GLEngine::fillLinearUVec2(std::shared_ptr<AttributeBuffer> dst, size_t count, glm::uvec2 start, glm::uvec2 step,
                               glm::uvec2 mod) {
  runTransformFeedbackCompute("FILL_LINEAR_UVEC2", {}, "outVal", dst, count, count,
                              [start, step, mod](GLShaderProgram& p) {
                                p.setUniform("u_start", start);
                                p.setUniform("u_step", step);
                                p.setUniform("u_mod", mod);
                              });
}

void GLEngine::affineIVec3ToVec3(std::shared_ptr<AttributeBuffer> src, std::shared_ptr<AttributeBuffer> dst,
                                 size_t count, glm::vec3 scale, glm::vec3 offset) {
  runTransformFeedbackCompute("AFFINE_IVEC3_TO_VEC3", {{"t_source", src}}, "outVal", dst, count, count,
                              [scale, offset](GLShaderProgram& p) {
                                p.setUniform("u_scale", scale);
                                p.setUniform("u_offset", offset);
                              });
}

void GLEngine::freeAllOwnedResources() {

  computePrograms.clear();

  registeredShaderPrograms.clear();
  registeredShaderRules.clear();
  compiledProgamCache.clear();

  Engine::freeAllOwnedResources();
}

void GLEngine::createSlicePlaneFliterRule(std::string uniquePostfix) {
  registeredShaderRules.insert({"SLICE_PLANE_CULL_" + uniquePostfix, generateSlicePlaneRule(uniquePostfix)});
  registeredShaderRules.insert(
      {"SLICE_PLANE_VOLUMEGRID_CULL_" + uniquePostfix, generateVolumeGridSlicePlaneRule(uniquePostfix)});
}

std::string GLEngine::getVendorName() {
  const GLubyte* s = glGetString(GL_VENDOR);
  return s ? reinterpret_cast<const char*>(s) : "";
}

std::string GLEngine::getRendererName() {
  const GLubyte* s = glGetString(GL_RENDERER);
  return s ? reinterpret_cast<const char*>(s) : "";
}


} // namespace backend_openGL3
} // namespace render
} // namespace polyscope

#endif // POLYSCOPE_BACKEND_OPENGL_ENABLED
