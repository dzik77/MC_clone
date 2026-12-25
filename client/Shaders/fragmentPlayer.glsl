#version 460 core
#include "scene.glsl"

in vec2 TexCoords;
in float Shade;
in vec3 WorldPosition;
out vec4 FragColor;

uniform sampler2D skin;
uniform vec3 tint;  // red after a hit
uniform vec2 light; // from the sky and from lamps, 0 to 1

void main() {
    vec4 color = texture(skin, TexCoords);
    if (color.a < 0.5) discard;
    FragColor = vec4(addFog(color.rgb * Shade * tint * lightColor(light.x, light.y * lampsAt(WorldPosition)), WorldPosition), 1.0);
}
