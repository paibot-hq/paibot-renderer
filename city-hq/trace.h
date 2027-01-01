// trace.h : the light calculation of the city, the same text for Metal, CUDA and plain C++ (see port.h).
// Only rays against shapes (tv, ti) may be replaced per chip; materials, paint, sky, bounces and random numbers stay here.
#pragma once
#include "port.h"
#define C_PI 3.14159265f
#define C_CA .004f
struct Nd{V4 a,b,c;I4 k;};
struct In{V4 o,x,y,z,ix,iy,iz,col;};
struct Sty{float t,bay,fh,u0,u1,v0,v1,rec,gx,gy,gz,sx,sy,sz,f0,mul;};
struct Globals{V4 sun,sunc,sx,sy,bw,be,cam[8],car[8];I4 sz,job,n;int bl[88];};
struct F2{V3 x,y;};
struct Tracer{
CP(Globals) g;GP(Nd) nd;GP(V4) tw;GP(float) vx;GP(uint) ix;GP(int) mt;GP(In) ins;GP(int) ord;GP(Sty) sty;GP(float) road;GP(V4) sk;
DF int blk(int i){return g->bl[i];}
DF V3 inv(V3 d){return V3(1.f/(absv(d.x)>1e-20f?d.x:1e-20f),1.f/(absv(d.y)>1e-20f?d.y:1e-20f),1.f/(absv(d.z)>1e-20f?d.z:1e-20f));}
DF float vn(V3 p){const V3 f=floorv(p);const int x=int(f.x),y=int(f.y),z=int(f.z);V3 w=p-f;w=w*w*w*(w*(w*6.f-15.f)+10.f);
 const float a=mix(h3(x,y,z),h3(x+1,y,z),w.x),b=mix(h3(x,y+1,z),h3(x+1,y+1,z),w.x),c=mix(h3(x,y,z+1),h3(x+1,y,z+1),w.x),d=mix(h3(x,y+1,z+1),h3(x+1,y+1,z+1),w.x);return mix(mix(a,b,w.y),mix(c,d,w.y),w.z);}
DF float ss(float a,float b,float x){const auto t=clamp((x-a)/(b-a),0.f,1.f);return t*t*(3.f-2.f*t);}
DF float mx(V3 a){return maxv(a.x,maxv(a.y,a.z));}
DF float lum(V3 a){return dot(a,V3(.2126f,.7152f,.0722f));}
DF V3 nrm(V3 a){return a/(length(a)+1e-20f);}
DF float sel(bool c,float a,float b){return pick(b,a,c);}
DF uint hs(uint x0){auto x=x0;x^=x>>16u;x*=0x7feb352du;x^=x>>15u;x*=0x846ca68bu;x^=x>>16u;return x;}
uint rs;
DF float rf(){const auto s=rs;rs=s*747796405u+2891336453u;const auto w=((s>>((s>>28u)+4u))^s)*277803737u;return float(((w>>22u)^w)>>8u)*(1.f/16777216.f);}
DF float h3(int a,int b,int c){return float(hs((uint(a)*73856093u)^(uint(b)*19349663u)^(uint(c)*83492791u)))*(1.f/4294967296.f);}
DF float fbm(V3 q,int o){auto p=q;auto a=.5f;auto s=0.f;auto t=0.f;for(auto i=0;i<o;i++){s+=a*vn(p);t+=a;a*=.5f;p=V3(p.y*1.6f+p.x*1.2f+7.1f,p.y*1.2f-p.x*1.6f+3.7f,p.z*2.03f+1.3f);}return s/t;}
DF V3 vn3(V3 p){return V3(vn(p),vn(p+V3(31.4f,7.7f,2.1f)),vn(p+V3(5.2f,41.3f,19.9f)))-.5f;}
DF V3 skg(int i,int j){return xyz(sk[clamp(j,0,1023)*2048+((i%2048+2048)%2048)]);}
DF V3 sky(V3 d){const auto u=atan2(d.x,d.y)*(.5f/C_PI)+.5f;const auto v=asin(clamp(d.z,-1.f,1.f))/C_PI+.5f;const auto x=u*2048.f-.5f;const auto y=v*1024.f-.5f;const auto i=int(floor(x));const auto j=int(floor(y));const auto a=x-floor(x);const auto b=y-floor(y);return mix(mix(skg(i,j),skg(i+1,j),a),mix(skg(i,j+1),skg(i+1,j+1),a),b);}
// ---- surfaces
V3 sa;float me;float ro;float f0;V3 se;V3 sn;float cc;bool leaf;
bool rcon;float rd;float ra;float rb;V4 rA;V3 rt;V3 rw;
DF void weather(V3 L,V3 P,V3 N,V3 col,float wear,float dist,float amt,float gloss){
 const auto big=fbm(L*.9f,3);const auto fi=fbm(L*9.f+big*3.f,pick(4,6,dist<40.f));const auto st=fbm(V3(P.x*5.1f,P.y*5.1f,P.z*.42f),4);const auto fa=fbm(L*.35f+V3(9.f,1.f,4.f),3);
 const auto k=fi*.62f+big*.38f+wear*.115f+amt;const auto ru=ss(.585f,.612f,k);const auto ha=ss(.50f,.60f,k);auto pc=col*(.80f+.34f*fa);const auto gg=lum(pc);pc=mix(pc,gg*V3(1.06f,1.f,.92f),.12f+.25f*ss(.45f,.7f,fa));
 pc=mix(pc,pc*V3(.62f,.47f,.34f),ha*.55f);const auto ver=1.f-absv(N.z);pc=mix(pc,pc*V3(.50f,.42f,.34f),ss(.50f,.74f,st)*.60f*ver);pc*=1.f-.35f*ss(.55f,.8f,fbm(L*4.3f+5.f,4));
 const auto rc=mix(V3(.085f,.034f,.017f),V3(.33f,.125f,.040f),ss(.35f,.68f,fbm(L*23.f,3)));auto c=mix(pc,rc,ru);const auto du=ss(.35f,.95f,N.z)*(.30f+.45f*ss(.42f,.66f,fbm(P*2.2f,4)));c=mix(c,V3(.37f,.30f,.215f),du*.55f);
 sa=c;ro=mix(gloss+.22f*ss(.4f,.7f,big)+.25f*du,.88f,ru);f0=mix(.045f,.03f,ru);
 if(dist<45.f){const auto f=pick(28.f,70.f,dist<12.f);const auto b=vn3(L*f)*(.10f+.55f*ru)+vn3(L*7.f)*.07f;sn=nrm(sn+b*(.55f*clamp(1.3f-dist/45.f,0.f,1.f)));}}
DF bool clearw(V3 n,V3 l){const auto c=dot(l,n);if(c<=1e-3f){return false;}const auto k=rd/c;const auto a=ra+dot(l,rt)*k;const auto b=rb+l.z*k;return a>rA.x&&a<rA.y&&b>rA.z&&b<rA.w;}
DF V3 wallc(V3 P,V3 C,float dist){const auto n=fbm(P*V3(.16f,.16f,.10f),3);const auto st=fbm(V3(P.x*.9f,P.y*.9f,P.z*.035f),4);auto f=.5f;if(dist<700.f){f=fbm(P*1.9f,3);}auto c=C*(.80f+.40f*n);c=mix(c,c*V3(.56f,.51f,.45f),ss(.46f,.74f,st)*.60f);return c*(.88f+.24f*f);}
DF void nearw(V3 P,float ux,float uz,float fh,float bay,int id,float k){ // what a wall shows from near by : slabs, joints, runs of dirt
 const auto jx=int(floor(ux/bay));const auto jz=int(floor(uz/fh));const auto fx=ux-float(jx)*bay;const auto fz=uz-float(jz)*fh;auto m=.86f+.28f*h3(jx,jz,id);if(minv(fz,fh-fz)<.022f){m*=.48f;}else if(fz<.30f&&fz>.022f){m*=.90f;}if(minv(fx,bay-fx)<.013f){m*=.60f;}
 const auto mid=absv(fz-fh*.5f);if(mid<.010f){m*=.74f;}const auto run=fbm(V3(ux*4.3f,float(id%53),uz*.16f),4);const auto top=ss(0.f,1.f,1.f-fz/fh);const auto dr=ss(.47f,.70f,run)*(.45f+.35f*top);const auto gr=fbm(P*7.f,3);sa=mix(sa,sa*m*(.84f+.32f*gr),k);sa=mix(sa,sa*V3(.42f,.36f,.29f),dr*k);}
DF void facade(V3 P,V3 N,V3 L,V3 C0,float W,float dist,V3 d){const auto kc=int(rintv(C0.x*997.f))*7+int(rintv(C0.y*997.f));const auto kb=h3(kc,3,1);const auto kt=h3(kc,8,2);const auto nk=1.f-ss(130.f,300.f,dist);const auto C=maxv(C0,V3(.165f,.158f,.150f))*(.86f+.28f*kb)*mix(V3(1.05f,1.f,.93f),V3(.95f,1.f,1.06f),kt);const auto q=sty[maxv(0,minv(g->n.x-1,int(rintv(W))))];const auto id=int(rintv(L.z));ro=.85f;f0=.035f;const auto ty=int(q.t);const auto base=mix(.70f,1.f,ss(0.f,26.f,P.z));const auto qs=V3(q.sx,q.sy,q.sz);const auto qg=V3(q.gx,q.gy,q.gz);
 if(ty==0){sa=wallc(P,C,dist);if(nk>0.f){nearw(P,L.x,L.y,q.fh,2.4f,id,nk*.5f);}const auto ci=int(floor(L.x/3.1f));const auto k=h3(ci,id,5);if(k<q.u0){const auto a=L.x/3.1f-floor(L.x/3.1f);const auto b=L.y/q.fh-floor(L.y/q.fh);if(a>.34f&&a<.66f&&b>.28f&&b<.76f&&h3(ci,int(floor(L.y/q.fh)),id)<.85f){sa=V3(.03f,.033f,.037f);f0=.12f;ro=.08f;sn=nrm(N+(V3(h3(id,int(L.y),1),h3(id,int(L.x),2),.5f)-.5f)*.02f);}}return;}
 const auto fi=floor(L.x);const auto fj=floor(L.y/q.fh);const auto i=int(fi);auto j=int(fj);const auto a=(L.x-fi)*q.bay;auto b=L.y-fj*q.fh;auto A0=q.u0*q.bay;auto A1=q.u1*q.bay;auto B0=q.v0*q.fh;auto B1=q.v1*q.fh;auto w0=B0;auto w1=B1;auto rec=q.rec;const auto shop=L.y<q.fh*1.35f&&ty!=6;
 if(shop){A0=.10f*q.bay;A1=.90f*q.bay;B0=.35f;b=L.y;B1=q.fh*1.15f;w0=B0;w1=B1;j=0;rec=.4f;}
 if(ty==2&&!shop){B0=-1e9f;B1=1e9f;}if(ty==3&&!shop){A0=-1e9f;A1=1e9f;}
 const auto inn0=a>A0&&a<A1&&b>B0&&b<B1;const auto wc=wallc(P,C,dist);
 if(!inn0){sa=wc;if(ty==1||ty==4){if(b<.22f&&(j%6)==5){sa*=1.12f;}if(b<B0&&b>B0-.22f&&a>A0-.12f&&a<A1+.12f){sa=sa*1.22f+.02f;}if(b>B1&&b<B1+.20f&&a>A0-.1f&&a<A1+.1f){sa*=1.08f;}}if(nk>0.f){nearw(P,L.x*q.bay+q.bay*.5f*sel(ty==1,0.f,1.f),L.y,q.fh,q.bay,id,nk);}sa*=base;return;}
 auto t=V3(-N.y,N.x,0.f);const auto tl=length(t);if(tl>1e-4f){t=t/tl;}else{t=V3(1.f,0.f,0.f);}const auto dn=maxv(-dot(d,N),1e-3f);const auto dt=dot(d,t)/dn;const auto dz=d.z/dn;const auto a2=a+dt*rec;const auto b2=b+dz*rec;rcon=true;rA=V4(A0,A1,B0,B1);rt=t;rw=wc;
 auto de=rec;auto side=0;if(a2<A0){de=(A0-a)/dt;side=1;}else if(a2>A1){de=(A1-a)/dt;side=2;}if(b2<B0){const auto e=(B0-b)/dz;if(e<de){de=e;side=3;}}else if(b2>B1){const auto e=(B1-b)/dz;if(e<de){de=e;side=4;}}
 if(side!=0){rd=maxv(de,.002f);ra=clamp(a+dt*de,A0+.004f,A1-.004f);rb=clamp(b+dz*de,B0+.004f,B1-.004f);sa=wc*.95f;if(side==1){sn=t;}else if(side==2){sn=-t;}else if(side==3){sn=V3(0.f,0.f,1.f);sa=wc*1.05f;}else{sn=V3(0.f,0.f,-1.f);}sa*=base;return;}
 rd=rec;ra=a2;rb=b2;
 if(b2<w0||b2>w1){sa=qs*(.80f+.4f*fbm(P*.7f,3))*(.66f+.68f*h3(i,j,id+5))*base;if(nk>0.f&&ty<4){sa=mix(sa,sa*V3(.5f,.45f,.40f),nk*ss(.45f,.7f,fbm(V3(L.x*q.bay*5.f,float(id%31),L.y*.2f),3)));}if(ty>=4){f0=q.f0*.8f;ro=.12f;}else{ro=.5f;f0=.05f;}return;}
 const auto wide=A1-A0>1e8f;const auto ww=pick(A1-A0,q.bay,wide);const auto u=pick((a2-A0)/ww,a2/q.bay,wide);const auto v=(b2-w0)/(w1-w0);auto np=maxv(1,int(rintv(q.mul)));if(np==1&&ty<4&&ww>1.1f&&kb>.5f){np=2;}const auto bar=ty<4&&kt>.55f&&absv(v-.70f)<.016f;auto up=u*float(np);const auto ip=int(floor(up));up-=floor(up);const auto pw=ww/float(np);const auto m=.045f/pw;const auto old=q.f0<.17f;
 auto fr=V3(.12f);if(old){fr=V3(.16f,.15f,.14f)+.25f*sel(h3(id,3,3)>.6f,1.f,0.f);}else if(ty==4){fr=qs*.8f+.05f;}
 if(up<m||up>1.f-m||v<.035f||v>.965f||bar||(old&&absv(v-.5f)<.028f)){sa=fr;ro=.5f;return;}
 if(old&&v<.38f&&h3(i*7+ip,j,id+3)<.10f&&up>.12f&&up<.88f&&(ty==1||ty==2)){sa=V3(.38f,.37f,.34f)*(.6f+.5f*h3(i,j,id));if(fmodv(v*60.f,1.f)<.4f){sa*=.6f;}ro=.6f;return;}
 const auto kx=i*5+ip;const auto k=V3(h3(id,kx,j),h3(j,id,kx+9),h3(kx,j,id+77));
 auto inn=V3(.026f,.028f,.032f)*(.5f+k.y);const auto bl=sel(k.y<.50f,0.f,(k.y-.42f)*1.35f);if(v>1.f-bl){inn=V3(.44f,.41f,.36f)*(.50f+.5f*k.z)*sel(dist<260.f&&fmodv(v*22.f,1.f)<.18f,.72f,1.f);}else if(k.z<.22f&&(up<.2f||up>.8f)){inn=V3(.36f,.31f,.26f);}
 inn=inn*qg;if(ty<4){inn*=.45f+2.0f*h3(kx,j+3,id)*h3(kx,j+3,id);}if(ty>=4){inn=mix(qg*V3(.05f,.055f,.06f),inn,.40f);}
 if(shop){inn=.05f+V3(.25f,.19f,.12f)*k.x*k.x;if(k.y>.6f){se=V3(1.f,.80f,.55f)*(.16f+.38f*k.z)*(.35f+1.1f*fbm(V3(P.x*1.7f+P.y*1.7f,P.z*2.1f,float(id%97)),3));}}else if(k.x>.975f){se=V3(1.f,.74f,.46f)*(.10f+.22f*k.z)*(.25f+.95f*v*v)*(.65f+.7f*h3(int(up*5.f),j,id))*sel(v>1.f-bl,.6f,1.f);}
 const auto dirt=ss(.5f,.75f,fbm(P*V3(.9f,.9f,.25f),2));sa=inn+V3(.022f,.020f,.017f)*dirt;f0=q.f0;ro=.045f+.07f*dirt;const auto ti=sel(old,.020f,.0075f);sn=nrm(N+t*((k.x-.5f)*ti)+V3(0.f,0.f,1.f)*((k.y-.5f)*ti)+vn3(P*.5f)*sel(ty>=4,.010f,.006f));}
DF void roofm(V3 P,V3 C,float dist){const auto n=fbm(P*.35f,4);const auto p=fbm(P*.10f+3.f,3);const auto f=fbm(P*2.3f,3);auto c=C*(.72f+.45f*n)*(.85f+.3f*f);c=mix(c,c*V3(.50f,.48f,.45f),ss(.50f,.60f,p)*.8f);const auto e=fbm(P*.05f+7.f,3);c=mix(c,V3(.05f,.05f,.052f),ss(.60f,.64f,e)*.7f);const auto gx=fmodv(absv(P.x)+.5f,3.f);const auto gy=fmodv(absv(P.y)+.5f,9.f);if(dist<900.f&&(gx<.10f||gy<.10f)){c=c*.72f;}
 if(dist<90.f){const auto g1=fbm(P*26.f,3);const auto g2=fbm(P*5.f,5);const auto g3=fbm(P*1.3f,5);c=c*(.72f+.56f*g1)*(1.f-.35f*ss(.50f,.62f,g2))*(1.f-.40f*ss(.52f,.60f,g3));sn=nrm(sn+vn3(P*38.f)*.10f);}sa=c;ro=.88f-.40f*ss(.56f,.64f,p);}
DF float fm(float a,float b){const auto q=fmodv(a,b);return pick(q,q+b,q<0.f);}
DF void street(V3 P){const auto n3=fbm(P*.7f,4);const auto n2=fbm(P*.05f,4);auto asp=V3(.070f,.070f,.072f)*(.70f+.6f*n3)*(1.f-.28f*ss(.5f,.7f,n2));const auto pav=V3(.255f,.245f,.225f)*(.72f+.5f*n3);
 const auto pt=vn(V3(floor(P.x/3.4f)*1.7f,floor(P.y/9.f)*1.3f,5.f));if(pt>.74f){asp*=.72f;}else if(pt<.2f){asp*=1.25f;}
 const auto nA=g->n.y;const auto nS=g->n.z;const auto pw=V3(.58f);
 auto c=V3(.12f,.115f,.105f)*(.6f+.8f*n3);if(P.x>g->bw.x&&P.x<g->bw.y){auto ia=-1;auto is=-1;auto da=0.f;auto ds=0.f;for(auto i=0;i<nA;i+=3){if(absv(P.x-road[i])<road[i+2]){ia=i;da=P.x-road[i];}}for(auto i=nA;i<nA+nS;i+=3){if(absv(P.y-road[i])<road[i+2]){is=i;ds=P.y-road[i];}}
  auto hA=0.f;auto hS=0.f;if(ia>=0){hA=road[ia+1];}if(is>=0){hS=road[is+1];}const auto ra_=ia>=0&&absv(da)<hA;const auto rs_=is>=0&&absv(ds)<hS;
  if(ra_||rs_){c=asp;
   if(ra_&&rs_){c=asp*.95f;}
   else if(ra_){const auto hw=hA;const auto lw=2.f*hw/maxv(1.f,rintv(2.f*hw/3.3f));auto dy=1e9f;for(auto i=nA;i<nA+nS;i+=3){dy=minv(dy,absv(P.y-road[i])-road[i+1]);}if(dy<4.6f&&dy>.8f){if(fm(da,1.22f)<.61f){c=mix(asp,pw,.75f*ss(.3f,.55f,n3+.12f));}}else if(dy>5.6f&&dy<6.1f){c=mix(asp,pw,.7f);}else if(dy>6.f){auto q=fm(da+hw,lw);q=minv(q,lw-q);if(absv(da)<hw-1.f&&q<.075f&&fm(P.y,9.1f)<3.05f){c=mix(asp,pw,.8f);}}}
   else{auto dx=1e9f;for(auto i=0;i<nA;i+=3){dx=minv(dx,absv(P.x-road[i])-road[i+1]);}const auto hw=hS;if(dx<4.6f&&dx>.8f){if(fm(ds,1.22f)<.61f){c=mix(asp,pw,.75f*ss(.3f,.55f,n3+.12f));}}else if(dx>6.f&&hw>7.f){if(absv(absv(ds)-.16f)<.06f){c=V3(.45f,.30f,.04f);}}else if(dx>6.f&&absv(absv(ds)-2.6f)<.06f){c=mix(asp,V3(.55f),.6f);}}
  }else if(ia>=0||is>=0){c=pav*sel(fm(P.x,1.52f)<.03f||fm(P.y,1.52f)<.03f,.72f,1.f);auto e=1e9f;if(ia>=0){e=minv(e,absv(absv(da)-hA));}if(is>=0){e=minv(e,absv(absv(ds)-hS));}if(e<.17f){c=V3(.36f,.355f,.34f);}const auto gg=fbm(P*3.1f,2);c=c*(1.f-.25f*ss(.55f,.7f,gg));}
 }sa=c;ro=.86f;}
DF float wH(float x,float y,float dist){auto a=fbm(V3(x*.045f,y*.07f,1.f),3)*3.f+fbm(V3(x*.26f+3.f,y*.38f,4.f),4)*.62f;if(dist<900.f){a+=fbm(V3(x*1.5f,y*2.1f,8.f),3)*.10f;}return a;}
DF void carp(V3 L,V3 N,V3 C){auto c=C;const auto tpz=N.z>.25f;const auto x=absv(L.x);const auto q=(L.x*L.x)/.16f+(L.y-1.72f)*(L.y-1.72f)/(.52f*.52f);cc=1.f;ro=.42f;me=.55f;c=c*(1.f+.5f*vn3(L*900.f).x);
 if(tpz){if(x<.17f){c=V3(.72f,.72f,.70f);me=0.f;}else if(x<.21f){c=V3(.72f,.26f,.015f);me=0.f;}}
 if(tpz&&L.y<0.f&&x<.86f){c=V3(.018f);me=0.f;cc=0.f;ro=.7f;}
 if(tpz&&q<1.f&&L.z>.62f){const auto an=atan2(L.x/.40f,(L.y-1.72f)/.52f);const auto r=sqrt(q);auto w=fmodv(an+4.f*C_PI,2.f*C_PI/5.f);w=minv(w,2.f*C_PI/5.f-w);const auto R0=.70f;const auto r0=.29f;const auto A=V2(R0,0.f);const auto B=V2(r0*cos(C_PI/5.f),r0*sin(C_PI/5.f));const auto p=V2(r*cos(w),r*sin(w));const auto e=(B.x-A.x)*(p.y-A.y)-(B.y-A.y)*(p.x-A.x);c=V3(.62f,.60f,.54f);if(e>0.f&&r<R0){c=V3(.022f,.05f,.10f);}if(r>.84f){c=V3(.022f,.05f,.10f);}me=0.f;ro=.3f;}
 const auto seam=minv(absv(L.y-.62f),minv(absv(L.y-2.52f),sel(L.y>.62f&&L.y<2.52f&&tpz,absv(x-.66f),9.f)));if(seam<.0035f){c=V3(.004f);cc=0.f;ro=.9f;}
 const auto ch=fbm(L*26.f,5)+.14f*ss(2.3f,3.0f,L.y)+sel(seam<.02f,.05f,0.f);if(ch>.745f){c=pick(V3(.42f,.41f,.39f),V3(.17f,.16f,.15f),ch>.762f);cc=0.f;me=0.f;ro=.7f;}
 for(auto k=0;k<3;k++){const auto an=float(k)*1.1f+.5f;const auto u=L.x*cos(an)+L.y*sin(an);const auto v=-L.x*sin(an)+L.y*cos(an);const auto w=vn(V3(u*1.7f,floor(v*70.f),float(k)*9.f));const auto ln=absv(v*70.f-floor(v*70.f)-.5f+.6f*(vn(V3(u*2.f,float(k),3.f))-.5f));if(w>.80f&&ln<.035f){c=mix(c,V3(.45f),.35f);ro=.6f;}}
 const auto du=ss(.42f,.70f,fbm(L*3.1f,5))*ss(-.1f,.8f,N.z);sa=mix(c,V3(.34f,.28f,.20f),.05f+.17f*du);cc*=1.f-.45f*du;}
DF void shade(int mat,V3 P,V3 N,V3 L,V3 C,float W,float dist,V3 d,V3 tint){sn=N;sa=C;me=0.f;ro=.6f;f0=.04f;se=V3(0.f);cc=0.f;leaf=false;rcon=false;
 switch(mat){
 case 0:{weather(L,P,N,C,W,dist,0.f,.36f);}break;
 case 28:{weather(L,P,N,C,W,dist,0.f,.36f);const auto pn=int(floor(L.z/7.2f));const auto pz=L.z-floor(L.z/7.2f)*7.2f;const auto tn=h3(pn,5,1);sa*=.74f+.46f*tn;sa=mix(sa,V3(lum(sa))*V3(1.25f,1.f,.92f),.10f+.22f*h3(pn,9,2));
  if(N.z>.5f){const auto au=absv(L.x);const auto lo=fbm(V3(L.x*21.f,L.z*.16f,3.f),4);const auto l2=fbm(V3(L.x*58.f,L.z*.33f,8.f),3);const auto bare=ss(.57f,.64f,lo+.10f*ss(.20f,.31f,au));sa=mix(sa,mix(V3(.20f,.085f,.04f),V3(.34f,.31f,.28f),ss(.45f,.62f,l2)),bare*.85f);ro=mix(ro,.7f,bare);
   const auto wob=.05f*(fbm(V3(L.z*.07f,2.f,2.f),2)-.5f);const auto oil=exp(-((L.x-wob)/.075f)*((L.x-wob)/.075f))*ss(.30f,.62f,fbm(V3(L.z*.09f,4.f,1.f),3))+.7f*ss(.60f,.72f,l2)*ss(.28f,.06f,au);sa=mix(sa,V3(.022f,.016f,.013f),clamp(oil,0.f,1.f)*.80f);ro=mix(ro,.26f,clamp(oil,0.f,1.f)*.7f);
   sa=mix(sa,V3(.20f,.15f,.105f),.55f*ss(.24f,.315f,au)*(.5f+.5f*fbm(V3(L.z*.4f,au*9.f,1.f),3)));
   if(pz<.62f){sa=sa*(.62f+.5f*h3(pn,3,3))+V3(.012f);ro=.5f;if(pz<.02f||pz>.60f){sa*=.25f;}}
   const auto bz=L.z/.24f-floor(L.z/.24f)-.5f;const auto bd=length(V2(au-.262f,bz*.24f));if(bd<.021f){sa=V3(.17f,.13f,.11f);ro=.45f;sn=nrm(sn+V3(L.x,0.f,0.f)*.5f);}else if(bd<.034f){sa*=.35f;}}}break;
 case 15:{weather(L,P,N,C,W*1.1f,dist,-.045f,.20f);f0=.05f;}break;
 case 1:{const auto n=fbm(L*14.f,4);const auto q=fbm(V3(P.x*4.f,P.y*4.f,P.z*.5f),3);const auto ru=ss(.66f,.74f,fbm(L*6.f,5)+W*.05f);sa=mix(C*(.62f+.7f*n),V3(.24f,.10f,.04f),ru*.8f)*(1.f-.3f*ss(.5f,.75f,q));me=.75f*(1.f-ru);ro=mix(.38f+.25f*n,.9f,ru);if(N.z>.5f){sa=mix(sa,V3(.33f,.28f,.21f),.25f);}if(dist<25.f){sn=nrm(sn+vn3(L*40.f)*.12f);}}break;
 case 14:{const auto n=fbm(L*30.f,4);sa=mix(C*.55f,V3(.15f,.07f,.035f),ss(.45f,.65f,n));me=.7f;ro=.30f+.4f*n;sn=nrm(sn+vn3(L*60.f)*.25f);}break;
 case 2:{const auto tp=ss(.070f,.095f,L.y+.012f*(vn(V3(L.z*3.f,0.f,1.f))-.5f));weather(L,P,N,C,0.f,dist,-.01f,.34f);if(tp>0.f){const auto br=vn(V3(L.x*420.f,L.y*90.f,L.z*.9f));const auto b2=fbm(V3(L.x*60.f,3.f,L.z*.7f),3);auto m=V3(.60f,.585f,.56f)*(.72f+.38f*br);m=mix(m,V3(.20f,.12f,.07f),ss(.60f,.72f,b2)*.5f);sa=mix(sa,m,tp);me=tp*.95f;ro=mix(ro,.16f+.16f*b2+.08f*br,tp);sn=nrm(mix(sn,N,tp*.8f)+vn3(V3(L.x*300.f,L.y*80.f,L.z*2.f))*.05f);}}break;
 case 3:{sa=C*(.8f+.5f*fbm(L*20.f,3))+V3(.02f,.016f,.011f)*ss(.3f,1.f,N.z);ro=.62f;sn=nrm(sn+vn3(L*160.f)*.12f);}break;
 case 4:{carp(L,N,C);}break;
 case 5:{const auto n=fbm(P*V3(.55f,.55f,.45f),4);const auto st=fbm(V3(P.x*1.9f,P.y*1.9f,P.z*.055f),4);const auto f=fbm(P*5.f,3);auto c=C*(.78f+.42f*n);c=mix(c,c*V3(.55f,.50f,.44f),ss(.50f,.74f,st)*.62f);c*=.88f+.24f*f;sa=c*mix(.72f,1.f,ss(0.f,30.f,P.z));ro=.85f;f0=.035f;}break;
 case 6:{const auto k=C;const auto u=L.x;const auto v=L.y;const auto gl=L.z>.5f;auto in=V3(.030f,.032f,.036f)*(.6f+k.y);const auto bl=sel(k.y<.55f,0.f,(k.y-.45f)*1.3f);if(v>1.f-bl){in=V3(.46f,.43f,.37f)*(.55f+.5f*k.z)*sel(fmodv(v*22.f,1.f)<.18f,.72f,1.f);}else if(k.z<.22f&&(u<.22f||u>.78f)){in=V3(.40f,.34f,.28f);}
  if(k.x>.985f){se=V3(1.f,.62f,.30f)*(.7f+k.z)*sel(v>1.f-bl,.6f,1.f);}if(gl){in=mix(V3(.045f,.052f,.056f),in*V3(.55f,.66f,.70f),.42f);}const auto dirt=ss(.5f,.75f,fbm(P*V3(.9f,.9f,.25f),3));sa=in+V3(.03f,.027f,.022f)*dirt;f0=sel(gl,.46f,.20f);ro=.055f+.10f*dirt;sn=nrm(sn+vn3(P*.55f)*.012f);}break;
 case 8:{const auto e=.12f+dist*.0006f;const auto h=wH(P.x,P.y,dist);sn=nrm(V3(-(wH(P.x+e,P.y,dist)-h)/e*.34f,-(wH(P.x,P.y+e,dist)-h)/e*.34f,1.f));sa=V3(.010f,.026f,.027f);f0=.021f;ro=.10f+.10f*ss(200.f,3000.f,dist);const auto fo=fbm(V3(P.x*.3f,P.y*.3f,2.f),5);if(fo>.735f){sa=V3(.25f,.27f,.27f);}}break;
 case 19:{facade(P,N,L,C,W,dist,d);}break;
 case 20:{roofm(P,C,dist);}break;
 case 22:{street(P);}break;
 case 23:{const auto n=fbm(P*.02f,4);const auto q=fbm(P*.15f,4);sa=mix(V3(.055f,.085f,.025f),V3(.12f,.105f,.05f),ss(.42f,.68f,n))*(.7f+.6f*q);const auto pa=absv(fbm(P*.007f+4.f,2)-.5f);if(pa<.012f&&P.y>800.f){sa=V3(.24f,.22f,.19f);}ro=.95f;}break;
 case 21:{const auto n=fbm(L*V3(1.3f,1.3f,.4f),3);sa=C*(.80f+.4f*n);me=.62f;ro=.30f+.12f*n;sn=nrm(sn+vn3(P*.8f)*.03f);}break;
 case 24:{const auto n=fbm(V3(P.x*6.f,P.y*6.f,P.z*.5f),4);const auto st=fbm(V3(P.x*2.f,P.y*2.f,P.z*.2f+3.f),3);sa=C*(.6f+.8f*n)*(1.f-.4f*ss(.45f,.7f,st));if(absv(fmodv(absv(P.z),.8f)-.4f)<.03f){sa=V3(.05f);}ro=.9f;}break;
 case 25:{const auto n=fbm(P*V3(.7f,.7f,.5f),4);const auto g1=fbm(P*14.f,4);const auto g2=fbm(P*47.f,2);const auto fx=pick(P.x,P.y,absv(N.x)>.5f);const auto st=fbm(V3(fx*3.1f,fbm(P*.8f,2)*1.2f,P.z*.22f),5);const auto st2=fbm(V3(fx*11.f,2.f,P.z*.5f),4);auto c=C*(.92f+.14f*n)*(.80f+.40f*g1)*(.90f+.20f*g2);const auto dr=ss(.50f,.66f,st)*.40f+ss(.55f,.72f,st2)*.22f;
  const auto row=int(floor((P.z+50.f)/.61f));const auto jz=fmodv(P.z+50.f,.61f);const auto bx=fx+50.f+float(row&1)*.46f;const auto jx=fmodv(bx,.92f);
  if(absv(N.z)<.5f){c=c*(.93f+.14f*h3(row,int(floor(bx/.92f)),3));c=mix(c,c*V3(.46f,.42f,.36f),dr);if(jz<.010f||jx<.010f){c=c*.55f;}}else{const auto so=ss(.40f,.62f,fbm(P*3.3f,5));c=mix(c,V3(.17f,.16f,.145f)*(.7f+.6f*g1),.35f+.40f*so);if(fmodv(fx+50.f,1.22f)<.014f){c=c*.45f;}}
  sa=c;ro=.88f;f0=.035f;if(dist<60.f){sn=nrm(sn+vn3(P*31.f)*.10f+vn3(P*9.f)*.05f);}}break;
 case 26:{const auto n=fbm(P*V3(.6f,.6f,.2f),4);sa=mix(V3(.17f,.33f,.27f),V3(.12f,.16f,.13f),n);ro=.8f;}break;
 case 27:{const auto n=fbm(P*1.1f,4);const auto p=fbm(P*.55f+3.f,5);const auto g1=fbm(P*21.f,3);const auto e=.61f;const auto i=int(floor(P.x/e));const auto j=int(floor(P.y/e));const auto a=P.x/e-floor(P.x/e);const auto b=P.y/e-floor(P.y/e);auto c=mix(V3(.215f,.195f,.170f),V3(.25f,.17f,.125f),sel(h3(i,j,9)>.93f,.5f,0.f))*(.86f+.24f*h3(i,j,3))*(.80f+.32f*n)*(.84f+.32f*g1);c=c*(1.f-.38f*ss(.50f,.60f,p));const auto w=minv(minv(a,1.f-a),minv(b,1.f-b));if(w<.016f){c=c*.50f;}if(vn(P*7.3f)>.90f){c=c*.6f;}sa=c;ro=.82f-.35f*ss(.55f,.66f,p);f0=.035f;if(dist<60.f){sn=nrm(sn+vn3(P*40.f)*.05f);}}break;
 case 9:{sa=tint*C*1.25f;ro=.55f;leaf=true;}break;
 case 10:{const auto n=fbm(P*.004f,5);sa=mix(V3(.055f,.070f,.040f),V3(.14f,.12f,.08f),ss(.4f,.7f,n));if(P.x>1900.f||P.y>9000.f||P.x< -4000.f){const auto a=h3(int(floor(P.x/14.f)),int(floor(P.y/19.f)),3);const auto b=h3(int(floor(P.x/61.f)),int(floor(P.y/83.f)),5);auto q=V3(.23f,.20f,.175f)*(.35f+1.3f*a);if(a>.80f){q=V3(.42f,.40f,.37f);}if(a<.22f){q=V3(.075f,.085f,.045f);}if(fmodv(absv(P.x),70.f)<13.f||fmodv(absv(P.y),190.f)<15.f){q=V3(.10f);}sa=mix(q,V3(.10f,.105f,.06f),sel(b>.90f,.85f,0.f));}ro=.95f;}break;
 case 11:{sa=V3(.5f,.05f,.05f);ro=.25f;se=C*(.36f+.12f*vn(L*3.f));}break;
 case 16:{const auto n=fbm(P*1.1f,4);const auto q=fbm(V3(P.x*2.f,P.y*2.f,P.z*.2f),3);sa=C*(.72f+.5f*n)*(1.f-.3f*ss(.5f,.75f,q));ro=.6f;}break;
 case 18:{sa=tint*C*.85f;cc=1.f;ro=.5f;}break;
 default:{sa=V3(1.f,0.f,1.f);}break;
 }ro=clamp(ro,.05f,1.f);}
DF F2 onb(V3 n){const auto s=pick(-1.f,1.f,n.z>=0.f);const auto k=-1.f/(s+n.z);const auto c=n.x*n.y*k;return F2{V3(1.f+s*n.x*n.x*k,s*c,-s*n.x),V3(c,s+n.y*n.y*k,-n.y)};}
DF float DG(float nh,float a){const auto a2=a*a;const auto d=nh*nh*(a2-1.f)+1.f;return a2/(C_PI*d*d);}
DF float G1(float nv,float a){const auto a2=a*a;return 2.f*nv/(nv+sqrt(a2+(1.f-a2)*nv*nv));}
DF float p5(float c){const auto q=1.f-clamp(c,0.f,1.f);const auto r=q*q;return r*r*q;}
DF V3 fres(V3 f,float c){return f+(1.f-f)*p5(c);}
V3 mo;float mv;V3 mF;float ma;float mps;float mpc;
DF void mset(V3 o){mo=o;mv=maxv(dot(sn,o),.02f);mF=mix(V3(f0),sa,me);ma=maxv(ro*ro,.003f);const auto ls=lum(fres(mF,mv));const auto ld=lum(sa)*(1.f-me);mps=clamp(ls/(ls+ld+1e-4f),.1f,.95f);mpc=0.f;if(cc>0.f){mpc=clamp(.04f+.96f*p5(mv),.1f,.7f)*cc;}}
DF V4 mf(V3 i){const auto nl=dot(sn,i);if(nl<=0.f){if(leaf){return V4(sa*V3(1.05f,.95f,.6f)*(.45f*-nl/C_PI),.5f*-nl/C_PI);}return V4(0.f);}const auto h=nrm(i+mo);const auto nh=maxv(dot(sn,h),0.f);const auto vh=maxv(dot(mo,h),0.f);const auto D=DG(nh,ma);const auto F=fres(mF,vh);const auto r=F*(D*G1(nl,ma)*G1(mv,ma)/(4.f*mv));const auto df=sa*((1.f-me)*(1.f-maxv(mF.x,0.f)*.5f)*nl/C_PI)*sel(leaf,.6f,1.f);auto pb=mps*D*G1(mv,ma)/(4.f*mv)+(1.f-mps)*nl/C_PI*sel(leaf,.5f,1.f);auto t=r+df;if(cc>0.f){const auto dc=DG(nh,C_CA);const auto fc=(.04f+.96f*p5(vh))*cc;t=t*(1.f-fc)+fc*dc*G1(nl,C_CA)*G1(mv,C_CA)/(4.f*mv);pb=pb*(1.f-mpc)+mpc*dc*G1(mv,C_CA)/(4.f*mv);}return V4(t,pb);}
V3 swt;
DF V3 msample(){const auto b=onb(sn);const auto q=rf();auto al=-1.f;if(q<mpc){al=C_CA;}else if((q-mpc)/(1.f-mpc)<mps){al=ma;}V3 i;
 if(al>0.f){const auto v=V3(dot(mo,b.x),dot(mo,b.y),mv);const auto vh=nrm(V3(al*v.x,al*v.y,v.z));const auto u1=rf();const auto u2=rf();const auto ph=2.f*C_PI*u1;const auto z=(1.f-u2)*(1.f+vh.z)-vh.z;const auto st=sqrt(clamp(1.f-z*z,0.f,1.f));auto h=V3(st*cos(ph),st*sin(ph),z)+vh;h=nrm(V3(al*h.x,al*h.y,maxv(h.z,1e-6f)));const auto hw=b.x*h.x+b.y*h.y+sn*h.z;i=hw*(2.f*dot(mo,hw))-mo;}
 else{const auto u=rf();const auto p=2.f*C_PI*rf();const auto r=sqrt(u);i=b.x*(r*cos(p))+b.y*(r*sin(p))+sn*sqrt(1.f-u);if(leaf){if(rf()<.5f){i=i-sn*(2.f*dot(i,sn));}}}
 const auto e=mf(i);swt=V3(0.f);if(e.w>1e-9f){swt=xyz(e)/e.w;}return i;}
// ---- finding what a ray meets. bl: for mesh m the starts of nodes, triangles, points, corners, materials and its root
float tf;int pr;float hu;float hq;
DF bool tv(int m,V3 o,V3 d,float tn,bool any){const auto nb=blk(m*6);const auto tb=blk(m*6+1);auto c=blk(m*6+5);int st[48];auto sp=0;const auto id=inv(d);auto hit=false;
 for(;;){
  while(c>=0){GP(Nd) n=&nd[nb+c];const auto a=(*n).a;const auto b=(*n).b;const auto e=(*n).c;const auto k=(*n).k;
   const auto l0=(V3(a.x,a.z,b.x)-o)*id;const auto h0=(V3(a.y,a.w,b.y)-o)*id;const auto l1=(V3(b.z,e.x,e.z)-o)*id;const auto h1=(V3(b.w,e.y,e.w)-o)*id;
   const auto p0=minv(l0,h0);const auto q0=maxv(l0,h0);const auto p1=minv(l1,h1);const auto q1=maxv(l1,h1);const auto t0=maxv(maxv(p0.x,p0.y),maxv(p0.z,tn));const auto t1=maxv(maxv(p1.x,p1.y),maxv(p1.z,tn));const auto x0=t0<=minv(minv(q0.x,q0.y),minv(q0.z,tf))*1.0000004f;const auto x1=t1<=minv(minv(q1.x,q1.y),minv(q1.z,tf))*1.0000004f;
   if(x0&&x1){if(t1<t0){st[sp]=k.x;c=k.y;}else{st[sp]=k.y;c=k.x;}sp++;}else if(x0){c=k.x;}else if(x1){c=k.y;}else{if(sp==0){return hit;}sp--;c=st[sp];}}
  const auto k=~c;auto a=k>>3u;const auto e=a+(k&7)+1;
  for(;a<e;a++){const auto q=(tb+a)*3;const auto A=tw[q];const auto E=xyz(tw[q+1]);const auto F=xyz(tw[q+2]);const auto p=cross(d,F);const auto dt=dot(E,p);if(dt==0.f){continue;}const auto iv=1.f/dt;const auto s=o-xyz(A);const auto u=dot(s,p)*iv;if(u<0.f||u>1.f){continue;}const auto r=cross(s,E);const auto v=dot(d,r)*iv;if(v<0.f||u+v>1.f){continue;}const auto t=dot(F,r)*iv;if(t>tn&&t<tf){tf=t;pr=asint(A.w);hu=u;hq=v;hit=true;if(any){return true;}}}
  if(sp==0){return hit;}sp--;c=st[sp];}
 return hit;}
DF int ti(V3 o,V3 d,float tn,bool any){const auto nb=blk(60);auto c=blk(61);int st[32];auto sp=0;const auto id=inv(d);auto r=-1;
 for(;;){
  while(c>=0){GP(Nd) n=&nd[nb+c];const auto a=(*n).a;const auto b=(*n).b;const auto e=(*n).c;const auto k=(*n).k;
   const auto l0=(V3(a.x,a.z,b.x)-o)*id;const auto h0=(V3(a.y,a.w,b.y)-o)*id;const auto l1=(V3(b.z,e.x,e.z)-o)*id;const auto h1=(V3(b.w,e.y,e.w)-o)*id;
   const auto p0=minv(l0,h0);const auto q0=maxv(l0,h0);const auto p1=minv(l1,h1);const auto q1=maxv(l1,h1);const auto t0=maxv(maxv(p0.x,p0.y),maxv(p0.z,tn));const auto t1=maxv(maxv(p1.x,p1.y),maxv(p1.z,tn));const auto x0=t0<=minv(minv(q0.x,q0.y),minv(q0.z,tf))*1.0000004f;const auto x1=t1<=minv(minv(q1.x,q1.y),minv(q1.z,tf))*1.0000004f;
   if(x0&&x1){if(t1<t0){st[sp]=k.x;c=k.y;}else{st[sp]=k.y;c=k.x;}sp++;}else if(x0){c=k.x;}else if(x1){c=k.y;}else{if(sp==0){return r;}sp--;c=st[sp];}}
  const auto k=~c;auto a=k>>3u;const auto e=a+(k&7)+1;
  for(;a<e;a++){const auto j=ord[a];const auto X=xyz(ins[j].ix);const auto Y=xyz(ins[j].iy);const auto Z=xyz(ins[j].iz);const auto p=o-xyz(ins[j].o);if(tv(asint(ins[j].x.w)+1,V3(dot(p,X),dot(p,Y),dot(p,Z)),V3(dot(d,X),dot(d,Y),dot(d,Z)),tn,any)){r=j;if(any){return r;}}}
  if(sp==0){return r;}sp--;c=st[sp];}
 return r;}
V3 co;V3 cx;V3 cy;V3 cz; // the car at this moment
DF void carat(float t){co=mix(xyz(g->car[0]),xyz(g->car[4]),t);cx=nrm(mix(xyz(g->car[1]),xyz(g->car[5]),t));cy=nrm(mix(xyz(g->car[2]),xyz(g->car[6]),t));cz=nrm(cross(cx,cy));}
int hm;V3 hP;V3 hN;V3 hG;V3 hL;V3 hC;V3 hT;float hW;bool hcar;
DF V3 v3(int i){return V3(vx[i],vx[i+1],vx[i+2]);}
DF bool trace(V3 o,V3 d,float tn){tf=1e9f;const auto a=tv(0,o,d,tn,false);const auto I=ti(o,d,tn,false);auto m=0;if(I>=0){m=asint(ins[I].x.w)+1;}auto car=false;
 if(g->n.w>0){const auto p=o-co;if(tv(9,V3(dot(p,cx),dot(p,cy),dot(p,cz)),V3(dot(d,cx),dot(d,cy),dot(d,cz)),tn,false)){car=true;m=9;}}
 if(!a&&m==0){return false;}hP=o+d*tf;const auto vb=blk(m*6+2);const auto ib=blk(m*6+3)+pr*3;const auto A=(vb+int(ix[ib]))*13;const auto B=(vb+int(ix[ib+1]))*13;const auto C=(vb+int(ix[ib+2]))*13;const auto w=1.f-hu-hq;hm=mt[blk(m*6+4)+pr];
 hN=v3(A+3)*w+v3(B+3)*hu+v3(C+3)*hq;const auto pA=v3(A);hG=cross(v3(B)-pA,v3(C)-pA);hL=v3(A+6)*w+v3(B+6)*hu+v3(C+6)*hq;hC=v3(A+9)*w+v3(B+9)*hu+v3(C+9)*hq;hW=vx[A+12]*w+vx[B+12]*hu+vx[C+12]*hq;hT=V3(1.f);hcar=car;
 if(car){hN=cx*hN.x+cy*hN.y+cz*hN.z;hG=cx*hG.x+cy*hG.y+cz*hG.z;}else if(m>0){const auto X=xyz(ins[I].x);const auto Y=xyz(ins[I].y);const auto Z=xyz(ins[I].z);hN=X*hN.x+Y*hN.y+Z*hN.z;hG=X*hG.x+Y*hG.y+Z*hG.z;hT=xyz(ins[I].col);}
 hN=nrm(hN);hG=nrm(hG);if(dot(hG,d)>0.f){hG=-hG;}if(dot(hN,hG)<0.f){hN=-hN;}return true;}
DF bool occ(V3 o,V3 d,float tn){tf=1e9f;if(tv(0,o,d,tn,true)){return true;}if(ti(o,d,tn,true)>=0){return true;}if(g->n.w==0){return false;}const auto e=o-co;return tv(9,V3(dot(e,cx),dot(e,cy),dot(e,cz)),V3(dot(d,cx),dot(d,cy),dot(d,cz)),tn,true);}
DF V3 sunv(){const auto a=2.f*C_PI*rf();const auto q=sqrt(rf())*.0075f;return nrm(xyz(g->sun)+xyz(g->sx)*(q*cos(a))+xyz(g->sy)*(q*sin(a)));}
DF float tent(){const auto u=2.f*rf();if(u<1.f){return sqrt(u)-1.f;}return 1.f-sqrt(2.f-u);}
// ---- one light path, one bounce at a time
V3 qo;V3 qd;V3 qT;V3 Xc;V3 Xa;V3 Xn;float Xz;float qn;int qb;
DF void start(int x,int y){const auto t=rf();carat(t);const auto e=mix(xyz(g->cam[0]),xyz(g->cam[4]),t);const auto f=nrm(mix(xyz(g->cam[1]),xyz(g->cam[5]),t));const auto rx=nrm(mix(xyz(g->cam[2]),xyz(g->cam[6]),t));const auto ry=nrm(cross(rx,f));
 const auto tx=tent();const auto ty=tent();const auto W=float(g->sz.x);const auto H=float(g->sz.y);const auto px=((float(x)+.5f+tx*.8f)/W*2.f-1.f)*g->be.y*W/H;const auto py=(1.f-(float(y)+.5f+ty*.8f)/H*2.f)*g->be.y;const auto d=f+rx*px+ry*py;const auto q=sqrt(rf())*.0016f;const auto an=2.f*C_PI*rf();const auto o=rx*(q*cos(an))+ry*(q*sin(an));qo=e+o;qd=nrm(d*14.f-o);qT=V3(1.f);Xc=V3(0.f);Xa=V3(1.f);Xn=V3(0.f);Xz=1e6f;qn=.02f;qb=0;}
DF bool step_(){const auto o=qo;const auto d=qd;const auto b=qb;const auto ok=trace(o,d,qn);const auto ht=tf;const auto P0=hP;const auto G0=hG;const auto N0=hN;
 if(b==0||(b==1&&ok&&ht>300.f)){const auto tm=pick(60000.f,ht,ok);const auto be=g->be.x;const auto Hh=700.f;auto tau=0.f;if(absv(d.z)<1e-3f){tau=be*Hh*exp(-o.z/Hh)*tm/Hh;}else{tau=be*Hh*(exp(-o.z/Hh)-exp(-(o.z+d.z*tm)/Hh))/d.z;}const auto tr=expv(V3(-tau*.85f,-tau,-tau*1.22f));
  if(b==0){const auto s=tm*rf();const auto p=o+d*s;const auto hz=sky(nrm(V3(d.x,d.y,maxv(d.z,0.f)*.5f+.035f)));const auto sd=sunv();const auto vis=pick(1.f,0.f,occ(p,sd,.01f));Xc+=hz*(1.f-tr)*(.38f+.62f*vis);}else{Xc+=qT*sky(nrm(V3(d.x,d.y,.035f)))*(1.f-tr)*.8f;}qT*=tr;}
 if(!ok){auto s=sky(d);if(b==0){if(dot(d,xyz(g->sun))>.99995f){s+=xyz(g->sunc)*40.f;}}else{const auto k=mx(qT*s);if(k>12.f){s=s*(12.f/k);}}Xc+=qT*s;return false;}
 if(hcar){const auto q=P0-co;const auto mt_=hm;shade(mt_,V3(dot(q,cx),dot(q,cy),dot(q,cz)),V3(dot(N0,cx),dot(N0,cy),dot(N0,cz)),hL,hC,hW,ht+sel(b>0,60.f,0.f),V3(dot(d,cx),dot(d,cy),dot(d,cz)),hT);if(mt_==4){sn=N0;}else{sn=nrm(cx*sn.x+cy*sn.y+cz*sn.z);}} // paint fixed to the car, not to the world
 else{shade(hm,P0,N0,hL,hC,hW,ht+sel(b>0,60.f,0.f),d,hT);}if(dot(sn,-d)<.01f){sn=nrm(sn-d*(dot(sn,d)+.02f));}
 if(b==0){Xa=sa+.02f;Xn=sn;Xz=ht;}
 const auto E=qT*se;if(b>0){Xc+=minv(E,V3(6.f));}else{Xc+=E;}mset(-d);const auto off=2e-4f+ht*2e-6f;auto P=P0+G0*off;const auto eps=1e-4f+ht*1e-6f;
 const auto l=sunv();auto rbk=false;if(rcon){rbk=!clearw(N0,l);}if(!rbk&&(dot(G0,l)>0.f||leaf)){const auto f=mf(l);if(mx(xyz(f))>0.f){auto p=P;if(leaf&&dot(G0,l)<0.f){p=P0-G0*off;}if(!occ(p,l,eps)){auto c=qT*xyz(f)*xyz(g->sunc);const auto k=mx(c);const auto lim=sel(b>0,6.f,160.f);if(k>lim){c=c*(lim/k);}Xc+=c;}}}
 auto i=msample();const auto w=swt;if(rcon){if(!clearw(N0,i)){qT*=rw*.62f;const auto f=onb(N0);const auto u=rf();const auto p=2.f*C_PI*rf();const auto e=sqrt(u);i=f.x*(e*cos(p))+f.y*(e*sin(p))+N0*sqrt(1.f-u);}}
 if(dot(i,G0)<=0.f){if(!leaf){return false;}P=P0-G0*off;}qT*=w;if(b>1){const auto p=minv(.95f,mx(qT));if(rf()>p){return false;}qT=qT/p;}if(mx(qT)<1e-4f){return false;}qo=P;qd=i;qn=eps;qb=b+1;return qb<7;}
DF void seed(int i,int s){rs=hs(uint(i)^hs(uint(s)*0x9E3779B9u^hs(uint(g->sz.z)+77u)));}
// samples first..first+count of one point; adds 20 numbers to o: colour, albedo, normal and 1/distance, for even and odd samples
template<class Out>DF void pixel(int x,int y,int first,int count,Out o){const int i=y*g->sz.x+x;int s=first;const int e=first+count;float a[20];for(int k=0;k<20;k++)a[k]=0.f;if(count<=0)return;seed(i,s);start(x,y);
 while(s<e){if(!step_()){if(!(mx(Xc)<1e6f))Xc=V3(0.f);const int k=(s&1)*10;
  a[k]+=Xc.x;a[k+1]+=Xc.y;a[k+2]+=Xc.z;a[k+3]+=Xa.x;a[k+4]+=Xa.y;a[k+5]+=Xa.z;a[k+6]+=Xn.x;a[k+7]+=Xn.y;a[k+8]+=Xn.z;a[k+9]+=1.f/Xz;s++;if(s<e){seed(i,s);start(x,y);}}}
 for(int k=0;k<20;k++)o[i*20+k]+=a[k];}
};
