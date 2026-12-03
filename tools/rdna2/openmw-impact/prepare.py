"""Specialize the upstream compatibility shader to one deterministic impact."""
from pathlib import Path
import sys
here=Path(__file__).resolve().parent
def source():
    s=(here/'blobber.frag').read_text()
    s=s.replace('#version 120','#version 450\nlayout(location=0) out vec4 result;')
    s=s.replace('uniform sampler2D imageIn;', 'layout(binding=0) uniform sampler2D imageIn;')
    s=s.replace('#define MAX_POSITIONS 100','').replace('uniform vec3 positions[MAX_POSITIONS];','const vec3 positions[1] = vec3[1](vec3(54.0,72.0,4.0));')
    s=s.replace('uniform int positionCount;','const int positionCount = 1;')
    s=s.replace('uniform float osg_SimulationTime;','const float osg_SimulationTime = 0.0;')
    s=s.replace('uniform vec2 offset;','const vec2 offset = vec2(0);')
    s=s.replace('#include "lib/water/ripples.glsl"',(here.parent/'openmw-ripples/ripples.glsl').read_text())
    return s.replace('@rippleMapSize','128.0').replace('texture2D','texture').replace('gl_FragColor','result')
if __name__=='__main__':
    Path(sys.argv[1]).write_text(source())
