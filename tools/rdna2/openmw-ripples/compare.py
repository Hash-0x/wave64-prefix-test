"""Render two independent 12-step RGBA16F ping-pong simulations."""
from pathlib import Path
import numpy as np
import moderngl as m
from PIL import Image
from lift import lift
from prepare import source

here=Path(__file__).resolve().parent
ctx=m.create_standalone_context(require=450,backend='egl')
N=128
vert='''#version 450
void main(){ vec2 p=vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
gl_Position=vec4(p*2.0-1.0,0.0,1.0); }'''
ps=[ctx.program(vertex_shader=vert,fragment_shader=s) for s in (
    source(),lift((here/'gfx1030.bin').read_bytes(),'glsl'))]
vaos=[ctx.vertex_array(p,[]) for p in ps]
tex=[[ctx.texture((N,N),4,dtype='f2') for _ in range(2)] for _ in ps]
fbo=[[ctx.framebuffer([t]) for t in pair] for pair in tex]
for pair in tex:
    for t in pair:
        t.repeat_x=t.repeat_y=False
        t.filter=(m.LINEAR,m.LINEAR)
x,y=np.meshgrid(np.arange(N),np.arange(N))
seed=np.zeros((N,N,4),dtype=np.float16)
seed[:,:,0]=.34*np.exp(-((x-55)**2+(y-61)**2)/12)+.22*np.exp(-((x-2)**2+(y-95)**2)/6)
for pair in tex: pair[0].write(seed.tobytes())
def frame(step):
    a=step%2
    for i,vao in enumerate(vaos):
        tex[i][a].use(0)
        fbo[i][1-a].use()
        vao.render(m.TRIANGLES,vertices=3)
    return [np.frombuffer(pair[1-a].read(),np.float16).reshape(N,N,4).astype('f4') for pair in tex]

snap=[]
seen=set()
err=0
for i in range(12):
    a,b=frame(i)
    delta=np.abs(a-b)
    assert np.isfinite(delta).all() and delta.max()<.02,(i,delta.max())
    assert b[:,:,2].min()<-.01 and b[:,:,2].max()>.01
    seen.add(b[:,:,0].tobytes())
    err=max(err,float(delta.max()))
    print(f'step {i+1}: {N*N} pixels, max deviation {delta.max():.7f}')
    if i in (0,5,11):
        vals=np.concatenate((a[:,:,0],b[:,:,0]),axis=1)[::-1]
        r=np.clip(.15+vals*1.1,0,1)
        g=np.clip(.25+vals*1.1,0,1)
        bl=np.clip(.39+vals*.9,0,1)
        snap.append(np.stack([r,g,bl],axis=2))
assert len(seen)==12
print(f'{ctx.info["GL_RENDERER"]}; total {12*N*N} pixel checks; max absolute delta {err:.7f}')
Image.fromarray(np.uint8(np.vstack(snap)*255+.5)).save('ripples-comparison.png')
