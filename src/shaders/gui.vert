#version 450
layout(set=0,binding=0,std430) readonly buffer Scene { uint words[]; };
layout(push_constant) uniform Window { vec2 size; };
layout(location=0) out vec2 position;
layout(location=1) flat out uint base;
vec4 rect(uint i) {
    return uintBitsToFloat(uvec4(words[i],words[i+1],words[i+2],words[i+3]));
}
void main() {
    base = gl_InstanceIndex * 12u;
    vec4 r = rect(base);
    vec4 clip = rect(base+4);
    vec2 corner = vec2(gl_VertexIndex & 1, gl_VertexIndex >> 1);
    position = clamp(r.xy + corner*r.zw, clip.xy, clip.xy+clip.zw);
    if (uintBitsToFloat(words[base+10]) > 0.0) position += corner*2.0-1.0;
    gl_Position = vec4(position * 2.0 / size - 1.0, 0, 1);
}
