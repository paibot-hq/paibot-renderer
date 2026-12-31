// Shared by Metal and GLSL. All positions are in 100 m units.
float cellHash(vec2 cell) {
    vec3 p = fract(vec3(cell.x,cell.y,cell.x)*0.1031);
    p += vec3(dot(p,p.yzx+vec3(33.33)));
    return fract((p.x+p.y)*p.z);
}

#if GOLDEN
// Blend the overlap between adjacent azimuths. Horizons are calibrated per
// image. The first and final samples wrap just like the three interior seams.
vec3 horizonPanel(float panel, float offset, float elevation, SKY_TEXTURE) {
    float row = panel<0.5 ? 0.337 : panel<1.5 ? 0.429 : panel<2.5 ? 0.357 : 0.327;
    float v = clamp(row-elevation*1.5,0.006,0.99);
    float u = clamp(0.5+offset*0.82,0.004,0.996);
    vec3 plate = READ_SKY(vec2((panel+u)*0.25,v));
    vec3 upper = mix(vec3(0.36,0.49,0.69),vec3(0.056,0.155,0.36),smoothstep(0.12,0.96,elevation));
    return mix(plate,upper,smoothstep(0.08,0.23,elevation));

}
#endif

vec3 skyline(vec3 direction, SKY_TEXTURE) {
#if GOLDEN
    float sector = fract(ATAN2(direction.z,direction.x)*0.159155+1.0)*4.0;
    float tile = floor(sector);
    float f = sector - tile;
    float elevation = asin(clamp(direction.y,-1.0,1.0));
    vec3 a = horizonPanel(tile,f,elevation,skyTexture);
    vec3 b = horizonPanel(tile>=3.0 ? 0.0 : tile+1.0,f-1.0,elevation,skyTexture);
    return mix(a,b,smoothstep(0.43,0.57,f));
#else
    float u = 0.5957 + (ATAN2(direction.z,direction.x)-2.44685)*0.159155;
    float v = 1.0-0.63662*asin(clamp(direction.y,0.0,1.0));
    vec3 hdr = READ_SKY(vec2(u,v))*4.25;
    vec3 exposed = hdr*hdr*vec3(0.65,0.48,0.49);
    vec3 mapped = exposed/(0.84+exposed);
    return mix(vec3(0.29,0.32,0.39),mapped,smoothstep(-0.14,0.055,direction.y));
#endif
}

// Anchor the distant skyline to a cylinder 6.5 km from the city centre.
// Intersect the same surface from the ground pass and the background pass.
vec3 distantView(vec3 eye, vec3 ray, SKY_TEXTURE) {
#if GOLDEN
    if (ray.y < 0.24) {
        float along = dot(eye.xz,ray.xz);
        float radial = dot(ray.xz,ray.xz);
        float c = dot(eye.xz,eye.xz)-65.0*65.0;
        float t = (sqrt(max(0.0,along*along-radial*c))-along)/max(radial,0.0001);
        vec3 farPoint = eye+t*ray;
        vec3 anchored = normalize(vec3(farPoint.x, max(-0.65,farPoint.y),farPoint.z));
        ray = mix(anchored,ray,smoothstep(0.03,0.24,ray.y));
    }
#endif
    return skyline(ray,skyTexture);
}

// Average details whose world-space cells project below a pixel.
float cellVisibility(vec2 coord) {
    vec2 span = fwidth(coord);
    return 1.0-smoothstep(0.32,1.10,max(span.x,span.y));
}

// Liberty Island. The same sky and sun are seen from the track and
// reflected in the harbour. World units are 100 metres.
vec3 harborSky(vec3 d,SKY_TEXTURE) {
    float az=ATAN2(d.z,d.x);
    vec3 key=normalize(vec3(-0.86,0.125,-0.48));
    float glow=max(dot(d,key),0.0);
    vec3 haze=mix(vec3(0.674,0.474,0.387),vec3(1.0,0.485,0.175),pow(glow,5.0));
    vec3 sky=mix(haze,vec3(0.163,0.348,0.624),smoothstep(0.015,0.37,d.y));
    sky=mix(sky,vec3(0.038,0.136,0.335),smoothstep(0.18,1.0,d.y));
    vec3 textureSky=skyline(vec3(d.x,max(0.11,d.y*0.68+0.11),d.z),skyTexture);
    sky=mix(sky,textureSky,smoothstep(0.03,0.35,d.y)*0.45);
    sky+=vec3(0.43,0.27,0.10)*pow(glow,42.0)+vec3(2.0,1.49,0.81)*pow(glow,750.0);
    sky+=vec3(1.45,1.15,0.78)*smoothstep(0.99991,0.99999,glow);
    float line=0.007+0.006*sin(28.0*az)+0.004*cos(64.0*az);
    line+=cellHash(floor(vec2(az*340.0,3.0)))*0.008;
    return mix(vec3(0.386,0.394,0.442),sky,smoothstep(line-0.001,line+0.0015,d.y));
}

vec3 harborView(vec3 eye, vec3 ray, float time, SKY_TEXTURE) {
    if (ray.y>=0.0) return harborSky(ray,skyTexture);
    float dist=-eye.y/min(-0.00001,ray.y);
    vec2 point=eye.xz*100.0+ray.xz*min(dist,120.0)*100.0;
    vec2 uv=vec2(0.73*point.x+0.68*point.y,-0.68*point.x+0.73*point.y);
    // Band-limited, irregular wave slopes. Broad wind patches modulate
    // short waves; only the high frequencies fade at the horizon.
    vec2 flow=uv*0.17+vec2(-time,time*0.52);
    float swell=sin(flow.x*1.64+flow.y*1.08+sin(flow.y*0.71));
    vec2 slope=vec2(0);
    float amp=0.069;
    vec2 k=uv*0.52;
    for (int i=0; i<5; ++i) {
        float visible=cellVisibility(k*0.16);
        vec2 phase=k+vec2(sin(k.y*0.7)+swell*2.1,cos(k.x*0.9)-swell*1.6);
        slope+=vec2(sin(phase.y+phase.x*0.43),cos(phase.x-phase.y*0.25))*amp*visible;
        k=vec2(k.x*1.69+k.y*1.63,k.y*1.69-k.x*1.63)+vec2(time*3.0,-time*4.0);
        amp*=0.75;
    }
    vec3 n=normalize(vec3(slope.x,1.0,slope.y));
    vec3 r=reflect(ray,n);
    float fresnel=0.019+0.44*pow(1.0-clamp(dot(-ray,n),0.0,1.0),4.0);
    vec3 sea=vec3(0.019,0.079,0.109)*(0.91+0.07*swell+1.28*slope.y);
    float coast=max(0.0,1.0-length(point/vec2(210,247)));
    sea*=1.0-0.57*coast;
    vec3 reflection=harborSky(normalize(vec3(r.x,abs(r.y),r.z)),skyTexture);
    sea=mix(sea,reflection,fresnel);
    sea+=vec3(1,0.75,0.29)*pow(max(dot(r,normalize(vec3(-0.86,0.125,-0.48))),0.0),1500.0);
    sea=mix(sea,vec3(0.386,0.394,0.442),smoothstep(9.0,35.0,dist));
    return mix(sea,harborSky(ray,skyTexture),smoothstep(-0.015,-0.0002,ray.y));
}

