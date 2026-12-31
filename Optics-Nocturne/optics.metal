#include <metal_stdlib>
using namespace metal;
constant float PI=3.14159265359f;
constant float TAU=6.28318530718f;
constant float3 gold=float3(1,.337,.046);
constant float3 ice=float3(.41,.69,1.);
float hash(float2 p){
 float3 q=fract(p.xyx*float3(.1031,.1030,.0973));q+=dot(q,q.yzx+33.33);return fract((q.x+q.y)*q.z);
}
float noise(float2 p){
 float2 g=floor(p),a=fract(p);a=a*a*(3.-2.*a);
 return mix(mix(hash(g),hash(g+float2(1,0)),a.x),mix(hash(g+float2(0,1)),hash(g+1.),a.x),a.y);
}
float band(float x,float w,float aa){return 1.-smoothstep(w-aa,w+aa,abs(x));}
float stripe(float x,float count,float w,float aa){
 return band(fract(x*count+.5)-.5,w,min(.49,aa*count));
}
float3 studio(float3 d,float t,float rough){
 // Soft boxes, flags and a narrow amber strip are reflected by all finishes.
 float a=atan2(d.x,d.z),y=d.y;
 float3 L=mix(float3(.006,.008,.009),float3(.225,.289,.354),smoothstep(.0,.99,y));
 float h=rough*1.085;
 float loc=-1.18+.6*sin(.46*t-1.2);
 L+=float3(.83,.93,1.)*1.76*band(a-loc+.32*y,.27,.056+h)*band(y-.54,.23,.141+h);
 L+=float3(.46,.738,1.)*.733*band(a-1.87,.081,.069+h)*band(y-.13,.56,.084+h);
 L+=float3(.774,.915,1.)*1.515*band(a+2.51,.176,.025+h)*band(y+.06,.41,.029+h);
 L+=float3(1.,.54,.172)*1.061*band(a-2.65,.216,.076+h)*band(y-.46,.28,.077+h);
 L+=float3(.71,.85,1.)*1.1*band(y+.48,.032,.014+h);
 L+=float3(1.,.396,.069)*1.39*band(a-.35-.93*sin(t*.65),.113,.025+h)*band(y+.54,.193,.047+h);
 L+=float3(.89,.948,1.)*1.46*pow(saturate(dot(d,normalize(float3(-.7,.51,.04)))),22.);
 float u=.5+.5*cos(a-2.2+.549*t);
 L+=float3(.287,.506,.654)*pow(u,22.)*band(y-.28,.163,.126+h);
 L+=float3(1.,.671,.365)*pow(saturate(dot(d,normalize(float3(.381,-.72,.497)))),33.)*.695;
 return L;
}
float3 background(float2 uv,float t){
 float2 a=uv*float2(.69,1);
 float v=exp(-3.5*dot(a-float2(.55,.23),a-float2(.55,.23)));
 float h=exp(-4.6*dot(a-float2(-.59,-.39),a-float2(-.59,-.39)));
 return float3(.0013,.0019,.0032)+float3(.021,.042,.056)*v+float3(.023,.029,.037)*h;
}
struct Ray{float3 p,d;};
struct Hit{float t;float3 n;int id;float ao;};
void plane(Ray r,float z,float lo,float hi,int id,thread Hit &h,float sign=1){
 float t=(z-r.p.z)/r.d.z;
 if(t<=.0001||t>=h.t)return;
 float2 p=r.p.xy+t*r.d.xy;
 float rr=dot(p,p);
 if(rr>=lo*lo&&rr<=hi*hi)h={t,float3(0,0,sign),id,1};
}
void side(Ray r,float radius,float z,float top,int id,thread Hit &h,int sign=1){
 float a=dot(r.d.xy,r.d.xy);
 float b=dot(r.d.xy,r.p.xy);
 float c=dot(r.p.xy,r.p.xy)-radius*radius;
 float discr=b*b-a*c;
 if(discr<0)return;
 float t=(-b-sign*sqrt(discr))/a;
 float3 p=r.p+r.d*t;
 if(t>.0001&&t<h.t&&p.z>=z&&p.z<=top){
   h={t,float3(p.xy/radius*float(sign),0),id,1};
 }
}
void section(Ray r,thread Hit& h,float rad,float z,float top,int id,float bevel){
 Hit b={h.t,0,0,0};
 side(r,rad,z,top,id,b);
 plane(r,top,.0,rad,id,b);plane(r,z,.0,rad,id,b,-1);
 if(b.t>=h.t)return;
 float3 p=r.p+r.d*b.t;
 float rr=length(p.xy);
 float gap=min(p.z-z,top-p.z);
 float2 edge=float2(rr-rad+bevel,bevel-gap);
 float3 radial=float3(p.xy/max(rr,.001),0);
 if(min(edge.x,edge.y)>0){
   float2 v=normalize(edge);
   b.n=radial*v.x+float3(0,0,sign(p.z-.5*(top+z))*v.y);
 }
 b.ao=.61+.39*smoothstep(.0,1.41,gap);
 h=b;
}
Hit body(Ray r){
 Hit h={1.e5,0,0,1};
 // Front bezel and shallow funnel around the optical cell.
 plane(r,55.,49.38,52.,1,h);
 side(r,52.,42.,55.,2,h);
 side(r,49.38,53.6,55.,3,h,-1);
 plane(r,53.6,40.8,49.38,4,h);
 side(r,40.8,48.65,53.61,3,h,-1);
 plane(r,48.65,38.21,40.8,5,h);
 plane(r,48.65,0.,38.21,17,h);
 side(r,38.21,32.,48.65,6,h,-1);
 if(h.id==1||h.id==2||h.id==3){
   float3 p=r.p+h.t*r.d;
   float l=length(p.xy);
   float2 e=float2(max(l-51.46,49.75-l),p.z-54.46);
   if(min(e.x,e.y)>0){
    float2 v=normalize(e);
    h.n=float3(p.xy*(l>51.?1.:-1.)*v.x/l,v.y);
   }
 }
 if(h.id>0)return h;
 // A continuous barrel closes the gaps between the metal rings.
 section(r,h,44.8,-62.,32.,7,.48);
 section(r,h,50.9,36.2,42.13,8,.43);
 section(r,h,50.43,34.2,36.4,9,.26);
 section(r,h,49.92,21.38,34.25,10,.25);
 section(r,h,49.41,18.79,21.33,11,.24);
 section(r,h,52.41,-7.7,18.81,12,.64);
 section(r,h,48.89,-11.3,-7.8,11,.3);
 section(r,h,48.56,-23.01,-11.38,13,.28);
 section(r,h,47.95,-27.2,-23.2,14,.32);
 section(r,h,50.69,-41.8,-27.35,12,.54);
 section(r,h,47.68,-46.4,-41.74,9,.47);
 section(r,h,47.19,-56.12,-46.39,15,.42);
 section(r,h,42.52,-63.1,-56.25,16,.51);
 section(r,h,37.72,-69.1,-63.18,5,.21);
 return h;
}
float2 spin(float2 v,float a){
 float s=sin(a),c=cos(a);
 return float2(c*v.x-s*v.y,s*v.x+c*v.y);
}
float area(float x,float w,float aa){return 1.-smoothstep(w-aa,w+aa,abs(x));}
constexpr sampler letters(coord::normalized,s_address::repeat,t_address::clamp_to_edge,filter::linear,mip_filter::linear);
float glyph(texture2d<float> ink,float angle,float row,float y,float scale,float pixel){
 float lod=max(.0,log2(pixel*scale));
 return ink.sample(letters,float2(.5+angle/TAU,(row-y*scale)/2048.),level(lod)).r;
}
float3 metalColor(Hit hit,float3 p,float3 v,float time,float pixel,texture2d<float> ink){
 float z=p.z,r=length(p.xy);
 float phi=atan2(p.y,p.x);
 float a=atan2(p.x,p.y);
 float rotation=.524*smoothstep(.16,5.24,time);
 float u=(phi-.14+rotation)/TAU;
 float3 n=hit.n;
 float3 tangent=float3(-p.y,p.x,0)/max(.01,r);

 int id=hit.id;
 float3 base=float3(.017,.02,.025),F=float3(.073,.079,.088);
 float gloss=.272,ao=hit.ao;
 float inkWhite=0,inkRed=0,groove=0;
 float aa=max(.001,pixel*.67);
 if(id==1){
    base=float3(.046,.049,.053);F=.121;gloss=.25;
    groove=band(r-50.63,.091,aa);
    inkRed=band(r-51.32,.111,aa);
 }else if(id==3||id==6){
    base=.008;F=.037;gloss=.35;ao=.25+.52*smoothstep(31.,55.,z);
    float wave=smoothstep(.0,.34,z-33.)*stripe(z,1.76,.26,aa);
    n=normalize(n+float3(0,0,.31*wave));ao*=1.-.55*wave;
 }else if(id==4){
    float phiTop=a-.029+.0029*time;
    float phiBot=atan2(-p.x,-p.y)-.029+.0029*time;
    inkWhite=glyph(ink,phiTop,190,r-45.16,28.,pixel)+glyph(ink,-phiBot,505,45.02-r,28.,pixel);
    inkRed=band(abs(phiTop)-1.276,.021,aa/45.)*band(r-45.17,1.79,aa);
    groove=band(r-41.93,.071,aa)+band(r-48.32,.064,aa);
    base=float3(.019,.021,.024);F=.105;gloss=.314;ao=.59+.41*smoothstep(.0,1.09,min(49.38-r,r-40.8));
 }else if(id==5||id==16){
    base=float3(.041,.049,.054);F=.183;gloss=.188;
    if(id==5)groove=band(r-39.45,.14,aa)+band(r-39.91,.06,aa);
 }else if(id==9){
    base=float3(.574,.071,.003);F=float3(.275,.055,.013);gloss=.254;
    groove=band(z-35.01,.065,aa);
 }else if(id==12){
    float pitch=132.;
    if(z<0.)u=(phi+.151+.526*smoothstep(5.383,7.688,time)-.116*smoothstep(8.17,9.95,time))/TAU;
    float cell=fract(u*pitch)-.5;
    float w=aa*pitch/(TAU*r);
    float border=min(abs(z-18.81),min(abs(z+7.7),min(abs(z+41.8),abs(z+27.35))));
    float edge=smoothstep(.27,1.23,border);
    float visible=1.-smoothstep(.17,.65,w);
    float top=1.-smoothstep(.265-w,.312+w,abs(cell));
    float face=(smoothstep(.225-w,.27+w,abs(cell))-smoothstep(.332-w,.374+w,abs(cell)))*sign(cell);
    n=normalize(n+1.85*tangent*face*edge*visible);
    base=.013;F=.033;gloss=.311;
    ao*=mix(1.,mix(.25,.93,top),edge);
    groove=band(border-1.42,.127,aa);
 }else if(id==10||id==13){
    bool f=id==10;
    float off=f?u+.115:.192+phi/TAU+.084*smoothstep(5.383,7.688,time)-.0185*smoothstep(8.17,9.95,time);
    float q=off-1./32.;
    float k=f?z-27.77:z+17.11;
    float du=aa/(TAU*r);

    float longTick=stripe(q,16.,.008,du);
    float midTick=stripe(q,64.,.021,du);
    float thinTick=stripe(q,256.,.059,du);
    if(f){
      inkWhite=glyph(ink,TAU*off,1179,k-3.,25.8,pixel)*band(k-3.,1.8,aa);
      inkRed=glyph(ink,TAU*off,1372,k+3.26,25.8,pixel)*band(k+3.26,1.8,aa);
      inkWhite+=max(longTick*band(k-.07,1.25,aa),max(midTick*band(k-.06,.86,aa),thinTick*band(k,.43,aa)));
    }else{
      inkWhite=glyph(ink,TAU*off,1553,k+1.35,27.2,pixel)*band(k+1.35,2.2,aa);
      inkWhite+=max(longTick*band(k-2.8,1.53,aa),max(midTick*band(k-2.3,.99,aa),thinTick*band(k-1.94,.6,aa)));
    }
    base=.0156;F=.067;gloss=.327;
 }else if(id==8||id==15){
    float dial=phi-.298;
    if(id==8)inkWhite=glyph(ink,dial,783,z-39.12,25.61,pixel);
    else inkRed=glyph(ink,dial,1820,z+51.25,27.,pixel);
    groove=id==8?band(z-41.34,.096,aa):band(z+55.4,.13,aa);
 }else if(id==11||id==14){
    float tick=abs(fract((phi-.35)/TAU*4.+.5)-.5);
    inkRed=1.-smoothstep(.0018,.0035+aa*.01,tick);
    groove=band(fract(z*1.51)-.5,.081,aa);
 }else{base=.013;F=.08;}
 float2 micro=float2(r+z,phi*r);
 float wear=noise(micro*1.42)*.5+noise(micro*7.21)*.5;
 float cut=sin((r+z)*119.+noise(micro*7.42)*1.94)*(1.-smoothstep(.014,.053,pixel));
 F*=.822+.306*wear+.067*cut;
 float3 axial=normalize(cross(tangent,n));
 n=normalize(n+.007*axial*(cut+wear-.5));
 float3 refl=reflect(-v,n);
 float fresnel=pow(1.-saturate(dot(n,v)),5.);
 float3 sky=studio(refl,time,gloss*.54);
 if(id==4||id==1||id==5){
   float sheen=.5+.5*cos(a-.55*time+.44);
   float line=sin(r*48.+.68*wear)*(1.-smoothstep(.031,.163,pixel));
   sky+=float3(.052,.064,.091)*(.27+pow(sheen,6.))*(.77+.18*line);
   sky+=float3(.335,.351,.374)*pow(saturate(cos(a+1.64-.376*time)),9.)*(.52+.083*line);
   float edgeR=band(r-48.06,.042,aa)+band(r-42.12,.043,aa)+band(r-40.51,.076,aa)+band(r-39.59,.074,aa);
   sky+=float3(.812,.971,1.)*edgeR*(.011+pow(saturate(cos(a+.52*time)),7.));
   if(id==4){
    float ticks=stripe(a/TAU,164.,.086,aa/283.)*band(r-47.726,.143,aa);
    groove+=.612*ticks;
    sky*=.75+.25*smoothstep(.06,.71,min(r-40.8,49.38-r));
   }
 }
 if(id==3||id==6){
    sky*=float3(.32,.61,.78)*(.42+.356*smoothstep(48.,55.,z));
    ao*=.49;
 }
 float3 L=normalize(float3(.54,.813,.38));
 float diffuse=.108+.66*max(0.,dot(n,L))+.234*max(0.,dot(n,float3(-.56,.26,.78)));
 float3 color=base*diffuse+sky*(F+(1.-F)*fresnel)*.728;
 color*=1.-.846*saturate(groove);
 float3 marking=mix(float3(.651,.649,.63),float3(.878,.158,.008),saturate(inkRed));
 color=mix(color,marking*(.249+.86*diffuse)+.036*sky,saturate(inkWhite+inkRed));
 float faded=1.-smoothstep(.014,.342,pixel);
 float brush=hash(floor(micro*15.25))-.5;
 color*=1.+faded*(.09*brush+.078*(wear-.5));
 if(id==4){
   float hole=length(float2(45.1*(abs(a)-1.909),r-45.));
   float boss=band(hole-.711,.099,aa);
   float notch=band(hole,.617,aa);
   float2 b=spin(float2(45.1*(abs(a)-1.909),r-45.),.48);
   color*=1.-.59*band(b.y,.11,aa)*notch;
   color+=float3(.172,.174,.172)*boss*(.49+.40*cos(atan2(b.y,b.x)-time*.31));
   color+=float3(.81,.929,1.)*pow(saturate(cos(a+1.83-.472*time)),16.)*.026*smoothstep(42.,44.,r);
 }
 if(id==2||id==8||id==10||id==12||id==13||id==15){
   float2 skin=float2(z*3.93,a*114.);
   float speckle=noise(skin*10.118)-.5;
   float fine=.65*sin(z*58.31+.738*wear)+.35*cos(z*109.14);
   color*=1.+.11*speckle+(.048*fine)*(1.-smoothstep(.02,.118,pixel));
 }
 return color*ao;
}

