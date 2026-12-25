#version 460 core
#include "scene.glsl"

// One triangle that covers the whole screen, as far away as possible.
out vec3 Direction;

void main() {
    vec2 corner = vec2((gl_VertexID & 1) * 4 - 1, (gl_VertexID >> 1) * 4 - 1);
    gl_Position = vec4(corner, 0.0, 1.0); // 0 is infinitely far away, 1 right in front of the camera
    vec4 far = directionOfPixel * vec4(corner, 1.0, 1.0);
    Direction = far.xyz / far.w;
}