vec3 islandLight(vec3 p, vec3 n, float tag, vec3 view,float visible,float range) {
    vec3 q=100.0*p;
    float light=max(0.0,dot(n,normalize(vec3(-2.4,1,2))))*visible;
    float e=cellHash(floor(q.xz*6.0+q.y*2.7));
    float patina=sin(3.4*q.y+2.0*q.z+sin(q.x*5.0))*0.5+0.5;
    vec3 base=vec3(0.55,0.425,0.299);
    float rim=pow(1.0-clamp(abs(dot(n,view)),0.0,1.0),3.0);
    float glint=max(0.0,dot(reflect(-view,n),normalize(vec3(-2.4,1,2))));
    if (tag<34.0) {
        float drip=sin(q.x*26.0+sin(q.z*17.0)+q.y*0.31)*0.5+0.5;
        base=mix(vec3(0.023,0.099,0.081),vec3(0.112,0.282,0.207),0.22+0.36*patina+0.21*e+0.13*drip);
        base*=0.82+0.25*smoothstep(-0.7,0.46,n.y);
    } else if (tag<38.0) {
        base=vec3(1,0.49,0.07);
    } else if (tag<42.0) {
        vec2 slab=vec2(dot(q.xz,vec2(n.z,-n.x))*0.66,q.y*1.32);
        slab.x+=fract(floor(slab.y)*0.5);
        vec2 d=abs(fract(slab)-0.5);
        base*=0.80+(cellHash(floor(slab))-0.5)*0.22+0.24*e;
        base*=1.0-0.44*smoothstep(0.444,0.5,max(d.x,d.y))*cellVisibility(slab);
    } else if (tag<46.0) base=vec3(0.133,0.11,0.095);
    else if (tag<50.0) base=mix(vec3(0.061,0.124,0.063),vec3(0.168,0.185,0.077),0.3*e+0.2*patina);
    else if (tag<54.0) base=vec3(0.044,0.125,0.036)*(0.45+0.6*e);
    else if (tag<58.0) base=vec3(0.51,0.46,0.392);
    else if (tag<62.0) {
        vec2 pane=vec2((q.x+q.z)*0.26,q.y*0.25);
        float office=cellHash(floor(pane));
        base=mix(vec3(0.07,0.107,0.149),vec3(0.37,0.417,0.458),0.18+0.68*office);
        base*=0.6+0.4*step(0.16,fract(pane.y));
        base+=vec3(0.78,0.49,0.22)*step(0.94,office);
    } else if (tag<66.0) base=vec3(0.035,0.046,0.059);
    else if (tag<70.0) base=vec3(0.58,0.77,0.80);
    else if (tag<74.0) base=vec3(0.024,0.089,0.171);
    else return vec3(1,0.76,0.42);
    vec3 sky=vec3(0.255,0.38,0.52)*(0.77+0.46*n.y);
    vec3 key=vec3(1.92,1.07,0.5)*light;
    vec3 lit=base*(sky+key+0.094);
    if (tag<38.0) lit+=vec3(0.08,0.129,0.155)*rim+key*pow(glint,21.0)*0.26;
    if (tag>34.0 && tag<38.0) lit+=vec3(0.82,0.29,0.006)+key*pow(glint,11.0);
    vec3 rgb=lit*(2.51*lit+0.03)/(lit*(2.43*lit+0.59)+0.14);
    float depth=range;
    return mix(rgb,vec3(0.286,0.369,0.455),1.0-exp2(-0.023*depth));
}

vec3 terrain(vec3 p, float openness, float sun) {
    vec2 block = vec2(dot(p.xz,vec2(0.874,0.486)),dot(p.xz,vec2(-0.486,0.874)));

    float parcel = cellHash(floor(block*vec2(4.0,9.0)));
    float street = max(abs(fract(block.x/2.73)-0.5),abs(fract(block.y/0.81)-0.5));
    vec3 land = mix(vec3(0.018,0.021,0.028),vec3(0.085,0.067,0.060),parcel);
    land *= 1.0-0.52*smoothstep(0.40,0.49,street);
    land *= (0.24+0.76*openness*openness) + vec3(1.0,0.54,0.25)*sun;
    return land;
}

// Use a world-space wave field. Filter short ripples at grazing angles.
#if GOLDEN
vec3 waterNormal(vec3 p) {
    vec2 uv = vec2(dot(p.xz,vec2(0.874,0.486)),dot(p.xz,vec2(-0.486,0.874)));
    float chop = sin(uv.y*63.0+sin(uv.x*9.0))*0.5*cellVisibility(uv*vec2(1.5,10.0));
    float swell = sin(uv.x*21.0+sin(uv.y*11.0))*cos(uv.y*7.0)*cellVisibility(uv*vec2(3.4,1.2));
    return normalize(vec3(0.018*chop+0.006*swell,1.0,0.023*chop-0.007*swell));
}

vec3 riverLight(vec3 p, vec3 view, vec3 reflection) {
    vec2 patchUV = p.xz*vec2(36.0,124.0);
    float detail = cellVisibility(patchUV);
    float wave = cellHash(floor(patchUV));
    float glint = pow(clamp(dot(view.xz,vec2(0.768,-0.640)),0.0,1.0),380.0);
    float fresnel = 0.045+0.34*pow(1.0-clamp(view.y,0.0,1.0),5.0);
    vec3 water = vec3(0.019,0.033,0.049)+reflection*fresnel;
    water += vec3(1.0,0.46,0.14)*glint*mix(0.2,pow(wave,4.0),detail)*1.9;
    return water*(0.88+0.23*mix(0.5,wave,detail));
}
#endif

// A downward reflected ray that misses the mesh sees the dark city below,
// even where the panorama would show a bright river or a lit rooftop.
vec3 skyRadiance(vec3 d, SKY_TEXTURE) {
    vec3 sky = skyline(d,skyTexture);
    return mix(vec3(0.014,0.020,0.033),sky,smoothstep(-0.19,0.21,d.y));
}

