#version 460 core
#include "scene.glsl"

// Rain and snow. There is no data for the drops: each one has a random place in a box that travels with
// the camera, and falls through it again and again. A drop below a roof is left out.
out vec2 Corner;
flat out float Kind; // 0 rain, 1 snow

uniform sampler2D roofs;     // the height that rain reaches, for the 64x64 blocks around the camera
uniform vec2 roofsCorner;    // the place of the first one
uniform sampler2D climate;   // 0: no rain, 0.5: rain, 1: snow

float random(float n) { return fract(sin(n * 78.233) * 43758.5453); }

void main() {
    float drop = float(gl_InstanceID);
    const vec3 BOX = vec3(44.0, 26.0, 44.0);
    vec2 place = vec2(random(drop + 0.1), random(drop + 0.7)) * BOX.xz;
    vec2 center = cameraPosition.xz;
    place = mod(place - center, BOX.xz) - BOX.xz * 0.5 + center;

    ivec2 cell = ivec2(floor(place) - roofsCorner);
    bool isKnown = all(greaterThanEqual(cell, ivec2(0))) && all(lessThan(cell, ivec2(64)));
    float kind = isKnown ? texelFetch(climate, cell, 0).r : 0.0;
    Kind = step(0.75, kind);

    float speed = mix(19.0 + 5.0 * random(drop + 0.3), 2.2 + random(drop + 0.3), Kind);
    float height = mod(random(drop + 0.5) * BOX.y - cameraPosition.w * speed - cameraPosition.y, BOX.y) - BOX.y * 0.5 + cameraPosition.y;
    vec3 position = vec3(place.x, height, place.y);
    if (Kind > 0.5) position.xz += 0.35 * sin(vec2(1.3, 1.7) * cameraPosition.w + drop);

    vec2 corner = vec2(gl_VertexID & 1, gl_VertexID >> 1);
    vec3 way = position - cameraPosition.xyz;
    vec3 side = normalize(vec3(-way.z, 0.0, way.x) + vec3(1e-4));
    vec2 size = Kind > 0.5 ? vec2(0.07) : vec2(0.022, 0.75);
    position += side * (corner.x - 0.5) * size.x + vec3(0.0, corner.y * size.y, 0.0);
    Corner = corner;

    bool isHidden = !isKnown || kind < 0.25 || height < texelFetch(roofs, cell, 0).r;
    gl_Position = isHidden ? vec4(2.0, 2.0, 2.0, 1.0) : viewProjection * vec4(position, 1.0);
}
