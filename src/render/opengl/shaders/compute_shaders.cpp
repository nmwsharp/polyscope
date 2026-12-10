// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run

#include "polyscope/render/opengl/shaders/compute_shaders.h"

namespace polyscope {
namespace render {
namespace backend_openGL3 {

// Generic 32-bit word gather via OpenGL 3.3 Core Transform Feedback + TBOs.
// Copies raw uint bits losslessly for any attribute RenderDataType / arrayCount.
const ShaderStageSpecification GATHER_INDEXED_BUFFER_VERT_SHADER = {

    // stage
    ShaderStageType::Vertex,

    // uniforms
    {
        {"u_wordsPerElem", RenderDataType::Int},
    },

    // attributes
    {},

    // textures
    {
        {"t_source", ShaderTextureType::TextureBuffer, true},
        {"t_indices", ShaderTextureType::TextureBuffer},
    },

    // transform feedback outputs
    {
        {"outWord", RenderDataType::UInt, true},
    },

    // source
    R"(
      ${ GLSL_VERSION }$

      uniform usamplerBuffer t_source;
      uniform usamplerBuffer t_indices;
      uniform int u_wordsPerElem;
      out uint outWord;

      void main() {
        int outElem = gl_VertexID / u_wordsPerElem;
        int comp = gl_VertexID - outElem * u_wordsPerElem;
        uint srcElem = texelFetch(t_indices, outElem).r;
        outWord = texelFetch(t_source, int(srcElem) * u_wordsPerElem + comp).r;
      }
)"};

} // namespace backend_openGL3
} // namespace render
} // namespace polyscope
