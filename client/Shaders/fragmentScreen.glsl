#version 460 core

// The finished picture, as if it had been filmed long ago: a little grain, faded colours, dark corners.
// Only used in the quiet places.

out vec4 FragColor;

uniform sampler2D picture;
uniform float seconds;

float random(vec3 p) { return fract(sin(dot(p, vec3(12.9898, 78.233, 37.719))) * 43758.5453); }

void main() {
    vec2 size = vec2(textureSize(picture, 0));
    vec3 color = texelFetch(picture, ivec2(gl_FragCoord.xy), 0).rgb;
    color = mix(vec3(dot(color, vec3(0.30, 0.59, 0.11))), color, 0.74);
    // The same pattern stays for a twelfth of a second. It is too weak to flicker.
    float grain = random(vec3(floor(gl_FragCoord.xy / max(size.y / 540.0, 1.0)), floor(seconds * 12.0))) - 0.5;
    color += grain * 0.05;
    vec2 fromMiddle = gl_FragCoord.xy / size - 0.5;
    color *= 1.0 - 0.75 * smoothstep(0.35, 0.85, length(fromMiddle));
    FragColor = vec4(color, 1.0);
}
