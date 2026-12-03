"""Bounded RDNA2 fragment lifter for the captured STK Vulkan pipeline ABI."""
import hashlib
import pathlib
import struct
import sys

SHA = 'ab206b3ccf2cca6ad130460f0972524fee04ac4b2ef87e23c77b7d2cde2d98f2'
# Descriptors and uniform offset mapping from the captured Vulkan pipeline.
uniforms = {
    (0xf4280502, 0xc0): (20, 4), (0xf4200002, 0x40): (0, 1),
    (0xf4200042, 0x54): (1, 1), (0xf4240082, 0x68): (2, 2),
    (0xf4300802, 0x80): (32, 16), (0xf4300c02, 0): (48, 16),
    (0xf4240102, 0xd0): (4, 2),
}
descriptor = {
 (0xf4080101,0xc0), (0xf40c0201,0), (0xf4080401,0x50),
 (0xf40c0601,0x60), (0xf4080001,0xb0),
}

def lift(raw, lang):
    if hashlib.sha256(raw).hexdigest() != SHA:
        raise ValueError('unsupported RDNA2 program/ABI')
    gl = lang == 'glsl'
    vec = 'vec' if gl else 'float'
    words = struct.unpack('<' + 'I' * (len(raw)//4), raw)
    ops, v, s = [], {2:'p.x',3:'p.y'}, {}
    i = ns = 0
    done = False
    def src(n):
        if 256 <= n < 512:
            return v[n-256]
        if n < 104:
            return s[n]
        return {128:'0.0', 240:'0.5',242:'1.0',243:'-1.0',244:'2.0'}[n]
    def emit(expr, vr):
        name = f'r{len(ops)}'
        ops.append('  '+('' if gl else 'precise ')+f'float {name} = {expr};')
        v[vr] = name
    def madd(a,b,c):
        return ('fma' if gl else 'mad')+f'({a},{b},{c})'
    while i < len(words):
        w = words[i]; i += 1
        if w == 0xbf810000:
            assert done and i == len(words)
            break
        if w in {0xb0038000, 0xbfa10004, 0xbfa10005, 0xbefe0a7e} or w >> 16 == 0xbf8c:
            continue
        if w >> 24 in (0xf4,0xf0,0xf8,0xcc,0xd5):
            q = words[i]; i += 1
        if w >> 24 == 0xf4:
            assert q & 0xffff0000 == 0xfa000000
            off = q & 0xffff
            if (w,off) in descriptor:
                continue
            dst,num = uniforms[w,off]
            for j in range(num):
                idx = off//4+j
                s[dst+j] = f'U[{idx//4}][{idx%4}]'
        elif w == 0x92029985:
            s[2] = '0.125' # s_bfm_b32 5,25 -> float bits 0x3e000000
        elif w >> 24 == 0xf0:
            dst, uv = (q>>8)&255, q&255
            if (w,q & 0xffff0000) == (0xf0800708,0x00820000):
                image, count = 'Color',3
            elif (w,q & 0xffff0000) == (0xf0800108,0x00060000):
                image, count = 'Depth',1
            else:
                raise ValueError(f'Unsupported image_sample {w:08x} {q:08x}')
            coord = f'{vec}2({v[uv]},{v[uv+1]})'
            expr = f'texture({image},{coord})' if gl else f'{image}.Sample({image}Sampler,{coord})'
            name = 'tap'+str(ns); ns += 1
            ops.append(f'  {vec}4 {name} = {expr};')
            for j in range(count):
                emit(name+'.'+'xyz'[j],dst+j)
        elif w >> 25 in (3,4,5,8,16,43):
            op = w>>25
            dst = (w>>17)&255
            a,b = src(w&511),v[(w>>9)&255]
            f={3:lambda:f'{a}+{b}',4:lambda:f'{a}-{b}',5:lambda:f'{b}-{a}',8:lambda:f'{a}*{b}',16:lambda:f'max({a},{b})',43:lambda:madd(a,b,v[dst])}
            emit(f[op](),dst)
        elif w >> 25 == 0x3f:
            op=(w>>9)&255
            a=src(w&511)
            emit({42:f'(1.0/{a})',51:f'sqrt({a})'}[op],(w>>17)&255)
        elif w>>16 in (0xd504,0xd508,0xd54b,0xd52f):
            op=w>>16
            a,b=src(q&511),src((q>>9)&511)
            dst=w&255
            if op==0xd54b:
                c=src((q>>18)&511)
                a=('-'+a) if q>>30&1 else a
                b=('-'+b) if q>>31&1 else b
                assert not (w&0xff00)
                mod=(q>>27)&7
                assert mod in (0,3)
                emit(madd(a,b,c)+('*0.5' if mod==3 else ''),dst)
            elif op==0xd52f:
                emit(f'halfRtz({a})',dst)
                alpha=b
            else:
                emit(a+('-' if op==0xd504 else '*')+b,dst)
        elif w>>16 in (0xcc21,0xcc22):
            assert q in (0x82020602,0x82020402)
            nm='exportR' if w>>16==0xcc21 else 'exportG'
            ops.append(f'  float {nm} = halfNear({src(q&511)}*{src((q>>9)&511)});')
        elif (w,q)==(0xf8001c0f,0x80800408):
            ops.append(f'  return {vec}4(exportR,exportG,{v[4]},{alpha});')
            done=True
        else:
            raise ValueError(f'instruction at word {i-1}: {w:08x}')
    assert ns == 9 and done
    if gl:
        header='''#version 450
uniform sampler2D Color;
uniform sampler2D Depth;
layout(std140) uniform Params { vec4 U[14]; };
out vec4 FragColor;
float halfNear(float x) { return unpackHalf2x16(packHalf2x16(vec2(x,0))).x; }
float halfRtz(float x) {
  uint h=packHalf2x16(vec2(x,0));
  return unpackHalf2x16(abs(unpackHalf2x16(h).x)>abs(x) ? h-1u : h).x;
}
vec4 mainPS(vec4 p) {
'''
        tail='}\nvoid main() { FragColor=mainPS(gl_FragCoord); }\n'
    else:
        header='''Texture2D<float4> Color : register(t0);
Texture2D<float4> Depth : register(t1);
SamplerState ColorSampler : register(s0);
SamplerState DepthSampler : register(s1);
cbuffer Params : register(b0) { float4 U[14]; };
float halfNear(float x) { return f16tof32(f32tof16(x)); }
float halfRtz(float x) {
  uint h=f32tof16(x);
  return f16tof32(abs(f16tof32(h))>abs(x) ? h-1u : h);
}
float4 mainPS(float4 p : SV_Position) : SV_Target {
'''
        tail='}\n'
    return header+'\n'.join(ops)+'\n'+tail

if __name__ == '__main__':
    source = pathlib.Path(sys.argv[1]).read_bytes()
    pathlib.Path(sys.argv[3]).write_text(lift(source,sys.argv[2]))
