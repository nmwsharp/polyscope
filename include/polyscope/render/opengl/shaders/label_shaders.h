// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run

#pragma once

#include "polyscope/render/opengl/gl_shaders.h"

namespace polyscope {
namespace render {
namespace backend_openGL3 {

// Draws integer labels, with one point per label expanded in to a screen-aligned quad
extern const ShaderStageSpecification INTEGER_LABEL_VERT_SHADER;
extern const ShaderStageSpecification INTEGER_LABEL_GEOM_SHADER;
extern const ShaderStageSpecification INTEGER_LABEL_FRAG_SHADER;

// Rules for where the value of each label comes from (every label program needs exactly one of these)
extern const ShaderReplacementRule INTEGER_LABEL_VALUE_FROM_BUFFER;
extern const ShaderReplacementRule INTEGER_LABEL_VALUE_FROM_VERTEX_ID;

// Defines the position used to cull labels with slice planes
extern const ShaderReplacementRule INTEGER_LABEL_CULLPOS;

} // namespace backend_openGL3
} // namespace render
} // namespace polyscope
