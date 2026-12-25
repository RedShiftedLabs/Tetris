#version 450

layout(location = 0) in vec2 aPos;

layout(location = 0) out vec2 TexCoords;

void main() {
    gl_Position = vec4(aPos, 0.0, 1.0);
    // Flip V when sampling render targets under SDL_GPU's top-left texture origin.
    TexCoords = vec2(aPos.x * 0.5 + 0.5, 0.5 - aPos.y * 0.5);
}
