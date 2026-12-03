"""Small GLSL interface adaptation for the OpenMW compatibility pass."""
from pathlib import Path
import sys
here=Path(__file__).resolve().parent
def source():
    s=(here/'simulate.frag').read_text()
    s=s.replace('#version 120','#version 450\nlayout(location=0) out vec4 result;')
    s=s.replace('uniform sampler2D imageIn;', 'layout(binding=0) uniform sampler2D imageIn;')
    s=s.replace('#include "lib/water/ripples.glsl"', (here/'ripples.glsl').read_text())
    s=s.replace('@rippleMapSize', '128.0').replace('texture2D', 'texture').replace('gl_FragColor', 'result')
    return s

if __name__=='__main__':
    Path(sys.argv[1]).write_text(source())
