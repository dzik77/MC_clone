#version 460 core
#include "scene.glsl"

in vec2 TexCoords;
flat in int TexLayer;
in float Shade;
in vec3 WorldPosition;
out vec4 FragColor;

uniform sampler2DArray textureArray;
uniform ivec3 lastTinted;
uniform vec3 grassTint, foliageTint;
uniform vec2 light;     // from the sky and from lamps, 0 to 1
uniform bool isInHand; // then there is no fog in between

void main() {
    vec4 color = texture(textureArray, vec3(TexCoords, float(TexLayer)));
    if (color.a < 0.5) discard;
    if (TexLayer < lastTinted.y) color.rgb *= mix(vec3(1.0), TexLayer < lastTinted.x ? grassTint : foliageTint, clamp((color.a - 0.75) * 4.0, 0.0, 1.0));
    color.rgb *= Shade * lightColor(light.x, light.y * lampsAt(isInHand ? cameraPosition.xyz : WorldPosition));
    FragColor = vec4(isInHand ? color.rgb : addFog(color.rgb, WorldPosition), 1.0);
}
