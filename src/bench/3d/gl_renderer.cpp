#include "bench/3d/gl_renderer.hpp"
#include "bench/3d/board_model.hpp"
#include "bench/3d/gl3_procs.hpp"
#include "bench/3d/lighting.hpp"
#include "bench/3d/meshgen.hpp"
#include "bench/3d/pmod_cards.hpp"
#include "bench/3d/silkscreen.hpp"
#include "bench/3d/vga_texture.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

namespace vzlab::bench::d3d {

// ---- VgaTexture ----
void VgaTexture::upload_rgba(const uint8_t* rgba, uint32_t w, uint32_t h, bool linear) {
    if (!rgba || !w || !h) return;
    if (tex_ == 0u) {
        glGenTextures(1, &tex_); glBindTexture(GL_TEXTURE_2D, tex_);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
    } else glBindTexture(GL_TEXTURE_2D, tex_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    if (w != w_ || h != h_) {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, static_cast<GLsizei>(w), static_cast<GLsizei>(h), 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
        w_ = w; h_ = h;
    } else glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, static_cast<GLsizei>(w), static_cast<GLsizei>(h), GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    if (const int wf = linear ? GL_LINEAR : GL_NEAREST; filter_ != wf) {
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, wf);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, wf);
        filter_ = wf;
    }
    glBindTexture(GL_TEXTURE_2D, 0);
}
void VgaTexture::release() noexcept {
    if (tex_) glDeleteTextures(1, &tex_);
    tex_ = w_ = h_ = 0u; filter_ = -1;
}

namespace {
static_assert(std::is_standard_layout_v<Vertex>);

// ============================================================================
// OpenGL 3.3 Core Shaders
// ============================================================================
constexpr const char* kShadowVs = R"(#version 330 core
layout(location=0) in vec3 a_pos;
uniform mat4 u_light_vp, u_model;
void main(){ gl_Position = u_light_vp * u_model * vec4(a_pos,1.0); })";

constexpr const char* kShadowFs = "#version 330 core\nvoid main(){}";

constexpr const char* kSceneVs = R"(#version 330 core
layout(location=0) in vec3 a_pos; layout(location=1) in vec3 a_normal; layout(location=2) in vec2 a_uv;
layout(location=3) in vec3 a_color; layout(location=4) in float a_rough; layout(location=5) in float a_metal;
layout(location=6) in uint a_pid;
uniform mat4 u_model, u_view_proj;
out vec3 v_wp, v_wn, v_col; out vec2 v_uv; out float v_ro, v_me; flat out uint v_pid;
void main(){
 vec4 wp = u_model * vec4(a_pos,1.0); v_wp = wp.xyz;
 v_wn = normalize(transpose(inverse(mat3(u_model))) * a_normal);
 v_uv = a_uv; v_col = a_color; v_ro = a_rough; v_me = a_metal; v_pid = a_pid;
 gl_Position = u_view_proj * wp;
})";

constexpr const char* kSceneFs = R"(#version 330 core
in vec3 v_wp, v_wn, v_col; in vec2 v_uv; in float v_ro, v_me; flat in uint v_pid;
uniform int u_mode, u_oled_on, u_oled_inv, u_oled_ent, u_light_theme, u_rig;
uniform float u_oled_con, u_sh_tmm, u_sh_ires, u_top_b;
uniform vec3 u_cam, u_key_dir, u_oled_c, u_oled_sp, u_bg_e, u_bg_c, u_led_p[12];
uniform vec4 u_led_ci[12], u_lens_e;
uniform mat4 u_light_vp;
uniform sampler2D u_alb_ao, u_mat_n, u_oled_t, u_brdf;
uniform sampler2DShadow u_sh_map;
layout(location=0) out vec4 frag_color; layout(location=1) out uint frag_pid;
const float PI=3.14159265;
const vec2 kP9[9]=vec2[9](vec2(0),vec2(-.6134,.6175),vec2(.7519,.4533),vec2(-.8411,-.321),vec2(.17,-.8877),
 vec2(.9267,-.2412),vec2(-.2738,-.7812),vec2(-.1846,.9032),vec2(.4421,.7618));
float ign(vec2 p){ return fract(52.9829189*fract(dot(p,vec2(.06711056,.00583715)))); }
float pcf(vec3 wp,vec3 N,vec3 L,float r){
 vec4 lp=u_light_vp*vec4(wp+N*((1.45-.7*max(dot(N,L),0.))*u_sh_tmm)+L*(.42*u_sh_tmm),1.);
 vec3 pr=(lp.xyz/lp.w)*.5+.5;
 if(any(lessThanEqual(pr.xy,vec2(0)))||any(greaterThanEqual(pr.xy,vec2(1)))||pr.z>=1.) return 1.;
 float a=ign(gl_FragCoord.xy)*6.2831853, c=cos(a), s=sin(a), rad=r*u_sh_ires, sum=0.;
 mat2 R=mat2(c,-s,s,c);
 for(int i=0;i<9;++i) sum+=texture(u_sh_map,vec3(pr.xy+(R*kP9[i])*rad,pr.z));
 return sum/9.;
}
float D_GGX(float nh,float a){ float a2=a*a,d=(nh*a2-nh)*nh+1.; return a2/max(PI*d*d,1e-7); }
float V_GGX(float nv,float nl,float a){ float a2=a*a; return .5/max(nl*sqrt(nv*nv*(1.-a2)+a2)+nv*sqrt(nl*nl*(1.-a2)+a2),1e-5); }
vec3 F_S(float c,vec3 F0){ float t=clamp(1.-c,0.,1.),t2=t*t; return F0+(1.-F0)*(t2*t2*t); }
float F_Ss(float c,float F0){ float t=clamp(1.-c,0.,1.),t2=t*t; return F0+(1.-F0)*(t2*t2*t); }
float sbox(vec3 d,vec3 ax,float w1,float w2,float ro){
 float dz=dot(d,ax); if(dz<=-.25) return 0.;
 vec3 t1=normalize(cross(vec3(0,1,0),ax)), t2=cross(ax,t1);
 vec2 p=vec2(dot(d,t1),dot(d,t2))/max(dz,.16);
 float r2=ro*ro, f=mix(.05,1.3,r2);
 return (1.-smoothstep(w1-f*.2,w1+f,abs(p.x)))*(1.-smoothstep(w2-f*.2,w2+f,abs(p.y)))*smoothstep(-.12,.24,dz)*mix(1.,.3,r2);
}
vec3 senv(vec3 d,float ro){
 float r2=ro*ro, ds=u_rig==2?.24:(u_rig==1?.64:1.), bs=u_rig==2?.36:(u_rig==1?1.45:1.), rs=u_rig==2?.92:(u_rig==1?1.62:1.), nw=mix(.22,.55,r2);
 bool lt=u_light_theme!=0;
 vec3 dome=mix(lt?vec3(.09,.095,.105):vec3(.045,.053,.066), lt?vec3(.38,.38,.39):vec3(.24,.28,.34), smoothstep(.02,nw+.35,d.y));
 dome=mix(dome, lt?vec3(.32,.305,.285):vec3(.12,.135,.155), 1.-smoothstep(-(nw+.25),-.02,d.y))*ds;
 dome+=(lt?vec3(2.25,2.2,2.1):vec3(2.1,2.04,1.94))*sbox(d,normalize(vec3(-.62,.74,-.26)),.36,.26,ro)*bs;
 dome+=vec3(3.15,2.96,2.66)*sbox(d,normalize(vec3(-.76,.5,.41)),.17,.54,ro)*bs*mix(1.,.35,u_top_b);
 dome+=vec3(1.85,2.22,2.9)*sbox(d,normalize(vec3(.75,.46,-.47)),.16,.52,ro)*rs;
 dome+=vec3(.85,.9,.98)*sbox(d,normalize(vec3(.28,.66,-.7)),.28,.16,ro)*bs;
 dome+=vec3(1.05,1.08,1.15)*sbox(d,normalize(vec3(.16,.36,.92)),.52,.32,max(ro,.35))*(lt?.55:.3)*ds*mix(1.,.35,u_top_b);
 return dome;
}
vec3 sirr(vec3 N){
 bool lt=u_light_theme!=0; float ri=u_rig==2?.28:(u_rig==1?.88:1.);
 return (mix(lt?vec3(.3,.285,.265):vec3(.15,.165,.19), lt?vec3(.62,.61,.59):vec3(.46,.5,.56), N.y*.5+.5)
  +vec3(.24,.23,.21)*max(dot(N,normalize(u_key_dir)),0.)+vec3(.09,.12,.17)*max(dot(N,normalize(vec3(.68,.48,-.55))),0.))*ri;
}
vec3 dpbr(vec3 N,vec3 V,vec3 L,vec3 lc,vec3 alb,float a,float me,vec3 F0,float cc,float ca){
 float nl=max(dot(N,L),0.); if(nl<=0.) return vec3(0);
 float nv=max(dot(N,V),1e-4); vec3 H=normalize(L+V); float nh=max(dot(N,H),0.), lh=max(dot(L,H),0.);
 vec3 F=F_S(lh,F0), brdf=(1.-F)*(1.-me)*(alb/PI)+F*(D_GGX(nh,a)*V_GGX(nv,nl,a));
 if(cc>.001){ float Fc=F_Ss(lh,.04)*cc; brdf=brdf*(1.-Fc)+vec3(D_GGX(nh,ca)*(.25/max(lh*lh,1e-4))*Fc); }
 return brdf*lc*nl;
}
vec3 kcol(){ return u_rig==2?vec3(.95,.98,1.06):(u_rig==1?vec3(3.1,2.96,2.76):vec3(2.38,2.28,2.14)); }
void main(){
 vec3 V=normalize(u_cam-v_wp), N=normalize(v_wn);
 if(u_mode==1){
  frag_pid=0u; float rd=length(v_wp.xz/vec2(265.,220.)), rs=smoothstep(.05,1.,rd);
  vec3 cyc=mix(u_bg_c,u_bg_e,rs*rs);
  vec2 mm=v_wp.xz, fw=max(fwidth(mm),vec2(1e-4));
  vec2 d10=abs(fract(mm/10.+.5)-.5)*10., d50=abs(fract(mm/50.+.5)-.5)*50.;
  vec2 w10=max(vec2(.1),fw*.5), w50=max(vec2(.18),fw*.5);
  vec2 l10=(1.-smoothstep(w10,w10+fw,d10))*clamp(.1/w10,0.,1.), l50=(1.-smoothstep(w50,w50+fw,d50))*clamp(.18/w50,0.,1.);
  cyc*=1.+(u_light_theme!=0?-.16:.42)*max(max(l10.x,l10.y)*.45,max(l50.x,l50.y))*(1.-smoothstep(.35,.95,rd));
  float cv=pcf(v_wp,vec3(0,1,0),u_key_dir,mix(2.35,3.6,u_top_b));
  vec2 p=abs(v_wp.xz)-vec2(77.,64.3); float sdf=length(max(p,0.))+min(max(p.x,p.y),0.)-3.;
  float pen=smoothstep(-2.,22.,sdf), con=smoothstep(-.5,4.5,sdf), ft=smoothstep(2.,6.2,length(abs(v_wp.xz)-vec2(75.,62.3)));
  if(u_light_theme!=0){
   float cb=u_rig==2?.76:(u_rig==1?.48:.54), cs=mix(cb,min(cb+.12,1.),u_top_b);
   cyc*=mix(cs,1.,cv)*mix(.78,1.,pen)*mix(.68,1.,con)*mix(.45,1.,ft);
  } else {
   float cs=u_rig==2?.5:(u_rig==1?.36:.46);
   cyc*=mix(cs,1.,cv)*mix(mix(.54,.72,u_top_b),1.,pen)*mix(mix(.48,.62,u_top_b),1.,con)*mix(.32,1.,ft);
  }
  vec3 sp=vec3(0);
  if(rd<.72){ float sg=u_light_theme!=0?.32:.55;
   for(int i=0;i<12;++i){ float li=u_led_ci[i].a; if(li<=.001) continue;
    vec3 dv=u_led_p[i]-v_wp; float d2=dot(dv,dv); if(d2>324.) continue;
    float d=sqrt(d2), w=clamp(1.-d/18.,0.,1.);
    sp+=u_led_ci[i].rgb*(li*sg*max(dv.y/max(d,.01),0.)*w*w/(1.+.3*d2));
  }}
  frag_color=vec4(mix(cyc+sp,u_bg_e,smoothstep(.84,1.06,rd)),1.); return;
 }
 frag_pid=(u_mode==0)?1u:(v_pid+1u);
 vec3 du=dFdx(N), dv=dFdy(N); float gv=clamp(.25*(dot(du,du)+dot(dv,dv)),0.,.18);
 if(u_mode==3){
  float px=0.; if(u_oled_on!=0){ float c=clamp(u_oled_con,0.,1.), r=texture(u_oled_t,v_uv).r; px=u_oled_ent!=0?c:((u_oled_inv!=0?1.-r:r)*c); }
  float nv=max(dot(N,V),.001), ca=clamp(.0025+gv*.5,.0025,1.);
  vec3 dc=dpbr(N,V,u_key_dir,kcol()*pcf(v_wp,N,u_key_dir,1.5),vec3(.004,.007,.011),.16,0.,vec3(.04),.9,ca);
  vec3 ev=senv(reflect(-V,N),sqrt(ca))*(F_Ss(nv,.04)*.9);
  frag_color=vec4(max(vec3(.004,.007,.011)+dc+ev*.72+vec3(.1,.86,1.)*(px*(u_rig==2?2.65:(u_light_theme!=0?2.05:2.25))),vec3(0)),1.); return;
 }
 if(u_mode==4){
  float nv=max(dot(N,V),.001), ca=clamp(.01+gv*.5,.004,1.);
  vec3 roff=pow(max(v_col,vec3(0)),vec3(2.2))*.42, ev=senv(reflect(-V,N),sqrt(ca))*(F_Ss(nv,.05)*.92);
  vec3 ds=dpbr(N,V,u_key_dir,kcol(),roff,.14,0.,vec3(.05),.92,ca);
  float eg=u_rig==2?18.:(u_light_theme!=0?12.:14.5);
  frag_color=vec4(max(roff*sirr(N)+ds+ev*.65+u_lens_e.rgb*(u_lens_e.a*eg),vec3(0)),1.); return;
 }
 vec3 alb=pow(max(v_col,vec3(0)),vec3(2.2)); float ro=clamp(v_ro,.08,.98), me=clamp(v_me,0.,1.), ao=1., cc=0.;
 if(u_mode==0){
  vec4 aa=texture(u_alb_ao,v_uv), mn=texture(u_mat_n,v_uv);
  alb=aa.rgb; ao=aa.a; ro=clamp(mn.r,.08,.98); me=clamp(mn.g,0.,1.);
  vec2 nxz=mn.ba*2.-1.; N=normalize(vec3(nxz.x,sqrt(max(0.,1.-dot(nxz,nxz))),nxz.y));
  vec3 d1=dFdx(N), d2=dFdy(N); gv=clamp(.25*(dot(d1,d1)+dot(d2,d2)),0.,.18);
  cc=.32*(1.-smoothstep(.2,.6,me))*(1.-.8*smoothstep(.32,.56,dot(alb,vec3(.2126,.7152,.0722))));
 }
 float al=clamp(ro*ro+gv,.0064,1.), ra=sqrt(al), ca=clamp(.0256+gv*.5,.0064,1.), nv=max(dot(N,V),.001);
 vec3 R=reflect(-V,N), mf0=alb; float ml=dot(mf0,vec3(.2126,.7152,.0722));
 if(me>.5&&ml<.07) mf0=mix(mf0,vec3(.095,.104,.12),1.-smoothstep(.01,.07,ml));
 vec3 F0=mix(vec3(.04),mf0,me);
 vec2 br=texture(u_brdf,vec2(clamp(nv,.001,.999),clamp(ra,.02,.999))).rg;
 vec3 Fss=F0*br.x+br.y; float Ems=max(1.-(br.x+br.y),0.);
 vec3 Favg=F0+(1.-F0)/21., Fms=Fss*Favg/max(vec3(1)-Ems*Favg,vec3(1e-4));
 float sao=clamp(pow(nv+ao,exp2(-16.*ra-1.))-1.+ao,0.,1.);
 vec3 ibl=max(vec3(1)-Fss-Fms*Ems,vec3(0))*(1.-me)*alb*sirr(N)*ao+(Fss+Fms*Ems)*senv(R,ra)*sao;
 if(cc>.001){ float Fc=F_Ss(nv,.04)*cc; ibl=ibl*(1.-Fc)+senv(R,sqrt(ca))*Fc*sao; }
 vec3 col=ibl+dpbr(N,V,u_key_dir,kcol(),alb,al,me,F0,cc,ca)*pcf(v_wp,N,u_key_dir,1.55)*mix(.55,1.,ao);
 vec3 C2=u_rig==2?vec3(.32,.44,.68):(u_rig==1?vec3(.84,1.04,1.34):vec3(.56,.72,.94));
 col+=dpbr(N,V,normalize(vec3(.68,.48,-.55)),C2,alb,al,me,F0,cc,ca)*mix(.6,1.,ao);
 vec3 kD=(1.-F0)*(1.-me); float lb=u_rig==2?6.2:4.8;
 for(int i=0;i<12;++i){ float li=u_led_ci[i].a; if(li<=.001) continue;
  vec3 d=u_led_p[i]-v_wp; float d2=dot(d,d); if(d2>256.) continue;
  float l=sqrt(d2), w=clamp(1.-l/16.,0.,1.);
  col+=kD*alb*u_led_ci[i].rgb*(li*lb*max(dot(N,d/max(l,.01)),0.)*w*w/(1.+.35*d2));
 }
 if(u_oled_sp.r+u_oled_sp.g+u_oled_sp.b>.001){
  vec2 cl=clamp(v_wp.xz-u_oled_c.xz,vec2(-13.5,-4.1),vec2(13.5,4.1));
  vec3 d=vec3(u_oled_c.x+cl.x,u_oled_c.y,u_oled_c.z+cl.y)-v_wp; float d2=dot(d,d);
  if(d2<900.){ float l=sqrt(d2), w=clamp(1.-l/30.,0.,1.);
   col+=kD*alb*u_oled_sp*((u_rig==2?4.4:3.2)*max(dot(N,d/max(l,.01)),0.)*w*w/(1.+.14*d2));
 }}
 frag_color=vec4(max(col,vec3(0)),1.);
})";

