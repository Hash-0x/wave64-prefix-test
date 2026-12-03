// Procedural 3D pond fixture. The impact, ripple update and Fresnel are lifted.
Texture2D<float4> RippleMap : register(t0);
SamplerState PondSampler : register(s0);
cbuffer Pond : register(b0) { float frame; float flat; };
#ifdef LIFTED_FRESNEL
#include "pond_fresnel.generated.hlsl"
float fresnel(float c, float eta) {
    // Bridge the standalone capture's positional input ABI back to cosine/IOR.
    return mainPS(float4(c*256.0, (eta-.65)*(128.0/.85), 0.0, 1.0)).w;
}
#else
float fresnel(float c, float eta) {
    float g=eta*eta-1+c*c;
    if(g<=0) return 1;
    g=sqrt(g);
    float a=(g-c)/(g+c), b=(c*(g+c)-1)/(c*(g-c)+1);
    return saturate(.5*a*a*(1+b*b));
}
#endif

float3 sky(float3 d) {
    float3 sun=normalize(float3(-.72,.26,.61));
    float glow=pow(saturate(dot(d,sun)),24);
    float disc=smoothstep(.998,.9995,dot(d,sun));
    return lerp(float3(.64,.36,.25),float3(.12,.29,.45),saturate(d.y*1.1))
        + glow*float3(.34,.23,.11)+disc*float3(.35,.25,.13);
}

float sphere(float3 eye,float3 dir,float3 center,float radius) {
    float3 q=eye-center;
    float b=dot(q,dir), h=b*b-dot(q,q)+radius*radius;
    return h>0?max(0,-b-sqrt(max(0,h))):0;
}
float3 ground(float3 p) {
    float tile=fmod(floor((p.x+50)*2.1)+floor((p.z+50)*2.1),2);
    float pattern=.5+.5*sin(p.x*11.4+sin(p.z*8.6))*cos(p.z*12.7);
    return lerp(float3(.24,.17,.12),float3(.5,.36,.22),.2+.22*tile+.45*pattern);
}
float4 pond_ps(float4 p : SV_Position) : SV_Target {
    const float t=frame/11.0;
    float3 eye=float3(lerp(2.4,-1.7,t),lerp(2.1,1.8,t),-5.4);
    float3 forward=normalize(float3(0,.15,.5)-eye);
    float3 right=normalize(cross(float3(0,1,0),forward));
    float3 up=cross(forward,right);
    float2 screen=(p.xy/float2(320,180)-.5)*float2(1.70,-.96);
    float3 d=normalize(forward+right*screen.x+up*screen.y);
    float plane=-eye.y/min(-.0001,d.y);
    float3 pos=eye+d*plane;
    const float2 impact=float2(-.625,.5);
    const float3 hitData[3]={float3(-.625,.5,2), float3(-.1875,.625,2), float3(-3.875,.125,6)};
    const float3 palette[3]={float3(.89,.36,.12),float3(.38,.72,.87),float3(.99,.74,.24)};
    float3 ball[3];
    float nearest=plane;
    int which=-1;
    [unroll] for(int i=0;i<3;++i){
        ball[i]=float3(hitData[i].x,.18+(hitData[i].z-frame)*.48,hitData[i].y);
        float hit=sphere(eye,d,ball[i],.18);
        if(hit>0 && hit<nearest){nearest=hit;which=i;}
    }
    if(which>=0){
        float3 n=normalize(eye+d*nearest-ball[which]);
        return float4(palette[which]*(.35+.65*saturate(dot(n,normalize(float3(-1,2,-1))))),1);
    }
    if(d.y>=0) return float4(sky(d),1);
    float2 uv=pos.xz*.125+.5;
    float shoreline=max(abs(pos.x),abs(pos.z));
    if(shoreline>=4.0){
        float fade=exp(-.027*plane);
        float3 color=ground(pos)*float3(.77,.85,.67);
        return float4(lerp(sky(d),color,fade),1);
    }

    float2 slope= RippleMap.Sample(PondSampler,uv).ba * (flat<.5?1.0:0.0);
    float2 breezy=.025*float2(sin(pos.z*2+frame*.21),cos(pos.x*3-frame*.17));
    float3 n=normalize(float3(-slope.x*2.7+breezy.x,1,-slope.y*2.7+breezy.y));
    const float eta=1.333;
    float f=fresnel(saturate(dot(-d,n)),eta);
    float3 reflected=sky(reflect(d,n));
    float3 bounce=normalize(reflect(d,n));
    [unroll] for(int i=0;i<3;++i){
        float3 toBall=ball[i]-pos;
        float along=max(0,dot(toBall,bounce));
        float reflectionMask=(1-smoothstep(.12,.22,length(toBall-bounce*along)))*saturate(ball[i].y*3);
        reflected=lerp(reflected,palette[i]*.75,reflectionMask);
    }
    float3 bend=refract(d,n,1/eta);
    float3 bed=pos+bend*(.72/max(.12,-bend.y));
    // Smooth band-limited patterns avoid a discontinuity when sample rounding differs.
    float3 bottom=float3(.11,.35,.29)
        +(.065*sin(bed.x*5)*cos(bed.z*5)+.028*sin(bed.x*9+bed.z*6)).xxx;
    float shallow=smoothstep(3.55,3.98,shoreline);
    bottom=lerp(bottom,float3(.34,.29,.18),shallow*.8);
    float3 outRgb=lerp(bottom,reflected,f);
    float shade=1-.33*exp(-dot(pos.xz-impact,pos.xz-impact)*4)*saturate(ball[0].y*3);
    return float4(saturate(outRgb*shade),.5+.45*f);
}
