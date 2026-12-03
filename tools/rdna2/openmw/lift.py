"""Decode the captured OpenMW Fresnel fragment's bounded GFX1030 ABI."""
from pathlib import Path
import struct
import sys


def lift(raw, lang):
    if lang not in ('hlsl', 'glsl'):
        raise ValueError('unsupported output')
    gl = lang == 'glsl'
    words = iter(struct.unpack(f'<{len(raw)//4}I', raw))
    ops = []
    vars_ = {2,3}
    sgprs = {}
    close_at = 0
    done = False
    def imm(w):
        return f'uintBitsToFloat(0x{w:08x}u)' if gl else f'asfloat(0x{w:08x}u)'
    def src(n):
        if 256 <= n < 512 and n-256 in vars_:
            return f'v{n-256}'
        if n in sgprs:
            return sgprs[n]
        return {128:'0.0',240:'0.5',242:'1.0',243:'-1.0'}[n]
    def emit(dst, expr):
        if not 0 <= dst <= 3:
            raise ValueError('unsupported VGPR')
        vars_.add(dst)
        ops.append(f'  v{dst} = {expr};')
    def fma(a,b,c):
        return ('fma' if gl else 'mad')+f'({a},{b},{c})'
    for w in words:
        if w == 0xbf810000:
            done = next(words, None) is None
            break
        if w == 0xbe80047e and close_at==0:
            close_at=1
        elif w == 0x7c220680 and close_at==1:
            ops.append('  if (v3 > 0.0) {')
            close_at=2
        elif w == 0x8afe7e00 and close_at==2:
            ops.append('  } else {')
            close_at=3
        elif w == 0xbefe0400 and close_at==3:
            ops.append('  }')
            close_at=4
        elif w & 0xfffcffff == 0xbe8003ff:
            sgprs[(w>>16)&3] = imm(next(words))
        elif w>>25 in (8,45,47):
            op=w>>25; x=w&511; dst=(w>>17)&255
            a = imm(next(words)) if x == 255 else src(x)
            b = src(((w>>9)&255)+256)
            if op==45:
                emit(dst,fma(a,b,imm(next(words))))
            elif op==47:
                if dst != 1 or close_at != 4:
                    raise ValueError('unexpected export pair')
                ops.append(f'  float blue = halfRtz({a});\n  float alpha = halfRtz({b});')
            else:
                emit(dst,f'{a}*{b}')
        elif w>>25 == 0x3f:
            a = src(w&511)
            op=(w>>9)&255
            emit((w>>17)&255,{1:a,42:f'1.0/{a}',51:f'sqrt({a})'}[op])
        elif w>>16 in (0xd503,0xd504,0xd54b):
            q=next(words)
            sources=[src((q>>i)&511) for i in ((0,9,18) if w>>16==0xd54b else (0,9))]
            mod=(w>>8)&255
            if (q>>27) or (mod & ~0x83):
                raise ValueError('unsupported source modifiers')
            for i,a in enumerate(sources):
                if mod & (1<<i):
                    sources[i]=f'abs({a})'
            if w>>16==0xd54b:
                expr=fma(*sources)
            else:
                a,b=sources
                expr=a+('+' if w>>16==0xd503 else '-')+b
            if mod & 128:
                expr=f'clamp({expr},0.0,1.0)'
            emit(w&255,expr)
        elif w in (0xcc220000,0xcc210000):
            q=next(words)
            if (q&511) != 255 or q>>27:
                raise ValueError('unsupported mix layout')
            a,b,c=imm(next(words)),src((q>>9)&511),src((q>>18)&511)
            channel='green' if w==0xcc220000 else 'red'
            ops.append(f'  float {channel} = halfNear({fma(a,b,c)});')
        elif w == 0xf8001c0f and next(words) == 0x80800100 and close_at == 4:
            ops.append(f"  return {'vec4' if gl else 'float4'}(red,green,blue,alpha);")
            close_at=5
        else:
            raise ValueError(f'unsupported word {w:08x}')
    if not done or close_at != 5:
        raise ValueError('unexpected EXEC or export layout')
    if gl:
        header='''#version 450
out vec4 FragColor;
float halfNear(float x) { return unpackHalf2x16(packHalf2x16(vec2(x,0))).x; }
float halfRtz(float x) {
  uint h=packHalf2x16(vec2(x,0));
  return unpackHalf2x16(abs(unpackHalf2x16(h).x)>abs(x) ? h-1u : h).x;
}
vec4 mainPS(vec4 p) {
  float v0=0, v1=0, v2=p.x, v3=p.y;
'''
        tail='}\nvoid main() { FragColor=mainPS(gl_FragCoord); }\n'
    else:
        header='''float halfNear(float x) { return f16tof32(f32tof16(x)); }
float halfRtz(float x) {
  uint h=f32tof16(x);
  return f16tof32(abs(f16tof32(h))>abs(x) ? h-1u : h);
}
float4 mainPS(float4 p : SV_Position) : SV_Target {
  precise float v0=0, v1=0, v2=p.x, v3=p.y;
'''
        tail='}\n'
    return header+'\n'.join(ops)+'\n'+tail

if __name__ == '__main__':
    Path(sys.argv[3]).write_text(lift(Path(sys.argv[1]).read_bytes(),sys.argv[2]))