constexpr const char* kBbVs = R"(#version 330 core
layout(location=0) in vec2 a_q; layout(location=1) in vec4 a_cr; layout(location=2) in vec4 a_ci; layout(location=3) in float a_m;
uniform mat4 u_vp; uniform vec3 u_cr, u_cu;
out vec2 v_q; flat out vec4 v_ci; flat out float v_m;
void main(){ v_q=a_q; v_ci=a_ci; v_m=a_m; gl_Position=u_vp*vec4(a_cr.xyz+(u_cr*a_q.x+u_cu*a_q.y)*a_cr.w,1.); })";

constexpr const char* kBbFs = R"(#version 330 core
in vec2 v_q; flat in vec4 v_ci; flat in float v_m; layout(location=0) out vec4 frag_color;
void main(){
 float r=length(v_q); if(r>1.) discard;
 int m=int(round(abs(v_m))); bool add=v_m<0.;
 if(m==1){ float rg=1.-smoothstep(.03,.14,abs(r-.72)); frag_color=vec4(v_ci.rgb*(rg*1.65),add?0.:clamp(rg,0.,1.)); }
 else if(m==2){ float rg=1.-smoothstep(.04,.18,abs(r-.72)), a=clamp(rg,0.,1.); vec3 e=v_ci.rgb*(rg*1.4*v_ci.a); frag_color=add?vec4(e,0.):vec4(e*a,a); }
 else { float oa=(1.-smoothstep(.84,.98,r))*.96, cm=1.-smoothstep(.56,.7,r), ch=1.-smoothstep(0.,.48,r);
  frag_color=vec4(mix(vec3(.02,.024,.032),v_ci.rgb*(v_ci.a*(.9+.18*ch)),cm)*oa,oa); }
})";

constexpr const char* kFsVs = R"(#version 330 core
layout(location=0) in vec2 a_q; out vec2 v_uv;
void main(){ v_uv=a_q*.5+.5; gl_Position=vec4(a_q,0.,1.); })";

constexpr const char* kMsaaFs = R"(#version 330 core
uniform sampler2DMS u_hdr; uniform usampler2DMS u_id; uniform int u_samps, u_has_id;
layout(location=0) out vec4 o_hdr; layout(location=1) out uint o_id;
void main(){
 ivec2 p=ivec2(gl_FragCoord.xy); vec3 acc=vec3(0); float ws=0.; uint ids[16]; int n=0;
 for(int i=0;i<u_samps;++i){ vec3 c=max(texelFetch(u_hdr,p,i).rgb,vec3(0)); float w=1./(1.+dot(c,vec3(.2126,.7152,.0722)));
  acc+=c*w; ws+=w; if(u_has_id!=0&&i<16) ids[n++]=texelFetch(u_id,p,i).r; }
 uint rid=0u;
 if(u_has_id!=0&&n>0){ int best=0; for(int i=0;i<n;++i){ int cv=0; for(int j=0;j<n;++j) if(ids[j]==ids[i]) ++cv; if(cv>best||(cv==best&&ids[i]>rid)){ best=cv; rid=ids[i]; } } }
 o_hdr=vec4(acc/max(ws,1e-5),1.); o_id=rid;
})";

constexpr const char* kBDownFs = R"(#version 330 core
in vec2 v_uv; uniform sampler2D u_src; uniform vec2 u_inv; uniform int u_first; uniform float u_th, u_kn; out vec4 fc;
float lm(vec3 c){ return dot(c,vec3(.2126,.7152,.0722)); }
vec3 tp(vec2 u){
 vec3 c=max(texture(u_src,u).rgb,vec3(0)); if(u_first==0) return c;
 c=clamp(c,vec3(0),vec3(64)); float b=lm(c), q=clamp(b-u_th+u_kn,0.,2.*u_kn);
 return c*(max(q*q/max(4.*u_kn,1e-4),b-u_th)/max(b,1e-4));
}
float kw(vec3 c){ return 1./(1.+lm(c)); }
void main(){
 vec2 d=u_inv;
 vec3 a=tp(v_uv+vec2(-2,2)*d),b=tp(v_uv+vec2(0,2)*d),c=tp(v_uv+vec2(2,2)*d),dd=tp(v_uv+vec2(-2,0)*d),e=tp(v_uv),f=tp(v_uv+vec2(2,0)*d);
 vec3 g=tp(v_uv+vec2(-2,-2)*d),h=tp(v_uv+vec2(0,-2)*d),i=tp(v_uv+vec2(2,-2)*d);
 vec3 j=tp(v_uv+vec2(-1,1)*d),k=tp(v_uv+vec2(1,1)*d),l=tp(v_uv+vec2(-1,-1)*d),m=tp(v_uv+vec2(1,-1)*d);
 vec3 g0=(j+k+l+m)*.25, g1=(a+b+dd+e)*.25, g2=(b+c+e+f)*.25, g3=(dd+e+g+h)*.25, g4=(e+f+h+i)*.25, col;
 if(u_first!=0){ float w0=.5*kw(g0),w1=.125*kw(g1),w2=.125*kw(g2),w3=.125*kw(g3),w4=.125*kw(g4);
  col=(g0*w0+g1*w1+g2*w2+g3*w3+g4*w4)/max(w0+w1+w2+w3+w4,1e-5); }
 else col=g0*.5+(g1+g2+g3+g4)*.125;
 fc=vec4(max(col,vec3(0)),1.);
})";

constexpr const char* kBUpFs = R"(#version 330 core
in vec2 v_uv; uniform sampler2D u_src; uniform vec2 u_inv; uniform float u_rad; out vec4 fc;
void main(){
 vec2 d=u_inv*u_rad;
 vec3 s=texture(u_src,v_uv).rgb*4.+(texture(u_src,v_uv+vec2(0,d.y)).rgb+texture(u_src,v_uv-vec2(d.x,0)).rgb
  +texture(u_src,v_uv+vec2(d.x,0)).rgb+texture(u_src,v_uv-vec2(0,d.y)).rgb)*2.
  +texture(u_src,v_uv+vec2(-d.x,d.y)).rgb+texture(u_src,v_uv+vec2(d.x,d.y)).rgb
  +texture(u_src,v_uv+vec2(-d.x,-d.y)).rgb+texture(u_src,v_uv+vec2(d.x,-d.y)).rgb;
 fc=vec4(max(s/16.,vec3(0)),1.);
})";

