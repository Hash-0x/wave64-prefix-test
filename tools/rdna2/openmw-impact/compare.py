"""Compare the impact fragment against the upstream source on a nonzero state."""
from pathlib import Path
import sys
import moderngl as m
import numpy as np
from prepare import source

here=Path(__file__).resolve().parent
sys.path.insert(0,str(here.parent/'openmw-ripples'))
from lift import lift

n=128
ctx=m.create_standalone_context(require=450,backend='egl')
vert='''#version 450
void main(){ vec2 p=vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
gl_Position=vec4(p*2.0-1.0,0.0,1.0); }'''
seed=np.random.default_rng(42).uniform(-.3,.3,(n,n,4)).astype('f2')
img=ctx.texture((n,n),4,seed.tobytes(),dtype='f2')
img.filter=(m.LINEAR,m.LINEAR)
img.repeat_x=img.repeat_y=False
img.use(0)
out=ctx.texture((n,n),4,dtype='f2')
ctx.framebuffer([out]).use()
def run(fragment):
    p=ctx.program(vertex_shader=vert,fragment_shader=fragment)
    ctx.vertex_array(p,[]).render(m.TRIANGLES,vertices=3)
    return np.frombuffer(out.read(),dtype='f2').reshape(n,n,4).astype('f4')

ref,translated=[run(s) for s in (source(),lift((here/'gfx1030.bin').read_bytes(),'glsl'))]
d=np.abs(ref-translated)
assert np.isfinite(d).all() and d.max()<=.001
assert (seed[:,:,2:]==translated[:,:,2:]).all()
touched=int(np.count_nonzero(np.abs(seed[:,:,0]-translated[:,:,0])>.02))
assert 80<touched<240
print(f'{ctx.info["GL_RENDERER"]}; {n*n} pixels, {touched} affected, max error {d.max():.8f}')
