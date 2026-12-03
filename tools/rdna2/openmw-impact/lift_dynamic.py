"""Decode the bounded uniform-loop AMDGFX1030 capture into GLSL or HLSL."""
from pathlib import Path
import hashlib
import struct
import sys

SHA='c3d4b65361f839aa6bada2ec6dc575b6be6c71273b2188797e537e9fa1ac3fdc'
def lift(raw, lang):
    if hashlib.sha256(raw).hexdigest()!=SHA:
        raise ValueError('unsupported RDNA2 dynamic impact capture')
    if lang not in ('glsl','hlsl'):
        raise ValueError('unsupported output')
    gl=lang=='glsl'; vec='vec' if gl else 'float'
    words=struct.unpack(f'<{len(raw)//4}I',raw)
    i=0; flow=0; loop_start=loop_end=None; ops=[]; scalar={}
    def take():
        nonlocal i
        w=words[i]; i+=1
        return w
    def imm(w):
        return f'uintBitsToFloat(0x{w:08x}u)' if gl else f'asfloat(0x{w:08x}u)'
    def src(n):
        if 256<=n<=266: return f'v{n-256}'
        if n in scalar: return scalar[n]
        return {242:'1.0',243:'-1.0'}[n]
    def arg(n):
        return imm(take()) if n==255 else src(n)
    def fma(a,b,c):
        return ('fma' if gl else 'mad')+f'({a},{b},{c})'
    def emit(dst, expr):
        if dst>10: raise ValueError('unsupported VGPR')
        ops.append(f'  v{dst} = {expr};')
    while i<len(words):
        w=take()
        if w in {0xb0038000,0xbfa10002,0xbefe0a7e,0xbfa00001,0xbfa00003} or w>>16==0xbf8c:
            continue
        if w in (0xf4080101,0xf40c0201,0xf4080001):
            if take()!={0xf4080101:0xfa0000c0,0xf40c0201:0xfa000000,0xf4080001:0xfa000050}[w]:
                raise ValueError('unexpected descriptor ABI')
        elif w==0xf4280402 and take()==0xfa000034:
            scalar.update({16:'time',17:'offset.x',18:'offset.y'})
        elif w==0xf4200002 and take()==0xfa000030:
            scalar[0]='positionCount'
        elif w==0xbe810380:
            ops.append('  int index = 0;')
            loop_start=None
        elif w==0xbf030001 and flow==0:
            # The backward branch targets the s_waitcnt immediately before the compare.
            if words[i-2]>>16!=0xbf8c: raise ValueError('unexpected loop entry')
            loop_start=i-2
            flow=1
        elif w>>16==0xbf85 and flow==1:
            loop_end=i+(w&65535)
            ops.append(('  ' if gl else '  [loop] ')+f'while (index < clamp({scalar[0]},0,3)) {{')
            flow=2
        elif w==0x8f028401 and flow==2:
            scalar[2]='index * 16'
        elif w==0xf4280202 and take()==0x04000000 and flow==2 and scalar[2]=='index * 16':
            ops.append('  '+vec+'3 pos = positions[index].xyz;')
            scalar.update({8:'pos.x',9:'pos.y',10:'pos.z'})
        elif w==0xbe8303ff:
            scalar[3]=imm(take())
        elif w==0x80018101 and flow==2:
            ops.append('  ++index;')
        elif w>>16==0xbf82 and flow==2:
            target=i+(w&65535)-65536
            if (target,loop_end)!=(loop_start,i): raise ValueError('invalid loop control')
            ops.append('  }')
            flow=3
        elif w>>25 in (3,4,8,43,44,47):
            op=w>>25; a=arg(w&511); b=src(((w>>9)&255)+256); dst=(w>>17)&255
            if op==43: emit(dst,fma(a,b,f'v{dst}'))
            elif op==44: emit(dst,fma(a,imm(take()),b))
            elif op==47 and flow==3:
                emit(dst,f'halfRtz({a})')
                emit(dst+1,f'halfRtz({b})')
            else: emit(dst,a+{3:'+',4:'-',8:'*'}[op]+b)
        elif w==0xf0800f08 and take()==0x00020404:
            args=f'{vec}2(v4,v5)'
            expr=f'texture(ImageIn,{args})' if gl else f'ImageIn.Sample(SourceSampler,{args})'
            ops.append(f'  {vec}4 tap = {expr};')
            for j,name in enumerate('xyzw'): emit(j+4,'tap.'+name)
        elif w>>25==0x3f:
            a=src(w&511); op=(w>>9)&255
            emit((w>>17)&255,{42:f'1.0/{a}',51:f'sqrt({a})',53:f'sin(({a}) * 6.283185307179586)'}[op])
        elif w>>16 in (0xd503,0xd508,0xd54b):
            q=take(); op=w>>16
            args=[arg((q>>shift)&511) for shift in ((0,9,18) if op==0xd54b else (0,9))]
            if q>>27 or (w>>8)&0x7d:
                raise ValueError('unexpected arithmetic modifiers')
            if w&0x200: args[1]=f'abs({args[1]})'
            expr=fma(*args) if op==0xd54b else args[0]+('+' if op==0xd503 else '*')+args[1]
            emit(w&255,f'clamp({expr},0.0,1.0)' if w&0x8000 else expr)
        elif w==0xf8001c0f and take()==0x80800604 and flow==3:
            ops.append(f'  return {vec}4(v4,v5,v6,v7);')
            flow=4
        elif w==0xbf810000 and flow==4 and i==len(words):
            break
        else:
            raise ValueError(f'unsupported instruction {w:08x}')
    else:
        raise ValueError('missing end')
    if gl:
        header='''#version 450
uniform sampler2D ImageIn;
layout(std140) uniform Inputs { vec4 positions[3]; int positionCount; float time; vec2 offset; };
out vec4 FragColor;
float halfRtz(float x) {
  uint h=packHalf2x16(vec2(x,0));
  return unpackHalf2x16(abs(unpackHalf2x16(h).x)>abs(x) ? h-1u : h).x;
}
vec4 mainPS(vec4 p) {
  float v0=0,v1=0,v2=p.x,v3=p.y,v4=0,v5=0,v6=0,v7=0,v8=0,v9=0,v10=0;
'''
        tail='}\nvoid main() { FragColor=mainPS(gl_FragCoord); }\n'
    else:
        header='''Texture2D<float4> ImageIn : register(t0);
SamplerState SourceSampler : register(s0);
cbuffer Inputs : register(b0) { float4 positions[3]; int positionCount; float time; float2 offset; };
float halfRtz(float x) {
  uint h=f32tof16(x);
  return f16tof32(abs(f16tof32(h))>abs(x) ? h-1u : h);
}
float4 mainPS(float4 p : SV_Position) : SV_Target {
  precise float v0=0,v1=0,v2=p.x,v3=p.y,v4=0,v5=0,v6=0,v7=0,v8=0,v9=0,v10=0;
'''
        tail='}\n'
    return header+'\n'.join(ops)+'\n'+tail

if __name__=='__main__':
    Path(sys.argv[3]).write_text(lift(Path(sys.argv[1]).read_bytes(),sys.argv[2]))