constexpr const char* kCompFs = R"(#version 330 core
in vec2 v_uv; uniform sampler2D u_hdr, u_blm; uniform usampler2D u_id;
uniform vec2 u_inv; uniform int u_fxaa, u_has_id; uniform float u_bstr;
uniform uint u_hov, u_sel, u_cmin, u_cmax; uniform vec3 u_chov, u_csel, u_ccrs; out vec4 fc;
vec3 pbrn(vec3 c){
 float x=min(c.r,min(c.g,c.b)); c-=(x<.08)?(x-6.25*x*x):.04;
 float pk=max(c.r,max(c.g,c.b)); if(pk<.76) return c;
 float np=1.-.0576/(pk-.52); c*=np/pk; return mix(c,vec3(np),1.-1./(.15*(pk-np)+1.));
}
vec3 srgb(vec3 c){ c=clamp(c,0.,1.); return mix(c*12.92,1.055*pow(c,vec3(1./2.4))-.055,step(vec3(.0031308),c)); }
vec3 samp(vec2 u){ return srgb(pbrn(max(texture(u_hdr,u).rgb,vec3(0))+max(texture(u_blm,u).rgb,vec3(0))*u_bstr)); }
float ol(ivec2 p,ivec2 sz,uint lo,uint hi){
 if(lo==0u||lo>hi) return 0.;
 ivec2 mp=sz-ivec2(1); uint cid=texelFetch(u_id,clamp(p,ivec2(0),mp),0).r;
 if(cid>=lo&&cid<=hi) return 0.;
 int r1=0,r2=0;
 for(int dy=-2;dy<=2;++dy) for(int dx=-2;dx<=2;++dx){ int d2=dx*dx+dy*dy; if(d2==0||d2>5) continue;
  uint s=texelFetch(u_id,clamp(p+ivec2(dx,dy),ivec2(0),mp),0).r; if(s>=lo&&s<=hi){ if(d2<=2) ++r1; else ++r2; } }
 return r1>0?clamp(.8+.2*(float(r1)/3.),0.,1.):(r2>0?clamp(float(r2)/5.,0.,1.)*.65:0.);
}
void main(){
 vec3 sM=samp(v_uv), oc=sM;
 if(u_fxaa!=0){
  const vec3 kL=vec3(.299,.587,.114);
  float nw=dot(samp(v_uv+vec2(-1,-1)*u_inv),kL), ne=dot(samp(v_uv+vec2(1,-1)*u_inv),kL);
  float sw=dot(samp(v_uv+vec2(-1,1)*u_inv),kL), se=dot(samp(v_uv+vec2(1,1)*u_inv),kL), lm=dot(sM,kL);
  float mn=min(lm,min(min(nw,ne),min(sw,se))), mx=max(lm,max(max(nw,ne),max(sw,se)));
  if(mx-mn>=max(.0312,mx*.125)){
   vec2 d=vec2(-((nw+ne)-(sw+se)),(nw+sw)-(ne+se)); float rd=max((nw+ne+sw+se)*.03125,1./128.);
   d=clamp(d/(min(abs(d.x),abs(d.y))+rd),vec2(-6.),vec2(6.))*u_inv;
   vec3 rA=.5*(samp(v_uv-d/6.)+samp(v_uv+d/6.)), rB=rA*.5+.25*(samp(v_uv-d*.5)+samp(v_uv+d*.5));
   float lB=dot(rB,kL); oc=(lB<mn||lB>mx)?rA:rB;
 }}
 bool hc=u_cmin!=0u&&u_cmin<=u_cmax;
 if(u_has_id!=0&&(u_hov!=0u||u_sel!=0u||hc)){
  ivec2 px=ivec2(gl_FragCoord.xy), sz=textureSize(u_id,0);
  if(hc) oc=mix(oc,u_ccrs,ol(px,sz,u_cmin,u_cmax));
  if(u_sel!=0u&&u_sel!=u_hov) oc=mix(oc,u_csel,ol(px,sz,u_sel,u_sel));
  if(u_hov!=0u) oc=mix(oc,u_chov,ol(px,sz,u_hov,u_hov));
 }
 float u=fract(52.9829189*fract(dot(gl_FragCoord.xy,vec2(.06711056,.00583715))))*2.-1.;
 float d=(u>=0.?1.:-1.)*(1.-sqrt(max(0.,1.-abs(u))))*(.5/255.);
 fc=vec4(clamp(oc+vec3(d),0.,1.),1.);
})";

// ============================================================================
// Move-only GL RAII Wrappers & Helpers
// ============================================================================
struct GlTex {
    GLuint id{0u};
    GlTex() = default; ~GlTex() { reset(); }
    GlTex(const GlTex&) = delete; GlTex& operator=(const GlTex&) = delete;
    GlTex(GlTex&& o) noexcept : id(std::exchange(o.id, 0u)) {}
    GlTex& operator=(GlTex&& o) noexcept { if (this != &o) { reset(); id = std::exchange(o.id, 0u); } return *this; }
    void reset(GLuint n = 0u) noexcept { if (id) glDeleteTextures(1, &id); id = n; }
    void release() noexcept { id = 0u; }
    explicit operator bool() const noexcept { return id != 0u; }
};

template <void (*Del)(const Gl3Procs&, GLuint)>
struct GlObj {
    const Gl3Procs* gl{nullptr}; GLuint id{0u};
    GlObj() = default; GlObj(const Gl3Procs* g, GLuint i) noexcept : gl(g), id(i) {} ~GlObj() { reset(); }
    GlObj(const GlObj&) = delete; GlObj& operator=(const GlObj&) = delete;
    GlObj(GlObj&& o) noexcept : gl(o.gl), id(std::exchange(o.id, 0u)) {}
    GlObj& operator=(GlObj&& o) noexcept { if (this != &o) { reset(); gl = o.gl; id = std::exchange(o.id, 0u); } return *this; }
    void reset(const Gl3Procs* g = nullptr, GLuint n = 0u) noexcept { if (id && gl) Del(*gl, id); gl = g; id = n; }
    void release() noexcept { id = 0u; gl = nullptr; }
    explicit operator bool() const noexcept { return id != 0u; }
};
void del_prog(const Gl3Procs& g, GLuint i) { if (g.DeleteProgram) g.DeleteProgram(i); }
void del_vao(const Gl3Procs& g, GLuint i)  { if (g.DeleteVertexArrays) g.DeleteVertexArrays(1, &i); }
void del_buf(const Gl3Procs& g, GLuint i)  { if (g.DeleteBuffers) g.DeleteBuffers(1, &i); }
void del_fbo(const Gl3Procs& g, GLuint i)  { if (g.DeleteFramebuffers) g.DeleteFramebuffers(1, &i); }
void del_rbo(const Gl3Procs& g, GLuint i)  { if (g.DeleteRenderbuffers) g.DeleteRenderbuffers(1, &i); }
using GlProg = GlObj<del_prog>; using GlVao = GlObj<del_vao>; using GlBuf = GlObj<del_buf>;
using GlFbo = GlObj<del_fbo>;   using GlRbo = GlObj<del_rbo>;

struct GlMesh {
    GlVao vao; GlBuf vbo, ebo;
    void upload(const Gl3Procs& gl, const std::vector<Vertex>& v, const std::vector<uint32_t>& idx) {
        GLuint va = 0, vb = 0, eb = 0; gl.GenVertexArrays(1, &va); gl.GenBuffers(1, &vb); gl.GenBuffers(1, &eb);
        vao.reset(&gl, va); vbo.reset(&gl, vb); ebo.reset(&gl, eb);
        gl.BindVertexArray(va);
        gl.BindBuffer(GL_ARRAY_BUFFER, vb); gl.BufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(v.size() * sizeof(Vertex)), v.data(), GL_STATIC_DRAW);
        gl.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, eb); gl.BufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(idx.size() * sizeof(uint32_t)), idx.data(), GL_STATIC_DRAW);
        const auto st = static_cast<GLsizei>(sizeof(Vertex));
        auto at = [&](GLuint l, GLint n, std::size_t o) { gl.EnableVertexAttribArray(l); gl.VertexAttribPointer(l, n, GL_FLOAT, GL_FALSE, st, reinterpret_cast<const void*>(o)); };
        at(0, 3, offsetof(Vertex, pos)); at(1, 3, offsetof(Vertex, normal)); at(2, 2, offsetof(Vertex, uv));
        at(3, 3, offsetof(Vertex, color)); at(4, 1, offsetof(Vertex, roughness)); at(5, 1, offsetof(Vertex, metallic));
        gl.EnableVertexAttribArray(6); gl.VertexAttribIPointer(6, 1, GL_UNSIGNED_INT, st, reinterpret_cast<const void*>(offsetof(Vertex, part_id)));
        gl.BindVertexArray(0);
    }
    static void draw(const DrawRange& r) noexcept {
        if (r.index_count) glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(r.index_count), GL_UNSIGNED_INT, reinterpret_cast<const void*>(static_cast<std::uintptr_t>(r.index_offset) * sizeof(uint32_t)));
    }
    void reset() noexcept { ebo.reset(); vbo.reset(); vao.reset(); }
    void release() noexcept { ebo.release(); vbo.release(); vao.release(); }
};

struct BbInst { float cx, cy, cz, rad, r, g, b, inten, mode; };
static_assert(sizeof(BbInst) == 9u * sizeof(float));

template <std::size_t N>
struct ShaderPack {
    GlProg prog;
    std::array<GLint, N> u{};
    void build(const Gl3Procs& gl, const char* vs, const char* fs, const std::array<const char*, N>& names) {
        auto comp = [&](GLenum t, const char* src) {
            GLuint s = gl.CreateShader(t); if (!s) throw std::runtime_error("glCreateShader failed");
            gl.ShaderSource(s, 1, &src, nullptr); gl.CompileShader(s);
            GLint ok = 0; gl.GetShaderiv(s, GL_COMPILE_STATUS, &ok);
            if (!ok) { GLint ln = 0; gl.GetShaderiv(s, GL_INFO_LOG_LENGTH, &ln); std::string lg(static_cast<std::size_t>(std::max(ln, 1)), '\0'); gl.GetShaderInfoLog(s, ln, nullptr, lg.data()); gl.DeleteShader(s); throw std::runtime_error("Shader compile failed: " + lg); }
            return s;
        };
        struct G { const Gl3Procs& g; GLuint id; ~G() { g.DeleteShader(id); } } v{gl, comp(GL_VERTEX_SHADER, vs)}, f{gl, comp(GL_FRAGMENT_SHADER, fs)};
        GLuint p = gl.CreateProgram(); if (!p) throw std::runtime_error("glCreateProgram failed");
        gl.AttachShader(p, v.id); gl.AttachShader(p, f.id); gl.LinkProgram(p);
        GLint ok = 0; gl.GetProgramiv(p, GL_LINK_STATUS, &ok);
        if (!ok) { GLint ln = 0; gl.GetProgramiv(p, GL_INFO_LOG_LENGTH, &ln); std::string lg(static_cast<std::size_t>(std::max(ln, 1)), '\0'); gl.GetProgramInfoLog(p, ln, nullptr, lg.data()); gl.DeleteProgram(p); throw std::runtime_error("Program link failed: " + lg); }
        prog.reset(&gl, p);
        for (std::size_t i = 0; i < N; ++i) u[i] = gl.GetUniformLocation(p, names[i]);
    }
    void reset() noexcept { prog.reset(); u.fill(-1); }
    void release() noexcept { prog.release(); }
};

GlTex make_tex2d(GLint ifmt, GLsizei w, GLsizei h, GLenum fmt, GLenum typ, const void* data, GLint filt, GLint wrap = GL_CLAMP_TO_EDGE) {
    GlTex t; glGenTextures(1, &t.id); glBindTexture(GL_TEXTURE_2D, t.id);
    if (w > 0 && h > 0) glTexImage2D(GL_TEXTURE_2D, 0, ifmt, w, h, 0, fmt, typ, data);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filt);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filt == GL_LINEAR_MIPMAP_LINEAR ? GL_LINEAR : filt);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
    return t;
}

