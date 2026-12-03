"""Compare the lifted program against the upstream fragment in software GL."""
from pathlib import Path
import numpy as np
import moderngl as m
from PIL import Image

ctx=m.create_standalone_context(require=450,backend='egl')
print(ctx.info['GL_RENDERER'])
W,H=320,180
vert='''#version 450
void main(){ vec2 p=vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
gl_Position=vec4(p*2.0-1.0,0.0,1.0); }'''
reference=Path('stk-adapter.frag').read_text().replace('set=0,','')
p_ref=ctx.program(vertex_shader=vert,fragment_shader=reference)
p_lift=ctx.program(vertex_shader=vert,fragment_shader=Path('stk-lift.frag').read_text())
colors=ctx.texture((W,H),4,dtype='f4')
depth=ctx.texture((W,H),1,dtype='f4')
colors.use(0); depth.use(1)
colors.repeat_x=colors.repeat_y=depth.repeat_x=depth.repeat_y=False
colors.filter=depth.filter=m.LINEAR,m.LINEAR
out=ctx.texture((W,H),4,dtype='f4')
target=ctx.framebuffer([out])
target.use()
params=ctx.buffer(reserve=224); params.bind_to_uniform_block(2)
for p,names in ((p_ref,('color_buffer','dtex')), (p_lift,('Color','Depth'))):
    p['Params'].binding=2
    for i,name in enumerate(names):
        p[name].value=i
vaos=[ctx.vertex_array(p,[]) for p in (p_ref,p_lift)]
def draw(vao):
    vao.render(m.TRIANGLES,vertices=3)
    return np.frombuffer(out.read(),dtype=np.float32).reshape(H,W,4)

x,y=np.meshgrid((np.arange(W)+.5)/W,(np.arange(H)+.5)/H)
cuts=[]
for frame in range(8):
    # Moving checkerboard, foreground occluder, and layered depths.
    horizon=y>.59
    road=np.abs(x-(.5+frame*.012)) < (.05+y*.24)
    kart=((x-(.42+frame*.025))/.10)**2+((y-.21)/.075)**2 < 1
    checker=(np.floor((x+frame*.023)*39)+np.floor((y+frame*.007)*31))%2
    base=np.stack([.12+.55*checker,.22+.31*checker,.28+.41*checker,np.ones_like(x)],axis=-1)
    base[road,:3]*=.6
    base[horizon,:3]=np.stack([.26+x*.4,.26+y*.5,.68+x*.2],axis=2)[horizon]
    base[kart,:3]=[.95,.18,.12]
    z=np.where(kart,.18,np.where(horizon,.97,.4+.4*y)).astype('f4')
    colors.write(base.astype('f4').tobytes()); depth.write(z.tobytes())
    inv_proj=np.eye(4,dtype='f4'); inv_proj[3,2]=.34
    inv_view=np.eye(4,dtype='f4'); inv_view[0,3]=.015*frame
    previous=np.linalg.inv(inv_proj).astype('f4')
    previous[0,3]=.025*frame
    previous[1,3]=-.008*frame
    opts=np.array([W,H,.42+frame*.025,.21,0 if not frame else .95,.09,0,0],dtype='f4')
    params.write(b''.join(a.T.copy().tobytes() for a in [previous,inv_proj,inv_view])+opts.tobytes())
    ref,lift=(draw(vao) for vao in vaos)
    delta=np.abs(ref-lift)
    assert np.isfinite(delta).all() and delta.max()<=0.0015, (frame,delta.max())
    changed=np.count_nonzero(np.max(np.abs(base[:,:,:3]-ref[:,:,:3]),axis=2)>.025)
    assert changed>4000 if frame else changed==0, (frame,changed)
    print(f'{frame} {W*H} px, max delta {delta.max():.7f}, {changed} affected pixels')
    assert np.max(np.abs(lift[:,:,3]-1))==0
    if frame in (0,7):
        cuts.append(np.concatenate([base,ref,lift],axis=1))
img=np.uint8(np.clip(np.vstack(cuts)[::-1],0,1)*255+0.5)
Image.fromarray(img).save('stk-comparison.png')
