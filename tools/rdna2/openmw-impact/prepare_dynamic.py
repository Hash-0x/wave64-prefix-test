"""Bind the original loop and parameters to a std140 Vulkan uniform block."""
from pathlib import Path
import sys
here=Path(__file__).resolve().parent
def source():
    s=(here/'blobber.frag').read_text()
    s=s.replace('#version 120','#version 450\n#extension GL_EXT_control_flow_attributes : require\nlayout(location=0) out vec4 result;')
    s=s.replace('uniform sampler2D imageIn;', 'layout(binding=0) uniform sampler2D imageIn;')
    s=s.replace('#define MAX_POSITIONS 100','').replace('uniform vec3 positions[MAX_POSITIONS];','''layout(std140,binding=2) uniform Inputs {
  vec3 positions[3];
  int positionCount;
  float osg_SimulationTime;
  vec2 offset;
};''')
    for line in ('uniform int positionCount;', 'uniform float osg_SimulationTime;', 'uniform vec2 offset;'):
        s=s.replace(line,'')
    s=s.replace('#include "lib/water/ripples.glsl"',(here.parent/'openmw-ripples/ripples.glsl').read_text())
    return s.replace("for (int", "[[dont_unroll]] for (int").replace('@rippleMapSize','128.0').replace('texture2D','texture').replace('gl_FragColor','result')
if __name__=='__main__':
    Path(sys.argv[1]).write_text(source())
