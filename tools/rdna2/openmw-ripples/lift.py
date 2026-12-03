"""Lift the captured compatibility ripple pass, including native MIMG samples."""
from pathlib import Path
import hashlib
import struct
import sys

SHA='614608afc548bfb0c6d66a17fd5340f13aa542d94904ae996923f1350cecc008'
def lift(raw, lang):
    if hashlib.sha256(raw).hexdigest()!=SHA:
        raise ValueError('unsupported RDNA2 capture/ABI')
    if lang not in ('glsl','hlsl'):
        raise ValueError('unsupported output')
    gl=lang=='glsl'; vec='vec' if gl else 'float'
    words=iter(struct.unpack(f'<{len(raw)//4}I',raw))
    ops=[]
    registers={2:'p.x',3:'p.y'}
    scalar={}
    taps=0; exported=False
    def imm(w):
        return f'uintBitsToFloat(0x{w:08x}u)' if gl else f'asfloat(0x{w:08x}u)'
    def source(n):
        if n>=256: return registers[n-256]
        if n in scalar: return scalar[n]
        return {242:'1.0'}[n]
    def emit(dst, expr):
        name=f'r{len(ops)}'
        ops.append('  '+('' if gl else 'precise ')+f'float {name} = {expr};')
        registers[dst]=name
    def fma(a,b,c):
        return ('fma' if gl else 'mad')+f'({a},{b},{c})'
    for w in words:
        if w==0xbf810000:
            if not exported or next(words,None) is not None:
                raise ValueError('invalid end')
            break
        if w in {0xb0038000,0xbfa10001,0xbefe0a7e,0xbfa10008} or w>>16==0xbf8c:
            continue
        if w in (0xf40c0201,0xf4080001):
            if next(words)!=(0xfa000000 if w==0xf40c0201 else 0xfa000050):
                raise ValueError('unexpected descriptor layout')
        elif w==0xbe840bbc:
            scalar[4]=imm(int(f'{60:032b}'[::-1],2))
        elif w>>25 in (3,8,44,47):
            op=w>>25; x=w&511; dst=(w>>17)&255
            a=imm(next(words)) if x==255 else source(x)
            b=source(((w>>9)&255)+256)
            if op==47:
                ops.append(f'  float red = halfRtz({a});\n  float green = halfRtz({b});')
            elif op==44:
                emit(dst,fma(a,imm(next(words)),b))
            else:
                emit(dst,a+('+' if op==3 else '*')+b)
        elif w in (0xf0800108,0xf080010a,0xf080030a):
            q=next(words)
            if q>>16!=2: raise ValueError('unexpected sampler register')
            x=q&255; dst=(q>>8)&255
            y=x+1 if w==0xf0800108 else next(words)
            coord=f'{vec}2({registers[x]},{registers[y]})'
            expr=f'texture(ImageIn,{coord})' if gl else f'ImageIn.Sample(SourceSampler,{coord})'
            name=f'tap{taps}';taps+=1
            ops.append(f'  {vec}4 {name} = {expr};')
            emit(dst,name+'.x')
            if w==0xf080030a: emit(dst+1,name+'.y')
        elif w>>16 in (0xd504,0xd54b,0xcc21,0xcc22):
            q=next(words); ids=[(q>>s)&511 for s in (0,9,18)]
            is_sub=w>>16==0xd504
            args=[imm(next(words)) if n==255 else source(n) for n in ids[:2 if is_sub else 3]]
            mod=q>>27
            if is_sub and mod in (1,3):
                emit(w&255,f'({args[0]}-{args[1]})*'+('2.0' if mod==1 else '0.5'))
            elif w>>16==0xd54b and mod==8:
                emit(w&255,fma(args[0],'-'+args[1],args[2]))
            elif w>>16 in (0xcc21,0xcc22) and mod==0:
                channel='blue' if w>>16==0xcc21 else 'alpha'
                ops.append(f'  float {channel} = halfNear({fma(*args)});')
            else:
                raise ValueError('unsupported arithmetic modifiers')
        elif w==0xf8001c0f and next(words)==0x80800d0b and taps==9:
            ops.append(f'  return {vec}4(red,green,blue,alpha);')
            exported=True
        else:
            raise ValueError(f'unsupported word {w:08x}')
    else:
        raise ValueError('missing end')
    if gl:
        header='''#version 450
uniform sampler2D ImageIn;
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
        header='''Texture2D<float4> ImageIn : register(t0);
SamplerState SourceSampler : register(s0);
float halfNear(float x) { return f16tof32(f32tof16(x)); }
float halfRtz(float x) {
  uint h=f32tof16(x);
  return f16tof32(abs(f16tof32(h))>abs(x) ? h-1u : h);
}
float4 mainPS(float4 p : SV_Position) : SV_Target {
'''
        tail='}\n'
    return header+'\n'.join(ops)+'\n'+tail

if __name__=='__main__':
    Path(sys.argv[3]).write_text(lift(Path(sys.argv[1]).read_bytes(),sys.argv[2]))
