#version 460 core
#include "scene.glsl"

layout (location = 0) in vec3 aPos;
layout (location = 1) in vec2 aTexCoords;
layout (location = 2) in int packedData;

out vec2 TexCoords;
out float Shade;
out vec3 WorldPosition;

uniform mat4 model;
uniform mat4 partTransforms[6];

// +x, -x, +y, -y, +z, -z: the order in which EntityRenderer::addBox adds the faces
const vec3 FACE_NORMALS[6] = vec3[6](
    vec3(1, 0, 0), vec3(-1, 0, 0), vec3(0, 1, 0), vec3(0, -1, 0), vec3(0, 0, 1), vec3(0, 0, -1)
);

void main() {

    int part = packedData >> 3;
    // The part turns around its joint first, then the whole body is placed in the world.
    mat4 world = model * partTransforms[part];
    WorldPosition = (world * vec4(aPos, 1.0)).xyz;
    gl_Position = viewProjection * vec4(WorldPosition, 1.0);
    TexCoords = aTexCoords;

    // Light from above and a little from one side, so that the edges of the body stay visible.
    vec3 normal = normalize(mat3(world) * FACE_NORMALS[packedData & 7]);
    Shade = 0.8 + 0.2 * normal.y + 0.06 * abs(normal.x);

}
