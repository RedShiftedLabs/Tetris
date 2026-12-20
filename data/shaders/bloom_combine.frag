#version 330 core

in vec2 TexCoords;
out vec4 FragColor;

uniform sampler2D sceneTexture;
uniform sampler2D bloomTexture;
uniform float bloomIntensity; // e.g., 0.5

void main() {
    vec3 scene = texture(sceneTexture, TexCoords).rgb;
    vec3 bloom = texture(bloomTexture, TexCoords).rgb;
    FragColor = vec4(scene + bloom * bloomIntensity, 1.0);
}
