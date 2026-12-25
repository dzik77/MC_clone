#version 460 core

in vec2 TexCoords;
flat in int TexLayer;
in float AmbientOcclusion;
in vec3 WorldPosition;
out vec4 FragColor;

uniform sampler2DArray textureArray;
// Number of the last grey texture that is coloured like grass, leaves or water (see Textures.hpp)
uniform ivec3 lastTinted;
uniform sampler2DArray tintMap; // colours of grass, leaves and water, see WorldRenderer.hpp
const float BLOCKS_IN_TINT_MAP = 512.0 * 8.0;
uniform float brightness; // of the time of day

void main() {

    vec4 color = texture(textureArray, vec3(TexCoords, float(TexLayer)));
    if (color.a < 0.5) discard; // holes, for example between blades of grass

    if (TexLayer < lastTinted.z) {
        int kind = TexLayer < lastTinted.x ? 0 : TexLayer < lastTinted.y ? 1 : 2;
        vec3 tint = texture(tintMap, vec3(WorldPosition.xz / BLOCKS_IN_TINT_MAP, float(kind))).rgb;
        // An alpha of 0.75 means: leave the colour alone, this is the soil below the grass.
        float amount = kind == 2 ? 1.0 : clamp((color.a - 0.75) * 4.0, 0.0, 1.0);
        color.rgb *= mix(vec3(1.0), tint, amount);
        if (kind != 2) color.a = 1.0;
    }

    color.rgb *= (1.0 - AmbientOcclusion * 0.2) * brightness;
    FragColor = color;

}