Vec3 srgb_u8_lin(uint8_t r, uint8_t g, uint8_t b) noexcept {
    static const auto t = []() { std::array<float, 256> a{}; for (std::size_t i = 0; i < 256u; ++i) a[i] = std::pow(i / 255.f, 2.2f); return a; }();
    return {t[r], t[g], t[b]};
}

Vec3 invert_pbrn(const Vec3& tgt) noexcept {
    const Vec3 cl{std::clamp(tgt.x, 0.f, .995f), std::clamp(tgt.y, 0.f, .995f), std::clamp(tgt.z, 0.f, .995f)};
    Vec3 mid = cl;
    if (const float pk_o = std::max({cl.x, cl.y, cl.z}); pk_o >= .76f) {
        const float pk = .52f + .0576f / std::max(1.f - pk_o, 1e-4f), g = 1.f - 1.f / (.15f * (pk - pk_o) + 1.f);
        const float sc = (pk / std::max(pk_o, 1e-5f)) / std::max(1.f - g, 1e-4f);
        mid = {(cl.x - pk_o * g) * sc, (cl.y - pk_o * g) * sc, (cl.z - pk_o * g) * sc};
    }
    const float mn = std::min({mid.x, mid.y, mid.z}), off = mn < .04f ? (std::sqrt(std::max(mn, 0.f) / 6.25f) - mn) : .04f;
    return {mid.x + off, mid.y + off, mid.z + off};
}

std::vector<float> gen_brdf_lut(uint32_t sz = 128u) {
    constexpr uint32_t kS = 64u; std::vector<float> rg(static_cast<std::size_t>(sz) * sz * 2u, 0.f);
    for (uint32_t y = 0; y < sz; ++y) {
        const float r = std::clamp((y + .5f) / sz, .02f, 1.f), a = r * r, a2 = a * a;
        for (uint32_t x = 0; x < sz; ++x) {
            const float nv = std::clamp((x + .5f) / sz, .001f, 1.f), vx = std::sqrt(std::max(0.f, 1.f - nv * nv));
            float aa = 0.f, ab = 0.f;
            for (uint32_t i = 0; i < kS; ++i) {
                uint32_t b = (i << 16) | (i >> 16);
                b = ((b & 0x55555555u) << 1) | ((b & 0xAAAAAAAAu) >> 1);
                b = ((b & 0x33333333u) << 2) | ((b & 0xCCCCCCCCu) >> 2);
                b = ((b & 0x0F0F0F0Fu) << 4) | ((b & 0xF0F0F0F0u) >> 4);
                b = ((b & 0x00FF00FFu) << 8) | ((b & 0xFF00FF00u) >> 8);
                const float x1 = (i + .5f) / kS, x2 = static_cast<float>(b) * 2.3283064365386963e-10f;
                const float ct = std::sqrt(std::max(0.f, (1.f - x2) / (1.f + (a2 - 1.f) * x2))), st = std::sqrt(std::max(0.f, 1.f - ct * ct));
                const float vh = std::max(vx * std::cos(2.f * kPi * x1) * st + nv * ct, 0.f), nl = std::max(2.f * vh * ct - nv, 0.f);
                if (nl > 0.f) {
                    const float gv = nl * std::sqrt(nv*nv*(1.f-a2)+a2), gl_ = nv * std::sqrt(nl*nl*(1.f-a2)+a2);
                    const float gvis = (2.f*nl*nv / std::max(gv + gl_, 1e-6f)) * vh / std::max(ct * nv, 1e-6f);
                    const float om = 1.f - vh, fc = om*om*om*om*om;
                    aa += (1.f - fc) * gvis; ab += fc * gvis;
                }
            }
            const std::size_t idx = (static_cast<std::size_t>(y) * sz + x) * 2u;
            rg[idx] = aa / kS; rg[idx + 1u] = ab / kS;
        }
    }
    return rg;
}

struct ShadowFrustum { Mat4 lvp{Mat4::identity()}; Vec3 ldir{}; float tmm{0.1f}; };

ShadowFrustum calc_shadow(LightingRig rig, float yaw, float pitch, uint32_t res, bool cards, bool acl) noexcept {
    const Vec3 ld = quantized_key_light_direction(rig, yaw, pitch), ctr{0, 4, 0};
    const Mat4 lv = Mat4::look_at(ctr + ld * 120.f, ctr, std::abs(ld.y) > .99f ? Vec3{0, 0, -1} : Vec3{0, 1, 0});
    const float hx = cards ? 120.f : 93.f, hz = cards ? 110.f : 80.f, y0 = acl ? -20.f : -6.f, y1 = cards ? 34.f : 26.f;
    Vec3 lo{1e30f, 1e30f, 1e30f}, hi{-1e30f, -1e30f, -1e30f};
    for (int s = 0; s < 8; ++s) {
        const Vec3 p = lv.transform_point({(s & 4) ? hx : -hx, (s & 2) ? y1 : y0, (s & 1) ? hz : -hz});
        lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
        hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
    }
    return {Mat4::ortho(lo.x - 2.f, hi.x + 2.f, lo.y - 2.f, hi.y + 2.f, std::max(1.f, -hi.z - 4.f), -lo.z + 4.f) * lv,
            ld, std::max(hi.x - lo.x + 4.f, hi.y - lo.y + 4.f) / static_cast<float>(std::max(res, 1u))};
}

uint64_t shadow_hash(const SceneFrame& f, LightingRig rig, uint32_t res) noexcept {
    uint64_t h = fnv1a64_val(static_cast<uint8_t>(rig), fnv1a64_val(res, 14695981039346656037ULL));
    const Vec3 ld = quantized_key_light_direction(rig, f.camera_yaw_deg, f.camera_pitch_deg);
    for (float v : {ld.x, ld.y, ld.z}) h = fnv1a64_float(v, h);
    h = fnv1a64_val(static_cast<uint64_t>(f.dynamic_parts.size()), h);
    for (const auto& dp : f.dynamic_parts) { h = fnv1a64_val(dp.part_id, h); for (float v : dp.model.m) h = fnv1a64_float(v, h); }
    for (int p : {f.pmod_cards.oled_port, f.pmod_cards.acl_port, f.pmod_cards.ssd_port}) h = fnv1a64_val(int32_t(p), h);
    if (f.pmod_cards.acl_port >= 0 && f.pmod_cards.acl_port <= 3) {
        auto q = [](float v) { return int32_t(std::lround((std::isfinite(v) ? std::clamp(v, -85.f, 85.f) : 0.f) * 10.f)); };
        h = fnv1a64_val(q(f.pmod_cards.acl_roll_deg), fnv1a64_val(q(f.pmod_cards.acl_pitch_deg), h));
    }
    return h;
}

void flip_rows(uint32_t w, uint32_t h, const std::vector<uint8_t>& bu, std::vector<uint8_t>& out) {
    out.resize(bu.size()); const std::size_t rb = static_cast<std::size_t>(w) * 4u;
    for (uint32_t y = 0; y < h; ++y) std::memcpy(out.data() + y * rb, bu.data() + (h - 1u - y) * rb, rb);
}

enum ScU {
    SU_MODEL, SU_VP, SU_MODE, SU_CAM, SU_ALB, SU_MAT, SU_OLED_T, SU_OLED_ON, SU_OLED_INV, SU_OLED_ENT, SU_OLED_CON,
    SU_BRDF, SU_SH_MAP, SU_LVP, SU_KEY, SU_TMM, SU_IRES, SU_LED_P, SU_LED_CI, SU_LENS, SU_OLED_C, SU_OLED_SP,
    SU_BGE, SU_BGC, SU_LT, SU_RIG, SU_TOPB, SU_COUNT
};
enum CmpU { CU_HDR, CU_BLM, CU_ID, CU_INV, CU_FXAA, CU_BSTR, CU_HASID, CU_HOV, CU_SEL, CU_CMIN, CU_CMAX, CU_CHOV, CU_CSEL, CU_CCRS, CU_COUNT };

} // namespace

struct GlRenderer::Impl {
    explicit Impl(bool fsw) : force_sw(fsw) {
        for (const auto& p : kBoardParts)
            if (p.emissive_index >= 0 && p.emissive_index < 12)
                led_pos[static_cast<std::size_t>(p.emissive_index)] = {p.center_mm.x, p.center_mm.y + p.size_mm.y * .5f + .35f, p.center_mm.z};
        if (const PartSpec* o = find_part_by_name("DISP1")) oled_ctr = {o->center_mm.x + .8f, kBoardThicknessMm + 3.58f, o->center_mm.z};
        sync_theme();
    }
    ~Impl() {
        if (bake_thr.joinable()) bake_thr.join();
        if ((init_ok || procs_ok) && SDL_GL_GetCurrentContext()) destroy_gl();
        else release_no_gl();
    }

    void sync_theme() noexcept {
        const auto& t = theme_tokens(theme);
        is_light = t.is_dark ? 0 : 1;
        bg_edge = invert_pbrn({srgb_to_linear(t.cyclorama_edge.r), srgb_to_linear(t.cyclorama_edge.g), srgb_to_linear(t.cyclorama_edge.b)});
        bg_ctr  = invert_pbrn({srgb_to_linear(t.cyclorama_center.r), srgb_to_linear(t.cyclorama_center.g), srgb_to_linear(t.cyclorama_center.b)});
        bstr = rig == LightingRig::DarkLab ? .36f : (!t.is_dark ? .16f : .28f);
        o_hov = t.is_dark ? ColorRgba::from_hex(0x5CC8FF) : ColorRgba::from_hex(0x0A6E9E);
        o_sel = t.is_dark ? ColorRgba::from_hex(0x3DDC97) : ColorRgba::from_hex(0x047857);
        o_crs = t.is_dark ? ColorRgba::from_hex(0xF5A524) : ColorRgba::from_hex(0xD97706);
    }

    void release_no_gl() noexcept {
        msaa_fbo.release(); msaa_hdr.release(); msaa_id.release(); msaa_dep.release();
        hdr_fbo.release(); hdr_tex.release(); id_tex.release(); hdr_dep.release();
        res_fbo.release(); res_tex.release(); sh_fbo.release(); sh_dep.release();
        for (std::size_t i = 0; i < kBloom; ++i) { bl_fbo[i].release(); bl_tex[i].release(); }
        brdf_t.release(); alb_t.release(); mat_t.release(); oled_t.release(); poled_t.release();
        m_board.release(); m_poled.release(); m_pacl.release(); m_pssd.release();
        q_vbo.release(); q_vao.release(); bb_vbo.release(); bb_vao.release();
        p_sh.release(); p_sc.release(); p_bb.release(); p_mr.release(); p_bd.release(); p_bu.release(); p_cmp.release();
    }
    void release_fbo() noexcept {
        msaa_fbo.reset(); msaa_hdr.reset(); msaa_id.reset(); msaa_dep.reset();
        hdr_fbo.reset(); hdr_tex.reset(); id_tex.reset(); hdr_dep.reset(); res_fbo.reset(); res_tex.reset();
        for (std::size_t i = 0; i < kBloom; ++i) { bl_fbo[i].reset(); bl_tex[i].reset(); bl_w[i] = bl_h[i] = 0u; }
        fw = fh = 0u; fmsaa = id_mrt = false; fsamps = 1u;
    }
    void destroy_gl() {
        if (bake_thr.joinable()) bake_thr.join();
        { std::lock_guard<std::mutex> lk(bake_mtx); pend_bake.reset(); bake_done = false; }
        stats.pcb_baked = stats.pcb_bake_done = false;
        if (!init_ok && !procs_ok) return;
        release_fbo(); sh_fbo.reset(); sh_dep.reset(); sh_res = 0u; sh_dirty = true;
        brdf_t.reset(); alb_t.reset(); mat_t.reset(); oled_t.reset(); poled_t.reset(); vga_t.release();
        m_board.reset(); m_poled.reset(); m_pacl.reset(); m_pssd.reset();
        q_vbo.reset(); q_vao.reset(); bb_vbo.reset(); bb_vao.reset();
        p_sh.reset(); p_sc.reset(); p_bb.reset(); p_mr.reset(); p_bd.reset(); p_bu.reset(); p_cmp.reset();
        init_ok = procs_ok = false;
    }

