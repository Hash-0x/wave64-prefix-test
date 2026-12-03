"""Adapt only the STK source interface for the Vulkan capture."""
from pathlib import Path
import re

base = Path(__file__).resolve().parent
src = (base / 'upstream/motion_blur.frag').read_text()
src = re.sub(r'^uniform (?!sampler2D\b).*;\n', '', src, flags=re.M)
for slot, name in enumerate(('color_buffer', 'dtex')):
    src = src.replace(f'uniform sampler2D {name};',
                      f'layout(set=0,binding={slot}) uniform sampler2D {name};')
src = src.replace('out vec4 FragColor;', 'layout(location=0) out vec4 FragColor;')
src = src.replace('#stk_include "utils/getPosFromUVDepth.frag"',
                  (base / 'upstream/getPosFromUVDepth.frag').read_text())
Path('stk-adapter.frag').write_text('#version 450\nlayout(set=0,binding=2,std140) uniform Params {\nmat4 previous_viewproj;\nmat4 u_inverse_projection_matrix;\nmat4 u_inverse_view_matrix;\nvec2 u_screen;\nvec2 center;\nfloat boost_amount;\nfloat mask_radius;\n};\n' + src)
