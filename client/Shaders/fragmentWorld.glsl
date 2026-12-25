#version 460 core

in vec2 TexCoords;
flat in int TexLayer;
in float AmbientOcclusion;
out vec4 FragColor;

uniform sampler2DArray textureArray;
// Number of the last grey texture that is coloured like grass, leaves or water (see Textures.hpp)
uniform ivec3 lastTinted;
uniform vec3 grassTint, foliageTint, waterTint;
uniform float brightness; // of the time of day

void main() {

    vec4 color = texture(textureArray, vec3(TexCoords, float(TexLayer)));
    if (color.a < 0.5) discard; // holes, for example between blades of grass

    if (TexLayer < lastTinted.y) {
        // An alpha of 0.75 means: leave the colour alone, this is the soil below the grass.
        float amount = clamp((color.a - 0.75) * 4.0, 0.0, 1.0);
        color.rgb *= mix(vec3(1.0), TexLayer < lastTinted.x ? grassTint : foliageTint, amount);
        color.a = 1.0;
    } else if (TexLayer < lastTinted.z) {
        color.rgb *= waterTint;
    }

    color.rgb *= (1.0 - AmbientOcclusion * 0.2) * brightness;
    FragColor = color;

}