    bool ensure_shadow(QualityTier t) {
        const uint32_t tgt = std::min(t == QualityTier::Gpu ? 2048u : 1024u, static_cast<uint32_t>(std::max(max_tex, 512)));
        if (sh_fbo && sh_res == tgt) return false;
        sh_fbo.reset(); sh_dep.reset(); sh_res = 0u; sh_dirty = true;
        sh_dep = make_tex2d(GL_DEPTH_COMPONENT24, static_cast<GLsizei>(tgt), static_cast<GLsizei>(tgt), GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr, GL_LINEAR, GL_CLAMP_TO_BORDER);
        constexpr std::array<float, 4> kB{1, 1, 1, 1}; gl.TexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, kB.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL); glBindTexture(GL_TEXTURE_2D, 0);
        GLuint f = 0; gl.GenFramebuffers(1, &f); sh_fbo.reset(&gl, f); gl.BindFramebuffer(GL_FRAMEBUFFER, f);
        gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, sh_dep.id, 0);
        glDrawBuffer(GL_NONE); glReadBuffer(GL_NONE);
        if (gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) { gl.BindFramebuffer(GL_FRAMEBUFFER, 0); sh_fbo.reset(); sh_dep.reset(); throw std::runtime_error("Shadow FBO incomplete"); }
        gl.BindFramebuffer(GL_FRAMEBUFFER, 0); sh_res = stats.shadow_map_res = tgt; sh_dirty = true; return true;
    }

    bool ensure_fbo(uint32_t w, uint32_t h, QualityTier t) {
        const uint32_t md = static_cast<uint32_t>(std::max(max_tex, 1)), cw = std::clamp(w, 1u, md), ch = std::clamp(h, 1u, md);
        const int cap = std::min({4, max_s, max_cs, max_is});
        bool want = (t == QualityTier::Gpu) && cap >= 2 && !msaa_off;
        if (res_fbo && fw == cw && fh == ch && fmsaa == want) return false;
        release_fbo();
        const auto gw = static_cast<GLsizei>(cw), gh = static_cast<GLsizei>(ch);
        auto gfbo = [&]() { GLuint f = 0; gl.GenFramebuffers(1, &f); return GlFbo(&gl, f); };
        auto adep = [&](GlRbo& r, GLsizei s) {
            GLuint id = 0; gl.GenRenderbuffers(1, &id); r.reset(&gl, id); gl.BindRenderbuffer(GL_RENDERBUFFER, id);
            if (s > 1) gl.RenderbufferStorageMultisample(GL_RENDERBUFFER, s, GL_DEPTH_COMPONENT24, gw, gh);
            else gl.RenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, gw, gh);
            gl.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, id);
        };
        constexpr std::array<GLenum, 2> kM2{GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1}; constexpr GLenum kM1 = GL_COLOR_ATTACHMENT0;

        res_tex = make_tex2d(GL_RGBA8, gw, gh, GL_RGBA, GL_UNSIGNED_BYTE, nullptr, GL_LINEAR);
        res_fbo = gfbo(); gl.BindFramebuffer(GL_FRAMEBUFFER, res_fbo.id);
        gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, res_tex.id, 0);
        if (gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) { gl.BindFramebuffer(GL_FRAMEBUFFER, 0); release_fbo(); throw std::runtime_error("Resolve FBO incomplete"); }

        hdr_tex = make_tex2d(GL_RGBA16F, gw, gh, GL_RGBA, GL_HALF_FLOAT, nullptr, GL_LINEAR);
        id_tex  = make_tex2d(GL_R16UI, gw, gh, GL_RED_INTEGER, GL_UNSIGNED_SHORT, nullptr, GL_NEAREST);
        hdr_fbo = gfbo(); gl.BindFramebuffer(GL_FRAMEBUFFER, hdr_fbo.id);
        gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, hdr_tex.id, 0);
        gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, id_tex.id, 0);
        gl.DrawBuffers(2, kM2.data());
        if (!want) adep(hdr_dep, 1);
        id_mrt = true;
        if (gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, 0, 0);
            gl.DrawBuffers(1, &kM1); id_tex.reset(); id_mrt = false;
            if (gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) { gl.BindFramebuffer(GL_FRAMEBUFFER, 0); release_fbo(); throw std::runtime_error("HDR FBO incomplete"); }
        }
        uint32_t as = 1u;
        if (want) {
            const auto sm = static_cast<GLsizei>(cap);
            glGenTextures(1, &msaa_hdr.id); glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, msaa_hdr.id); gl.TexImage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, sm, GL_RGBA16F, gw, gh, GL_TRUE);
            if (id_mrt) { glGenTextures(1, &msaa_id.id); glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, msaa_id.id); gl.TexImage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, sm, GL_R16UI, gw, gh, GL_TRUE); }
            glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, 0);
            msaa_fbo = gfbo(); gl.BindFramebuffer(GL_FRAMEBUFFER, msaa_fbo.id);
            gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D_MULTISAMPLE, msaa_hdr.id, 0);
            if (id_mrt) { gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D_MULTISAMPLE, msaa_id.id, 0); gl.DrawBuffers(2, kM2.data()); }
            else gl.DrawBuffers(1, &kM1);
            adep(msaa_dep, sm);
            if (gl.CheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE) as = static_cast<uint32_t>(sm);
            else {
                gl.BindFramebuffer(GL_FRAMEBUFFER, 0); msaa_fbo.reset(); msaa_hdr.reset(); msaa_id.reset(); msaa_dep.reset();
                msaa_off = stats.msaa_fallback = true; want = false;
                gl.BindFramebuffer(GL_FRAMEBUFFER, hdr_fbo.id); adep(hdr_dep, 1);
                if (gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) { gl.BindFramebuffer(GL_FRAMEBUFFER, 0); release_fbo(); throw std::runtime_error("HDR fallback incomplete"); }
            }
        }
        uint32_t bw = cw, bh = ch;
        for (std::size_t i = 0; i < kBloom; ++i) {
            bw = std::max(1u, bw >> 1u); bh = std::max(1u, bh >> 1u); bl_w[i] = bw; bl_h[i] = bh;
            bl_tex[i] = make_tex2d(GL_RGBA16F, static_cast<GLsizei>(bw), static_cast<GLsizei>(bh), GL_RGBA, GL_HALF_FLOAT, nullptr, GL_LINEAR);
            bl_fbo[i] = gfbo(); gl.BindFramebuffer(GL_FRAMEBUFFER, bl_fbo[i].id);
            gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, bl_tex[i].id, 0);
            if (gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) { gl.BindFramebuffer(GL_FRAMEBUFFER, 0); release_fbo(); throw std::runtime_error("Bloom FBO incomplete"); }
        }
        gl.BindFramebuffer(GL_FRAMEBUFFER, 0); gl.BindRenderbuffer(GL_RENDERBUFFER, 0); glBindTexture(GL_TEXTURE_2D, 0);
        fw = stats.fbo_w = cw; fh = stats.fbo_h = ch; fmsaa = want; fsamps = stats.msaa_samples = as; stats.id_mrt_active = id_mrt;
        return true;
    }

    void apply_aniso(QualityTier t) {
        const float a = t == QualityTier::Gpu ? max_aniso : 1.f;
        if (max_aniso > 1.f) { for (GLuint id : {alb_t.id, mat_t.id}) if (id) { glBindTexture(GL_TEXTURE_2D, id); glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, a); } glBindTexture(GL_TEXTURE_2D, 0); }
        cur_aniso = stats.max_anisotropy = a;
    }
    void upload_pcb(const PcbTextureSet& tex, bool fin) {
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        auto up = [&](GLuint tid, GLint fm, const std::vector<uint8_t>& b, const std::vector<PcbMipLevel>& ms) {
            glBindTexture(GL_TEXTURE_2D, tid); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, static_cast<GLint>(ms.size()));
            glTexImage2D(GL_TEXTURE_2D, 0, fm, static_cast<GLsizei>(tex.width), static_cast<GLsizei>(tex.height), 0, GL_RGBA, GL_UNSIGNED_BYTE, b.data());
            for (std::size_t i = 0; i < ms.size(); ++i) glTexImage2D(GL_TEXTURE_2D, static_cast<GLint>(i + 1u), fm, static_cast<GLsizei>(ms[i].width), static_cast<GLsizei>(ms[i].height), 0, GL_RGBA, GL_UNSIGNED_BYTE, ms[i].rgba.data());
        };
        up(alb_t.id, GL_SRGB8_ALPHA8, tex.albedo_ao_rgba, tex.albedo_ao_mips);
        up(mat_t.id, GL_RGBA8, tex.material_normal_rgba, tex.material_normal_mips);
        glBindTexture(GL_TEXTURE_2D, 0); apply_aniso(stats.tier); stats.pcb_tex_res = tex.width;
        if (fin) stats.pcb_baked = true;
    }
    bool poll_bake() {
        std::optional<PcbTextureSet> rd; bool dn = false;
        { std::lock_guard<std::mutex> lk(bake_mtx); if (pend_bake) { rd = std::move(pend_bake); pend_bake.reset(); } dn = bake_done; }
        if (rd) { upload_pcb(*rd, true); stats.pcb_bake_done = true; return true; }
        if (dn) stats.pcb_bake_done = true;
        return false;
    }

    void draw_cards(const SceneFrame& fr, GLint u_mod, bool shadow_only) {
        if (m_poled.vao) if (const auto tf = pmod_oled_card_transform(fr.pmod_cards.oled_port)) {
            gl.BindVertexArray(m_poled.vao.id); gl.UniformMatrix4fv(u_mod, 1, GL_FALSE, tf->model.m.data());
            if (!shadow_only) gl.Uniform1i(p_sc.u[SU_MODE], 2);
            GlMesh::draw(r_poled_b);
            if (r_poled_g.index_count) {
                if (!shadow_only) {
                    gl.ActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, poled_t.id);
                    gl.Uniform1i(p_sc.u[SU_OLED_ON], (fr.pmod_cards.oled_valid && fr.pmod_cards.oled_display_on) ? 1 : 0);
                    gl.Uniform1i(p_sc.u[SU_OLED_INV], fr.pmod_cards.oled_inverted ? 1 : 0);
                    gl.Uniform1i(p_sc.u[SU_OLED_ENT], fr.pmod_cards.oled_entire_on ? 1 : 0);
                    gl.Uniform1f(p_sc.u[SU_OLED_CON], fr.pmod_cards.oled_contrast / 255.f);
                    gl.Uniform1i(p_sc.u[SU_MODE], 3);
                }
                GlMesh::draw(r_poled_g);
                if (!shadow_only) {
                    glBindTexture(GL_TEXTURE_2D, oled_t.id);
                    gl.Uniform1i(p_sc.u[SU_OLED_ON], 1); gl.Uniform1i(p_sc.u[SU_OLED_INV], 0); gl.Uniform1i(p_sc.u[SU_OLED_ENT], 0); gl.Uniform1f(p_sc.u[SU_OLED_CON], 1.f);
                }
            }
        }
        if (m_pacl.vao) if (const auto tf = pmod_acl_card_transform(fr.pmod_cards.acl_port, fr.pmod_cards.acl_pitch_deg, fr.pmod_cards.acl_roll_deg)) {
            gl.BindVertexArray(m_pacl.vao.id); gl.UniformMatrix4fv(u_mod, 1, GL_FALSE, tf->model.m.data());
            if (!shadow_only) gl.Uniform1i(p_sc.u[SU_MODE], 2);
            GlMesh::draw(r_pacl_b);
        }
        if (m_pssd.vao) if (const auto tf = pmod_ssd_card_transform(fr.pmod_cards.ssd_port)) {
            gl.BindVertexArray(m_pssd.vao.id); gl.UniformMatrix4fv(u_mod, 1, GL_FALSE, tf->model.m.data());
            if (!shadow_only) gl.Uniform1i(p_sc.u[SU_MODE], 2);
            GlMesh::draw(r_pssd_b);
            if (!shadow_only) {
                gl.Uniform1i(p_sc.u[SU_MODE], 4);
                for (std::size_t i = 0; i < 14u; ++i) {
                    if (!r_pssd_s[i].index_count) continue;
                    gl.Uniform4f(p_sc.u[SU_LENS], 1.f, .08f, .04f, std::clamp(fr.pmod_cards.ssd_seg_glow[i], 0.f, 1.f));
                    GlMesh::draw(r_pssd_s[i]);
                }
            }
        }
    }

    bool force_sw{false}, init_ok{false}, procs_ok{false};
    Gl3Procs gl{}; std::string ren_name{};
    QualityTier det_tier{QualityTier::Gpu}; std::optional<QualityTier> tier_ov{};
    GLint max_s{1}, max_cs{1}, max_is{1}, max_tex{2048};
    float max_aniso{1.f}, cur_aniso{1.f};

    ShaderPack<2> p_sh; ShaderPack<SU_COUNT> p_sc; ShaderPack<3> p_bb; ShaderPack<4> p_mr;
    ShaderPack<5> p_bd; ShaderPack<3> p_bu; ShaderPack<CU_COUNT> p_cmp;

    ThemeId theme{ThemeId::ObsidianStudio}; LightingRig rig{LightingRig::Studio};
    int is_light{0}; Vec3 bg_edge{}, bg_ctr{}; float bstr{.28f}; ColorRgba o_hov{}, o_sel{}, o_crs{};

    GlMesh m_board, m_poled, m_pacl, m_pssd;
    std::vector<DrawRange> ranges{};
    DrawRange r_poled_b{}, r_poled_g{}, r_pacl_b{}, r_pssd_b{}; std::array<DrawRange, 14> r_pssd_s{};
    GlVao q_vao, bb_vao; GlBuf q_vbo, bb_vbo; std::vector<BbInst> bb_batch{};
    GlTex alb_t, mat_t, oled_t, poled_t, brdf_t; VgaTexture vga_t{};

    GlFbo sh_fbo; GlTex sh_dep; uint32_t sh_res{0u}; bool sh_dirty{true}; uint64_t sh_hash{0u}; ShadowFrustum sh_fr{};
    GlFbo msaa_fbo, hdr_fbo, res_fbo; GlTex msaa_hdr, msaa_id, hdr_tex, id_tex, res_tex; GlRbo msaa_dep, hdr_dep;
    static constexpr std::size_t kBloom = 4u;
    std::array<GlFbo, kBloom> bl_fbo{}; std::array<GlTex, kBloom> bl_tex{}; std::array<uint32_t, kBloom> bl_w{}, bl_h{};
    uint32_t fw{0u}, fh{0u}, fsamps{1u}; bool fmsaa{false}, id_mrt{false}, msaa_off{false};

    std::array<Vec3, 12> led_pos{}; Vec3 oled_ctr{}, oled_spill{};
    std::array<uint8_t, 4096> oled_b{}, poled_b{};
    bool oled_dirty{true}, poled_dirty{true}, pend_redraw{true};
    std::mutex bake_mtx{}; std::optional<PcbTextureSet> pend_bake{}; bool bake_done{false}; std::thread bake_thr{};
    GlRendererStats stats{};
};

