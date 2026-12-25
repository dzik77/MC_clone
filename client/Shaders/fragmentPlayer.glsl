#version 460 core

in vec2 TexCoords;
in float Shade;
out vec4 FragColor;

uniform sampler2D skin;
uniform vec3 tint; // time of day, and red after a hit

void main() {
    vec4 color = texture(skin, TexCoords);
    if (color.a < 0.5) discard;
    FragColor = vec4(color.rgb * Shade * tint, 1.0);
}
