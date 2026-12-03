#version 450
layout(location=0) out vec4 pixel;
float fresnel_dielectric(vec3, vec3, float);
void main() {
  vec3 incoming = vec3(gl_FragCoord.x / 256.0, gl_FragCoord.y / 128.0, 0.0);
  vec3 normal = vec3(1.0, 0.0, 0.0);
  float eta = 0.65 + incoming.y * 0.85;
  float f = clamp(fresnel_dielectric(incoming, normal, eta), 0.0, 1.0);
  vec3 refracted = vec3(0.12, 0.32, 0.26);
  vec3 reflected = vec3(0.78, 0.84, 0.95);
  pixel = vec4(mix(refracted, reflected, f), f);
}
