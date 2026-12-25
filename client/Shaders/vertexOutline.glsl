#version 460 core

// A cube around the block the player aims at: 24 vertices as lines, or 36 as triangles.

out vec3 Local;
uniform mat4 viewProjection;
uniform vec3 block;
uniform bool isSolid;

const ivec2 EDGES[12] = ivec2[12](ivec2(0, 1), ivec2(1, 3), ivec2(3, 2), ivec2(2, 0), ivec2(4, 5), ivec2(5, 7),
                                  ivec2(7, 6), ivec2(6, 4), ivec2(0, 4), ivec2(1, 5), ivec2(2, 6), ivec2(3, 7));
const int FACES[36] = int[36](4, 5, 7, 4, 7, 6, 1, 0, 2, 1, 2, 3, 0, 4, 6, 0, 6, 2, 5, 1, 3, 5, 3, 7, 6, 7, 3, 6, 3, 2, 0, 1, 5, 0, 5, 4);

void main() {
    int corner = isSolid ? FACES[gl_VertexID] : (gl_VertexID % 2 == 0 ? EDGES[gl_VertexID / 2].x : EDGES[gl_VertexID / 2].y);
    Local = vec3(corner & 1, corner >> 1 & 1, corner >> 2 & 1);
    gl_Position = viewProjection * vec4(block + (Local - 0.5) * 1.004 + 0.5, 1.0);
}
