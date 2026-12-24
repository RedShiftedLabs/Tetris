#version 330 core

in vec2 TexCoords;
out vec4 FragColor;

uniform sampler2D sceneTexture;
uniform float threshold; // Brightness threshold (e.g., 0.70)

void main() {
  vec4 color = texture(sceneTexture, TexCoords);
  float lum = dot(color.rgb, vec3(0.2126, 0.7152, 0.0722));
  float peak = max(color.r, max(color.g, color.b));
  float chroma = peak - min(color.r, min(color.g, color.b));
  float energy = max(lum * 0.76, peak * (0.65 + 0.30 * chroma));
  float knee = 0.10;
  float weight = smoothstep(threshold - knee, threshold + knee, energy);

  FragColor = vec4(color.rgb * weight, 1.0);
}