// Measure the local horizon in six directions. The full roof map makes
// this independent of the screen, including occluders behind the camera.
float skyAccess(vec3 p, vec3 normal, ROOF_MAP) {
    float limit = max(abs(p.x),abs(p.z));
    if (limit >= 15.0) return 1.0;
    vec2 start = p.xz+normal.xz*0.011;
    float hidden = 0.0;
    float weight = 0.0;
    vec2 rayDir = vec2(0.96,0.28);
    for (int i=0; i<6; ++i) {
        float facing = max(0.0,dot(rayDir,normal.xz)+normal.y);
        float cover = 0.0;
        float range = 0.023;
        for (int j=0; j<4; ++j) {
            vec2 uv = 0.5+(start+rayDir*range)/32.0;
            float rise = max(0.0,ROOF(uv)-p.y-0.005);
            cover = max(cover,rise/(rise+range*0.68));
            range *= 3.8;
        }
        hidden += facing*cover;
        weight += facing;
        rayDir = vec2(0.5*rayDir.x-0.8660254*rayDir.y,0.8660254*rayDir.x+0.5*rayDir.y);
    }
    return mix(max(0.19,1.0-hidden/max(weight,0.01)),1.0,smoothstep(13.2,15.0,limit));
}

float exposureAt(vec3 p, SHADOW_MAP) {
    vec2 uv = 0.5 + (p.xz+vec2(2.4,-2.0)*p.y)/32.0;
    float light = 0.0;
    for (int i=-1; i<=1; ++i) {
        for (int j=-1; j<=1; ++j) {
            float h = READ_HEIGHT(uv+vec2(float(i),float(j))/4096.0);
            light += smoothstep(h-0.012,h,p.y+0.005);
        }
    }
    return light/9.0;
}

// Surface wear stays fixed to the object. Smooth between samples so
// panning across a stain never changes it at a cell boundary.
float weatherField(vec2 coord) {
    vec2 id=floor(coord);
    vec2 t=fract(coord);
    t=t*t*(3.0-2.0*t);
    float a=mix(cellHash(id),cellHash(id+vec2(1,0)),t.x);
    float b=mix(cellHash(id+vec2(0,1)),cellHash(id+vec2(1)),t.x);
    return mix(0.5,mix(a,b,t.y),cellVisibility(coord));
}

// The ride mesh stores a material number in bands of the Y component.
// Normalise only after decoding, so tubes retain smooth radial normals.
float rideFinish(vec3 n) {
    return floor((-n.y-1.5)*0.5);
}

vec3 rideAxis(vec3 n) {
    return normalize(vec3(n.x,(n.y+2.5+2.0*rideFinish(n))*1.25,n.z));
}

vec3 rideLight(vec3 p, vec3 n, vec3 local, vec3 eye, vec3 reflection, float visibility) {
    float kind = rideFinish(n);
    vec3 axis = rideAxis(n);
    vec3 view = normalize(eye-p);
    vec3 sun = normalize(vec3(-2.4,1.0,2.0));
    vec3 gold = vec3(1.0,0.61,0.32);
    vec3 beam = reflect(-view,axis);
    float direct = max(dot(axis,sun),0.0)*visibility;
    float gleam = clamp(dot(beam,sun),0.0,1.0);
    float rim = pow(1.0-clamp(abs(dot(view,axis)),0.0,1.0),4.0);
    float upper = smoothstep(-0.045,0.11,beam.y);
    vec3 sky = mix(vec3(0.021,0.024,0.038),vec3(0.38,0.51,0.78),upper);
    sky += reflection*0.64+gold*(0.36*pow(gleam,10.0)+2.1*pow(gleam,120.0))*visibility;
    vec3 light = vec3(0.24,0.27,0.34)*(0.78+0.54*axis.y)+gold*direct*1.42;
    sky *= 0.68+0.32*direct;
    sky += vec3(0.41,0.55,0.77)*exp2(-abs(beam.y-0.29)*13.0);
    vec3 c;
    if (kind < 0.5) {
        // Darker oxidised flanks, with the bright running band on top.
        float wear = smoothstep(0.66,0.96,axis.y);
        float polish = 1.0-smoothstep(0.033,0.14,abs(axis.y-0.98));
        float grain = weatherField(p.xz*520.0)-0.5;
        c = sky*(0.21+0.22*wear+0.42*polish+0.18*rim);
        float oxide=weatherField(vec2(p.x+p.z,p.y)*vec2(63.0,410.0));
        c += mix(vec3(0.097,0.057,0.032),vec3(0.082,0.091,0.102),
                 clamp(wear+oxide,0.0,1.0))*(0.45+direct);
        c *= 1.0+0.084*grain*cellVisibility(p.xz*520.0);
    } else if (kind < 4.5) {
        vec3 enamel = kind<1.5 ? vec3(0.314,0.035,0.014) :
                      kind<2.5 ? vec3(0.075,0.103,0.126) :
                      kind<3.5 ? vec3(0.339,0.049,0.018) : vec3(0.185,0.019,0.007);
        if (kind<1.5 || kind>2.5) {
            float dust=weatherField(vec2(p.x+p.y,p.z-p.y)*54.0);
            float fade=smoothstep(-0.2,0.94,axis.y)*dust;
            enamel=mix(enamel,vec3(0.41,0.142,0.070),0.38*fade);
            enamel*=0.72+0.39*dust;
        }
        c = enamel*light+sky*(0.034+0.14*rim)+gold*pow(gleam,52.0)*visibility*0.18;
        if (kind==1.0) c *= 0.57+0.43*smoothstep(0.56,0.96,axis.y);
    } else if (kind<5.5 || kind==8.0) {
        c = sky*(0.60+0.27*rim)+vec3(0.035,0.043,0.067)*light;
        // The anodised base is much duller than the turned grip collars.
        float plate = 1.0-smoothstep(0.797,0.818,local.y);
        float brush = cellHash(floor(local.xz*vec2(1100.0,38.0)));
        c *= mix(0.88+0.19*weatherField(local.xy*119.0),0.14+0.07*brush,plate);
    } else if (kind==6.0) {
        // Twin pinstripes follow the crown of the front moulding.
        float x = abs(local.x);
        float trim = abs(x-0.19-0.09*(1.16-local.z));
        float stripe = 1.0-smoothstep(0.018,0.020,trim);
        stripe += 1.0-smoothstep(0.002,0.004,abs(trim-0.029));
        vec2 uv=local.xz;
        float chalk=weatherField(uv*8.4);
        float patina=weatherField(uv*vec2(57.0,24.0));
        float fleck=weatherField(uv*285.0);
        float nick=smoothstep(0.755,0.94,fleck+0.17*(patina-0.5));
        vec3 paint = mix(vec3(0.238,0.016,0.008),vec3(0.68,0.46,0.21),stripe);
        paint=mix(paint,vec3(0.34,0.093,0.048),0.25*chalk);
        paint*=0.83+0.23*patina+0.13*fleck;
        paint=mix(paint,vec3(0.103,0.075,0.057),nick*0.65);
        float coat = (0.047+0.39*rim)*(1.14-0.38*chalk-0.43*nick);
        c = paint*light+sky*coat;
        float scratch=weatherField(uv*vec2(21.0,680.0));
        c+=sky*0.126*smoothstep(0.78,0.91,scratch)*patina;
        c += vec3(0.31,0.38,0.48)*coat*exp2(-abs(beam.y-0.21)*18.0);
        // Rubber inlay and brushed trim just behind the front edge.
        float groove = abs(local.z-0.917+0.19*x*x);
        c = mix(c,vec3(0.006,0.008,0.011),1.0-smoothstep(0.003,0.005,groove));
        c += sky*(1.0-smoothstep(0.001,0.003,abs(groove-0.007)))*0.53;
        float seat = length(vec2(x-0.424,local.z-0.954));
        c *= 0.26+0.74*smoothstep(0.08,0.205,seat);
        c *= 0.70+0.30*smoothstep(0.74,0.92,local.z);
    } else {
        bool pad = kind>9.5;
        float rib = pad ? 0.0 : 0.19*cos(dot(local,vec3(sign(local.x)*0.19,-0.81,0.55))*1040.0);
        float grain = cellHash(floor(local.xy*520.0+local.z*137.0))-0.5;
        vec3 rubber = pad ? vec3(0.042,0.049,0.061) : vec3(0.026,0.029,0.033);
        c = (rubber*light+sky*(0.022+0.113*rim))*(1.0+rib+0.18*grain);
        if (pad) {
            // Double-stitched vinyl, with a recessed seam along the front.
            float seam = abs(local.y-1.115);
            float stitch = smoothstep(0.13,0.20,fract(local.x*168.0))*
                           (1.0-smoothstep(0.74,0.81,fract(local.x*168.0)));
            c *= 0.30+0.70*smoothstep(0.0008,0.0028,seam);
            c += vec3(0.34,0.08,0.032)*light*stitch*(1.0-smoothstep(0.0005,0.0013,abs(seam-0.004)));
        }
        if (kind==9.0) c *= 0.55;
    }
    c = (c*(2.51*c+0.03))/(c*(2.43*c+0.59)+0.14);
    return mix(c,vec3(0.17,0.235,0.34),0.65*smoothstep(0.8,8.0,length(eye-p)));
}

