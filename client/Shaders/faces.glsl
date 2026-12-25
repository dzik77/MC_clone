// The corners of a face, for sections and for the land far away.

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