GlRenderer::GlRenderer(bool fsw) : impl_(std::make_unique<Impl>(fsw)) {}
GlRenderer::~GlRenderer() = default;

void GlRenderer::init() {
    if (impl_->init_ok) return;
    try {
        impl_->gl.load(); impl_->procs_ok = true;
        const auto& gl = impl_->gl;
        const GLubyte* rn = glGetString(GL_RENDERER);
        impl_->ren_name = rn ? reinterpret_cast<const char*>(rn) : "Unknown GL Renderer";
        impl_->det_tier = select_tier(impl_->ren_name, impl_->force_sw);
        impl_->stats.tier = impl_->tier_ov.value_or(impl_->det_tier);
        glGetIntegerv(GL_MAX_SAMPLES, &impl_->max_s); glGetIntegerv(GL_MAX_COLOR_TEXTURE_SAMPLES, &impl_->max_cs);
        glGetIntegerv(GL_MAX_INTEGER_SAMPLES, &impl_->max_is); glGetIntegerv(GL_MAX_TEXTURE_SIZE, &impl_->max_tex);
        impl_->max_aniso = gl.query_max_anisotropy(16.f);

        impl_->p_sh.build(gl, kShadowVs, kShadowFs, {"u_light_vp", "u_model"});
        impl_->p_sc.build(gl, kSceneVs, kSceneFs, {
            "u_model", "u_view_proj", "u_mode", "u_cam", "u_alb_ao", "u_mat_n", "u_oled_t", "u_oled_on", "u_oled_inv",
            "u_oled_ent", "u_oled_con", "u_brdf", "u_sh_map", "u_light_vp", "u_key_dir", "u_sh_tmm", "u_sh_ires",
            "u_led_p", "u_led_ci", "u_lens_e", "u_oled_c", "u_oled_sp", "u_bg_e", "u_bg_c", "u_light_theme", "u_rig", "u_top_b"});
        impl_->p_bb.build(gl, kBbVs, kBbFs, {"u_vp", "u_cr", "u_cu"});
        impl_->p_mr.build(gl, kFsVs, kMsaaFs, {"u_hdr", "u_id", "u_samps", "u_has_id"});
        impl_->p_bd.build(gl, kFsVs, kBDownFs, {"u_src", "u_inv", "u_first", "u_th", "u_kn"});
        impl_->p_bu.build(gl, kFsVs, kBUpFs, {"u_src", "u_inv", "u_rad"});
        impl_->p_cmp.build(gl, kFsVs, kCompFs, {
            "u_hdr", "u_blm", "u_id", "u_inv", "u_fxaa", "u_bstr", "u_has_id", "u_hov", "u_sel", "u_cmin", "u_cmax", "u_chov", "u_csel", "u_ccrs"});

        MeshData m = generate_zedboard_mesh();
        impl_->stats.triangles = m.total_triangles(); impl_->ranges = std::move(m.ranges); impl_->m_board.upload(gl, m.vertices, m.indices);
        const auto oc = generate_pmod_oled_card_mesh(); impl_->r_poled_b = oc.body; impl_->r_poled_g = oc.glass; impl_->m_poled.upload(gl, oc.vertices, oc.indices);
        const auto ac = generate_pmod_acl_card_mesh();  impl_->r_pacl_b = ac.body; impl_->m_pacl.upload(gl, ac.vertices, ac.indices);
        const auto sc = generate_pmod_ssd_card_mesh();  impl_->r_pssd_b = sc.body; impl_->r_pssd_s = sc.seg_ranges; impl_->m_pssd.upload(gl, sc.vertices, sc.indices);

        constexpr std::array<float, 12> kQ{-1,-1, 1,-1, 1,1, -1,-1, 1,1, -1,1};
        GLuint qva = 0, qvb = 0, bva = 0, bvb = 0;
        gl.GenVertexArrays(1, &qva); gl.GenBuffers(1, &qvb); impl_->q_vao.reset(&gl, qva); impl_->q_vbo.reset(&gl, qvb);
        gl.BindVertexArray(qva); gl.BindBuffer(GL_ARRAY_BUFFER, qvb); gl.BufferData(GL_ARRAY_BUFFER, sizeof(kQ), kQ.data(), GL_STATIC_DRAW);
        gl.EnableVertexAttribArray(0); gl.VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 8, nullptr);
        gl.GenVertexArrays(1, &bva); gl.GenBuffers(1, &bvb); impl_->bb_vao.reset(&gl, bva); impl_->bb_vbo.reset(&gl, bvb);
        gl.BindVertexArray(bva); gl.BindBuffer(GL_ARRAY_BUFFER, qvb);
        gl.EnableVertexAttribArray(0); gl.VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 8, nullptr);
        gl.BindBuffer(GL_ARRAY_BUFFER, bvb); gl.BufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(256u * sizeof(BbInst)), nullptr, GL_STREAM_DRAW);
        const auto bs = static_cast<GLsizei>(sizeof(BbInst));
        gl.EnableVertexAttribArray(1); gl.VertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, bs, reinterpret_cast<const void*>(offsetof(BbInst, cx))); gl.VertexAttribDivisor(1, 1);
        gl.EnableVertexAttribArray(2); gl.VertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, bs, reinterpret_cast<const void*>(offsetof(BbInst, r)));  gl.VertexAttribDivisor(2, 1);
        gl.EnableVertexAttribArray(3); gl.VertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, bs, reinterpret_cast<const void*>(offsetof(BbInst, mode))); gl.VertexAttribDivisor(3, 1);
        gl.BindVertexArray(0);

        const auto brdf = gen_brdf_lut(128u); glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        impl_->brdf_t = make_tex2d(GL_RG16F, 128, 128, GL_RG, GL_FLOAT, brdf.data(), GL_LINEAR);
        impl_->alb_t = make_tex2d(GL_SRGB8_ALPHA8, 0, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr, GL_LINEAR_MIPMAP_LINEAR);
        impl_->mat_t = make_tex2d(GL_RGBA8, 0, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr, GL_LINEAR_MIPMAP_LINEAR);
        impl_->upload_pcb(bake_pcb_textures(256u), false);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        impl_->oled_t = make_tex2d(GL_R8, 128, 32, GL_RED, GL_UNSIGNED_BYTE, impl_->oled_b.data(), GL_NEAREST);
        impl_->poled_t = make_tex2d(GL_R8, 128, 32, GL_RED, GL_UNSIGNED_BYTE, impl_->poled_b.data(), GL_NEAREST);
        glBindTexture(GL_TEXTURE_2D, 0);

        impl_->ensure_shadow(impl_->stats.tier);
        impl_->init_ok = impl_->pend_redraw = impl_->oled_dirty = impl_->poled_dirty = true;
        const uint32_t res = std::min(impl_->stats.tier == QualityTier::Gpu ? 4096u : 2048u, static_cast<uint32_t>(std::max(impl_->max_tex, 256)));
        impl_->bake_done = impl_->stats.pcb_baked = impl_->stats.pcb_bake_done = false;
        impl_->bake_thr = std::thread([im = impl_.get(), res]() {
            try { PcbTextureSet bk = load_or_bake_pcb_textures(res); std::lock_guard<std::mutex> lk(im->bake_mtx); im->pend_bake = std::move(bk); im->bake_done = true; }
            catch (...) { std::lock_guard<std::mutex> lk(im->bake_mtx); im->bake_done = true; }
        });
    } catch (...) { impl_->destroy_gl(); throw; }
}

void GlRenderer::destroy() { impl_->destroy_gl(); }
void GlRenderer::finish_pending_bake() {
    if (impl_->bake_thr.joinable()) impl_->bake_thr.join();
    if (impl_->init_ok && impl_->poll_bake()) impl_->pend_redraw = true;
}

void GlRenderer::upload_oled_gddram(const std::array<uint8_t, 512>& gd, const std::array<float, 4096>& ph,
                                    bool on, bool inv, bool ent, float con) {
    bool any_p = false; for (float v : ph) if (v > 1e-4f) { any_p = true; break; }
    std::array<uint8_t, 4096> nxt{}; double acc = 0.0; const float sc = std::clamp(con, 0.f, 1.f);
    for (unsigned y = 0; y < 32u; ++y) {
        const std::size_t pb = (y / 8u) * 128u; const auto bm = static_cast<uint8_t>(1u << (y & 7u));
        for (unsigned x = 0; x < 128u; ++x) {
            const std::size_t i = y * 128u + x; float p = ph[i];
            if (!any_p && on) { const bool b = (gd[pb + x] & bm) != 0u; p = ent ? sc : ((inv ? !b : b) ? sc : 0.f); }
            const float cl = std::clamp(p, 0.f, 1.f); nxt[i] = static_cast<uint8_t>(std::lround(cl * 255.f)); acc += cl;
        }
    }
    if (nxt != impl_->oled_b) {
        impl_->oled_b = nxt; const float avg = static_cast<float>(acc / 4096.0) * 1.6f;
        impl_->oled_spill = {.14f * avg, .85f * avg, .98f * avg}; impl_->oled_dirty = true;
    }
}

void GlRenderer::upload_pmod_oled_gddram(const uint8_t* gd) {
    std::array<uint8_t, 4096> nxt{};
    if (gd) for (unsigned y = 0; y < 32u; ++y) for (unsigned x = 0; x < 128u; ++x)
        nxt[y * 128u + x] = (gd[(y / 8u) * 128u + x] & (1u << (y & 7u))) ? 255u : 0u;
    if (nxt != impl_->poled_b) { impl_->poled_b = nxt; impl_->poled_dirty = true; }
}

