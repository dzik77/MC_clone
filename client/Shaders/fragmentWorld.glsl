#version 460 core
#include "scene.glsl"

in vec2 TexCoords;
flat in int TexLayer;
in vec3 Light;
in vec3 WorldPosition;
out vec4 FragColor;

uniform sampler2DArray textureArray;
// Number of the last grey texture that is coloured like grass, leaves or water (see Textures.hpp)
uniform ivec3 lastTinted;
uniform bool isFar; // the land far away, where water has no ground to shine through
uniform sampler2DArray tintMap; // colours of grass, leaves and water, see WorldRenderer.hpp
const float BLOCKS_IN_TINT_MAP = 512.0 * 8.0;

void main() {

    vec2 place = TexCoords;
    bool isWater = TexLayer + 1 == lastTinted.z;
    if (isWater) place += vec2(0.03, 0.02) * floor(cameraPosition.w * 8.0) / 2.0; // drifts in small jumps, like pixels
    vec4 color = texture(textureArray, vec3(place, float(TexLayer)));
    if (color.a < 0.5) discard; // holes, for example between blades of grass

    if (TexLayer < lastTinted.z) {
        int kind = TexLayer < lastTinted.x ? 0 : TexLayer < lastTinted.y ? 1 : 2;
        vec3 tint = texture(tintMap, vec3(WorldPosition.xz / BLOCKS_IN_TINT_MAP, float(kind))).rgb;
        // An alpha of 0.75 means: leave the colour alone, this is the soil below the grass.
        float amount = kind == 2 ? 1.0 : clamp((color.a - 0.75) * 4.0, 0.0, 1.0);
        color.rgb *= mix(vec3(1.0), tint, amount);
        if (kind != 2) color.a = 1.0;
    }

    color.rgb *= Light;
    if (isWater) {
        // Seen at a flat angle, water mirrors the sky.
        vec3 way = normalize(WorldPosition - cameraPosition.xyz);
        float mirror = pow(1.0 - abs(way.y), 4.0) * sunDirection.w * step(inside.w, 0.0);
        color.rgb = mix(color.rgb, skyColor(vec3(way.x, abs(way.y), way.z)) * max(Light.g, 0.1), mirror * 0.65);
        color.a = mix(color.a, 0.95, mirror);
        // A flat look through the water would pass below the end of the loaded land, where there is no ground.
        // Long before that the water becomes dark and closed, exactly like the water of the land far away.
        float distance = length(WorldPosition.xz - cameraPosition.xz);
        float reach = distance + 60.0 * distance / max(cameraPosition.y - WorldPosition.y, 0.1);
        // Not for water above the eyes: seen from below, nothing but the sky is behind it.
        float closed = isFar ? 1.0 : cameraPosition.y < WorldPosition.y ? 0.0 : smoothstep(140.0, 440.0, reach);
        color = vec4(color.rgb * mix(1.0, color.a, closed), mix(color.a, 1.0, closed));
    }
    FragColor = vec4(addFog(color.rgb, WorldPosition), color.a);

}
