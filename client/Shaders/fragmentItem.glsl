#version 460 core

in vec2 TexCoords;
flat in int TexLayer;
in float Shade;
out vec4 FragColor;

uniform sampler2DArray textureArray;
uniform ivec3 lastTinted;
uniform vec3 grassTint, foliageTint;
uniform float brightness;

void main() {
    vec4 color = texture(textureArray, vec3(TexCoords, float(TexLayer)));
    if (color.a < 0.5) discard;
    if (TexLayer < lastTinted.y) color.rgb *= mix(vec3(1.0), TexLayer < lastTinted.x ? grassTint : foliageTint, clamp((color.a - 0.75) * 4.0, 0.0, 1.0));
    FragColor = vec4(color.rgb * Shade * brightness, 1.0);
}