// Sequential spherical interfaces in mm. Compute the path inside the glass and
// trace the reflected branches back out through the front group.
struct Element{float radius,apex,n2;};
constant Element design[]={
 {83.,43.,1.63},{149.,34.5,1.},
 {96.,32.8,1.581},{-158.,20.61,1.},
 {-123.,18.9,1.737},{-142.,13.,1.},
 {108.,4.,1.66},{-113.,-5.,1.},
 {119.,-9.,1.602},{-112.,-20.,1.}
};
bool optical(thread Ray& s,Element e,thread float3&normal){
 float3 offset=s.p-float3(0,0,e.apex-e.radius);
 float b=dot(offset,s.d);
 float delta=b*b-dot(offset,offset)+e.radius*e.radius;
 if(delta<=0)return false;
 float x=-b+copysign(sqrt(delta),e.radius*s.d.z);
 if(x<-.02)return false;
 s.p+=s.d*x;
 normal=normalize((s.p-float3(0,0,e.apex-e.radius))/e.radius);
 return true;
}
float3 panel(float3 d,float t,float spread){
 float2 uv=d.xy/max(.05,d.z);
 float3 light=float3(.007,.011,.017);
 float sweep=-.84+.172*t;
 float2 point=uv-float2(.445-.232*(t-8.367),.243-.137*(t-8.367));
 float glow=exp(-8.*length(point));
 light+=float3(.962,.723,.408)*(3.36*glow+64.*pow(saturate(1.-length(point)*10.21),2.1))*exp(-3.91*(t-8.37)*(t-8.37));
 float2 a=spin(uv-float2(-.678+.077*t,.639+.045*sin(t*.765)),.366);
 light+=float3(.676,.86,1.)*4.08*band(a.x,.519,.031+spread)*band(a.y,.072,.018+spread);
 light+=float3(.212,.669,1.)*3.48*band(a.x,.53,.021+spread)*band(a.y-.127,.012,.005+spread);
 float2 b=spin(uv-float2(1.191-.06*t,-.249-.119*sin(.68*t)),.584);
 light+=float3(1.,.442,.19)*3.54*band(b.x,.103,.013+spread)*band(b.y,.46,.039+spread);
 light+=float3(.058,.466,1.)*1.78*band(uv.x+.806,.062,.043+spread)*band(uv.y+.082,.321,.031+spread);
 light+=float3(.573,.764,1.)*1.68*exp(-16.*length(uv-float2(sweep,.52)));
 light+=float3(.936,.681,.341)*1.28*exp(-9.*length(uv-float2(.37,-.43)));
 light+=float3(.531,.86,1.)*.778*band(length(uv+float2(.038,-.078))-.694,.014,.012+spread)*smoothstep(.02,.45,uv.x)*smoothstep(-.24,.52,uv.y);
 return light*smoothstep(.06,.53,d.z);
}
float3 iris(float2 p,float aperture,float time,float aa){
 float r=length(p);
 float sector=TAU/11.;
 float theta=atan2(p.y,p.x)+aperture*.054;
 float f=fract(theta/sector+.5)-.5;
 float poly=cos(f*sector);
 float oblique=(theta+1.04*acos(clamp(aperture/max(r,aperture),0.,1.)))/sector;
 float vane=floor(oblique+.5),span=fract(oblique+.5);
 float back=band(span-.45,.389,.07);
 float rim=1.-smoothstep(.01,.029+aa,abs(fract(oblique+.5)-.045));
 float m=hash(float2(vane-11.*floor(vane/11.),21));
 float edge=1.-smoothstep(.0,.137+aa,abs(r*poly-aperture));
 float3 blade=float3(.037,.047,.059)*(.44+.34*m+.323*span+.132*back);
 float bend=theta+acos(clamp(aperture/max(r,aperture),0.,1.));
 float3 shine=float3(.056,.087,.117)*pow(max(.0,cos(bend+1.03)),7.)*(.21+.71*span);
 blade+=shine+float3(.048,.019,.005)*pow(saturate(cos(bend-2.796)),14.);
 blade*=.63+.37*smoothstep(.013,.116,span);
 blade*=.428+.51*max(0.,cos(theta-1.82));
 blade+=float3(.021,.028,.034)*rim+float3(.159,.108,.06)*edge;
 return blade;
}
float3 optics(Ray ray,float time,float px){
 float3 sum=0,energy=1;
 float stop=4.45+8.79*smoothstep(5.33,7.27,time)-8.49*smoothstep(7.82,8.61,time);
 float aa=px*.68;
 float medium=1.;
 for(int j=0;j<10;j++){
    if(j==6){
      float2 q=ray.p.xy+ray.d.xy*((8.-ray.p.z)/ray.d.z);
      float theta=atan2(q.y,q.x)+stop*.054;
      float shape=length(q)*cos((fract(theta*11./TAU+.5)-.5)*TAU/11.);
      float passed=smoothstep(stop-aa,stop+aa,shape);
      if(passed>0.)sum+=energy*passed*iris(q,stop,time,aa);
      energy*=1.-passed;
      if(passed>.999)return sum;
    }
    float3 n;
    Element lens=design[j];
    if(!optical(ray,lens,n))return sum;
    float rr=length(ray.p.xy);
    if(rr>38.23-1.38*j){
      float rib=fract(rr*1.89);
      float ring=1.-smoothstep(.016,.072+px*.374,abs(fract(rr*1.276)-.27));
      return sum+energy*float3(.009,.015,.019)*(.251+.34*rib+.496*ring);
    }
    float3 echo=reflect(ray.d,n);
    float grazing=pow(1.-saturate(dot(-ray.d,n)),4.);
    float3 ar=.007+.013*(.5+.5*cos(float3(0.,1.38,2.41)+j*2.547+1.67*dot(n,-ray.d)));
    if(j==0)ar=float3(.009,.042,.073);
    if(j==1)ar=float3(.023,.006,.019);
    if(j==2)ar=float3(.008,.019,.015);
    float3 F=mix(ar,float3(.85),grazing);
    Ray bounce={ray.p,echo};
    for(int k=j-1;k>=0;k--){
      float3 nn;
      if(!optical(bounce,design[k],nn)){bounce.d=0;break;}
      float outside=k==0?1.:design[k-1].n2;
      bounce.d=refract(bounce.d,-nn,design[k].n2/outside);
      if(dot(bounce.d,bounce.d)<.1)break;
    }
    if(bounce.d.z>.04){
      float2 end=bounce.p.xy+bounce.d.xy*(48.66-bounce.p.z)/bounce.d.z;
      float vis=1.-smoothstep(37.93,38.26,length(end));
      float3 source=panel(bounce.d,time,.002+j*.003);
      if(j==0)source+=float3(.085,.149,.237)*smoothstep(.064,.98,bounce.d.y);
      sum+=energy*F*source*vis;
      if(j==0){
          float r=length(ray.p.xy)/38.2;
          float eye=smoothstep(.722,1.,r);
          float3 tint=mix(float3(.019,.063,.069),float3(.034,.059,.074),eye);
          float grain=noise(ray.p.xy*5.4)*.035;
          sum+=tint*(.045+.077*eye)*(.37+.98*abs(n.y)+grain);
          sum+=float3(.088,.188,.249)*exp(-15.*abs(r-.834))*(.06+.85*pow(saturate(-n.y*2.),3.));
      }
    }
    float3 next=refract(ray.d,n,medium/lens.n2);
    if(dot(next,next)<.1)return sum;
    ray.d=next; medium=lens.n2;
    energy*=(1.-F)*float3(.976,.973,.978);
 }
 return sum+energy*(float3(.001,.002,.003)+.011*studio(-ray.d,time,.17));
}
float3 scene(float2 uv,float time,float px,float2 random,texture2d<float> atlas){
 float t=clamp(time*.1,0.,1.);
 float ease=t*t*(3.-2.*t);
 float angleMix=.29*t+.71*smoothstep(.035,.84,t);
 float az=mix(1.103,.002,angleMix);
 float elevation=.093+.171*sin(t*PI)-.083*t;
 float radius=229.+67.*smoothstep(.0,.58,t)-26.*smoothstep(.637,1.,t);
 float3 axis=float3(sin(az)*cos(elevation),sin(elevation),cos(az)*cos(elevation));
 float3 target=float3(9.*(1.-ease),16.47*(1.-smoothstep(.0,.47,t)),-.5+52.*ease);
 float3 eye=target+radius*axis;
 float3 right=normalize(cross(float3(0,1,0),axis));
 float3 up=cross(axis,right);
 float roll=-.478*(1.-smoothstep(.0,.79,t));
 right=cos(roll)*right+sin(roll)*up;
 up=cross(axis,right);
 float focus=radius-mix(44.6,4.,smoothstep(.332,.729,t));
 float3 dof=(right*random.x+up*random.y)*mix(1.69,.409,smoothstep(.11,.411,t));
 float scale=.112+.147*smoothstep(.0,.463,t)-.023*smoothstep(.581,1.,t);
 px*=scale*radius/71.5;
 float3 dir=normalize(-axis+scale*(uv.x*right+uv.y*up)-dof/focus);
 Ray r={eye+dof,dir};
 Hit h=body(r);
 if(h.id==0)return background(uv,time);
 float3 p=r.p+r.d*h.t;
 float3 c=metalColor(h,p,-r.d,time,px,atlas);
 if(h.id==17){
   float z=48.65;
   r.p+=r.d*((z-r.p.z)/r.d.z);
   c=optics(r,time,px);
 }
 return c;
}
struct Args{int w,h,samples,frame;float time,shutter,exposure,variant;};
kernel void expose(device uchar4 *out [[buffer(0)]],constant Args& params [[buffer(1)]],constant uint& firstRow [[buffer(2)]],texture2d<float> atlas [[texture(0)]],uint2 cell [[thread_position_in_grid]]){
 uint2 id=cell+uint2(0,firstRow);
 float3 col=0;
 float2 seed=float2(id);
 float fit=params.w>=params.h?1.:mix(1.121,1.794,smoothstep(.034,.385,params.time*.1));
 float phase=hash(seed),jitter=hash(seed.yx+217.2);
 for(int i=0;i<params.samples;i++){
    float ss=(i+.5)/params.samples;
    float2 offset=fract(float2(phase,jitter)+i*float2(.754877666,.569840291))-.5;
    float2 xy=(float2(id)+.5+offset-float2(params.w,params.h)*.5)*float2(2.,-2.)/params.h;
    float a=TAU*fract(i*.381966+jitter);
    float2 disk=float2(cos(a),sin(a))*sqrt(fract(phase+i*.618034));
    col+=scene(xy*fit,params.time+params.shutter*(ss-.5),143.*fit/params.h,disk,atlas);
 }
 col*=params.exposure/params.samples;
 float2 st=(float2(id)+.5-float2(params.w,params.h)*.5)/params.h;
 float key=exp(-powr(abs((params.time-8.379)*5.1),2.));
 float2 spot=st-float2(.186-.081*(params.time-8.379),-.115);
 col+=key*(.009*exp(-9.*abs(spot.x)-86.*abs(spot.y)))*float3(.997,.523,.199);
 col*=1.-.197*dot(st,st);
 col*=.762+.238*smoothstep(0.,1.,params.time);
 col*=float3(.929,.962,.986);
 col=col*(2.51*col+.033)/(col*(2.43*col+.59)+.14);
 col=pow(saturate(col),float3(1./2.26));
 col+=(hash(seed+float2(6.377,2.191))-.5)*.0029;
 out[id.y*params.w+id.x]=uchar4(uchar3(saturate(col.zyx)*255.+.5),uchar(255));
}
