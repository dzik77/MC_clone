#version 460 core
#include "scene.glsl"

in vec2 Corner;
flat in float Kind;
out vec4 FragColor;

void main() {
    vec3 color = mix(vec3(0.62, 0.72, 0.88), vec3(1.0), Kind) * lightColor(1.0, 0.0);
    FragColor = vec4(color, Kind > 0.5 ? 0.9 : 0.38 * sin(Corner.y * 3.14159));
}
