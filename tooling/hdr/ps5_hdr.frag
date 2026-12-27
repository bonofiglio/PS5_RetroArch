#version 310 es
#extension GL_GOOGLE_include_directive : require
// SPDX-License-Identifier: GPL-3.0-or-later
precision highp float;
layout(location = 0) in vec2 vTexCoord;
layout(location = 0) out vec4 FragColor;
layout(set = 0, binding = 2) uniform highp sampler2D Source;

#include "hdr_common.glsl"

void main()
{
    vec4 source = texture(Source, vTexCoord);
    vec3 linear = source.rgb;
    if (settings.inverse_tonemap > 0.0)
        linear = InverseTonemap(linear);

    // The inverse Reinhard shoulder can exceed the configured peak. Limit
    // in linear BT.2020 before PQ. Expanded gamut can also go below zero.
    vec3 rec2020 = linear * (settings.expand_gamut > 0.0 ? kExpanded709to2020 : k709to2020);
    vec3 normalized = NormalizeHDRSceneValue(rec2020);
    float peak = settings.max_nits / kMaxNitsFor2084;
    FragColor = vec4(LinearToST2084(clamp(normalized, 0.0, peak)), source.a);
}