#if GOLDEN
// Slight bowing between the fixings breaks up mirror-flat reflections.
// Use the same storeys as the geometry and filter out sub-pixel panes.
vec3 paneNormal(vec3 p,vec3 n,float key) {
    float slot = floor((key-10000.0)/5000.0);
    float family = slot-4.0*floor(slot*0.25);
    float height = (key-10000.0-5000.0*slot)*0.1;
    vec3 t = vec3(-n.z,0,n.x);
    float pitch = family<0.5 ? 2.74 : family<1.5 ? 2.35 : family<2.5 ? 1.65 : 1.90;
    float level = family<0.5 ? 3.18 : family<1.5 ? 3.65 : 3.98;
    vec2 uv = vec2(dot(p,t)*100.0/pitch,p.y*100.0*max(1.0,floor(height/level+0.5))/height);
    float bias = cellHash(floor(uv)+vec2(slot,0))-0.5;
    vec2 warp = sin(uv*6.283185)*0.0022+vec2(bias,-bias)*0.0041;
    return normalize(n+(t*warp.x+vec3(0,warp.y,0))*cellVisibility(uv));
}

// Sample a single sash from the existing elevation atlas. Gradients come
// from continuous metre coordinates, independent of the chosen room or seam.
vec3 elevationLight(vec3 p,vec3 n,float key,vec3 view,vec3 reflected,
                    float sun,float ambient,vec4 bounce,MATERIAL_TEXTURE) {
    float slot = floor((key-10000.0)/5000.0);
    float family = slot-4.0*floor(slot*0.25);
    float height = (key-10000.0-5000.0*slot)*0.1;
    float tone = cellHash(vec2(slot,1.0));
    bool brick = family<0.5;
    bool stone = family>0.5 && family<1.5;
    bool curtain = family>1.5 && family<2.5;
    float bay = brick ? 2.74 : stone ? 2.35 : curtain ? 1.65 : 1.90;
    float nominal = brick ? 3.18 : stone ? 3.65 : 3.98;
    float floors = max(1.0,floor(height/nominal+0.5));
    vec3 tangent = vec3(-n.z,0,n.x);
    float x = dot(p,tangent)*100.0;
    vec2 grid = vec2(x/bay,p.y*100.0*floors/height);
    vec2 id = floor(grid);
    vec2 q = fract(grid)-0.5;
    vec2 pixel = max(fwidth(grid),vec2(0.0001));
    float detail = 1.0-smoothstep(0.22,0.85,max(pixel.x,pixel.y));
    float floorSeed = cellHash(vec2(id.y,slot));
    float office = cellHash(vec2(floor((id.x+3.0*tone)/3.0),id.y+slot));
    float pane = cellHash(id+vec2(slot,2.0*slot));
    vec2 halfWindow = brick ? vec2(0.30,0.316) : stone ? vec2(0.328,0.345) :
                      curtain ? vec2(0.466,0.407) : vec2(0.466,0.355);
    vec2 edge = halfWindow-abs(q);
    vec2 coverage = smoothstep(-pixel*0.5,pixel*0.5,edge);
    float glass = coverage.x*coverage.y;
    float vertical = 1.0-smoothstep(0.015,0.015+pixel.x,abs(q.x));
    float transom = 1.0-smoothstep(0.012,0.012+pixel.y,abs(q.y-0.107));
    float jamb = 1.0-smoothstep(0.010,0.010+pixel.x,abs(edge.x));
    float sill = 1.0-smoothstep(0.012,0.012+pixel.y,abs(edge.y));
    float frame = max(jamb*coverage.y,sill*coverage.x);
    if (brick || stone) frame = max(frame,glass*max(vertical,transom)*0.79);
    frame *= detail;
    // Recess: the inner wall of the opening hides more glass as the
    // observer moves to the side. Shift the room behind the pane separately.
    vec2 slope = vec2(dot(view,tangent),view.y)/max(0.16,abs(dot(view,n)));
    vec2 inset = q-slope*(brick ? 0.076 : stone ? 0.062 : 0.014);
    vec2 reveal = smoothstep(-pixel*0.5,pixel*0.5,halfWindow-abs(inset));
    float opening = glass*mix(1.0,reveal.x*reveal.y,detail);
    vec2 roomUV = clamp((inset-0.045*slope)/(2.0*halfWindow)+0.5,0.0,1.0);
    vec2 blindUV = clamp((inset-0.017*slope)/(2.0*halfWindow)+0.5,0.0,1.0);
    // Crop the interior atlas inside the frames. Each floor takes a
    // different row, with no vertical mirroring and no baked exterior sky.
    float col = floor(pane*8.0);
    float row = floor(cellHash(vec2(slot+id.y,office))*6.0);
    vec2 start = vec2(23.0+68.2*col,654.0+102.6*row);
    vec2 span = vec2(38.0,57.0);
    if (stone) {
        start = vec2(38.0+65.5*col,32.0+76.0*row);
        span = vec2(26.0,42.0);
    }
    if (family>1.5) {
        start = vec2(644.0+31.0*floor(17.0*pane),648.0+83.0*row);
        span = vec2(24.0,54.0);
    }
    vec2 extent = vec2(3232.0,2172.0);
    if (cellHash(id+vec2(3.0,slot))>0.5) roomUV.x=1.0-roomUV.x;
    vec2 texel = (start+span*vec2(roomUV.x,1.0-roomUV.y))/extent;
    vec2 scale = span/(2.0*halfWindow*extent);
    vec3 room = BAY_SAMPLE(texel,dfdx(grid)*scale,dfdy(grid)*scale);
    // Dirt accumulates below ledges. Stone joints and brick courses fade
    // toward the mean before the mortar becomes smaller than one pixel.
    vec2 brickUV = vec2(x*4.55,p.y*1330.0);
    brickUV.x += 0.5*step(0.5,fract(brickUV.y*0.5));
    vec2 joint = abs(fract(brickUV)-0.5);
    float mortar = smoothstep(0.426,0.485,max(joint.x,joint.y));
    vec3 base = mix(vec3(0.116,0.061,0.046),vec3(0.32,0.174,0.129),tone);
    if (brick) {
        if (tone<0.19) base=vec3(0.259,0.231,0.192);
        float grain = cellHash(floor(brickUV));
        base = mix(base,base*(0.69+grain*0.53)+vec3(0.079)*mortar,cellVisibility(brickUV));
    } else if (stone) {
        base = mix(vec3(0.172,0.156,0.14),vec3(0.495,0.435,0.36),tone);
        base *= 1.0-(1.0-smoothstep(0.0,0.022+pixel.y,0.5-abs(q.y)))*detail*0.52;
    } else {
        base = mix(vec3(0.026,0.032,0.041),vec3(0.135,0.158,0.17),tone);
        if (curtain) base = mix(base,reflected,0.18);
    }
    vec3 skyFill = vec3(0.244,0.286,0.346)*ambient;
    // Blend back to the horizon estimate at the atlas boundary. A small
    // diffuse floor stands in for scattering beyond the two measured bounces.
    float useCache = bounce.w<0.0 ? 0.0 : 1.0-smoothstep(13.0,16.0,length(p.xz));
    skyFill = mix(skyFill,bounce.rgb*1.25+skyFill*0.36,useCache);
    vec3 incident = skyFill+vec3(1.56,0.88,0.48)*sun;
    float section = cellHash(vec2(floor(x/8.7),slot));
    float runoff = cellHash(vec2(floor(x*1.71),slot));
    float grime = 0.92+0.08*sin(0.97*x+floorSeed)*sin(0.13*p.y*100.0);
    float weathering = (0.79+0.25*section)*grime*(0.89+0.20*runoff);
    weathering *= 0.63+0.37*smoothstep(0.0,0.155+pixel.y,0.5-abs(q.y));
    vec3 wall = base*weathering*incident;
    if (brick || stone) {
        float head = (1.0-smoothstep(0.045,0.052+pixel.y,abs(q.y-halfWindow.y-0.046)))*
                     (1.0-smoothstep(0.038,0.046+pixel.x,-edge.x));
        wall = mix(wall,incident*vec3(0.39,0.325,0.245),head*detail*0.68);
    }
    // Shadow of the lintel and the side exposed by a grazing view.
    vec3 surround = mix(vec3(0.045,0.038,0.032),base*0.58,0.5+0.5*sign(inset.x)*dot(tangent,vec3(-0.74,0.3,0.61)));
    wall = mix(wall,surround*incident,(glass-opening)*detail);
    float floorGroup = cellHash(vec2(slot,floor(id.y*0.5)));
    float tenant = cellHash(vec2(floor(id.x*0.186)+slot,id.y));
    float activeRoom = smoothstep(0.77,1.03,office+0.25*floorSeed+0.08*pane);
    float lightOn = mix(0.10,activeRoom,detail)*(0.08+0.92*floorGroup)*(0.42+0.83*tenant);
    float blind = smoothstep(0.60,0.91,pane);
    float shade = smoothstep(-0.02,0.02+pixel.y,blindUV.y-0.78+0.61*office)*blind;
    vec3 roomLight = mix(vec3(1.0,0.49,0.19),vec3(0.84,0.81,0.70),floorSeed);
    // The first sash in the brick atlas contains a lamp. Keep the
    // fixture for occupied rooms only so it does not repeat down a stack.
    float occupied = mix(0.14,activeRoom,detail);
    vec3 interior = min(room,vec3(0.46))*(0.095+0.175*occupied+lightOn*1.28);
    interior += roomLight*lightOn*(0.064+0.073*pane);
    interior = mix(interior,vec3(0.102,0.091,0.073)*(0.08+lightOn),shade);
    interior *= 0.66+0.34*smoothstep(0.0,0.11+pixel.y,edge.y);
    vec3 tint = mix(vec3(0.97,0.94,0.85),vec3(0.64,0.82,0.92),tone);
    float fresnel = pow(1.0-clamp(abs(dot(n,view)),0.0,1.0),4.0);
    float coat = (curtain ? 0.58 : 0.19)+0.32*fresnel;
    float film = 0.69+0.35*mix(0.5,pane,detail)+0.22*floorSeed;
    vec3 glazing = reflected*tint*coat*film;
    if (curtain) glazing *= 0.74+0.42*floorGroup;
    glazing += interior*(1.0-coat*0.72)+skyFill*vec3(0.021,0.028,0.039);
    float sunFlash = max(0.0,dot(reflect(-view,n),normalize(vec3(-2.4,1.0,2.0))));
    glazing += vec3(1.0,0.56,0.24)*sun*pow(sunFlash,190.0)*1.38;
    vec3 result = mix(wall,glazing,opening);
    float sheen = smoothstep(0.005,0.04,edge.y)*smoothstep(0.0,0.015,edge.x);
    result *= mix(1.0,0.71+sheen*0.29,detail*glass);
    vec3 metal = mix(vec3(0.018,0.021,0.026),vec3(0.24,0.215,0.173),tone);
    result = mix(result,metal*incident,frame);
    // Stone and metal sills catch light on the upper lip and occlude the
    // wall immediately below. Floor zero has taller shop glazing.
    float below = q.y+halfWindow.y;
    float ledge = 1.0-smoothstep(0.010,0.014+pixel.y,abs(below+0.022));
    float extentX = 1.0-smoothstep(0.04,0.05+pixel.x,-edge.x);
    result *= 1.0-(1.0-smoothstep(0.01,0.09+pixel.y,abs(below+0.057)))*extentX*detail*0.49;
    result = mix(result,vec3(0.33,0.305,0.26)*(skyFill+sun*vec3(1.0,0.62,0.31)),ledge*extentX*detail*0.95);
    if (id.y==0.0 && p.y<0.05) {
        float door = smoothstep(0.036,0.054,0.5-abs(q.x))*smoothstep(0.077,0.10,p.y*31.0);
        vec3 lobby = reflected*0.16+room*vec3(0.94,0.70,0.52)*mix(0.16,2.8,office);
        result = mix(result,lobby,door*0.85);
        float soffit = 1.0-smoothstep(0.004,0.012,abs(p.y-0.0275));
        result += vec3(0.46,0.20,0.056)*soffit*(0.25+office);
        result *= 1.0-smoothstep(0.026,0.035,p.y)*0.52;
    }
    // Under the canopy the warm light fades up into the masonry.
    vec3 spill = vec3(0.073,0.034,0.012)*(0.33+office);
    result += spill*(1.0-smoothstep(0.018,0.065,p.y))*(1.0-opening);
    float top = smoothstep(0.2,1.3,height-100.0*p.y);
    result *= 0.61+0.39*top;
    return result*mix(0.47,1.0,smoothstep(0.0,0.065,p.y));
}
#endif

