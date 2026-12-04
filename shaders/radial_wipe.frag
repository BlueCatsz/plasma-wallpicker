#version 440
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float progress;
    float aspect;
    float softness;
};

layout(binding = 1) uniform sampler2D source;

void main() {
    vec4 tex = texture(source, qt_TexCoord0);
    vec2 p = qt_TexCoord0 - vec2(0.5, 0.5);
    p.x *= aspect;
    float s = max(softness, 0.0001);
    float maxR = length(vec2(0.5 * aspect, 0.5)) + s;
    float r = progress * maxR;
    float dist = length(p);
    float mask = 1.0 - smoothstep(r - s, r, dist);
    fragColor = tex * mask * qt_Opacity;
}
