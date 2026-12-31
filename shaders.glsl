uniform mat4 vp;
uniform mat4 train;
uniform vec4 eyeTime;
uniform bool city;
uniform bool liberty;
uniform bool photo;
uniform bool backdrop;
uniform float height;

#ifdef VERTEX
layout(location=0) in vec3 position;
layout(location=1) in vec3 normal;
layout(location=2) in vec4 centerScale;
layout(location=3) in vec4 color;
centroid out vec3 world;
flat out float surfaceKey;
out vec3 surface;
flat out vec3 albedo;

void main() {
    if (backdrop) {
        gl_Position = vec4(gl_VertexID == 1 ? 3 : -1,gl_VertexID == 2 ? 3 : -1,1,1);
        return;
    }
    vec3 p = position;
    surface = normal;
    if (city && normal.y < -13.5) {
        p = (train*vec4(p*0.01,1)).xyz;
        float tag = 2.5+2.0*floor((-normal.y-1.5)*0.5);
        surface = mat3(train)*vec3(normal.x,normal.y+tag,normal.z);
        surface.y -= tag;
    }
    surfaceKey = floor((normal.y>0.5 ? p.y : dot(p.xz,normal.xz))*100.0+0.5);
    if (city && normal.y>=10000.0) {
        surfaceKey = normal.y;
        surface.y = 0.0;
    }
    albedo = color.rgb;
    if (photo) {
        world = normal;
        gl_Position = vp*vec4(p,1);
        gl_Position.z = 2*gl_Position.z-gl_Position.w;
        return;
    }
    if (!city) {
        if (color.w > 0) {
            float a = 2*eyeTime.w;
            mat2 rotation = mat2(cos(a),sin(a),-sin(a),cos(a));
            p.xz = rotation*p.xz;
            surface.xz = rotation*surface.xz;
        } else {
            p.y = 4*p.y + 0.34*sin(1.4*length(centerScale.xz)-3*eyeTime.w);
        }
    }
    world = p*centerScale.w + centerScale.xyz;
    gl_Position = vp*vec4(world,1);
    // The shared camera uses 0..w for clip depth.
    gl_Position.z = 2*gl_Position.z - gl_Position.w;
}
#else
#define SHADOW_MAP sampler2D shadowMap
#define READ_HEIGHT(uv) texture(shadowMap,uv).r
uniform sampler2D shadows;
#define SKY_TEXTURE sampler2D skyTexture
#define READ_SKY(uv) texture(skyTexture,uv).rgb
#define ATAN2 atan
uniform sampler2D evening;
#define MATERIAL_TEXTURE sampler2D appearance
#define MATERIAL(uv) texture(appearance,uv).rgb
#define BAY_SAMPLE(uv,dx,dy) textureGrad(appearance,uv,dx,dy).rgb
#define dfdx dFdx
#define dfdy dFdy
uniform sampler2D appearance;
uniform float screenWidth;
#define ROOF_MAP sampler2D roofs
#define ROOF(uv) texture(roofs,uv).r
uniform sampler2D rooftops;
#include "city.shader"
centroid in vec3 world;
flat in float surfaceKey;
in vec3 surface;
flat in vec3 albedo;
out vec4 result;

vec3 sky(float y) {
    return mix(vec3(0.002,0.005,0.02),vec3(0.06,0.20,0.32),exp2(-7*abs(y)));
}

vec3 shade(float y) {
    if (backdrop) {
        if (!city) return sky(y);
        vec2 ndc = 2*gl_FragCoord.xy/vec2(screenWidth,height)-1;
        mat4 rows = transpose(vp);
        vec3 dir = rows[3].xyz + normalize(rows[0].xyz)*ndc.x/length(rows[0].xyz)
                               + normalize(rows[1].xyz)*ndc.y/length(rows[1].xyz);
        if (liberty) return harborView(eyeTime.xyz,normalize(dir),eyeTime.w,evening);
        return distantView(eyeTime.xyz,normalize(dir),evening);
    }
    if (photo) return texture(appearance,world.xy).rgb;
    vec3 n = city ? surface : normalize(surface);
    if (city) {
        vec3 dir = normalize(world-eyeTime.xyz);
        if (n.y>30.0 && n.y<80.0) {
            float tag=4.0*round(n.y*0.25);
            vec3 normal=normalize(vec3(n.x,(n.y-tag)/0.84,n.z));
            return islandLight(world,normal,tag,-dir,exposureAt(world,shadows),length(eyeTime.xyz-world));
        }
        if (n.y < -1.5) {
            vec3 local = n.y < -13.5 ? (world-train[3].xyz)*mat3(train)*100.0 : vec3(0);
            vec3 light = skyRadiance(reflect(dir,rideAxis(n)),evening);
            return rideLight(world,n,local,eyeTime.xyz,light,exposureAt(world,shadows));
        }
        vec3 face = n.y>0.5 ? vec3(0,1,0) : normalize(vec3(n.x,0,n.z));
        if (empireFace(n.y)) face=normalize(vec3(n.x,0,n.z));
#if GOLDEN
        if (abs(n.y-3.0)<0.25) face = waterNormal(world);
        if (surfaceKey>=10000.0) face = paneNormal(world,face,surfaceKey);
#endif
        vec3 reflected = skyRadiance(reflect(dir,face),evening)*(abs(n.y-3.0)<0.25 ? 1.0 : 0.32);
        return cityLight(world,n,surfaceKey,eyeTime.xyz,world.y<=0.0 && length(world.xz)>49.0 ? distantView(eyeTime.xyz,dir,evening) : vec3(0),exposureAt(world,shadows),reflected,skyAccess(world,face,rooftops),vec4(0,0,0,-1),appearance);
    }
    vec3 delta = eyeTime.xyz-world;
    vec3 v = normalize(delta);
    vec3 r = reflect(-v,n);
    float rim = pow(clamp(1-dot(n,v),0,1),3);
    float key = max(0,dot(n,vec3(-0.48,0.8,0.36)));
    vec3 lit = albedo*(0.12+0.22*n.y+key*0.74);
    float strip = smoothstep(0.91,0.96,dot(r,vec3(-0.5,0.7,0.51)));
    float band = 1-smoothstep(0.035,0.10,abs(r.y-0.28));
    lit += sky(r.y)*(0.4+rim) + vec3(1,0.86,0.68)*strip;
    lit += vec3(0.58,0.87,1)*(band*0.52+rim*0.55);
    if (world.y < -1.4) {
        float r2 = dot(world.xz,world.xz);
        lit *= 0.56-0.46*exp2(-0.32*r2);
        lit += vec3(0.58,0.068,0.004)*exp2(-0.6*r2);
    }
    return mix(lit,sky(y),smoothstep(7,22,length(delta)));
}

void main() {
    vec3 c = max(shade(gl_FragCoord.y/height-0.5),vec3(0));
    result = vec4(mix(12.92*c,1.055*pow(c,vec3(1.0/2.4))-0.055,step(vec3(0.0031308),c)),1);
}
#endif