// Vertical finishes on the Empire model. Round the interpolated tag
// before testing it, including at silhouettes. Horizontal caps use roof zinc.
bool empireFace(float tag) { return tag>11.5 && tag<24.5; }
bool empireGlass(float tag) {
    return abs(tag-13.0)<0.5 || (tag>17.5 && tag<22.5);
}

// Project the view through the sash onto a recessed office. Match the
// two windows per bay and the storey heights in Empire::storeys (metres).
vec3 sashLight(vec3 p,vec3 n,float tag,vec3 view,vec3 reflected,float ambient,float rim) {
    vec3 tangent=vec3(-n.z,0,n.x);
    float x=dot((p.xz-vec2(-0.04,2.84))*100.0,tangent.xz);
    float y=p.y*100.0;
    bool broad=abs(n.z)>0.7;
    float pitch=y<302.0 ? 6.35 : 5.6;
    float offset=y<78.0 ? 21.0 : y<93.0 ? 78.0 : y<111.0 ? 93.0 :
                 y<267.0 ? 111.0 : y<302.0 ? 267.0 : 302.0;
    float height=y<78.0 ? 57.0/16.0 : y<93.0 ? 3.75 : y<111.0 ? 3.6 :
                 y<267.0 ? 156.0/42.0 : y<302.0 ? 35.0/9.0 : 3.6;
    bool odd=broad ? y<302.0 : y<78.0 || (y>=93.0 && y<111.0) || (y>=267.0 && y<302.0);
    vec2 grid=vec2(x/pitch+(odd ? 0.5 : 0.0),(y-offset)/height);
    vec2 id=floor(grid);
    float office=cellHash(id+vec2(offset,n.z*17.0));
    float sash=(fract(grid.x)-0.5)*pitch;
    float h=fract(grid.y)*height-1.10;
    float paneHeight=height-1.32;
    float gap=min(min(abs(sash)-0.205,0.337*pitch-abs(sash)),min(h,paneHeight-h));
    float reveal=mix(0.44,1.0,smoothstep(0.0,0.37,gap));
    vec2 slope=vec2(dot(view,tangent),view.y)/max(0.23,dot(view,n));
    vec2 inside=vec2(sash,h)-slope*(1.8+1.4*office);
    float ceiling=smoothstep(paneHeight-0.3,paneHeight+0.1,inside.y);
    float officeWall=1.0-smoothstep(2.15,2.55,abs(inside.x));
    float blindLevel=tag>21.5 ? 0.15+0.58*office : 0.84+0.41*office;
    float blind=smoothstep(blindLevel-0.032,blindLevel+0.032,h/paneHeight);
    vec3 tint=mix(vec3(1.0,0.58,0.31),vec3(0.91,0.86,0.74),office);
    float occupied=tag>20.5 && tag<21.5 ? 1.0 : 0.0;
    vec3 interior=vec3(0.012,0.016,0.021)*ambient+tint*(0.021+0.075*occupied);
    interior*=0.36+0.64*officeWall;
    interior+=tint*ceiling*(0.018+occupied*0.12);
    interior=mix(interior,vec3(0.052,0.049,0.042)*(ambient+occupied*1.3),blind);
    vec3 reflection=reflected*vec3(0.72,0.84,0.96)*(0.26+0.45*rim);
    return (interior+reflection*(0.76+0.32*office))*reveal;
}

