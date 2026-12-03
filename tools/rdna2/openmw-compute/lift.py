"""Decode the native compute ripple pass with image loads and storage writes."""
from pathlib import Path
import hashlib
import struct
import sys

SHA='a6ef07985ee94d05843c6284d2e170f52007af4fe7fc7849412fa7fb8d77301d'
def lift(raw, lang):
    if hashlib.sha256(raw).hexdigest()!=SHA:
        raise ValueError('unsupported RDNA2 compute capture')
    if lang not in ('glsl','hlsl'):
        raise ValueError('unsupported output')
    gl=lang=='glsl'; vec='vec' if gl else 'float'; ivec='ivec' if gl else 'int'
    words=iter(struct.unpack(f'<{len(raw)//4}I',raw))
    ops=[]
    regs={0:'local.x',1:'local.y'}
    taps=0; stored=False
    def imm(w):
        return f'uintBitsToFloat(0x{w:08x}u)' if gl else f'asfloat(0x{w:08x}u)'
    def src(n):
        if n>=256: return regs[n-256]
        return {128:'0',129:'1',130:'2',132:'4',193:'-1',194:'-2'}[n]
    def arg(n):
        return imm(next(words)) if n==255 else src(n)
    def fma(a,b,c):
        return ('fma' if gl else 'mad')+f'({a},{b},{c})'
    def emit(dst, expr, integer=False):
        name=f'r{len(ops)}'
        ty='int' if integer else ('float' if gl else 'precise float')
        ops.append(f'  {ty} {name} = {expr};')
        regs[dst]=name
    for w in words:
        if w==0xbf810000:
            if not stored or next(words,None) is not None: raise ValueError('invalid end')
            break
        if w in {0xbe800303,0xb0038000,0xbfa10001,0xbfa10008} or w>>16==0xbf8c:
            continue
        if w in (0xf40c0201,0xf40c0401):
            if next(words)!=(0xfa000020 if w==0xf40c0201 else 0xfa000000):
                raise ValueError('unexpected descriptor ABI')
        elif w>>16==0xd746:
            q=next(words)
            grp={0:'group.x',4:'group.y'}[q&511]
            shift=src((q>>9)&511); loc=src((q>>18)&511)
            emit(w&255,f'({grp} << {shift}) + {loc}',True)
        elif w>>25 in (3,8,37,44):
            op=w>>25; a=arg(w&511); b=src(((w>>9)&255)+256)
            dst=(w>>17)&255
            if op==44: emit(dst,fma(a,imm(next(words)),b))
            else: emit(dst,a+('*' if op==8 else '+')+b,op==37)
        elif w in (0xf0001108,0xf000110a,0xf000130a):
            q=next(words)
            if q>>16!=2: raise ValueError('unexpected input image')
            x=q&255; dst=(q>>8)&255
            y=x+1 if w==0xf0001108 else next(words)
            coord=f'{ivec}2({regs[x]},{regs[y]})'
            expr=f'loadPixel({coord})'
            name=f'tap{taps}';taps+=1
            ops.append(f'  {vec}4 {name} = {expr};')
            emit(dst,name+'.x')
            if w==0xf000130a: emit(dst+1,name+'.y')
        elif w>>16 in (0xd504,0xd54b):
            q=next(words); mod=q>>27; sub=w>>16==0xd504
            args=[arg((q>>j)&511) for j in ((0,9) if sub else (0,9,18))]
            if sub and mod in (1,3):
                emit(w&255,f'({args[0]}-{args[1]})*'+('2.0' if mod==1 else '0.5'))
            elif not sub and mod==8:
                emit(w&255,fma(args[0],'-'+args[1],args[2]))
            else: raise ValueError('unsupported arithmetic modifiers')
        elif w==0xd7000010 and next(words)==0x00021280:
            regs[16],regs[17]=regs[9],regs[10] # shift-by-zero 64-bit copy for image tuple
        elif w==0xf0201f0a and next(words)==0x00041002 and next(words)==1 and taps==9:
            coord=f'{ivec}2({regs[2]},{regs[1]})'
            val=f'{vec}4('+','.join(regs[k] for k in range(16,20))+')'
            ops.append(f'  imageStore(ImageOut,{coord},{val});' if gl else f'  ImageOut[{coord}] = {val};')
            stored=True
        else: raise ValueError(f'unsupported word {w:08x}')
    else: raise ValueError('missing end')
    if gl:
        header='''#version 450
layout(binding=0,rgba16f) writeonly uniform image2D ImageOut;
layout(binding=1,rgba16f) readonly uniform image2D ImageIn;
layout(local_size_x=16,local_size_y=16) in;
vec4 loadPixel(ivec2 p) {
  // Explicit zero extension for portable edge handling.
  if(any(lessThan(p,ivec2(0))) || any(greaterThanEqual(p,imageSize(ImageIn)))) return vec4(0);
  return imageLoad(ImageIn,p);
}
void main() {
  ivec2 group=ivec2(gl_WorkGroupID.xy), local=ivec2(gl_LocalInvocationID.xy);
'''
    else:
        header='''Texture2D<float4> ImageIn : register(t0);
RWTexture2D<float4> ImageOut : register(u0);
float4 loadPixel(int2 p) { return ImageIn.Load(int3(p,0)); }
[numthreads(16,16,1)]
void mainCS(uint3 g : SV_GroupID, uint3 l : SV_GroupThreadID) {
  int2 group=int2(g.xy), local=int2(l.xy);
'''
    return header+'\n'.join(ops)+'\n}\n'

if __name__=='__main__':
    Path(sys.argv[3]).write_text(lift(Path(sys.argv[1]).read_bytes(),sys.argv[2]))
