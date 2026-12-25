#version 460 core
#include "scene.glsl"

in vec3 Direction;
out vec4 FragColor;

float random(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }

// Clouds are flat boxes on a grid, a square is either cloud or not.
float cloudAt(vec2 place) {
    vec2 cell = floor(place / 12.0);
    float big = random(floor(cell / 5.0)), small = random(cell);
    vec2 soft = fract(cell / 5.0);
    float next = mix(mix(big, random(floor(cell / 5.0) + vec2(1, 0)), soft.x), mix(random(floor(cell / 5.0) + vec2(0, 1)), random(floor(cell / 5.0) + 1.0), soft.x), soft.y);
    return step(1.0 - mix(0.36, 0.85, zenith.w), next * 0.9 + small * 0.1);
}

void main() {
    if (inside.w > 0.0) { FragColor = vec4(inside.rgb, 1.0); return; }
    vec3 direction = normalize(Direction);
    vec3 color = skyColor(direction);
    // Below the end of the land nothing should be seen. Through water one can look past the last loaded
    // ground, and there it has to be dark like the deep sea. fog.y is where the land ends.
    float below = -direction.y - max(cameraPosition.y - 100.0, 0.0) / fog.y;
    color *= 1.0 - 0.9 * smoothstep(0.0, 0.05, below);
    if (sunDirection.w < 0.5) { FragColor = vec4(color, 1.0); return; }

    // Sun and moon are squares, on opposite sides. A square around an axis: how far the direction is away
    // from it along two others.
    vec3 sun = sunDirection.xyz;
    vec3 side = vec3(0.0, 0.0, 1.0), above = normalize(cross(side, sun));
    vec2 onSky = vec2(dot(direction, side), dot(direction, above));
    float size = max(abs(onSky.x), abs(onSky.y));
    float clear = 1.0 - 0.9 * smoothstep(0.3, 1.0, zenith.w);
    float visible = smoothstep(-0.06, 0.02, direction.y) * clear;
    if (dot(direction, sun) > 0.0) {
        color = mix(color, vec3(1.0, 0.96, 0.80), step(size, 0.045) * visible);
        color += vec3(1.0, 0.8, 0.5) * exp(-length(onSky) * 9.0) * 0.28 * visible * (1.0 - skyLight.w);
    } else {
        // The moon has a few darker squares.
        vec2 pixel = floor(onSky / 0.0085);
        float spots = 0.82 + 0.18 * step(0.35, random(pixel));
        color = mix(color, vec3(0.85, 0.88, 0.96) * spots, step(size, 0.034) * visible);
        // Stars turn with the sky.
        vec2 grid = vec2(atan(dot(direction, above), dot(direction, -sun)), onSky.x) * 90.0;
        vec2 cell = floor(grid), inCell = abs(fract(grid) - 0.5);
        float brightness = random(cell + 7.0);
        float star = step(0.985, random(cell)) * step(max(inCell.x, inCell.y), 0.10 + 0.14 * brightness);
        color += star * skyLight.w * visible * (0.35 + 0.65 * brightness) * step(0.034, size);
    }
    if (dot(direction, sun) > 0.0 && skyLight.w > 0.0) {
        vec2 grid = vec2(atan(dot(direction, above), dot(direction, sun)), onSky.x) * 90.0;
        vec2 cell = floor(grid) + 500.0, inCell = abs(fract(grid) - 0.5);
        float brightness = random(cell + 7.0);
        color += step(0.985, random(cell)) * step(max(inCell.x, inCell.y), 0.10 + 0.14 * brightness) * skyLight.w * visible * (0.35 + 0.65 * brightness) * step(0.05, size);
    }

    if (direction.y > 0.02) {
        // The clouds drift slowly and fade out towards the horizon.
        float height = max(560.0 - cameraPosition.y, 60.0);
        vec2 place = cameraPosition.xz + direction.xz / direction.y * height + vec2(cameraPosition.w * 1.5, 0.0);
        float fade = smoothstep(0.02, 0.2, direction.y);
        vec3 cloud = mix(horizon.rgb, vec3(1.0), 0.55) * (0.35 + 0.65 * skyLight.rgb) * mix(1.0, 0.72, zenith.w);
        color = mix(color, cloud, cloudAt(place) * fade * mix(0.55, 0.9, zenith.w));
    }
    FragColor = vec4(color, 1.0);
}
