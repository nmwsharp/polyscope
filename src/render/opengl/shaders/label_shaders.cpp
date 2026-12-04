// Copyright 2017-2023, Nicholas Sharp and the Polyscope contributors. https://polyscope.run

#include "polyscope/render/opengl/shaders/label_shaders.h"

namespace polyscope {
namespace render {
namespace backend_openGL3 {

// clang-format off

// Each label is one point, with a world position and an integer value. The geometry shader expands it to a quad
// (centered on the projected position, with a fixed size in pixels) covering all the digits, and the fragment shader
// works out which digit it is in and samples a glyph atlas (see digit_atlas_defs.h) to draw it.

const ShaderStageSpecification INTEGER_LABEL_VERT_SHADER = {

    ShaderStageType::Vertex,

    // uniforms
    {
        {"u_modelView", RenderDataType::Matrix44Float},
    }, 

    // attributes
    {
        {"a_position", RenderDataType::Vector3Float},
    },

    {}, // textures

    // source
R"(
        ${ GLSL_VERSION }$

        in vec3 a_position;
        uniform mat4 u_modelView;
        flat out int a_valueToGeom;

        ${ VERT_DECLARATIONS }$

        void main()
        {
            gl_Position = u_modelView * vec4(a_position, 1.0);

            // (a rule must set a_valueToGeom)
            ${ VERT_ASSIGNMENTS }$
        }
)"
};

const ShaderStageSpecification INTEGER_LABEL_GEOM_SHADER = {
    
    ShaderStageType::Geometry,
    
    // uniforms
    {
        {"u_projMatrix", RenderDataType::Matrix44Float},
        {"u_viewportSize", RenderDataType::Vector2Float},
        {"u_glyphSize", RenderDataType::Vector2Float},
        {"u_padding", RenderDataType::Float},
        {"u_depthOffset", RenderDataType::Float},
        {"u_labelDepthOffset", RenderDataType::Float},
    }, 

    {}, // attributes
    {}, // textures

    // source
R"(
        ${ GLSL_VERSION }$

        layout(points) in;
        layout(triangle_strip, max_vertices=4) out;
        flat in int a_valueToGeom[];
        uniform mat4 u_projMatrix;
        uniform vec2 u_viewportSize; // size in pixels of the viewport being drawn to
        uniform vec2 u_glyphSize;    // size in pixels of one digit
        uniform float u_padding;     // extra space in pixels around the digits, for the background
        uniform float u_depthOffset; // moves labels this far towards the camera (in view space)
        uniform float u_labelDepthOffset; // moves labels this many label heights towards the camera

        out vec2 uvToFrag;
        flat out int valueToFrag;
        flat out int digitCountToFrag;
        flat out vec3 cullPosToFrag; // view space position of the label, for culling it as a whole

        void main() {
           
            // the number of characters to draw, including a sign
            int value = a_valueToGeom[0];
            uint mag = (value < 0) ? (uint(-(value + 1)) + 1u) : uint(value);
            int nDigits = 1;
            for (uint m = mag; m >= 10u; m /= 10u) nDigits++;
            int nChars = nDigits + ((value < 0) ? 1 : 0);

            // how big a label is in the world, at this depth (works for both perspective and orthographic, as the w
            // coordinate is the distance for perspective and 1 for orthographic)
            vec4 viewPos = gl_in[0].gl_Position;
            float worldPerPixel = (u_projMatrix * viewPos).w * 2. / (u_projMatrix[1][1] * u_viewportSize.y);

            vec4 center = u_projMatrix * viewPos;
            if (center.w <= 0.) return; // behind the camera

            // The label is drawn at the true screen position of its point, but its depth is moved towards the camera.
            // (Moving the point itself would also shift it on the screen, away from the center of the view.)
            viewPos.z += u_depthOffset + u_labelDepthOffset * u_glyphSize.y * worldPerPixel;
            vec4 depthPos = u_projMatrix * viewPos;
            // (the depth after the divide by w is the offset one)
            float clipZ = (depthPos.w > 0.) ? (depthPos.z / depthPos.w) * center.w : center.z;

            // half the size of the quad in clip space
            vec2 halfSizePx = 0.5 * vec2(float(nChars) * u_glyphSize.x, u_glyphSize.y) + vec2(u_padding);
            vec2 halfSizeNdc = 2. * halfSizePx / u_viewportSize;

            // skip labels which are completely outside the view
            vec2 ndc = center.xy / center.w;
            if (any(greaterThan(abs(ndc), vec2(1.) + halfSizeNdc)) || abs(center.z) > center.w) return;

            vec4 dx = vec4(halfSizeNdc.x * center.w, 0., 0., 0.);
            vec4 dy = vec4(0., halfSizeNdc.y * center.w, 0., 0.);

            valueToFrag = value;
            digitCountToFrag = nDigits;
            cullPosToFrag = gl_in[0].gl_Position.xyz;
            float n = float(nChars);

            // (u is in units of digits, and v is 0 at the top of the digits and 1 at the bottom, like the rows of the
            // atlas. Both go outside [0,1] in the padding.)
            vec2 pad = u_padding / u_glyphSize;
            center.z = clipZ;
            uvToFrag = vec2(-pad.x, 1. + pad.y);    gl_Position = center - dx - dy; EmitVertex();
            uvToFrag = vec2(n + pad.x, 1. + pad.y); gl_Position = center + dx - dy; EmitVertex();
            uvToFrag = vec2(-pad.x, -pad.y);        gl_Position = center - dx + dy; EmitVertex();
            uvToFrag = vec2(n + pad.x, -pad.y);     gl_Position = center + dx + dy; EmitVertex();
    
            EndPrimitive();
        }

)"
};

const ShaderStageSpecification INTEGER_LABEL_FRAG_SHADER = {
    
    ShaderStageType::Fragment,
    
    // uniforms
    {
        {"u_color", RenderDataType::Vector4Float},
        {"u_backgroundColor", RenderDataType::Vector4Float},
        {"u_glyphSize", RenderDataType::Vector2Float},
        {"u_padding", RenderDataType::Float},
        {"u_numGlyphs", RenderDataType::Float},
        {"u_sdfPixelScale", RenderDataType::Float},
    }, 

    {}, // attributes
    
    // textures 
    {
        {"t_glyphs", ShaderTextureType::Texture2D},
    },
 
    // source
R"(
        ${ GLSL_VERSION }$

        in vec2 uvToFrag;
        flat in int valueToFrag;
        flat in int digitCountToFrag;
        flat in vec3 cullPosToFrag;
        uniform vec4 u_color;
        uniform vec4 u_backgroundColor;
        uniform vec2 u_glyphSize;
        uniform float u_padding;
        uniform float u_numGlyphs;      // how many glyphs are in the atlas
        uniform float u_sdfPixelScale;  // converts atlas SDF texel values (centered at .5) to distance in screen pixels
        uniform sampler2D t_glyphs;
        layout(location = 0) out vec4 outputF;

        ${ FRAG_DECLARATIONS }$

        void main()
        {
           
           float depth = gl_FragCoord.z;
           ${ GLOBAL_FRAGMENT_FILTER_PREP }$
           ${ GLOBAL_FRAGMENT_FILTER }$

           // Are we on top of the digits, or just in the background padding?
           int nChars = digitCountToFrag + ((valueToFrag < 0) ? 1 : 0);
           bool onDigits = uvToFrag.x >= 0. && uvToFrag.x < float(nChars) && uvToFrag.y >= 0. && uvToFrag.y <= 1.;

           float glyphAlpha = 0.;
           if (onDigits) {
             // Which character of the label are we in? Glyphs 0-9 are digits, and 10 is the minus sign.
             int charInd = int(floor(uvToFrag.x));
             bool hasSign = valueToFrag < 0;
             int glyphInd = 10;
             if (!(hasSign && charInd == 0)) {
               int digitInd = charInd - (hasSign ? 1 : 0); // counting from the left
               uint mag = (valueToFrag < 0) ? (uint(-(valueToFrag + 1)) + 1u) : uint(valueToFrag);
               for (int i = 0; i < digitCountToFrag - 1 - digitInd; i++) mag /= 10u;
               glyphInd = int(mag % 10u);
             }

             // Look up the glyph
             vec2 atlasCoord = vec2((float(glyphInd) + fract(uvToFrag.x)) / u_numGlyphs, uvToFrag.y);
             float sdf = (texture(t_glyphs, atlasCoord).r - 0.5) * u_sdfPixelScale;
             glyphAlpha = clamp(sdf + 0.5, 0., 1.) * u_color.a;
           }

           // The background is a rounded rectangle, find how much of this pixel it covers from the distance to its edge
           vec2 halfSizePx = 0.5 * vec2(float(nChars) * u_glyphSize.x, u_glyphSize.y) + vec2(u_padding);
           vec2 fromCenterPx = (uvToFrag - vec2(0.5 * float(nChars), 0.5)) * u_glyphSize;
           float cornerRadius = 1.25 * u_padding;
           vec2 cornerDist = abs(fromCenterPx) - (halfSizePx - vec2(cornerRadius));
           float edgeDist = length(max(cornerDist, 0.)) + min(max(cornerDist.x, cornerDist.y), 0.) - cornerRadius;
           float backgroundAlpha = u_backgroundColor.a * clamp(0.5 - edgeDist, 0., 1.);

           // Composite the digits over the background
           float alphaOut = glyphAlpha + backgroundAlpha * (1. - glyphAlpha);
           if (alphaOut <= 0.) discard;

           // Each color goes through the INVERSE_TONEMAP rule separately, so the hook is pasted in twice, each time in its
           // own block so the rule's local variables do not clash. This assumes that rule is the only one which adds to
           // the hook for this program (rules which declare litColor themselves, like the lighting ones, cannot be used).
           vec3 litColor = u_color.rgb;
           { ${ GENERATE_LIT_COLOR }$ }
           vec3 glyphColor = litColor;
           litColor = u_backgroundColor.rgb;
           { ${ GENERATE_LIT_COLOR }$ }
           vec3 backgroundColor = litColor;

           litColor = glyphColor * glyphAlpha + backgroundColor * backgroundAlpha * (1. - glyphAlpha); // premultiplied
           float alphaBeforeTransparency = alphaOut;
           ${ GENERATE_ALPHA }$
           litColor *= alphaOut / alphaBeforeTransparency;

           // Write output
           outputF = vec4(litColor, alphaOut);
        }
)"
};

