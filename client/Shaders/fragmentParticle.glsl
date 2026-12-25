#version 460 core
#include "scene.glsl"

in vec2 TexCoords;
flat in int TexLayer;
in vec3 Color;
in vec3 WorldPosition;
out vec4 FragColor;

uniform sampler2DArray textureArray;

void main() {
    vec4 color = TexLayer < 0 ? vec4(1.0) : textureLod(textureArray, vec3(TexCoords, float(TexLayer)), 0.0);
    if (color.a < 0.5) discard; // holes in leaves
    FragColor = vec4(addFog(color.rgb * Color, WorldPosition), 1.0);
}
