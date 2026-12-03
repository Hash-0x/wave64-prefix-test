"""Exercise the compute lift with non-square images and workgroup boundaries."""
from pathlib import Path
import moderngl as m
import numpy as np
from lift import lift
from prepare import source

here=Path(__file__).resolve().parent
ctx=m.create_standalone_context(require=450,backend='egl')
# Give both backends defined zero extension at the boundary, retaining upstream arithmetic.
ref=source().replace('imageLoad(imageIn,','safeLoad(')
ref=ref.replace('void main()', '''vec4 safeLoad(ivec2 p) {
    if(any(lessThan(p,ivec2(0))) || any(greaterThanEqual(p,imageSize(imageIn)))) return vec4(0);
    return imageLoad(imageIn,p);
}
void main()''')
ps=[ctx.compute_shader(s) for s in (ref,lift((here/'gfx1030.bin').read_bytes(),'glsl'))]
count=0
for w,h in ((64,64),(96,64),(128,128)):
    x,y=np.meshgrid(np.arange(w),np.arange(h))
    # Seed on a workgroup seam and at a real edge.
    seed=np.zeros((h,w,4),dtype='f2')
    seed[:,:,0]=.25*np.exp(-((x-15)**2+(y-16)**2)/8)+.22*np.exp(-(x*x+(y-9)**2)/8)
    tex=[[ctx.texture((w,h),4,dtype='f2') for _ in range(2)] for _ in ps]
    for pair in tex: pair[0].write(seed.tobytes())
    for i in range(12):
        a=i%2
        for p,pair in zip(ps,tex):
            pair[a].bind_to_image(1,read=True,write=False)
            pair[1-a].bind_to_image(0,read=False,write=True)
            p.run(w//16,h//16,1)
            ctx.memory_barrier()
        ref,lifted=[np.frombuffer(pair[1-a].read(),np.float16).reshape(h,w,4).astype('f4') for pair in tex]
        delta=np.abs(ref-lifted)
        assert np.isfinite(delta).all() and delta.max()<=.005,(w,h,i,delta.max())
        assert (lifted[:,:,2]<-.015).any() and (lifted[:,:,2]>.015).any()
        assert np.max(np.abs(lifted[:,0,0]))>.01
        count+=w*h
    print(w,h,float(delta.max()))
print(f'{ctx.info["GL_RENDERER"]}; 12 steps per size, {count} pixel checks')
