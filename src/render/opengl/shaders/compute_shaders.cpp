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
        {"u_indexStride", RenderDataType::Int},
        {"u_indexOffset", RenderDataType::Int},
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
      uniform int u_indexStride;
      uniform int u_indexOffset;
      out uint outWord;

      void main() {
        int outElem = gl_VertexID / u_wordsPerElem;
        int comp = gl_VertexID - outElem * u_wordsPerElem;
        uint srcElem = texelFetch(t_indices, outElem * u_indexStride + u_indexOffset).r;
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
        {"t_indexPairs", ShaderTextureType::TextureBuffer},
    },

    // transform feedback outputs
    {
        {"outAvg", RenderDataType::Vector3Float},
    },

    // source
    R"(
      ${ GLSL_VERSION }$

      uniform samplerBuffer t_source;
      uniform usamplerBuffer t_indexPairs;
      out vec3 outAvg;

      vec3 fetchVec3(uint idx) {
        int base = int(idx) * 3;
        return vec3(texelFetch(t_source, base).r,
                    texelFetch(t_source, base + 1).r,
                    texelFetch(t_source, base + 2).r);
      }

      void main() {
        uint iA = texelFetch(t_indexPairs, gl_VertexID * 2).r;
        uint iB = texelFetch(t_indexPairs, gl_VertexID * 2 + 1).r;
        outAvg = 0.5 * (fetchVec3(iA) + fetchVec3(iB));
      }
)"};

// Fill a uvec2 buffer with component-wise arithmetic progressions (optionally modulo u_mod):
//   out[i].c = (u_mod.c > 0) ? ((u_start.c + i * u_step.c) % u_mod.c) : (u_start.c + i * u_step.c).
const ShaderStageSpecification FILL_LINEAR_UVEC2_VERT_SHADER = {

    // stage
    ShaderStageType::Vertex,

    // uniforms
    {
        {"u_start", RenderDataType::Vector2UInt},
        {"u_step", RenderDataType::Vector2UInt},
        {"u_mod", RenderDataType::Vector2UInt},
    },

    // attributes
    {},

    // textures
    {},

    // transform feedback outputs
    {
        {"outVal", RenderDataType::Vector2UInt},
    },

    // source
    R"(
      ${ GLSL_VERSION }$

      uniform uvec2 u_start;
      uniform uvec2 u_step;
      uniform uvec2 u_mod;
      out uvec2 outVal;

      void main() {
        uvec2 v = u_start + uint(gl_VertexID) * u_step;
        outVal = uvec2((u_mod.x > 0u) ? (v.x % u_mod.x) : v.x,
                       (u_mod.y > 0u) ? (v.y % u_mod.y) : v.y);
      }
)"};

// Transform an ivec3 attribute buffer to vec3 via component-wise affine map:
//   outVal[i] = u_offset + vec3(src[i]) * u_scale.
const ShaderStageSpecification AFFINE_IVEC3_TO_VEC3_VERT_SHADER = {

    // stage
    ShaderStageType::Vertex,

    // uniforms
    {
        {"u_scale", RenderDataType::Vector3Float},
        {"u_offset", RenderDataType::Vector3Float},
    },

    // attributes
    {},

    // textures
    {
        {"t_source", ShaderTextureType::TextureBuffer},
    },

    // transform feedback outputs
    {
        {"outVal", RenderDataType::Vector3Float},
    },

    // source
    R"(
      ${ GLSL_VERSION }$

      uniform isamplerBuffer t_source;
      uniform vec3 u_scale;
      uniform vec3 u_offset;
      out vec3 outVal;

      void main() {
        int base = gl_VertexID * 3;
        ivec3 v = ivec3(texelFetch(t_source, base).r,
                        texelFetch(t_source, base + 1).r,
                        texelFetch(t_source, base + 2).r);
        outVal = u_offset + vec3(v) * u_scale;
      }
)"};

} // namespace backend_openGL3
} // namespace render
} // namespace polyscope
