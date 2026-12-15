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

// Compute per-polygon unit normals for a CSR polygon list (handles triangles and arbitrary polygons).
const ShaderStageSpecification COMPUTE_POLYGON_NORMALS_CSR_VERT_SHADER = {

    // stage
    ShaderStageType::Vertex,

    // uniforms
    {},

    // attributes
    {},

    // textures
    {
        {"t_positions", ShaderTextureType::TextureBuffer},
        {"t_starts", ShaderTextureType::TextureBuffer},
        {"t_entries", ShaderTextureType::TextureBuffer},
    },

    // transform feedback outputs
    {
        {"outNormal", RenderDataType::Vector3Float},
    },

    // source
    R"(
      ${ GLSL_VERSION }$

      uniform samplerBuffer t_positions;
      uniform usamplerBuffer t_starts;
      uniform usamplerBuffer t_entries;
      out vec3 outNormal;

      vec3 fetchPos(uint idx) {
        int base = int(idx) * 3;
        return vec3(texelFetch(t_positions, base).r,
                    texelFetch(t_positions, base + 1).r,
                    texelFetch(t_positions, base + 2).r);
      }

      void main() {
        uint iStart = texelFetch(t_starts, gl_VertexID).r;
        uint iEnd = texelFetch(t_starts, gl_VertexID + 1).r;
        uint D = iEnd - iStart;

        vec3 fN = vec3(0.0);
        if (D == 3u) {
          vec3 pA = fetchPos(texelFetch(t_entries, int(iStart)).r);
          vec3 pB = fetchPos(texelFetch(t_entries, int(iStart + 1u)).r);
          vec3 pC = fetchPos(texelFetch(t_entries, int(iStart + 2u)).r);
          fN = cross(pB - pA, pC - pA);
        } else {
          for (uint j = 0u; j < D; j++) {
            vec3 pA = fetchPos(texelFetch(t_entries, int(iStart + j)).r);
            vec3 pB = fetchPos(texelFetch(t_entries, int(iStart + ((j + 1u) % D))).r);
            vec3 pC = fetchPos(texelFetch(t_entries, int(iStart + ((j + 2u) % D))).r);
            fN += cross(pC - pB, pA - pB);
          }
        }
        outNormal = normalize(fN);
      }
)"};

// Compute CSR-indexed vec3 mean reductions: out[i] = mean(src[entries[j]] for j in [starts[i], starts[i+1])).
const ShaderStageSpecification AVERAGE_INDEXED_CSR_VEC3_VERT_SHADER = {

    // stage
    ShaderStageType::Vertex,

    // uniforms
    {},

    // attributes
    {},

    // textures
    {
        {"t_source", ShaderTextureType::TextureBuffer},
        {"t_starts", ShaderTextureType::TextureBuffer},
        {"t_entries", ShaderTextureType::TextureBuffer},
    },

    // transform feedback outputs
    {
        {"outAvg", RenderDataType::Vector3Float},
    },

    // source
    R"(
      ${ GLSL_VERSION }$

      uniform samplerBuffer t_source;
      uniform usamplerBuffer t_starts;
      uniform usamplerBuffer t_entries;
      out vec3 outAvg;

      vec3 fetchVec3(uint idx) {
        int base = int(idx) * 3;
        return vec3(texelFetch(t_source, base).r,
                    texelFetch(t_source, base + 1).r,
                    texelFetch(t_source, base + 2).r);
      }

      void main() {
        uint iStart = texelFetch(t_starts, gl_VertexID).r;
        uint iEnd = texelFetch(t_starts, gl_VertexID + 1).r;
        uint D = iEnd - iStart;

        vec3 sum = vec3(0.0);
        for (uint j = 0u; j < D; j++) {
          sum += fetchVec3(texelFetch(t_entries, int(iStart + j)).r);
        }
        outAvg = (D > 0u) ? (sum / float(D)) : vec3(0.0);
      }
)"};

// Compute indexed pairwise vec3 averages: out[i] = 0.5 * (src[indsA[i]] + src[indsB[i]]).
const ShaderStageSpecification AVERAGE_INDEXED_PAIRS_VEC3_VERT_SHADER = {

    // stage
    ShaderStageType::Vertex,

    // uniforms
    {},

    // attributes
    {},

    // textures
    {
        {"t_source", ShaderTextureType::TextureBuffer},
        {"t_indsA", ShaderTextureType::TextureBuffer},
        {"t_indsB", ShaderTextureType::TextureBuffer},
    },

    // transform feedback outputs
    {
        {"outAvg", RenderDataType::Vector3Float},
    },

    // source
    R"(
      ${ GLSL_VERSION }$

      uniform samplerBuffer t_source;
      uniform usamplerBuffer t_indsA;
      uniform usamplerBuffer t_indsB;
      out vec3 outAvg;

      vec3 fetchVec3(uint idx) {
        int base = int(idx) * 3;
        return vec3(texelFetch(t_source, base).r,
                    texelFetch(t_source, base + 1).r,
                    texelFetch(t_source, base + 2).r);
      }

      void main() {
        uint iA = texelFetch(t_indsA, gl_VertexID).r;
        uint iB = texelFetch(t_indsB, gl_VertexID).r;
        outAvg = 0.5 * (fetchVec3(iA) + fetchVec3(iB));
      }
)"};

// Fill a uint32 buffer with an arithmetic progression (optionally modulo u_mod):
//   out[i] = (u_mod > 0) ? ((u_start + i * u_step) % u_mod) : (u_start + i * u_step).
const ShaderStageSpecification FILL_LINEAR_UINT_VERT_SHADER = {

    // stage
    ShaderStageType::Vertex,

    // uniforms
    {
        {"u_start", RenderDataType::UInt},
        {"u_step", RenderDataType::UInt},
        {"u_mod", RenderDataType::UInt},
    },

    // attributes
    {},

    // textures
    {},

    // transform feedback outputs
    {
        {"outVal", RenderDataType::UInt},
    },

    // source
    R"(
      ${ GLSL_VERSION }$

      uniform uint u_start;
      uniform uint u_step;
      uniform uint u_mod;
      out uint outVal;

      void main() {
        uint v = u_start + uint(gl_VertexID) * u_step;
        outVal = (u_mod > 0u) ? (v % u_mod) : v;
      }
)"};

} // namespace backend_openGL3
} // namespace render
} // namespace polyscope
