#version 440
layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float itemWidth;
    float itemHeight;
    float radius;
};

layout(binding = 1) uniform sampler2D source;

void main() {
    vec4 tex = texture(source, qt_TexCoord0);
    vec2 size = vec2(itemWidth, itemHeight);
    float r = min(radius, min(size.x, size.y) * 0.5);
    vec2 pos = qt_TexCoord0 * size - size * 0.5;
    vec2 halfSize = size * 0.5 - vec2(r);
    vec2 q = abs(pos) - halfSize;
    float dist = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
    float alpha = 1.0 - smoothstep(-0.75, 0.75, dist);
    fragColor = tex * alpha * qt_Opacity;
}
