"""Exercise the uniform loop with 0–3 positions and shifted, timed samples."""
from pathlib import Path
import struct
import moderngl as m
import numpy as np
from prepare_dynamic import source
from lift_dynamic import lift

here=Path(__file__).resolve().parent
ctx=m.create_standalone_context(require=450,backend='egl')
vert='''#version 450
void main(){ vec2 p=vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
gl_Position=vec4(p*2.0-1.0,0.0,1.0); }'''
n=128
seed=np.random.default_rng(42).uniform(-.3,.3,(n,n,4)).astype('f2')
img=ctx.texture((n,n),4,seed.tobytes(),dtype='f2')
img.filter=(m.LINEAR,m.LINEAR)
img.repeat_x=img.repeat_y=False
img.use(0)
out=ctx.texture((n,n),4,dtype='f2')
ctx.framebuffer([out]).use()
ubo=ctx.buffer(reserve=64)
ubo.bind_to_uniform_block(2)
code=source().replace('#extension GL_EXT_control_flow_attributes : require','').replace('[[dont_unroll]] ','')
ps=[ctx.program(vertex_shader=vert,fragment_shader=s) for s in (
    code,lift((here/'dynamic-gfx1030.bin').read_bytes(),'glsl'))]
vaos=[ctx.vertex_array(p,[]) for p in ps]
for p in ps: p['Inputs'].binding=2

def draw(vao):
    vao.render(m.TRIANGLES,vertices=3)
    return np.frombuffer(out.read(),dtype='f2').reshape(n,n,4).astype('f4')

samples=[]
for count in range(4):
    for time in (0.,.17,.54):
        for shift in ((0.,0.),(.25,-.375)):
            data=struct.pack('<12fif2f',54,72,5,0,61,74,4.5,0,2,66,5,0,count,time,*shift)
            ubo.write(data)
            ref,translated=[draw(v) for v in vaos]
            delta=np.abs(ref-translated)
            assert np.isfinite(delta).all() and delta.max()<.002,(count,time,shift,delta.max())
            if time==0 and shift==(0.,0.): samples.append(translated.copy())
assert np.array_equal(samples[0],seed)
assert not np.array_equal(samples[1],samples[2]) and not np.array_equal(samples[2],samples[3])
assert np.max(np.abs(samples[3][64:69,0:4,0]-samples[2][64:69,0:4,0]))>.1
assert np.max(np.abs(samples[2][70:77,56:61,0]-samples[1][70:77,56:61,0]))>.08
print(f'{ctx.info["GL_RENDERER"]}; 24 cases, {24*n*n} pixels, dynamic counts and boundary verified')
