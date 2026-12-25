#version 460 core
#include "scene.glsl"
#include "faces.glsl"

// The land beyond the loaded columns: pillars of 2, 4 or 8 blocks. FarTerrainRenderer::createMesh
// describes the bits of a face. The fragment shader is that of the normal world.

out vec2 TexCoords;
flat out int TexLayer;
out vec3 WorldPosition;
out vec3 Light;

layout(std430, binding = 2) readonly buffer Tiles {
    ivec4 tiles[]; // x and z of the corner, blocks per cell
};
layout(std430, binding = 3) readonly buffer Faces {
    uvec2 faces[];
};

uniform sampler2D columnMap; // which columns are drawn as real blocks, see FarTerrainRenderer.hpp
uniform ivec2 mapCorner;
uniform int waterLayer;

void main() {

    uvec2 face = faces[gl_VertexID >> 2];
    ivec4 tile = tiles[gl_BaseInstance];
    ivec2 cell = ivec2(face.x & 31u, face.x >> 5u & 31u);
    uint direction = face.x >> 10u & 7u, corner = uint(gl_VertexID) & 3u;
    float step = float(tile.z), upper = float(face.y & 1023u), lower = float(face.y >> 10u & 1023u);
    vec3 unit = FACE_CORNERS[direction * 4u + corner];

    ivec2 block = tile.xy + cell * tile.z;
    ivec2 place = (block >> 4) - mapCorner;
    TexLayer = int(face.x >> 13u & 255u) - 1;
    bool isWater = TexLayer + 1 == waterLayer;
    float real = any(lessThan(place, ivec2(0))) || any(greaterThanEqual(place, textureSize(columnMap, 0))) ? 0.0 : texelFetch(columnMap, place, 0).r;
    if (real > (isWater ? 0.25 : 0.75)) { // real blocks are here
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        return;
    }

    // Long faces run along z on the left and right side, otherwise along x.
    float size = step * float((face.x >> 21u & 7u) + 1u);
    bool isAlongZ = direction == 2u || direction == 3u;
    vec3 position = vec3(float(block.x) + unit.x * (isAlongZ ? step : size), unit.y > 0.5 || direction == 4u ? upper : lower,
                         float(block.y) + unit.z * (isAlongZ ? size : step));
    if (isWater && position.y == upper) position.y -= 0.12;
    // Below the outermost real columns the land goes on a little deeper, so that nobody can look through
    // the gap where the two do not meet exactly.
    if (real > 0.25) position.y -= step + 3.0;
    WorldPosition = position;
    gl_Position = viewProjection * vec4(position, 1.0);

    TexCoords = CORNER_UV[corner] * vec2(size, direction == 4u ? step : upper - lower);
    Light = lightColor(1.0, 0.0) * SHADES[direction];

}
