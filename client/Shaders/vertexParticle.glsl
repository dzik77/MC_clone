#version 460 core
#include "scene.glsl"

// Each particle is one entry in the buffer and becomes a square that faces the camera. See Particles.hpp.
struct Particle {
    vec4 place;  // w: size in blocks
    vec4 color;
    vec4 piece;  // corner in the texture, then its layer, -1 for a plain colour
    vec4 light;  // from the sky and from lamps, 0 to 1
};
layout(std430, binding = 5) readonly buffer Particles { Particle particles[]; };

out vec2 TexCoords;
flat out int TexLayer;
out vec3 Color;
out vec3 WorldPosition;

void main() {
    Particle particle = particles[gl_InstanceID];
    vec2 corner = vec2(gl_VertexID & 1, gl_VertexID >> 1);
    vec3 way = normalize(particle.place.xyz - cameraPosition.xyz);
    vec3 side = normalize(vec3(-way.z, 0.0, way.x) + vec3(1e-4)), up = cross(side, way);
    WorldPosition = particle.place.xyz + (side * (corner.x - 0.5) + up * (corner.y - 0.5)) * particle.place.w;
    gl_Position = viewProjection * vec4(WorldPosition, 1.0);
    TexCoords = particle.piece.xy + corner * (3.0 / 16.0);
    TexLayer = int(particle.piece.z);
    Color = particle.color.rgb * lightColor(particle.light.x, particle.light.y * lampsAt(WorldPosition));
}
