#version 450
layout(set=0,binding=0,std430) readonly buffer Scene { uint words[]; };
layout(set=0,binding=1) uniform sampler2DArray atlas;
layout(location=0) in vec2 position;
layout(location=1) flat in uint base;
layout(location=0) out vec4 pixel;
void main() {
    uint rgb = words[base+8];
    uint tile = words[base+9];
    float radius = uintBitsToFloat(words[base+10]);
    vec2 origin = uintBitsToFloat(uvec2(words[base],words[base+1]));
    vec2 size = uintBitsToFloat(uvec2(words[base+2],words[base+3]));
    vec2 local = position-origin;
    float alpha = 1.0;
    if (tile != 0) {
        vec2 start = vec2((tile-1u)&65535u,(tile-1u)>>16u);
        vec2 uv = start + clamp(local, vec2(0.5),size-0.5);
        alpha = textureLod(atlas,vec3(uv/vec2(textureSize(atlas,0).xy),float(words[base+11])),0.0).r;
    } else if (radius > 0.0) {
        vec2 q = abs(local-size*0.5)-size*0.5+radius;
        float d = length(max(q,0.0))+min(max(q.x,q.y),0.0)-radius;
        alpha = clamp(0.5-d/max(fwidth(d),0.0001),0.0,1.0);
    }
    pixel = vec4(unpackUnorm4x8(rgb).bgr,alpha);
}
