#version 460 core

// There is no vertex data. gl_VertexID says which corner of which face this is, and everything else
// comes from the two buffers. Face.hpp describes the bits.

out vec2 TexCoords;
flat out int TexLayer;
out float AmbientOcclusion;
out vec3 WorldPosition;

layout(std430, binding = 0) readonly buffer SectionPositions {
    vec4 positions[];
};
layout(std430, binding = 1) readonly buffer Faces {
    uvec2 faces[];
};

uniform mat4 view;
uniform mat4 projection;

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
    WorldPosition = position;
    gl_Position = projection * view * vec4(position, 1.0);

    TexCoords = CORNER_UV[corner];
    TexLayer = int(shape >> 24u) - 1;
    AmbientOcclusion = float(occlusion[corner]);

}
