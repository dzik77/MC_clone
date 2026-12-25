#version 460 core

in vec3 Local;
out vec4 FragColor;
uniform bool isSolid;
uniform float progress; // of breaking the block, 0 to 1

void main() {
    if (!isSolid) {
        FragColor = vec4(0.0, 0.0, 0.0, 0.55);
        return;
    }
    // More and more of the 16x16x16 grains turn dark, starting from random seeds that grow together.
    vec3 grain = floor(clamp(Local, 0.001, 0.999) * 16.0);
    float coarse = fract(sin(dot(floor(grain / 3.0), vec3(12.9898, 78.233, 37.719))) * 43758.5453);
    float fine = fract(sin(dot(grain, vec3(39.346, 11.135, 83.155))) * 43758.5453);
    if (coarse * 0.65 + fine * 0.35 > progress * 0.8) discard;
    FragColor = vec4(0.05, 0.04, 0.04, 0.55);
}
