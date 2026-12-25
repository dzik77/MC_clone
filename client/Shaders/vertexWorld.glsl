#version 460 core
#include "scene.glsl"

// There is no vertex data. gl_VertexID says which corner of which face this is, and everything else
// comes from the two buffers. Face.hpp describes the bits.

out vec2 TexCoords;
flat out int TexLayer;
out vec3 WorldPosition;
out vec3 Light; // colour of the light that falls on this corner

layout(std430, binding = 0) readonly buffer SectionPositions {
    vec4 positions[];
};
layout(std430, binding = 1) readonly buffer Faces {
    uvec2 faces[];
};

uniform int waterLayer; // number of the texture of water

// The same table as in ChunkMesher.cpp: top left, top right, bottom right, bottom left
const vec3 FACE_CORNERS[32] = vec3[32](
    vec3(0, 1, 1), vec3(1, 1, 1), vec3(1, 0, 1), vec3(0, 0, 1), // forward
    vec3(1, 1, 0), vec3(0, 1, 0), vec3(0, 0, 0), vec3(1, 0, 0), // backward
    vec3(0, 1, 0), vec3(0, 1, 1), vec3(0, 0, 1), vec3(0, 0, 0), // left
    vec3(1, 1, 1), vec3(1, 1, 0), vec3(1, 0, 0), vec3(1, 0, 1), // right
    vec3(0, 1, 0), vec3(1, 1, 0), vec3(1, 1, 1), vec3(0, 1, 1), // up
    vec3(0, 0, 1), vec3(1, 0, 1), vec3(1, 0, 0), vec3(0, 0, 0), // down
    // The two diagonals of a plant, only in this table
    vec3(0.1, 1, 0.1), vec3(0.9, 1, 0.9), vec3(0.9, 0, 0.9), vec3(0.1, 0, 0.1),
    vec3(0.1, 1, 0.9), vec3(0.9, 1, 0.1), vec3(0.9, 0, 0.1), vec3(0.1, 0, 0.9)
);
// Sides are a little darker than the top, so that edges stay visible in flat light. Plants count as top.
const float SHADES[8] = float[8](0.86, 0.86, 0.76, 0.76, 1.0, 0.62, 0.95, 0.95);
const vec2 CORNER_UV[4] = vec2[4](vec2(0, 1), vec2(1, 1), vec2(1, 0), vec2(0, 0));

void main() {

    uint shape = faces[gl_VertexID >> 2].x;
    vec3 block = vec3(shape & 15u, (shape >> 4u) & 15u, (shape >> 8u) & 15u);
    uint direction = (shape >> 12u) & 7u;
    uvec4 occlusion = (uvec4(shape) >> uvec4(16u, 18u, 20u, 22u)) & 3u;

    // Every face is cut into two triangles from corner 0 to corner 2. When the shadow lies on the other
    // diagonal, the corners move on by one, which cuts the face the other way.
    uint corner = uint(gl_VertexID) & 3u;
    if (occlusion.x + occlusion.z < occlusion.y + occlusion.w) corner = (corner + 1u) & 3u;
    if ((shape >> 15u & 1u) == 1u) corner = 3u - corner; // seen from behind

    vec3 position = positions[gl_BaseInstance].xyz + block + FACE_CORNERS[direction * 4u + corner];
    TexLayer = int(shape >> 24u) - 1;
    if (TexLayer + 1 == waterLayer) {
        // The surface lies a little below the edge of the block and moves slowly. The sides reach up to it,
        // and the surface seen from below is the bottom of the block above.
        bool isSurface = direction == 4u || direction == 5u || FACE_CORNERS[direction * 4u + corner].y > 0.5;
        float wave = sin(position.x * 0.7 + cameraPosition.w * 1.1) + sin(position.z * 0.9 + cameraPosition.w * 0.8);
        if (isSurface) position.y -= 0.12 + 0.025 * wave;
    }
    WorldPosition = position;
    gl_Position = viewProjection * vec4(position, 1.0);

    TexCoords = CORNER_UV[corner];

    uint light = faces[gl_VertexID >> 2].y >> (corner * 8u);
    Light = lightColor(float(light >> 4u & 15u) / 15.0, float(light & 15u) / 15.0) * SHADES[direction] * (1.0 - 0.17 * float(occlusion[corner]));

}
