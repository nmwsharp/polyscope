// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run

#pragma once

#include "polyscope/render/opengl/gl_shaders.h"

namespace polyscope {
namespace render {
namespace backend_openGL3 {

extern const ShaderStageSpecification GATHER_INDEXED_BUFFER_VERT_SHADER;
extern const ShaderStageSpecification COMPUTE_POLYGON_NORMALS_CSR_VERT_SHADER;
extern const ShaderStageSpecification AVERAGE_INDEXED_CSR_VEC3_VERT_SHADER;
extern const ShaderStageSpecification AVERAGE_INDEXED_PAIRS_VEC3_VERT_SHADER;
extern const ShaderStageSpecification FILL_LINEAR_UVEC2_VERT_SHADER;
extern const ShaderStageSpecification AFFINE_IVEC3_TO_VEC3_VERT_SHADER;

} // namespace backend_openGL3
} // namespace render
} // namespace polyscope