// The value of each label comes from a rule, either from an attribute buffer or from the index of the point
const ShaderReplacementRule INTEGER_LABEL_VALUE_FROM_BUFFER (
    /* rule name */ "INTEGER_LABEL_VALUE_FROM_BUFFER",
    { /* replacement sources */
      {"VERT_DECLARATIONS", R"(
          in int a_value;
        )"},
      {"VERT_ASSIGNMENTS", R"(
          a_valueToGeom = a_value;
        )"},
    },
    /* uniforms */ {},
    /* attributes */ {
      {"a_value", RenderDataType::Int},
    },
    /* textures */ {}
);

const ShaderReplacementRule INTEGER_LABEL_VALUE_FROM_VERTEX_ID (
    /* rule name */ "INTEGER_LABEL_VALUE_FROM_VERTEX_ID",
    { /* replacement sources */
      {"VERT_ASSIGNMENTS", R"(
          a_valueToGeom = gl_VertexID;
        )"},
    },
    /* uniforms */ {},
    /* attributes */ {},
    /* textures */ {}
);

// Slice planes cull each label as a whole, based on the position of its point (rather than the position of each
// fragment of the label)
const ShaderReplacementRule INTEGER_LABEL_CULLPOS (
    /* rule name */ "INTEGER_LABEL_CULLPOS",
    { /* replacement sources */
      {"GLOBAL_FRAGMENT_FILTER_PREP", R"(
          vec3 cullPos = cullPosToFrag;
        )"},
    },
    /* uniforms */ {},
    /* attributes */ {},
    /* textures */ {}
);

// clang-format on

} // namespace backend_openGL3
} // namespace render
} // namespace polyscope