vec3 empireLight(vec3 p,vec3 n,float tag,vec3 view,vec3 reflected,
                 float sun,float ambient,vec4 bounce) {
    float y=p.y*100.0;
    float x=dot(p.xz,vec2(-n.z,n.x))*100.0;
    vec3 direct=vec3(1.52,0.91,0.53)*sun;
    vec3 fill=vec3(0.227,0.28,0.367)*ambient;
    if (bounce.w>=0.0) fill=mix(fill,bounce.rgb+0.14*fill,0.79);
    float rim=pow(1.0-clamp(abs(dot(n,view)),0.0,1.0),4.0);
    float glint=max(dot(reflect(-view,n),normalize(vec3(-2.4,1.0,2.0))),0.0);
    if (tag>23.5) {
        vec3 nickel=vec3(0.109,0.102,0.086);
        return nickel*(fill+direct)+vec3(0.026,0.033,0.044)*(0.63+rim)+pow(glint,54.0)*direct;
    }
    if (tag>22.5) {
        // Ribbed cast metal between floors, with an oxidised shadow at the sill.
        vec2 uv=vec2(x*2.26,y*0.72);
        float flute=sin(uv.x*6.283185)*cellVisibility(uv);
        float panel=weatherField(vec2(x*1.26,y*0.21));
        vec3 bronze=mix(vec3(0.076,0.062,0.051),vec3(0.158,0.16,0.151),panel);
        return bronze*(fill+direct)*(0.87+0.34*flute)+0.05*direct*pow(glint,18.0);
    }
    if (tag>19.5) return sashLight(p,n,tag,view,reflected,ambient,rim);
    if (empireGlass(tag)) {
        vec3 sky=reflected*(0.17+0.42*rim)*vec3(0.76,0.87,0.98);
        vec3 room=vec3(0.016,0.021,0.027)*ambient;
        if (tag>18.5) room+=vec3(0.038,0.035,0.031)+0.048*direct;
        else if (tag>17.5) room+=vec3(0.23,0.143,0.075);
        return room+sky+pow(glint,170.0)*direct;
    }
    if (tag<12.5) {
        vec2 slab=vec2(x*0.69,y*1.08);
        float seam=smoothstep(0.464,0.5,abs(fract(slab.y)-0.5));
        float joint=smoothstep(0.463,0.50,abs(fract(slab.x+floor(slab.y)*0.5)-0.5));
        float variation=cellHash(floor(slab))-0.5;
        float streak=weatherField(vec2(x*1.62,y*0.067));
        float age=0.90+0.14*streak+(0.15*variation-0.26*seam-0.18*joint)*cellVisibility(slab);
        float runoff=weatherField(vec2(x*3.3,y*0.026));
        age*=0.81+0.25*runoff;
        // Copper and soot collect below the metal terrace copings.
        float ledge=y<78.0 ? 78.0 : y<93.0 ? 93.0 : y<111.0 ? 111.0 :
                    y<267.0 ? 267.0 : y<302.0 ? 302.0 : 320.0;
        float trail=weatherField(vec2(x*1.7,y*0.09));
        float damp=exp2(-max(0.0,ledge-y)*0.39)*(0.25+0.71*trail);
        vec3 stone=mix(vec3(0.304,0.273,0.237),vec3(0.107,0.105,0.091),damp)*age;
        return stone*(fill+direct)+0.036*direct*pow(glint,22.0);
    }
    if (tag<14.5) {
        float polish=0.74+0.23*weatherField(vec2(x*1.05,y*0.22));
        float stain=weatherField(vec2(x*2.4,y*0.096));
        float runoff=smoothstep(0.43,0.89,stain);
        polish*=1.0-0.43*runoff;
        return polish*(vec3(0.242,0.251,0.261)*(fill+direct)
                      +direct*pow(glint,64.0)*1.26+vec3(0.054,0.069,0.089)*rim);
    }
    if (tag<15.5) {
        float ripple=sin(x*22.0)*cellVisibility(vec2(x*3.5,y));
        return vec3(0.103,0.095,0.087)*(fill+0.69*direct)*(1.0+0.23*ripple);
    }
    if (tag<16.5) return vec3(0.047,0.051,0.063)*(fill+direct);
    return vec3(2.3,0.023,0.004);
}

