"""Compare the lifted fragment to the upstream dielectric Fresnel code."""
from pathlib import Path
import numpy as np
import moderngl as m
from PIL import Image
from lift import lift

here = Path(__file__).resolve().parent
ctx = m.create_standalone_context(require=450, backend='egl')
width, height = 256, 128
vert = '''#version 450
void main() { vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
gl_Position = vec4(p*2.0-1.0,0.0,1.0); }'''
reference=(here/'wrapper.frag').read_text()+(here/'fresnel.glsl').read_text()
translated=lift((here/'openmw-fresnel-gfx1030.bin').read_bytes(), 'glsl')
color=ctx.texture((width,height),4,dtype='f4')
ctx.framebuffer([color]).use()

def render(text):
    p=ctx.program(vertex_shader=vert,fragment_shader=text)
    ctx.vertex_array(p,[]).render(m.TRIANGLES,vertices=3)
    return np.frombuffer(color.read(),dtype=np.float32).reshape(height,width,4)

a,b=[render(s) for s in (reference,translated)]
d=np.abs(a-b)
assert np.isfinite(d).all() and d.max() < .0015, d.max()
counts=(int(np.count_nonzero(a[:,:,3]==1)), int(np.count_nonzero(a[:,:,3]<.1)))
assert min(counts)>1000, counts
print(f'{ctx.info["GL_RENDERER"]}: {width*height} pixels, max per channel {d.max():.8f}; total reflection / low reflection {counts}')
Image.fromarray(np.uint8(np.clip(b[::-1,:,:3],0,1)*255+.5)).save('openmw-fresnel.png')
