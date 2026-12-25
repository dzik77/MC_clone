#version 460 core

// Blocks and items outside the world grid: in the hand or lying on the ground. There is no vertex
// data, gl_VertexID counts through the corners of a cube from 0 to 1.

out vec2 TexCoords;
flat out int TexLayer;
out float Shade;
out vec3 WorldPosition;

uniform mat4 camera, model;
uniform ivec3 layers;  // side, top, bottom
uniform bool isFlat;   // a single upright picture instead of a cube

const vec3 CORNERS[24] = vec3[24](
    vec3(0, 1, 1), vec3(1, 1, 1), vec3(1, 0, 1), vec3(0, 0, 1),
    vec3(1, 1, 0), vec3(0, 1, 0), vec3(0, 0, 0), vec3(1, 0, 0),
    vec3(0, 1, 0), vec3(0, 1, 1), vec3(0, 0, 1), vec3(0, 0, 0),
    vec3(1, 1, 1), vec3(1, 1, 0), vec3(1, 0, 0), vec3(1, 0, 1),
    vec3(0, 1, 0), vec3(1, 1, 0), vec3(1, 1, 1), vec3(0, 1, 1),
    vec3(0, 0, 1), vec3(1, 0, 1), vec3(1, 0, 0), vec3(0, 0, 0)
);
const vec2 UV[4] = vec2[4](vec2(0, 1), vec2(1, 1), vec2(1, 0), vec2(0, 0));
const int ORDER[6] = int[6](0, 3, 2, 0, 2, 1);
const float SHADES[6] = float[6](0.85, 0.85, 0.72, 0.72, 1.0, 0.6);

void main() {
    int face = gl_VertexID / 6, corner = ORDER[gl_VertexID % 6];
    vec3 position = CORNERS[face * 4 + corner];
    if (isFlat) position.z = 0.5; // both sides of the cube fall together into one picture
    WorldPosition = (model * vec4(position, 1.0)).xyz;
    gl_Position = camera * vec4(WorldPosition, 1.0);
    TexCoords = UV[corner];
    if (isFlat && face == 1) TexCoords.x = 1.0 - TexCoords.x;
    TexLayer = (face == 4 ? layers.y : face == 5 ? layers.z : layers.x) - 1;
    Shade = isFlat ? 1.0 : SHADES[face];
}
