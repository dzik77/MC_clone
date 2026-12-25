#version 460 core
#include "scene.glsl"
#include "faces.glsl"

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

void main() {

    uint shape = faces[gl_VertexID >> 2].x;
    vec3 block = vec3(shape & 15u, (shape >> 4u) & 15u, (shape >> 8u) & 15u);
    uint direction = (shape >> 12u) & 7u;
    uvec4 occlusion = (uvec4(shape) >> uvec4(16u, 18u, 20u, 22u)) & 3u;

    // A flat panel, for doors: these bits say at which side of the block it lies.
    uint side = direction;
    bool isPanel = false;
    if (direction >= 6u && (shape >> 16u & 255u) != 0u) {
        side = (shape >> 16u & 255u) - 1u;
        isPanel = true;
        occlusion = uvec4(0u);
    }

    // Every face is cut into two triangles from corner 0 to corner 2. When the shadow lies on the other
    // diagonal, the corners move on by one, which cuts the face the other way.
    uint corner = uint(gl_VertexID) & 3u;
    bool isWater = int(shape >> 24u) == waterLayer;
    if (occlusion.x + occlusion.z < occlusion.y + occlusion.w) corner = (corner + 1u) & 3u;
    if (!isWater && (shape >> 15u & 1u) == 1u) corner = 3u - corner; // seen from behind

    vec3 position = positions[gl_BaseInstance].xyz + block + FACE_CORNERS[side * 4u + corner];
    // A little inside its block. Exactly at the side, the wall next to an open door would cover it.
    if (isPanel) position -= 0.0625 * (side == 0u ? vec3(0, 0, 1) : side == 1u ? vec3(0, 0, -1) : side == 2u ? vec3(-1, 0, 0) : vec3(1, 0, 0));
    TexLayer = int(shape >> 24u) - 1;
    if (isWater) {
        // The surface lies a little below the edge of the block and moves slowly. The sides reach up to it,
        // and the surface seen from below is the bottom of the block above.
        bool isSurface = direction == 4u || direction == 5u || FACE_CORNERS[direction * 4u + corner].y > 0.5;
        float wave = sin(position.x * 0.7 + cameraPosition.w * 1.1) + sin(position.z * 0.9 + cameraPosition.w * 0.8);
        // Where water flows down a slope, each corner says how far. Below more water there is no surface at all.
        bool isFull = (shape >> 15u & 1u) == 1u;
        if (isSurface && !isFull) position.y -= 0.12 + 0.025 * wave + 0.25 * float(occlusion[corner]);
    }
    WorldPosition = position;
    gl_Position = viewProjection * vec4(position, 1.0);

    TexCoords = CORNER_UV[corner];

    uint light = faces[gl_VertexID >> 2].y >> (corner * 8u);
    Light = lightColor(float(light >> 4u & 15u) / 15.0, float(light & 15u) / 15.0 * lampsAt(position)) * SHADES[side] * (isWater ? 1.0 : 1.0 - 0.17 * float(occlusion[corner]));

}