vec3 cityLight(vec3 p, vec3 n, float surfaceKey, vec3 eye, vec3 atmosphere, float visibility, vec3 reflected, float openness, vec4 bounce, MATERIAL_TEXTURE) {
    float dist = length(eye-p);
    vec3 view = normalize(eye-p);
    vec3 sunDir = normalize(vec3(-2.4,1.0,2.0));
    vec3 face = n.y>0.5 ? vec3(0,1,0) : n;
    if (empireFace(n.y)) face=normalize(vec3(n.x,0,n.z));
    if (face.y < -0.5) face.y=0.0;
    float sun = max(0.0,dot(face,sunDir))*visibility;
    float high = smoothstep(0.0,2.5,p.y);
    // Modulate the sky fill by the local horizon, including lower floors.
    float ambient = (0.62+0.38*high)*(0.50+0.50*openness);
    vec3 warm = vec3(1.0,0.58,0.28);
    vec3 color;
    vec3 material = vec3(0);
    if (n.y < -1.37) return vec3(0.038,0.037,0.042)*(0.36+sun*warm*1.06);
    if (n.y < -1.15) {
        vec2 uv = vec2(dot(p.xz,vec2(-n.z,n.x))*25.0,p.y*100.0);
        vec2 panel = abs(fract(uv)-0.5);
        float gap = smoothstep(0.477,0.497,panel.x)*cellVisibility(uv);
        float louver = (0.53+0.47*sin(uv.y*58.0))*cellVisibility(uv*vec2(1.0,9.2));
        vec3 zinc = vec3(0.11,0.12,0.13)*(0.71+0.23*cellHash(floor(uv)));
        return zinc*(0.34*openness+1.2*sun*warm)*(1.0-0.55*gap-0.47*louver);
    }
    if (n.y < -0.5) {
        float bands = 0.90+0.2*(cellHash(floor(p.xz*210.0))-0.5)*cellVisibility(p.xz*210.0);
        return (vec3(0.082,0.062,0.052)*bands+vec3(0.011,0.019,0.031))*
               (openness*0.55+1.6*sun);
    }
    if (n.y>1.14 && n.y<1.21) return vec3(0.47,0.237,0.084);
    if (n.y>1.36 && n.y<1.5) {
        float r = length(n.xz);
        float rings = 0.6+0.4*cos(r*84.0)*cellVisibility(n.xz*14.0);
        float grille = 0.18+0.82*smoothstep(0.83,0.94,r);
        grille += 0.42*(1.0-smoothstep(0.18,0.24,r));
        return vec3(0.25,0.29,0.33)*(openness*0.52+warm*sun)*grille*rings;
    }
    if (n.y>1.1 && n.y<1.5)
        return vec3(0.162,0.155,0.146)*(openness*0.63+sun*warm);
    if (empireFace(n.y)) {
        color=empireLight(p,face,n.y,view,reflected,sun,ambient,bounce);
    } else
#if GOLDEN
    if (surfaceKey>=10000.0) {
        color = elevationLight(p,n,surfaceKey,view,reflected,sun,ambient,bounce,appearance);
    } else if (abs(n.y-3.0)<0.25) {
        color = riverLight(p,view,reflected);
    } else
#endif
    if (n.y > 1.5) {
        if (n.y>3.5) {
            if (n.y>8.5) return n.x>0.0 ? vec3(2.9,0.049,0.004) : vec3(2.0,1.72,1.5);
            if (n.y>7.5) return vec3(0.014,0.023,0.038)+0.035*reflected;
            vec3 enamel = n.y>6.5 ? vec3(0.8,0.32,0.005) : n.y>5.5 ?
                vec3(0.35,0.39,0.44) : n.y>4.5 ? vec3(0.035,0.045,0.068) : vec3(0.009,0.014,0.022);
            return enamel*vec3(0.61,0.64,0.73)*(0.38+0.62*n.z);
        }
        float side = abs(n.x);
        float crosswalk = (1.0-smoothstep(5.0,8.0,n.z))*step(0.6,fract(n.z*0.8));
        float lane = (1.0-smoothstep(0.01,0.08,side))*step(0.6,fract(n.z*0.09));
        float curb = smoothstep(0.75,0.82,side);
        float asphalt = 0.87+0.30*(cellHash(floor(p.xz*310.0))-0.5)*cellVisibility(p.xz*310.0);
        color = vec3(0.030,0.041,0.059)*(1.0+lane+crosswalk+curb)*asphalt*openness;
        color += (0.06+0.095*curb)*warm*sun;
#if GOLDEN
        vec2 streetGrid = vec2(dot(p.xz,vec2(0.874,0.486)),dot(p.xz,vec2(-0.486,0.874)))*100.0;
        float interval = abs(fract(streetGrid.y/80.85+0.5)-0.5)*80.85;
        float curbLine = smoothstep(0.68,0.708,side);
        float concrete = cellHash(floor(streetGrid*0.58));
        color = mix(color,vec3(0.122,0.117,0.109)*(0.84+0.27*concrete)*(0.34*openness+warm*sun),curbLine);
        float crossing = (1.0-smoothstep(1.4,1.73,abs(interval-7.8)))*cellVisibility(streetGrid*0.56);
        float paint = smoothstep(0.20,0.34,fract(streetGrid.x*1.09))*(1.0-curbLine);
        color += vec3(0.10,0.095,0.088)*crossing*paint*openness;
#endif
    } else if (p.y < 0.0 && n.y > 0.5) {
#if GOLDEN
        color = terrain(p,openness,sun);
#else
        color = vec3(0.048,0.051,0.063)*openness*openness + warm*sun*0.13;
#endif
    } else if (n.y > 0.5) {
        vec2 roof = 1.0-abs(fract((p.xz*vec2(2.1,1.9)+p.y*0.4)*0.5)*2.0-1.0);
        vec2 roofUV = vec2(0.5,0.0)+vec2(0.495,0.99)*roof;
#if GOLDEN
        roofUV *= vec2(2508.0/3232.0,1254.0/2172.0);
#endif
        vec3 gravel = MATERIAL(roofUV);
        float weather = cellHash(vec2(surfaceKey,8.0));
        vec2 seam = vec2(dot(p.xz,vec2(0.874,0.486)),dot(p.xz,vec2(-0.486,0.874)))*vec2(63.0,11.0);
        float ridge = smoothstep(0.45,0.49,abs(fract(seam.x)-0.5))*cellVisibility(seam);
        float bitumen = cellHash(floor(seam));
        gravel *= 0.82+0.23*bitumen-0.28*ridge;
        gravel *= mix(vec3(0.53,0.62,0.72),vec3(1.08,1.01,0.9),weather);
        vec3 diffuse = vec3(0.40,0.50,0.69)*openness*openness;
        if (bounce.w>=0.0) diffuse = mix(diffuse,bounce.rgb*1.18+diffuse*0.11,
                                         1.0-smoothstep(13.0,16.0,length(p.xz)));
        color = gravel*(diffuse+warm*sun*1.08);
        color *= 0.65+0.35*sun;
    } else {
        float u = dot(p.xz,vec2(-n.z,n.x));
        float seed = surfaceKey;
        float style = cellHash(vec2(seed,3.0));
        // Tile each material independently with mirrored seams. V runs
        // down from the roofline in the atlas and up in world coordinates.
        vec2 tile = vec2(step(0.5,style),step(0.5,fract(style*3.17)));
        float stone = 1.0-tile.x;
        float module = mix(2.50,2.83,cellHash(vec2(seed,0.0)));
        vec2 bays = vec2(u*(stone>0.5 ? 3.2 : 2.4),-p.y*module);
        bays += vec2(style,cellHash(vec2(seed,1.0)));
        vec2 uv = 1.0-abs(fract(0.5*bays)*2.0-1.0);
        vec2 atlas = vec2(0.5,1.0)*(0.5*tile + mix(vec2(0.005),vec2(0.495),uv));
#if GOLDEN
        // Keep the baked sky strip above the curtain wall out of the repeat.
        if (tile.x > 0.5 && tile.y < 0.5)
            atlas.y = 0.125 + 0.75*atlas.y;
        atlas *= vec2(2508.0/3232.0,1254.0/2172.0);
#endif
        material = MATERIAL(atlas);
#if GOLDEN
        // Limit residual highlights in the glass albedo before adding reflections.
        if (tile.x > 0.5 && tile.y < 0.5)
            material *= 0.105/(0.105+material.b);
#endif
        vec3 towardSun = reflect(-view,n);
        float grazing = 1.0-clamp(abs(dot(n,view)),0.0,1.0);
        float fresnel = 0.052+0.73*pow(grazing,5.0);
        float glass = 1.0-smoothstep(0.075,0.28,dot(material,vec3(0.30,0.59,0.11)));
        glass = mix(0.70,glass,stone);
        float specular = pow(max(dot(towardSun,sunDir),0.0),110.0);
        vec3 tint = mix(vec3(0.92,0.80,0.69),vec3(0.70,0.90,1.0),style);
        vec3 incident = vec3(0.23,0.32,0.48)*openness + vec3(2.23,1.17,0.53)*sun;
        vec3 masonry = material*incident*tint;
        vec3 glazing = material*(0.32+0.38*sun)*openness;
        // Adjacent panes differ slightly in coating and reflectivity.
        float pane = cellHash(floor(vec2(u*50.0,p.y*26.0)));
        float film = mix(1.0,0.78+0.36*pane,1.0-smoothstep(0.35,1.4,max(fwidth(u)*50.0,fwidth(p.y)*26.0)));
        glazing += reflected*tint*(0.056+0.43*fresnel)*(0.25+0.75*openness)*film;
        glazing += vec3(1.0,0.65,0.35)*sun*specular*1.65;
        float footing = mix(0.44,1.0,smoothstep(0.0,0.065,p.y));
        color = mix(masonry,glazing,glass)*ambient*footing;
        float lit = smoothstep(0.11,0.43,material.r-material.b);
        // Tie illumination to groups of windows and floors in world space.
        float floorId = floor(p.y*module*10.0);
        float office = cellHash(vec2(floor(u*11.0)+seed,floorId));
        float level = cellHash(vec2(seed,floorId));
        float on = smoothstep(0.62,0.82,office+0.29*level);
        float detail = cellVisibility(vec2(u*11.0,p.y*module*10.0));
        float occupancy = mix(0.49,on,detail);
        color *= 1.0-lit*(1.0-occupancy)*0.72;
        color += material*lit*occupancy*1.12;
    }

    // In linear light, attenuate the surface and add only the light
    // scattered along the sightline. Map coordinates never drive extinction.
    float depth = max(dist-0.35,0.0);
    float fog = 1.0-exp2(-0.003*depth-0.005*max(0.0,depth-14.0));
#if GOLDEN
    // A short warm path through the haze before the distant panorama.
    fog += (1.0-fog)*0.24*(1.0-exp2(-depth*0.065));
#endif
    vec3 air = mix(vec3(0.131,0.169,0.223),vec3(0.345,0.22,0.159),
                   pow(max(0.0,dot(sunDir,-view)),4.0));
    // Keep the toe dark and roll off bright sky reflections smoothly.
    vec3 x = max(color,vec3(0));
    color = (x*(2.51*x+0.03))/(x*(2.43*x+0.59)+0.14);
    color = mix(color,air,fog);
    // Match the base of the distant skyline beyond the outermost footprints.
    if (p.y<=0.0) {
        color = mix(color,atmosphere,smoothstep(49.0,65.0,length(p.xz)));
    }
    return color;
}
