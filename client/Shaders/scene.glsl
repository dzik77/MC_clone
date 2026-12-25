// Everything that is the same for all shaders in a frame. The struct SceneData in Scene.hpp has the same
// fields in the same order. Included after the #version line, see Shaders.cpp.
layout(std140, binding = 0) uniform Scene {
    mat4 viewProjection;
    mat4 directionOfPixel;   // from the screen to the direction that is seen there
    vec4 cameraPosition;     // w: seconds, for things that move by themselves
    vec4 skyLight;           // colour of the light from the sky. w: how many stars are visible
    vec4 lampLight;          // colour of lamps and torches. w: light that is there even in the deepest cave
    vec4 zenith;             // colour of the sky straight up. w: how cloudy it is
    vec4 horizon;            // w: strength of the red light at sunrise and sunset
    vec4 sunDirection;       // w: 1 if there is a sky at all
    vec4 fog;                // from, to, then how thick it is close by
    vec4 inside;             // colour of the water or lava the camera is in. w: how thick, 0 means in the air
    vec4 lamps;              // only in the quiet places. x, y: where the lights go out, z: how far, w: 1 if some flicker
};

float randomOf(vec2 p) { return fract(sin(dot(p, vec2(41.3, 289.1))) * 43758.5453); }

// How bright the lamps of one room are, 0 to 1. The rooms of the offices are 8 blocks long.
float lampsOfRoom(vec2 room) {
    float bright = 1.0, chance = randomOf(room);
    if (lamps.w > 0.0 && chance < 0.07) {
        // Slow noise: a lamp needs about a second to go out and come back. Never faster, no flashes.
        float time = cameraPosition.w * 0.8 + chance * 9000.0;
        float noise = mix(randomOf(vec2(floor(time), chance)), randomOf(vec2(floor(time) + 1.0, chance)), smoothstep(0.0, 1.0, fract(time)));
        bright = 0.12 + 0.88 * smoothstep(0.25, 0.55, noise);
    }
    if (lamps.z > 0.0) bright *= smoothstep(lamps.z * 0.45, lamps.z, distance((room + 0.5) * 8.0, lamps.xy));
    return bright;
}

// The same for any place. Between the middles of two rooms it goes smoothly from one to the other. The
// light in the meshes stays as it is, so nothing has to be built again when a lamp flickers.
float lampsAt(vec3 position) {
    if (lamps.w == 0.0 && lamps.z == 0.0) return 1.0;
    vec2 place = position.xz / 8.0 - 0.5, room = floor(place), between = smoothstep(0.25, 0.75, place - room);
    return mix(mix(lampsOfRoom(room), lampsOfRoom(room + vec2(1, 0)), between.x), mix(lampsOfRoom(room + vec2(0, 1)), lampsOfRoom(room + 1.0), between.x), between.y);
}

// 0 to 1 from the light level. Falls quickly near a lamp and slowly in the dark.
float brightnessOf(float level) { return pow(level, 1.7); }

vec3 lightColor(float sky, float lamps) {
    vec3 fromSky = skyLight.rgb * brightnessOf(sky);
    vec3 fromLamps = lampLight.rgb * brightnessOf(lamps);
    return lampLight.w + (1.0 - lampLight.w) * (fromSky + fromLamps * (1.0 - fromSky)); // never brighter than 1
}

// Without sun, moon and stars. The fog uses it as well: land far away fades into the sky behind it.
vec3 skyColor(vec3 direction) {
    float up = clamp(direction.y, 0.0, 1.0);
    vec3 color = mix(horizon.rgb, zenith.rgb, 1.0 - pow(1.0 - up, 3.0));
    float toSun = max(dot(direction, sunDirection.xyz), 0.0);
    color += horizon.w * vec3(0.95, 0.38, 0.10) * pow(toSun, 5.0) * pow(1.0 - up, 2.5) * 0.75;
    return color;
}

vec3 addFog(vec3 color, vec3 position) {
    vec3 way = position - cameraPosition.xyz;
    float distance = length(way);
    if (inside.w > 0.0) return mix(inside.rgb, color, exp(-distance * inside.w));
    // Measured on the ground, so that the bottom of a high mountain does not disappear before its summit.
    float amount = smoothstep(fog.x, fog.y, length(way.xz));
    amount = max(amount, 1.0 - exp(-distance * fog.z));
    return mix(color, skyColor(way / max(distance, 0.001)), amount);
}
