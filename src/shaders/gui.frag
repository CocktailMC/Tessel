#version 450
layout(set=0,binding=0,std430) readonly buffer Scene { uint words[]; };
layout(set=0,binding=1) uniform sampler2DArray atlas;
layout(location=0) in vec2 position;
layout(location=1) flat in uint base;
layout(location=0) out vec4 pixel;
vec4 rgba(uint offset, uvec2 dimensions, uvec2 p) {
    p = min(p, dimensions-1u);
    vec4 c = unpackUnorm4x8(words[offset+p.y*dimensions.x+p.x]);
    return vec4(c.rgb*c.a,c.a);
}
void main() {
    uint rgb = words[base+8];
    uint tile = words[base+9];
    float radius = uintBitsToFloat(words[base+10]);
    vec2 origin = uintBitsToFloat(uvec2(words[base],words[base+1]));
    vec2 size = uintBitsToFloat(uvec2(words[base+2],words[base+3]));
    vec2 local = position-origin;
    float alpha = 1.0;
    if (radius < 0.0) {
        uint packedSize = words[base+11];
        uvec2 dim = uvec2(packedSize & 65535u, packedSize >> 16u);
        vec2 src = max(vec2(0),local / size * vec2(dim) - 0.5);
        uvec2 p = uvec2(src);
        vec2 f = fract(src);
        vec4 a = mix(rgba(tile,dim,p),rgba(tile,dim,p+uvec2(1,0)),f.x);
        vec4 b = mix(rgba(tile,dim,p+uvec2(0,1)),rgba(tile,dim,p+uvec2(1,1)),f.x);
        vec4 c = mix(a,b,f.y);
        pixel = vec4(c.rgb/max(c.a,0.00001),c.a*float(rgb)/255.0);
        return;
    }
    if (tile != 0) {
        vec2 start = vec2((tile-1u)&65535u,(tile-1u)>>16u);
        vec2 uv = start + clamp(local, vec2(0.5),size-0.5);
        alpha = textureLod(atlas,vec3(uv/vec2(textureSize(atlas,0).xy),float(words[base+11])),0.0).r;
    } else if (radius > 0.0) {
        vec2 q = abs(local-size*0.5)-size*0.5+radius;
        float d = length(max(q,0.0))+min(max(q.x,q.y),0.0)-radius;
        alpha = clamp(0.5-d/max(fwidth(d),0.0001),0.0,1.0);
    }
    if (tile == 0 && words[base+11] != 0u)
        alpha *= float(words[base+11]-1u)/255.0;
    pixel = vec4(unpackUnorm4x8(rgb).bgr,alpha);
}