void GlRenderer::upload_vga_rgba(const uint8_t* r, uint32_t w, uint32_t h, bool l) { if (impl_->init_ok) impl_->vga_t.upload_rgba(r, w, h, l); }
void GlRenderer::clear_vga() noexcept { if (impl_->init_ok) impl_->vga_t.release(); }
uint32_t GlRenderer::vga_texture_id() const noexcept { return impl_->init_ok ? impl_->vga_t.id() : 0u; }

void GlRenderer::set_tier_override(std::optional<QualityTier> ov) {
    impl_->tier_ov = ov;
    if (const QualityTier nt = ov.value_or(impl_->det_tier); nt != impl_->stats.tier) { impl_->stats.tier = nt; impl_->sh_dirty = impl_->pend_redraw = true; }
}
void GlRenderer::set_backdrop_theme(ThemeId th, LightingRig r) {
    if (impl_->theme != th || impl_->rig != r) { if (impl_->rig != r) impl_->sh_dirty = true; impl_->theme = th; impl_->rig = r; impl_->sync_theme(); impl_->pend_redraw = true; }
}

void GlRenderer::render(const SceneFrame& fr, uint32_t vw, uint32_t vh) {
    if (!impl_->init_ok) return;
    const QualityTier tier = impl_->tier_ov.value_or(impl_->det_tier); impl_->stats.tier = tier;
    if (std::abs((tier == QualityTier::Gpu ? impl_->max_aniso : 1.f) - impl_->cur_aniso) > 1e-3f) impl_->apply_aniso(tier);
    const bool r0 = impl_->ensure_fbo(vw, vh, tier), r1 = impl_->ensure_shadow(tier), r2 = impl_->poll_bake();
    if (!(fr.needs_redraw || r0 || r1 || impl_->oled_dirty || impl_->poled_dirty || r2 || impl_->pend_redraw)) return;

    const auto& gl = impl_->gl; glDisable(GL_FRAMEBUFFER_SRGB);
    auto sync_o = [&](bool& d, GLuint id, const std::array<uint8_t, 4096>& b) {
        if (!d) return;
        glBindTexture(GL_TEXTURE_2D, id); glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 128, 32, GL_RED, GL_UNSIGNED_BYTE, b.data()); glBindTexture(GL_TEXTURE_2D, 0); d = false;
    };
    sync_o(impl_->oled_dirty, impl_->oled_t.id, impl_->oled_b);
    sync_o(impl_->poled_dirty, impl_->poled_t.id, impl_->poled_b);

    const Mat4 id = Mat4::identity();
    // Pass 0: Cached Shadow Map
    if (const uint64_t sh = shadow_hash(fr, impl_->rig, impl_->sh_res); impl_->sh_dirty || sh != impl_->sh_hash) {
        const bool acl = fr.pmod_cards.acl_port >= 0 && fr.pmod_cards.acl_port <= 3;
        const bool any = acl || (fr.pmod_cards.oled_port >= 0 && fr.pmod_cards.oled_port <= 3) || (fr.pmod_cards.ssd_port >= 0 && fr.pmod_cards.ssd_port <= 3);
        impl_->sh_fr = calc_shadow(impl_->rig, fr.camera_yaw_deg, fr.camera_pitch_deg, impl_->sh_res, any, acl);
        gl.BindFramebuffer(GL_FRAMEBUFFER, impl_->sh_fbo.id); glViewport(0, 0, static_cast<GLsizei>(impl_->sh_res), static_cast<GLsizei>(impl_->sh_res));
        glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE); glEnable(GL_CULL_FACE); glCullFace(GL_BACK); glFrontFace(GL_CCW);
        glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(1.f, 1.f); glClear(GL_DEPTH_BUFFER_BIT);
        gl.UseProgram(impl_->p_sh.prog.id); gl.UniformMatrix4fv(impl_->p_sh.u[0], 1, GL_FALSE, impl_->sh_fr.lvp.m.data());
        gl.BindVertexArray(impl_->m_board.vao.id);
        for (const auto& r : impl_->ranges) {
            if (r.kind == SubmeshKind::DeskPlane || r.kind == SubmeshKind::LedLens) continue;
            const Mat4* m = &id;
            if (r.kind == SubmeshKind::SwitchLever || r.kind == SubmeshKind::ButtonPlunger)
                for (const auto& dp : fr.dynamic_parts) if (dp.part_id == r.owner_part_id) { m = &dp.model; break; }
            gl.UniformMatrix4fv(impl_->p_sh.u[1], 1, GL_FALSE, m->m.data()); GlMesh::draw(r);
        }
        impl_->draw_cards(fr, impl_->p_sh.u[1], true);
        gl.BindVertexArray(0); glDisable(GL_POLYGON_OFFSET_FILL);
        ++impl_->stats.shadow_renders; impl_->sh_hash = sh; impl_->sh_dirty = false;
    }

    // Pass 1: HDR + Part-ID MRT Scene
    constexpr std::array<GLenum, 2> kM2{GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1}; constexpr GLenum kM1 = GL_COLOR_ATTACHMENT0;
    gl.BindFramebuffer(GL_FRAMEBUFFER, impl_->fmsaa ? impl_->msaa_fbo.id : impl_->hdr_fbo.id);
    glViewport(0, 0, static_cast<GLsizei>(impl_->fw), static_cast<GLsizei>(impl_->fh));
    gl.DrawBuffers(impl_->id_mrt ? 2 : 1, impl_->id_mrt ? kM2.data() : &kM1);
    glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE); glEnable(GL_CULL_FACE); glCullFace(GL_BACK); glFrontFace(GL_CCW); glDisable(GL_BLEND);
    const std::array<GLfloat, 4> chdr{impl_->bg_edge.x, impl_->bg_edge.y, impl_->bg_edge.z, 1.f};
    gl.ClearBufferfv(GL_COLOR, 0, chdr.data());
    if (impl_->id_mrt) { constexpr std::array<GLuint, 4> kZ{}; gl.ClearBufferuiv(GL_COLOR, 1, kZ.data()); }
    glClear(GL_DEPTH_BUFFER_BIT);

    const auto& su = impl_->p_sc.u;
    gl.UseProgram(impl_->p_sc.prog.id);
    gl.UniformMatrix4fv(su[SU_VP], 1, GL_FALSE, fr.view_proj.m.data());
    gl.Uniform3f(su[SU_CAM], fr.camera_pos.x, fr.camera_pos.y, fr.camera_pos.z);
    gl.UniformMatrix4fv(su[SU_LVP], 1, GL_FALSE, impl_->sh_fr.lvp.m.data());
    gl.Uniform3f(su[SU_KEY], impl_->sh_fr.ldir.x, impl_->sh_fr.ldir.y, impl_->sh_fr.ldir.z);
    gl.Uniform1f(su[SU_TMM], impl_->sh_fr.tmm); gl.Uniform1f(su[SU_IRES], 1.f / std::max(impl_->sh_res, 1u));
    gl.Uniform3f(su[SU_BGE], impl_->bg_edge.x, impl_->bg_edge.y, impl_->bg_edge.z);
    gl.Uniform3f(su[SU_BGC], impl_->bg_ctr.x, impl_->bg_ctr.y, impl_->bg_ctr.z);
    gl.Uniform1i(su[SU_LT], impl_->is_light); gl.Uniform1i(su[SU_RIG], static_cast<GLint>(impl_->rig));
    gl.Uniform1f(su[SU_TOPB], top_lamp_blend(quantize_deg(fr.camera_pitch_deg)));
    const std::array<std::pair<int, GLuint>, 5> kTB{{{SU_ALB, impl_->alb_t.id}, {SU_MAT, impl_->mat_t.id}, {SU_OLED_T, impl_->oled_t.id}, {SU_BRDF, impl_->brdf_t.id}, {SU_SH_MAP, impl_->sh_dep.id}}};
    for (int i = 0; i < 5; ++i) { gl.ActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + i)); glBindTexture(GL_TEXTURE_2D, kTB[i].second); gl.Uniform1i(su[kTB[i].first], i); }
    gl.Uniform1i(su[SU_OLED_ON], 1); gl.Uniform1i(su[SU_OLED_INV], 0); gl.Uniform1i(su[SU_OLED_ENT], 0); gl.Uniform1f(su[SU_OLED_CON], 1.f);

    std::array<float, 36> lp{}; std::array<float, 48> lc{};
    for (std::size_t i = 0; i < 12u; ++i) {
        lp[i*3] = impl_->led_pos[i].x; lp[i*3+1] = impl_->led_pos[i].y; lp[i*3+2] = impl_->led_pos[i].z;
        const Vec3 ln = srgb_u8_lin(fr.leds[i].r, fr.leds[i].g, fr.leds[i].b);
        lc[i*4] = ln.x; lc[i*4+1] = ln.y; lc[i*4+2] = ln.z; lc[i*4+3] = fr.leds[i].intensity;
    }
    gl.Uniform3fv(su[SU_LED_P], 12, lp.data()); gl.Uniform4fv(su[SU_LED_CI], 12, lc.data());
    gl.Uniform3f(su[SU_OLED_C], impl_->oled_ctr.x, impl_->oled_ctr.y, impl_->oled_ctr.z);
    gl.Uniform3f(su[SU_OLED_SP], impl_->oled_spill.x, impl_->oled_spill.y, impl_->oled_spill.z);

    const Mat4 cyc = Mat4::scale({7.5f, 1.f, 9.f});
    gl.BindVertexArray(impl_->m_board.vao.id);
    for (const auto& r : impl_->ranges) {
        const Mat4* m = &id; int mode = 2;
        if (r.kind == SubmeshKind::DeskPlane) { m = &cyc; mode = 1; }
        else if (r.kind == SubmeshKind::BoardTop) mode = 0;
        else if (r.kind == SubmeshKind::OledGlass) mode = 3;
        else if (r.kind == SubmeshKind::SwitchLever || r.kind == SubmeshKind::ButtonPlunger) {
            for (const auto& dp : fr.dynamic_parts) if (dp.part_id == r.owner_part_id) { m = &dp.model; break; }
        } else if (r.kind == SubmeshKind::LedLens) {
            mode = 4; Vec3 el{}; float ei = 0.f;
            if (const PartSpec* p = find_part_by_id(r.owner_part_id); p && p->emissive_index >= 0 && p->emissive_index < 12) {
                const auto& l = fr.leds[static_cast<std::size_t>(p->emissive_index)]; el = srgb_u8_lin(l.r, l.g, l.b); ei = l.intensity;
            }
            gl.Uniform4f(su[SU_LENS], el.x, el.y, el.z, ei);
        }
        gl.UniformMatrix4fv(su[SU_MODEL], 1, GL_FALSE, m->m.data()); gl.Uniform1i(su[SU_MODE], mode);
        GlMesh::draw(r);
    }
    impl_->draw_cards(fr, su[SU_MODEL], false);
    gl.BindVertexArray(0);

    // Pass 1b: Instanced Billboards
    impl_->bb_batch.clear();
    auto push_bb = [&](const Vec3& c, float rad, const Vec3& col, float inten, float mode) { impl_->bb_batch.push_back({c.x, c.y, c.z, rad, col.x, col.y, col.z, inten, mode}); };
    for (std::size_t i = 0; i < 12u; ++i) {
        const auto& l = fr.leds[i]; if (!l.unknown_x && !l.high_z && !l.fault) continue;
        const Vec3& p = impl_->led_pos[i];
        push_bb({p.x, p.y + .15f, p.z}, 5.2f, l.fault ? Vec3{1, .12f, .1f} : (l.high_z ? Vec3{.22f, .55f, 1} : Vec3{1, .55f, .04f}), 1.f, -1.f);
    }
    const bool dpmod = fr.has_pmod_visual && fr.show_pin_overlays, dprb = fr.show_pin_overlays && fr.probed_pmod_mask != 0u;
    const auto& pins = cached_pmod_pin_specs();
    if (dpmod || dprb || fr.cross_highlight_pmod_index) {
        static const Vec3 kHi = srgb_u8_lin(0x22, 0xD4, 0x7E), kLo = srgb_u8_lin(0x52, 0x60, 0x71), kX = srgb_u8_lin(0xF5, 0xA5, 0x24);
        static const Vec3 kZ = srgb_u8_lin(0x8B, 0x94, 0x9E), kFl = srgb_u8_lin(0xEF, 0x44, 0x44), kPr = srgb_u8_lin(0x38, 0xBD, 0xF8);
        for (std::size_t i = 0; i < pins.size(); ++i) {
            const Vec3 tc = normalized(fr.camera_pos - pins[i].pin_tip_mm);
            const Vec3 bp = Vec3{pins[i].pin_tip_mm.x, pins[i].pin_tip_mm.y + .5f, pins[i].pin_tip_mm.z} + tc * .55f;
            const auto& pv = fr.pmod_pins[i];
            if (dpmod) {
                if (pv.level == ipc::PmodPinLevel::kHigh) push_bb(bp, .72f, kHi, 1.12f, 3.f);
                else if (pv.level == ipc::PmodPinLevel::kLow) push_bb(bp, .70f, kLo, 1.f, 3.f);
                else if (pv.level == ipc::PmodPinLevel::kX) push_bb(bp, .72f, kX, 1.12f, 3.f);
                else push_bb(bp, .80f, kZ, .78f, 2.f);
            }
            if (fr.show_pin_overlays && ((fr.probed_pmod_mask >> i) & 1u)) push_bb(bp + tc * .04f, 1.06f, kPr, 1.10f, 2.f);
            if (dpmod && pv.fault != ipc::PmodPinFault::kNone) push_bb(bp + tc * .08f, 1.24f, kFl, 1.18f, 2.f);
            if (fr.cross_highlight_pmod_index && *fr.cross_highlight_pmod_index == static_cast<uint8_t>(i)) push_bb(bp + tc * .12f, 1.40f, kX, 1.22f, 2.f);
        }
    }
    for (const auto& [hit, col] : std::array<std::pair<const std::optional<PickHit>*, Vec3>, 2>{{{&fr.hovered, {1, .71f, .28f}}, {&fr.selected, {.24f, .86f, .59f}}}})
        if (*hit && (*hit)->kind == PickHit::Kind::PmodPin)
            for (const auto& pin : pins) if (pin.net_id == (*hit)->id) {
                const Vec3 tc = normalized(fr.camera_pos - pin.pin_tip_mm);
                push_bb(Vec3{pin.pin_tip_mm.x, pin.pin_tip_mm.y + .5f, pin.pin_tip_mm.z} + tc * .65f, 1.65f, col, 1.f, -2.f); break;
            }
    if (!impl_->bb_batch.empty()) {
        gl.DrawBuffers(1, &kM1); gl.UseProgram(impl_->p_bb.prog.id);
        gl.UniformMatrix4fv(impl_->p_bb.u[0], 1, GL_FALSE, fr.view_proj.m.data());
        gl.Uniform3f(impl_->p_bb.u[1], fr.view.at(0, 0), fr.view.at(0, 1), fr.view.at(0, 2));
        gl.Uniform3f(impl_->p_bb.u[2], fr.view.at(1, 0), fr.view.at(1, 1), fr.view.at(1, 2));
        glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE); glDisable(GL_CULL_FACE);
        gl.BindVertexArray(impl_->bb_vao.id); gl.BindBuffer(GL_ARRAY_BUFFER, impl_->bb_vbo.id);
        gl.BufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(impl_->bb_batch.size() * sizeof(BbInst)), impl_->bb_batch.data(), GL_STREAM_DRAW);
        gl.DrawArraysInstanced(GL_TRIANGLES, 0, 6, static_cast<GLsizei>(impl_->bb_batch.size()));
    }

    glDepthMask(GL_TRUE); glDisable(GL_BLEND); glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE);
    gl.BindVertexArray(impl_->q_vao.id);

    // Pass 2: MSAA Resolve
    if (impl_->fmsaa) {
        gl.BindFramebuffer(GL_FRAMEBUFFER, impl_->hdr_fbo.id); glViewport(0, 0, static_cast<GLsizei>(impl_->fw), static_cast<GLsizei>(impl_->fh));
        gl.DrawBuffers(impl_->id_mrt ? 2 : 1, impl_->id_mrt ? kM2.data() : &kM1); gl.UseProgram(impl_->p_mr.prog.id);
        gl.ActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, impl_->msaa_hdr.id); gl.Uniform1i(impl_->p_mr.u[0], 0);
        gl.ActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, impl_->id_mrt ? impl_->msaa_id.id : 0u); gl.Uniform1i(impl_->p_mr.u[1], 1);
        gl.Uniform1i(impl_->p_mr.u[2], static_cast<GLint>(impl_->fsamps)); gl.Uniform1i(impl_->p_mr.u[3], impl_->id_mrt ? 1 : 0);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, 0); gl.ActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, 0);
    }

    // Pass 2b: 4-Level Bloom
    gl.UseProgram(impl_->p_bd.prog.id); gl.Uniform1i(impl_->p_bd.u[0], 0); gl.Uniform1f(impl_->p_bd.u[3], 1.15f); gl.Uniform1f(impl_->p_bd.u[4], .5f);
    GLuint st = impl_->hdr_tex.id; uint32_t sw = impl_->fw, sh = impl_->fh;
    for (std::size_t i = 0; i < Impl::kBloom; ++i) {
        gl.BindFramebuffer(GL_FRAMEBUFFER, impl_->bl_fbo[i].id); glViewport(0, 0, static_cast<GLsizei>(impl_->bl_w[i]), static_cast<GLsizei>(impl_->bl_h[i]));
        gl.ActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, st);
        gl.Uniform2f(impl_->p_bd.u[1], 1.f / std::max(1u, sw), 1.f / std::max(1u, sh)); gl.Uniform1i(impl_->p_bd.u[2], i == 0u ? 1 : 0);
        glDrawArrays(GL_TRIANGLES, 0, 6); st = impl_->bl_tex[i].id; sw = impl_->bl_w[i]; sh = impl_->bl_h[i];
    }
    glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE); gl.UseProgram(impl_->p_bu.prog.id); gl.Uniform1i(impl_->p_bu.u[0], 0); gl.Uniform1f(impl_->p_bu.u[2], 1.f);
    for (std::size_t i = Impl::kBloom - 1u; i > 0u; --i) {
        gl.BindFramebuffer(GL_FRAMEBUFFER, impl_->bl_fbo[i - 1u].id); glViewport(0, 0, static_cast<GLsizei>(impl_->bl_w[i - 1u]), static_cast<GLsizei>(impl_->bl_h[i - 1u]));
        gl.ActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, impl_->bl_tex[i].id);
        gl.Uniform2f(impl_->p_bu.u[1], 1.f / std::max(1u, impl_->bl_w[i]), 1.f / std::max(1u, impl_->bl_h[i]));
        glDrawArrays(GL_TRIANGLES, 0, 6);
    }
    glDisable(GL_BLEND);

    // Pass 3: Composite
    const auto& cu = impl_->p_cmp.u;
    gl.BindFramebuffer(GL_FRAMEBUFFER, impl_->res_fbo.id); glViewport(0, 0, static_cast<GLsizei>(impl_->fw), static_cast<GLsizei>(impl_->fh));
    gl.UseProgram(impl_->p_cmp.prog.id);
    gl.ActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, impl_->hdr_tex.id); gl.Uniform1i(cu[CU_HDR], 0);
    gl.ActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, impl_->bl_tex[0].id); gl.Uniform1i(cu[CU_BLM], 1);
    gl.ActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, impl_->id_mrt ? impl_->id_tex.id : 0u); gl.Uniform1i(cu[CU_ID], 2);
    gl.Uniform2f(cu[CU_INV], 1.f / impl_->fw, 1.f / impl_->fh);
    gl.Uniform1i(cu[CU_FXAA], impl_->fmsaa ? 0 : 1); gl.Uniform1f(cu[CU_BSTR], impl_->bstr); gl.Uniform1i(cu[CU_HASID], impl_->id_mrt ? 1 : 0);
    auto mid = [](const std::optional<PickHit>& h) noexcept -> uint32_t {
        if (!h) return 0u;
        if (h->kind == PickHit::Kind::Part && h->id) return h->id + 1u;
        return (h->kind == PickHit::Kind::PmodCard && h->card_part_id) ? (uint32_t(h->card_part_id) + 1u) : 0u;
    };
    const bool hcp = fr.cross_highlight_part_min <= fr.cross_highlight_part_max && fr.cross_highlight_part_min > 0u;
    gl.Uniform1ui(cu[CU_HOV], mid(fr.hovered)); gl.Uniform1ui(cu[CU_SEL], mid(fr.selected));
    gl.Uniform1ui(cu[CU_CMIN], hcp ? fr.cross_highlight_part_min + 1u : 0u); gl.Uniform1ui(cu[CU_CMAX], hcp ? fr.cross_highlight_part_max + 1u : 0u);
    gl.Uniform3f(cu[CU_CHOV], impl_->o_hov.r, impl_->o_hov.g, impl_->o_hov.b);
    gl.Uniform3f(cu[CU_CSEL], impl_->o_sel.r, impl_->o_sel.g, impl_->o_sel.b);
    gl.Uniform3f(cu[CU_CCRS], impl_->o_crs.r, impl_->o_crs.g, impl_->o_crs.b);
    glDrawArrays(GL_TRIANGLES, 0, 6);

    glDisable(GL_FRAMEBUFFER_SRGB); gl.BindVertexArray(0); gl.UseProgram(0);
    for (int i = 4; i >= 0; --i) { gl.ActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + i)); glBindTexture(GL_TEXTURE_2D, 0); }
    gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
    impl_->pend_redraw = false; ++impl_->stats.redraws;
}

uint32_t GlRenderer::color_texture_id() const noexcept { return impl_->res_tex.id; }
uint32_t GlRenderer::part_id_texture_id() const noexcept { return impl_->id_tex.id; }
const GlRendererStats& GlRenderer::stats() const noexcept { return impl_->stats; }
std::string_view GlRenderer::gl_renderer_name() const noexcept { return impl_->ren_name; }

bool GlRenderer::read_rgba_pixels(uint32_t& ow, uint32_t& oh, std::vector<uint8_t>& out) const {
    if (!impl_->init_ok || !impl_->res_fbo || !impl_->fw || !impl_->fh) return false;
    std::vector<uint8_t> bu(static_cast<std::size_t>(impl_->fw) * impl_->fh * 4u);
    impl_->gl.BindFramebuffer(GL_FRAMEBUFFER, impl_->res_fbo.id); glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, static_cast<GLsizei>(impl_->fw), static_cast<GLsizei>(impl_->fh), GL_RGBA, GL_UNSIGNED_BYTE, bu.data());
    impl_->gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
    flip_rows(impl_->fw, impl_->fh, bu, out); ow = impl_->fw; oh = impl_->fh; return true;
}

void GlRenderer::clear_default_framebuffer(uint32_t w, uint32_t h, ColorRgba c) noexcept {
    glDisable(GL_FRAMEBUFFER_SRGB); glViewport(0, 0, static_cast<GLsizei>(std::max(1u, w)), static_cast<GLsizei>(std::max(1u, h)));
    glClearColor(c.r, c.g, c.b, 1.f); glClear(GL_COLOR_BUFFER_BIT);
}

bool GlRenderer::read_default_framebuffer_rgba(uint32_t w, uint32_t h, std::vector<uint8_t>& out) {
    out.clear(); if (!w || !h) return false;
    const std::size_t px = static_cast<std::size_t>(w) * h;
    if (px / w != h || px > std::numeric_limits<std::size_t>::max() / 4u) return false;
    glFinish(); while (glGetError() != GL_NO_ERROR) {}
    GLint db = GL_NONE; glGetIntegerv(GL_DRAW_BUFFER, &db);
    std::vector<uint8_t> bu(px * 4u); glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadBuffer((db == GL_FRONT || db == GL_BACK) ? static_cast<GLenum>(db) : GL_BACK);
    if (glGetError() != GL_NO_ERROR) return false;
    glReadPixels(0, 0, static_cast<GLsizei>(w), static_cast<GLsizei>(h), GL_RGBA, GL_UNSIGNED_BYTE, bu.data());
    if (glGetError() != GL_NO_ERROR) return false;
    flip_rows(w, h, bu, out); return true;
}

} // namespace vzlab::bench::d3d
