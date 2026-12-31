// Path tracer for a single subject outdoors in evening light.
// y is up and one unit is treated as one metre.
#include <metal_stdlib>
#include <metal_raytracing>
using namespace metal;
using namespace metal::raytracing;

// TEXTURED is defined for models that come with images. Everything it guards is
// absent for the others, so that their pictures stay the same to the last bit.

// Keep these structs in step with hq.hpp and textures.hpp.
struct Vertex { float3 position, normal; };

struct Surface {
    float4 base;      // rgb, roughness
    float4 emission;  // rgb, metallic
    float4 coat;      // clearcoat, clearcoat roughness, 1 for the built-in paint
};

struct Globals {
    float4 sun, sunColor, sunX, sunY;
    float4 eye[2], forward[2], right[2];  // shutter opening and closing
    int2 size;
    int frame;
    float tanHalf, aperture, focus, ground, pixelAngle, exposure;
};

struct Job { int row, firstSample, samples, rows; };

#ifdef TEXTURED
struct Attributes { float2 uv[2]; float4 tangent[2]; };  // tangent 1 for mirrored mappings

struct MapUse {
    int image, set, wrap;
    float strength;
    float4 turn;
    float2 shift;
};

struct SurfaceMaps {
    MapUse base, rough, normal, emission;
    float alpha, cutoff;
    int alphaMode, plain;  // 0 opaque, 1 mask, 2 blend
};

typedef array<texture2d<float>,96> TextureList;
typedef array<sampler,9> SamplerList;
#endif

// Two half buffers (even and odd samples) let the filter measure the noise.
struct Half {
    packed_float3 color, albedo, normal;
    float invDepth;
};

constant float PI = 3.14159265f;
constant int skyWidth = 2048, skyHeight = 1024;
constant int maxBounces = 7;
constant float plainEnd = 420;

// ---- small helpers

static float sstep(float a, float b, float x) {
    float t = saturate((x-a)/(b-a));
    return t*t*(3-2*t);
}
static float maxOf(float3 v) { return max(v.x,max(v.y,v.z)); }
static float luma(float3 v) { return dot(v,float3(.2126f,.7152f,.0722f)); }
static float3 unit(float3 v) { return v/(length(v)+1e-20f); }

// isfinite() may be folded away by fast math, so look at the exponent bits.
static bool finiteBits(float v) { return (as_type<uint>(v)&0x7f800000u)!=0x7f800000u; }

static uint hashInt(uint x) {
    x ^= x>>16; x *= 0x7feb352du;
    x ^= x>>15; x *= 0x846ca68bu;
    return x^(x>>16);
}

struct Random {
    uint state;
    Random(int pixel, int sample, int frame) {
        state = hashInt(uint(pixel)^hashInt(uint(sample)*0x9E3779B9u^hashInt(uint(frame)+77u)));
    }
    float next() {
        uint s = state;
        state = s*747796405u+2891336453u;
        uint w = ((s>>((s>>28)+4))^s)*277803737u;
        return float(((w>>22)^w)>>8)*(1.f/16777216.f);
    }
};

// The first five numbers of a path (time, pixel, lens) follow an additive
// recurrence with a random offset per pixel. Edges and defocus are then covered
// evenly, which leaves far less grain than independent numbers.
constant uint recurrence[5] = {3785032107u,3335640777u,2939605023u,2590590015u,2283013049u};

struct Spread {
    uint sample, key;
    float at(int dimension) const {
        uint v = hashInt(key+uint(dimension)*0x9E3779B9u)+sample*recurrence[dimension];
        return float(v>>8)*(1.f/16777216.f);
    }
};

// ---- noise

static float lattice(int3 p) {
    uint h = (uint(p.x)*73856093u)^(uint(p.y)*19349663u)^(uint(p.z)*83492791u);
    return float(hashInt(h))*(1.f/4294967296.f);
}

static float valueNoise(float3 p) {
    float3 cell = floor(p);
    int3 i = int3(cell);
    float3 w = p-cell;
    w = w*w*w*(w*(w*6-15)+10);
    float4 a(lattice(i),lattice(i+int3(0,1,0)),lattice(i+int3(0,0,1)),lattice(i+int3(0,1,1)));
    float4 b(lattice(i+int3(1,0,0)),lattice(i+int3(1,1,0)),lattice(i+int3(1,0,1)),lattice(i+int3(1,1,1)));
    float4 c = mix(a,b,w.x);
    float2 d = mix(c.xz,c.yw,w.y);
    return mix(d.x,d.y,w.z);
}

static float fbm(float3 p, int octaves) {
    float amplitude = .5f, sum = 0, total = 0;
    for (int i=0;i<octaves;++i) {
        sum += amplitude*valueNoise(p);
        total += amplitude;
        amplitude *= .5f;
        p = float3(p.y*1.6f+p.x*1.2f+7.1f,p.y*1.2f-p.x*1.6f+3.7f,p.z*2.03f+1.3f);
    }
    return sum/total;
}

static float3 noiseVector(float3 p) {
    return float3(valueNoise(p),valueNoise(p+float3(31.4f,7.7f,2.1f)),valueNoise(p+float3(5.2f,41.3f,19.9f)))-.5f;
}

// Slope of a 2D value noise, for height fields.
static float2 noiseSlope(float2 p, int seed) {
    float2 cell = floor(p);
    int2 i = int2(cell);
    float2 f = p-cell;
    float2 w = f*f*f*(f*(f*6-15)+10);
    float2 dw = 30*f*f*(f*(f-2)+1);
    float a = lattice(int3(i,seed)), b = lattice(int3(i+int2(1,0),seed));
    float c = lattice(int3(i+int2(0,1),seed)), d = lattice(int3(i+int2(1,1),seed));
    float k = a-b-c+d;
    return dw*float2(b-a+k*w.y,c-a+k*w.x);
}

// Nearest points of a jittered grid: distance to the first, gap to the second
// and a random number for the first. toFirst points from it to p.
struct Cells { float first, gap, id; float2 toFirst; };

static Cells cells(float2 p, int seed) {
    int2 home = int2(floor(p));
    float best = 1e9f, second = 1e9f;
    Cells c = {0,0,0,0};
    for (int j=-1;j<=1;++j) for (int i=-1;i<=1;++i) {
        int2 at = home+int2(i,j);
        float2 point = float2(at)+float2(lattice(int3(at,seed)),lattice(int3(at,seed+1)));
        float d = length(p-point);
        if (d<best) {
            second = best;
            best = d;
            c.id = lattice(int3(at,seed+2));
            c.toFirst = p-point;
        } else second = min(second,d);
    }
    c.first = best;
    c.gap = second-best;
    return c;
}

// ---- sky: single scattering through a clear atmosphere, plus thin cloud

constant float3 rayleigh(5.8e-6f,13.5e-6f,33.1e-6f);
constant float3 ozone(1.95e-6f,5.64e-6f,.255e-6f);
constant float mie = 1.35e-5f;
constant float earth = 6360e3f, airTop = 6460e3f;

static float exitDistance(float3 o, float3 d) {
    float b = dot(o,d), q = b*b-(dot(o,o)-airTop*airTop);
    return q<0 ? -1 : -b+sqrt(q);
}

static float ozoneAt(float h) { return max(0.f,1-fabs(h-25000)/15000); }

static float3 opticalDepth(float3 o, float3 d, int steps) {
    float dt = exitDistance(o,d)/steps;
    float3 sum = 0;
    for (int i=0;i<steps;++i) {
        float h = max(length(o+d*((i+.5f)*dt))-earth,0.f);
        sum += (rayleigh*exp(-h/8000)+mie*1.1f*exp(-h/1200)+ozone*ozoneAt(h))*dt;
    }
    return sum;
}

static float3 atmosphere(float3 d, float3 sun) {
    float3 o(0,earth+200,0);
    d.y = max(d.y,.002f);
    d = unit(d);
    constexpr int steps = 40;
    float range = exitDistance(o,d);
    float mu = dot(d,sun);
    constexpr float g = .78f;
    float phaseR = .0597f*(1+mu*mu);
    float phaseM = .1194f*((1-g*g)*(1+mu*mu))/((2+g*g)*pow(1+g*g-2*g*mu,1.5f));
    float3 light = 0, depth = 0;
    float t0 = 0;
    for (int i=0;i<steps;++i) {
        float t1 = range*pow((i+1.f)/steps,2.2f), dt = t1-t0;
        float3 p = o+d*((t0+t1)*.5f);
        float h = max(length(p)-earth,0.f);
        float3 scatterR = rayleigh*exp(-h/8000);
        float scatterM = mie*exp(-h/1200);
        float3 extinction = scatterR+scatterM*1.1f+ozone*ozoneAt(h);
        depth += extinction*(dt*.5f);
        float3 toEye = exp(-depth), toSun = exp(-opticalDepth(p,sun,8));
        float3 multiple = (scatterR+scatterM)*float3(.150f,.152f,.158f)*(.35f+.65f*saturate(sun.y*3));
        light += toEye*(toSun*(scatterR*phaseR+scatterM*phaseM)+multiple)*dt;
        depth += extinction*(dt*.5f);
        t0 = t1;
    }
    return light*21;
}

static float3 addCloud(float3 d, float3 clear, constant Globals& g) {
    if (d.y<.012f) return clear;
    float3 q = float3(d.x,d.z,0)/(d.y+.09f);
    float warp = fbm(q*1.3f+float3(3,8,1),4);
    float3 a = float3(q.x*.9f+q.y*.5f,(q.y-q.x*.4f)*3.1f,2)+float3(warp*2.2f,warp*3,0);
    float cirrus = sstep(.42f,.70f,fbm(a*.9f,7))*sstep(.36f,.56f,fbm(q*.55f+float3(9,2,4),3));
    float puffs = sstep(.49f,.63f,fbm(q*2.3f+float3(warp,1,7),6))*sstep(.50f,.64f,fbm(q*.42f+float3(1,5,3),3));
    float mu = max(dot(d,g.sun.xyz),0.f);
    float3 warm = g.sunColor.xyz*(.115f+.30f*pow(mu,6)+1.1f*pow(mu,40))+clear*.55f;
    return mix(clear,warm,saturate(cirrus*.62f+puffs*.70f)*sstep(.012f,.09f,d.y));
}

static float3 skyTexel(device const float4* table, int x, int y) {
    x = (x%skyWidth+skyWidth)%skyWidth;
    return table[clamp(y,0,skyHeight-1)*skyWidth+x].xyz;
}

static float3 skyLookup(device const float4* table, float3 d) {
    float x = (atan2(d.x,d.z)*(.5f/PI)+.5f)*skyWidth-.5f;
    float y = (asin(clamp(d.y,-1.f,1.f))/PI+.5f)*skyHeight-.5f;
    int i = int(floor(x)), j = int(floor(y));
    float a = x-floor(x), b = y-floor(y);
    return mix(mix(skyTexel(table,i,j),skyTexel(table,i+1,j),a),
               mix(skyTexel(table,i,j+1),skyTexel(table,i+1,j+1),a),b);
}

// Angle around the horizon. The seam lies behind the camera.
static float bearing(float3 d) { return atan2(d.x,-d.z); }

// One row of trees at the given distance. Each crown is a lumpy ellipsoid that
// takes the light on its own side. w is 0 where the row leaves a gap.
static float4 treeRow(float3 d, float turn, float away, int row, constant Globals& g) {
    constexpr float spacing = 7.5f;
    float across = turn*away, high = d.y*away;  // metres on a wall at this distance
    if (high>19) return 0;
    float3 q(across,high,row*31.f);
    float leaves = fbm(q*.62f,4)-.5f, clusters = fbm(q*.21f+float3(5,2,8),3)-.5f;
    float3 side = float3(cos(turn),0,sin(turn)), near = -unit(float3(d.x,0,d.z));
    float3 sun(dot(g.sun.xyz,side),g.sun.y,dot(g.sun.xyz,near));
    int home = int(floor(across/spacing));
    float front = -1e9f;
    float3 normal = 0, tint = 0;
    float inside = 0;
    for (int i=home-2;i<=home+2;++i) {
        float a = lattice(int3(i,row,41)), b = lattice(int3(i,row,42)), c = lattice(int3(i,row,43));
        float grove = valueNoise(float3(i*.17f,row*9.f,3));
        if (a>.35f+1.1f*grove) continue;
        bool slim = c>.86f;
        float height = (slim ? 11.f : 7.f)+6.5f*b*(.5f+grove);
        float2 radius = slim ? float2(1.7f+.8f*a,height*.47f) : float2(3.6f+3.4f*c,height*.45f);
        float2 e = float2(across-(i+.15f+.7f*b)*spacing,high-(height-radius.y))/radius;
        float edge = dot(e,e)+leaves*1.5f+clusters*1.1f;
        if (edge>=1) continue;
        float depth = sqrt(1-max(edge,0.f))*radius.x+5*a;
        if (depth<front) continue;
        front = depth;
        inside = 1-max(edge,0.f);
        normal = float3(e.x,e.y,sqrt(max(1-dot(e,e),0.f)));
        // Olive, deep green and a few that have begun to turn.
        tint = mix(float3(.052f,.068f,.022f),float3(.030f,.052f,.026f),b);
        tint = mix(tint,float3(.125f,.080f,.024f),sstep(.70f,.95f,fract(c*7.3f+a*3.1f))*.75f);
    }
    // Bushes close the row at the bottom.
    float bush = 2.7f+3.2f*valueNoise(float3(across*.13f,row*7.f,1))+2.4f*leaves+1.6f*clusters;
    if (front<-1e8f && high<bush) {
        front = 0;
        inside = saturate((bush-high)*.5f);
        normal = unit(float3(clusters*2.5f,.75f-.25f*(bush-high),.8f));
        tint = mix(float3(.060f,.062f,.024f),float3(.090f,.074f,.030f),valueNoise(float3(across*.06f,2,row)));
    }
    if (front<-1e8f) return 0;
    normal = unit(normal+float3(clusters*1.6f,leaves*1.8f,leaves*.8f));
    // Leaves let part of the light through, so the turned side is not black.
    float facing = dot(normal,sun);
    float direct = saturate((facing+.30f)/1.30f)*.95f+.30f*saturate(.5f-.5f*facing)*(1-.7f*inside);
    direct *= sstep(-1.5f,5.5f,high+3*clusters)*(.55f+.9f*sstep(-.16f,.16f,leaves));
    float open = (.30f+.70f*sstep(0,9,high))*(.6f+.4f*normal.y)*(.75f+1.1f*leaves);
    float3 light = g.sunColor.xyz*direct/PI*1.6f+float3(.62f,.78f,1.f)*(1.15f*max(open,.08f));
    return float4(tint*light,1);
}

// A distant tree line and hills in haze end the plain without a ruled horizon.
// Behind the camera the trees stand closer and catch the sun. They are never
// in the picture, but polished subjects need something to reflect.
static float3 addTrees(float3 d, float3 sky, device const float4* clear, constant Globals& g) {
    if (d.y>.26f) return sky;
    float2 along = unit(float3(d.x,0,d.z)).xz;
    float3 haze = skyLookup(clear,unit(float3(d.x,.035f,d.z)));
    float facing = dot(along,unit(float3(g.forward[0].x,0,g.forward[0].z)).xz);
    float close = sstep(.05f,-.55f,facing);
    float turn = bearing(d);
    if (close<=0 && d.y<.05f) {
        // Three rows, each deeper in the haze than the one before it.
        constexpr float away[3] = {430,640,980}, veil[3] = {.10f,.24f,.42f};
        for (int row=0;row<3;++row) {
            float4 tree = treeRow(d,turn+row*1.7f,away[row],row,g);
            if (tree.w>0) return mix(tree.xyz,haze*.92f,veil[row]);
        }
    }
    float hills = .010f+.030f*fbm(float3(along*2.3f,4),4)+.0016f*fbm(float3(turn*160,1,7),3);
    float clumps = fbm(float3(along*9,9),3), crowns = fbm(float3(along*130,2),4);
    float trees = .002f+.012f*sstep(.30f,.70f,clumps)+.007f*crowns;
    trees += close*(.05f+.15f*sstep(.25f,.75f,fbm(float3(along*5,6),4)));
    if (close>0 && d.y<trees) {
        float3 shade = mix(float3(.026f,.028f,.015f)*luma(haze),haze,.11f);
        float leaves = fbm(float3(along*26,d.y*26),4);
        float3 lit = float3(.050f,.052f,.018f)*g.sunColor.xyz*(.10f+.9f*sstep(.40f,.66f,leaves));
        return mix(shade,lit,close*.8f);
    }
    if (d.y<hills) {
        float woods = fbm(float3(turn*46,d.y*150,5),4);
        return mix(mix(float3(.040f,.050f,.038f),float3(.105f,.098f,.062f),woods)*luma(haze),haze,.58f+.10f*sstep(0,.03f,d.y));
    }
    return sky;
}

// ---- the meadow

// Rough grass beyond the slabs, with swells, tussocks and scattered bushes. The
// lens blurs whatever is smaller than half a metre out there, so only shapes
// larger than that are built. Rays that see it directly or in a mirror get it.
// All others make do with the flat colour in groundLook.
constant float meadowStart = 40;    // nothing grows closer to the subject
constant float bushSpacing = 11;

struct Meadow { bool found; float distance; float3 light, albedo, normal; };

// 0 on the slabs, 1 in the grass. The border runs in bays and islands.
static float meadowCover(float2 p) {
    float bays = valueNoise(float3(p*.045f,51)), islands = valueNoise(float3(p*.21f,52));
    return sstep(0,24,length(p)-62+44*(bays-.5f)+13*(islands-.5f));
}

// Height of the soil in metres above the slabs.
static float swell(float2 p) {
    float rise = sstep(66,190,length(p));
    float wide = valueNoise(float3(p*.013f,53)), narrow = valueNoise(float3(p*.041f,54));
    return rise*(2.1f*wide*wide+.75f*narrow);
}

// Height of the grass above the soil.
static float tussocks(float2 p) {
    float cover = meadowCover(p);
    if (cover<=0) return 0;
    float stand = valueNoise(float3(p*.075f,55));
    float tuft = valueNoise(float3(p*.62f,56))*.65f+valueNoise(float3(p*1.7f,57))*.35f;
    // Towards the slabs the clumps shrink to their cores and stand alone.
    float bare = 1-cover;
    float clump = sstep(.34f+.30f*bare,.72f+.12f*bare,tuft);
    return .10f*cover*cover+(.25f+.75f*sstep(.30f,.70f,stand)*cover+.35f*bare)*clump*.85f*sstep(0,.12f,cover);
}

struct Bush { bool grows; float2 at; float radius, height, tone; };

static Bush bushIn(int2 cell) {
    float a = lattice(int3(cell,61)), b = lattice(int3(cell,62)), c = lattice(int3(cell,63));
    Bush bush;
    bush.at = (float2(cell)+.28f+.44f*float2(a,b))*bushSpacing;
    float away = length(bush.at);
    bush.grows = false;
    if (away<=78) return bush;
    // They keep together in loose groups.
    float group = valueNoise(float3(bush.at*.019f,64));
    bush.grows = c<1.5f*sstep(.44f,.80f,group)+.05f;
    bush.tone = fract(c*17.3f+a*5.1f);
    bush.height = (.8f+1.9f*b*b+.9f*bush.tone)*(.7f+.6f*group);
    bush.radius = min(bush.height*(.75f+.6f*a),bushSpacing*.27f);
    return bush;
}

// Share of the sun that reaches a point: tussocks and bushes cast long shadows.
static float meadowSun(float3 p, constant Globals& g) {
    float2 along = g.sun.xz/length(float2(g.sun.xz));
    float climb = g.sun.y/length(float2(g.sun.xz)), open = 1;
    for (int k=0;k<4;++k) {
        float reach = .5f+.75f*k;
        float2 at = p.xz+along*reach;
        float over = swell(at)+tussocks(at)-(p.y+climb*reach);
        open = min(open,1-sstep(-.10f,.22f,over));
    }
    for (int k=0;k<2;++k) {
        int2 cell = int2(floor((p.xz+along*(k*bushSpacing*.8f))/bushSpacing));
        Bush bush = bushIn(cell);
        if (!bush.grows) continue;
        float2 to = bush.at-p.xz;
        float reach = dot(to,along), side = fabs(to.x*along.y-to.y*along.x);
        if (reach<bush.radius*.5f) continue;
        float high = p.y+climb*reach-swell(bush.at);
        float2 e(side/bush.radius,high/bush.height);
        open *= mix(.18f,1.f,sstep(.65f,1.15f,length(e)));
    }
    return open;
}

static float3 meadowSky(float open) { return float3(.62f,.78f,1.f)*(1.15f*open); }

// Mirrors get by with coarser steps than the direct view.
static Meadow meadow(float3 o, float3 d, float limit, float coarse, constant Globals& g) {
    Meadow m;
    m.found = false;
    o.y -= g.ground;
    limit = min(limit,plainEnd);
    // Skip rays that pass above the tallest bushes.
    if (o.y+d.y*70>7.6f) return m;
    float flat = max(dot(float2(d.xz),float2(d.xz)),1e-6f);
    float b = dot(float2(o.xz),float2(d.xz)), c = dot(float2(o.xz),float2(o.xz))-meadowStart*meadowStart;
    float root = b*b-flat*c;
    float t = c<0 ? (sqrt(max(root,0.f))-b)/flat : 0;
    if (t>=limit) return m;

    // Bushes first: one per square, and each stays inside its own.
    float nearest = limit;
    bool isBush = false;
    Bush hit = {false,0,0,0,0};
    float3 lump = 0;
    {
        float3 q = o+d*t;
        int2 cell = int2(floor(float2(q.xz)/bushSpacing));
        int2 way(d.x<0 ? -1 : 1,d.z<0 ? -1 : 1);
        float2 inverse(1/(fabs(d.x)+1e-9f),1/(fabs(d.z)+1e-9f));
        float2 part = float2(q.xz)/bushSpacing-float2(cell);
        float2 next = float2(way.x>0 ? 1-part.x : part.x,way.y>0 ? 1-part.y : part.y)*bushSpacing*inverse+t;
        for (int k=0;k<72;++k) {
            float leave = min(next.x,next.y);
            if (d.y>0 && o.y+d.y*(leave-2*bushSpacing)>7.6f) break;
            Bush bush = bushIn(cell);
            if (bush.grows) {
                float3 size(bush.radius,bush.height,bush.radius);
                float3 e = (o-float3(bush.at.x,swell(bush.at),bush.at.y))/size, f = d/size;
                float ff = dot(f,f), middle = dot(e,f)/ff;
                float3 closest = e-f*middle;
                float miss = dot(closest,closest);
                if (miss<1.6f) {
                    // Leaves make the outline ragged.
                    float ragged = valueNoise((o-d*middle)*.85f)-.5f;
                    if (miss+ragged*1.1f<1.4f) ragged = ragged*.9f+.8f*(fbm((o-d*middle)*2.1f,3)-.5f);
                    miss += ragged*1.25f;
                    float at = -middle-sqrt(max(1-miss,0.f)/ff);
                    if (miss<1 && at>t && at<nearest) {
                        nearest = at;
                        isBush = true;
                        hit = bush;
                        lump = e+f*at;
                    }
                }
            }
            if (leave>nearest) break;
            if (next.x<next.y) { cell.x += way.x; next.x += bushSpacing*inverse.x; }
            else { cell.y += way.y; next.y += bushSpacing*inverse.y; }
        }
    }

    // Then walk along the ray, in long steps where it is clear of the grass.
    // The first step is random, so that steps never show as rings.
    float shift = lattice(int3(as_type<int>(d.x),as_type<int>(d.y),as_type<int>(d.z)));
    float before = t, soil = 0;
    bool low = false;
    float stride = 1;
    t += shift;
    for (int k=0;k<110 && t<nearest;++k) {
        float3 p = o+d*t;
        if (d.y>=0 && p.y>3.9f) break;  // above all grass, and rising
        soil = swell(p.xz);
        float over = p.y-soil;
        if (over<1.0f) {
            if (over<tussocks(p.xz) || (soil>.03f && over<0)) { low = true; break; }
            stride = coarse*(.35f+.0035f*t);
        } else stride = coarse*(.35f+.0035f*t)+(over-1)*9;
        before = t;
        t += stride;
    }
    if (!low && !isBush) return m;
    m.found = true;
    float3 sun = g.sun.xyz;
    if (low) {
        for (int k=0;k<4;++k) {
            float middle = (before+t)*.5f;
            float3 p = o+d*middle;
            if (p.y<swell(p.xz)+tussocks(p.xz)) t = middle;
            else before = middle;
        }
        float3 p = o+d*t;
        soil = swell(p.xz);
        float top = soil+tussocks(p.xz);
        constexpr float w = .35f;
        float2 ax = p.xz+float2(w,0), az = p.xz+float2(0,w);
        float2 slope(swell(ax)+tussocks(ax)-top,swell(az)+tussocks(az)-top);
        m.normal = unit(float3(-slope.x/w,1.1f,-slope.y/w));
        float level = saturate((p.y-soil)/.95f);
        // Straw on the crowns of the tussocks, green in the hollows and in some meadows.
        float ripe = valueNoise(float3(p.xz*.030f,58)), herbs = valueNoise(float3(p.xz*.16f,59));
        float3 green = mix(float3(.048f,.068f,.026f),float3(.072f,.084f,.036f),herbs);
        float3 straw = mix(float3(.126f,.128f,.080f),float3(.096f,.092f,.056f),herbs);
        m.albedo = mix(green,straw,saturate(sstep(.30f,.70f,ripe)*.75f+.55f*(level-.25f)));
        m.albedo = mix(m.albedo,float3(.072f,.062f,.044f),.5f*sstep(.66f,.82f,herbs));
        // Blades stand upright. They catch a low sun from any side and glow against it.
        float facing = dot(m.normal,sun);
        float through = .30f+.25f*sstep(-.2f,.9f,dot(d,sun));
        float direct = (saturate(facing)*.75f+through)*meadowSun(p,g)*(.45f+.75f*level);
        m.light = m.albedo*(g.sunColor.xyz*direct/PI*1.25f+meadowSky(.30f+.70f*level));
    } else {
        t = nearest;
        float3 p = o+d*t;
        float leaves = fbm(p*2.1f,3)-.5f, clusters = valueNoise(p*.9f)-.5f;
        float3 n = unit(lump/float3(hit.radius,hit.height,hit.radius));
        m.normal = unit(n+float3(clusters*1.3f,leaves*1.6f,clusters*.8f));
        m.albedo = mix(float3(.050f,.066f,.024f),float3(.088f,.082f,.030f),hit.tone);
        m.albedo = mix(m.albedo,float3(.096f,.072f,.034f),sstep(.80f,.95f,hit.tone)*.6f);
        float facing = dot(m.normal,sun);
        float direct = saturate((facing+.3f)/1.3f)*(.55f+.9f*sstep(-.16f,.16f,leaves))+.10f;
        float open = (.35f+.65f*saturate(lump.y))*(.65f+.35f*m.normal.y)*(1+leaves);
        m.light = m.albedo*(g.sunColor.xyz*direct/PI*1.35f+meadowSky(open));
    }
    // Thin evening mist hangs low over the grass.
    float mist = 1-exp(-t/1500);
    m.light = mix(m.light,float3(.62f,.70f,.78f)*.9f,mist);
    m.distance = t;
    return m;
}

// ---- surfaces

struct Look {
    float3 albedo, emission, normal;
    float metallic, roughness, f0, coat, coatAlpha;
};

// One layer of a height field. It fades before it gets finer than a pixel.
static float2 slopeLayer(float2 p, float footprint, float frequency, float strength, int seed) {
    float keep = 1-sstep(.30f,1.1f,footprint*frequency);
    return keep>0 ? noiseSlope(p*frequency,seed)*(strength*keep) : float2(0);
}

// Old concrete slabs after rain: exposed stones, cracks, damp stains and a few
// shallow puddles. Further out they give way to the meadow.
static Look groundLook(float3 p, float3 d, float distance, bool primary, constant Globals& g) {
    float cosine = -d.y;
    Look s;
    s.emission = 0;
    s.metallic = 0;
    s.f0 = .04f;
    s.coat = 0;
    s.coatAlpha = .004f;
    float3 q(p.x,p.z,0);

    float broad = fbm(q*.31f+float3(4,2,1),4);
    float mid = fbm(q*1.7f+float3(1,7,3),5);
    float fine = fbm(q*13+float3(5,1,8),4);

    constexpr float slab = 3.6f;
    float2 tile = p.xz/slab+float2(.37f,.21f);
    int2 id = int2(floor(tile));
    float2 edge = min(fract(tile),1-fract(tile))*slab;
    float joint = min(edge.x,edge.y)+.004f*(fine-.5f);

    // A cool grey: the low sun alone would turn a neutral one reddish brown.
    float3 color = float3(.154f,.192f,.190f)*(.66f+.68f*mid)*(.62f+.76f*fine);
    color *= .84f+.32f*lattice(int3(id,3));
    s.roughness = .80f;

    // The surface is a height field. Each layer fades before it gets finer than a pixel.
    float footprint = distance*g.pixelAngle/max(cosine,.05f);
    float2 slope = 0;
    if (primary) {
        slope += slopeLayer(p.xz,footprint,1.3f,.012f,11);
        slope += slopeLayer(p.xz,footprint,8,.030f,12);
        slope += slopeLayer(p.xz,footprint,41,.070f,13);
        slope += slopeLayer(p.xz,footprint,140,.090f,14);
        // Worn areas show the stones in the mix.
        float worn = sstep(.44f,.60f,fbm(q*.9f+float3(2,9,6),4));
        constexpr float stones = 62;
        float seen = 1-sstep(.35f,1.3f,footprint*stones);
        if (seen>0) {
            Cells c = cells(p.xz*stones,21);
            float shape = 1-sstep(.30f,.44f,c.first);
            float stone = shape*step(.42f,c.id)*seen*(.25f+.75f*worn);
            float3 tint = mix(float3(.085f,.080f,.076f),float3(.36f,.33f,.28f),fract(c.id*37.7f));
            color = mix(color,tint,stone*.62f);
            slope += c.toFirst*(stone*.30f);
            color *= 1-.16f*seen*worn*sstep(.40f,.62f,c.first);
        }
    }
    // Long cracks that wander between the joints, only in some slabs.
    float2 bent = p.xz+.16f*(float2(fbm(q*2.6f,4),fbm(q*2.6f+float3(9,4,2),4))-.5f)*2;
    float gap = cells(bent*.42f,31).gap/.42f;
    float broken = sstep(.45f,.62f,fbm(q*.45f+float3(7,3,2),3));
    float crack = broken*(1-sstep(.002f,.007f,gap+.004f*(fine-.4f)));
    float groove = max(1-sstep(.005f,.010f,joint),crack);
    color *= 1-.24f*(1-sstep(.010f,.05f,joint))*(.4f+fine);
    color *= 1-.18f*broken*(1-sstep(.0f,.05f,gap));

    float stain = fbm(q*.8f+float3(broad*1.5f,3,8),5);
    color *= 1-.38f*sstep(.52f,.64f,stain);

    // Water settles in the low places and darkens a rim around them.
    float level = broad+.16f*(mid-.5f)+.030f*(fine-.5f)+.078f*sstep(3,14,length(p.xz));
    float damp = 1-sstep(.415f,.475f,level);
    float water = 1-sstep(.398f,.410f,level);
    color *= mix(1.f,.46f,damp);
    s.roughness = mix(s.roughness,.42f,damp);
    slope *= mix(1.f,.55f,damp);
    color *= mix(1.f,.16f,groove);
    s.roughness = mix(s.roughness,.9f,groove);
    color *= mix(1.f,.72f,water);
    s.roughness = mix(s.roughness,.045f,water);
    s.f0 = mix(s.f0,.021f,water);
    slope *= 1-water;
    if (primary && water>0) slope += .0022f*noiseSlope(p.xz*3.1f,17)*water;

    // Earth and roots where grass stands. Rays that skip the meadow see only this:
    // its average colour, without relief.
    float field = sstep(.03f,.14f,tussocks(p.xz));
    color = mix(color,float3(.088f,.082f,.036f)*(.6f+.8f*mid),field);
    s.roughness = mix(s.roughness,.95f,field);
    slope *= 1-field;
    s.albedo = color;
    s.normal = unit(float3(-slope.x,1,-slope.y));
    return s;
}

static Look subjectLook(Surface m, float3 p, float3 n, bool primary) {
    Look s;
    s.albedo = m.base.xyz;
    s.roughness = m.base.w;
    s.emission = m.emission.xyz;
    s.metallic = m.emission.w;
    s.f0 = .04f;
    s.coat = m.coat.x;
    s.coatAlpha = max(m.coat.y*m.coat.y,.004f);
    s.normal = n;
    float dust = sstep(.40f,.72f,fbm(p*3.1f,5))*sstep(-.1f,.8f,n.y);
    constexpr float3 dustColor(.34f,.28f,.20f);
    if (m.coat.z>0) {
        // Sprayed paint: a faint orange peel in the lacquer and a little dust.
                s.albedo = mix(s.albedo,dustColor,.008f+.05f*dust);
        s.coat *= 1-.35f*dust;
        if (primary) s.normal = unit(n+noiseVector(p*26)*.010f);
        return s;
    }
    // Loaded materials keep their colour. Only rough ones get visible wear.
    float rough = s.roughness*(1-s.metallic);
    float cloudy = fbm(p*2.1f+float3(3,1,6),5);
    float speck = primary ? fbm(p*46,3) : .5f;
    s.albedo *= 1+rough*(.44f*(cloudy-.5f)+.30f*(speck-.5f));
    s.albedo = min(mix(s.albedo,s.albedo*float3(1.02f,.95f,.84f),rough*dust*.6f),1.f);
    s.roughness = clamp(s.roughness+.16f*(cloudy-.5f)*s.roughness,.05f,1.f);
    if (primary) s.normal = unit(n+(noiseVector(p*70)*.16f+noiseVector(p*21)*.07f)*rough*rough);
    return s;
}

// ---- reflection: GGX over diffuse, with an optional clear coat

static float ggx(float nh, float a) {
    float a2 = a*a, d = nh*nh*(a2-1)+1;
    return a2/(PI*d*d);
}
static float smith(float nv, float a) {
    float a2 = a*a;
    return 2*nv/(nv+sqrt(a2+(1-a2)*nv*nv));
}
static float pow5(float c) {
    float q = 1-saturate(c), r = q*q;
    return r*r*q;
}
static float3 fresnel(float3 f, float c) { return f+(1-f)*pow5(c); }

static void basis(float3 n, thread float3& x, thread float3& y) {
    float s = n.z>=0 ? 1.f : -1.f;
    float k = -1/(s+n.z), c = n.x*n.y*k;
    x = float3(1+s*n.x*n.x*k,s*c,-s*n.x);
    y = float3(c,s+n.y*n.y*k,-n.y);
}

struct Reflection {
    Look s;
    float3 out, f0;
    float nv, alpha, pickSpecular, pickCoat;

    Reflection(Look look, float3 o) : s(look), out(o) {
        nv = max(dot(s.normal,o),.02f);
        f0 = mix(float3(s.f0),s.albedo,s.metallic);
        alpha = max(s.roughness*s.roughness,.003f);
        float specular = luma(fresnel(f0,nv)), diffuse = luma(s.albedo)*(1-s.metallic);
        pickSpecular = clamp(specular/(specular+diffuse+1e-4f),.1f,.95f);
        pickCoat = s.coat>0 ? clamp(.04f+.96f*pow5(nv),.1f,.7f)*s.coat : 0;
    }

    // Reflected fraction times cosine in xyz, sampling density in w.
    float4 evaluate(float3 i) const {
        float nl = dot(s.normal,i);
        if (nl<=0) return 0;
        float3 h = unit(i+out);
        float nh = max(dot(s.normal,h),0.f), vh = max(dot(out,h),0.f);
        float d = ggx(nh,alpha), gv = smith(nv,alpha);
        float3 total = fresnel(f0,vh)*(d*smith(nl,alpha)*gv/(4*nv));
        total += s.albedo*((1-s.metallic)*(1-max(f0.x,0.f)*.5f)*nl/PI);
        float density = pickSpecular*d*gv/(4*nv)+(1-pickSpecular)*nl/PI;
        if (s.coat>0) {
            float dc = ggx(nh,s.coatAlpha), gc = smith(nv,s.coatAlpha);
            float fc = (.04f+.96f*pow5(vh))*s.coat;
            total = total*(1-fc)+fc*dc*smith(nl,s.coatAlpha)*gc/(4*nv);
            density = density*(1-pickCoat)+pickCoat*dc*gc/(4*nv);
        }
        return float4(total,density);
    }

    float3 sample(thread Random& random, thread float3& weight) const {
        float3 x, y;
        basis(s.normal,x,y);
        float pick = random.next(), a = -1;
        if (pick<pickCoat) a = s.coatAlpha;
        else if ((pick-pickCoat)/(1-pickCoat)<pickSpecular) a = alpha;
        float3 i;
        if (a>0) {
            // Visible normals, sampled as a spherical cap.
            float3 v(dot(out,x),dot(out,y),nv);
            float3 vh = unit(float3(a*v.x,a*v.y,v.z));
            float u1 = random.next(), u2 = random.next();
            float phi = 2*PI*u1, z = (1-u2)*(1+vh.z)-vh.z;
            float r = sqrt(saturate(1-z*z));
            float3 h = float3(r*cos(phi),r*sin(phi),z)+vh;
            h = unit(float3(a*h.x,a*h.y,max(h.z,1e-6f)));
            float3 hw = x*h.x+y*h.y+s.normal*h.z;
            i = hw*(2*dot(out,hw))-out;
        } else {
            float u = random.next(), phi = 2*PI*random.next(), r = sqrt(u);
            i = x*(r*cos(phi))+y*(r*sin(phi))+s.normal*sqrt(1-u);
        }
        float4 e = evaluate(i);
        weight = e.w>1e-9f ? e.xyz/e.w : float3(0);
        return i;
    }
};

// ---- what a ray meets

struct Scene {
    primitive_acceleration_structure shape;
    device const Vertex* vertices;
    device const packed_uint3* triangles;
    device const uint* surfaceOf;
    device const Surface* surfaces;
    device const float4* sky;    // with cloud
    device const float4* clear;  // without
#ifdef TEXTURED
    device const Attributes* attributes;
    device const SurfaceMaps* maps;
    thread const TextureList* textures;
    thread const SamplerList* samplers;
#endif
};

struct Hit {
    bool found, onGround;
    float distance;
    float3 point, normal, face;
    float3 start;  // where the next ray leaves from
    uint surface;
#ifdef TEXTURED
    uint3 corners;
    float2 uv;
#endif
};

static float groundDistance(float3 o, float3 d, float nearest, constant Globals& g) {
    if (d.y>=0) return INFINITY;
    float t = (g.ground-o.y)/d.y;
    if (t<=nearest || t>=plainEnd) return INFINITY;
    if (t>plainEnd*.6f) {
        // The plain stops at the bushes, which stand in bays and not on a ruled line.
        float turn = bearing(d);
        float bay = .45f*valueNoise(float3(turn*9,1,2))+.35f*valueNoise(float3(turn*41,5,2))+.2f*valueNoise(float3(turn*190,3,2));
        if (t>plainEnd*(.6f+.4f*bay)) return INFINITY;
    }
    return t;
}

// How far below the tangent plane of a vertex the flat triangle lies here.
static float3 sag(float3 point, Vertex v, float side) {
    float3 n = v.normal*side;
    return n*min(dot(point-v.position,n),0.f);
}

struct Nearest { float distance; uint triangle; float2 uv; };

// Metal does not build the same tree every time. A ray through a shared edge
// meets two triangles at one distance, and the tree decides which one comes
// back. Take the lowest index, so that a restarted export repeats its frames.
static Nearest settleTie(thread const Scene& scene, float3 o, float3 d, Nearest found) {
    intersection_params params;
    params.assume_geometry_type(geometry_type::triangle);
    params.force_opacity(forced_opacity::non_opaque);
    intersection_query<triangle_data> query;
    query.reset(ray(o,d,found.distance*(1-1e-6f),found.distance*(1+1e-6f)),scene.shape,params);
    while (query.next()) {
        uint triangle = query.get_candidate_primitive_id();
        if (query.get_candidate_triangle_distance()==found.distance && triangle<found.triangle) {
            found.triangle = triangle;
            found.uv = query.get_candidate_triangle_barycentric_coord();
        }
    }
    return found;
}

static Hit trace(thread const Scene& scene, float3 o, float3 d, float nearest, constant Globals& g) {
    intersector<triangle_data> search;
    search.assume_geometry_type(geometry_type::triangle);
    search.force_opacity(forced_opacity::opaque);
    auto found = search.intersect(ray(o,d,nearest,INFINITY),scene.shape);
    Hit hit;
    hit.found = false;
    hit.onGround = false;
    hit.surface = 0;
    float plane = groundDistance(o,d,nearest,g);
    bool subject = found.type!=intersection_type::none;
    if (!subject && plane==INFINITY) return hit;
    hit.found = true;
    if (!subject || plane<found.distance) {
        hit.onGround = true;
        hit.distance = plane;
        hit.point = o+d*plane;
        hit.point.y = g.ground;
        hit.normal = hit.face = float3(0,1,0);
        hit.start = hit.point+hit.face*(2e-4f+plane*2e-6f);
        return hit;
    }
    Nearest nearestHit = settleTie(scene,o,d,{found.distance,found.primitive_id,found.triangle_barycentric_coord});
    hit.distance = nearestHit.distance;
    uint3 index = uint3(scene.triangles[nearestHit.triangle]);
    Vertex a = scene.vertices[index.x], b = scene.vertices[index.y], c = scene.vertices[index.z];
    float2 uv = nearestHit.uv;
    float w = 1-uv.x-uv.y;
    hit.point = a.position*w+b.position*uv.x+c.position*uv.y;
    hit.surface = scene.surfaceOf[nearestHit.triangle];
    float3 face = unit(cross(b.position-a.position,c.position-a.position));
    if (dot(face,d)>0) face = -face;
    float3 normal = unit(a.normal*w+b.normal*uv.x+c.normal*uv.y);
    float side = dot(normal,face)<0 ? -1.f : 1.f;
    hit.normal = normal*side;
    hit.face = face;
    // Leave from the smooth surface that the normals describe instead of the
    // flat triangle, which would cast faceted shadows near the terminator.
    float3 lifted = hit.point-sag(hit.point,a,side)*w-sag(hit.point,b,side)*uv.x-sag(hit.point,c,side)*uv.y;
    hit.start = lifted+face*(2e-4f+hit.distance*2e-6f);
#ifdef TEXTURED
    hit.corners = index;
    hit.uv = uv;
#endif
    return hit;
}

#ifdef TEXTURED
// ---- images

// Where a ray meets a triangle, and how the texture coordinates change across
// the width of the ray there.
struct Spot {
    Attributes a, b, c;
    float3 weights;
    float3 alongU, alongV;  // barycentric weights of b and c per unit length: dot(alongU,p), dot(alongV,p)
    float3 wide, tall;      // the ray's footprint on the surface
};

static Spot spotAt(thread const Scene& scene, uint3 corners, float2 uv, float3 d, float width) {
    Spot s;
    s.a = scene.attributes[corners.x];
    s.b = scene.attributes[corners.y];
    s.c = scene.attributes[corners.z];
    s.weights = float3(1-uv.x-uv.y,uv);
    float3 p = scene.vertices[corners.x].position;
    float3 e1 = scene.vertices[corners.y].position-p, e2 = scene.vertices[corners.z].position-p;
    float3 n = cross(e1,e2);
    float k = 1/max(dot(n,n),1e-30f);
    s.alongU = cross(e2,n)*k;
    s.alongV = cross(n,e1)*k;
    n = unit(n);
    float cosine = max(abs(dot(n,d)),.05f);
    float3 x, y;
    basis(n,x,y);
    float3 slant = d-n*dot(d,n);
    if (dot(slant,slant)>1e-8f) {
        x = unit(slant);
        y = cross(n,x);
    }
    s.wide = y*width;
    s.tall = x*(width/cosine);
    return s;
}

static float4 readMap(thread const Scene& scene, thread const Spot& s, MapUse m) {
    float2 a = s.a.uv[m.set], b = s.b.uv[m.set], c = s.c.uv[m.set];
    float2 e1 = b-a, e2 = c-a;
    float2 raw = a*s.weights.x+b*s.weights.y+c*s.weights.z;
    float2 dx = e1*dot(s.alongU,s.wide)+e2*dot(s.alongV,s.wide);
    float2 dy = e1*dot(s.alongU,s.tall)+e2*dot(s.alongV,s.tall);
    float2x2 turn = float2x2(float2(m.turn.x,m.turn.z),float2(m.turn.y,m.turn.w));
    return (*scene.textures)[m.image].sample((*scene.samplers)[m.wrap],turn*raw+m.shift,gradient2d(turn*dx,turn*dy));
}

static float coverage(thread const Scene& scene, uint surface, uint3 corners, float2 uv, float3 d, float width) {
    SurfaceMaps maps = scene.maps[surface];
    float alpha = maps.alpha;
    if (maps.base.image>=0) alpha *= readMap(scene,spotAt(scene,corners,uv,d,width),maps.base).w;
    return maps.alphaMode==1 ? float(alpha>=maps.cutoff) : alpha;
}

// Colour, roughness, metal, normal and light from the images. No wear is added:
// the images already show it.
static Look imageLook(thread const Scene& scene, thread const Hit& hit, float3 d, float width) {
    Surface m = scene.surfaces[hit.surface];
    SurfaceMaps maps = scene.maps[hit.surface];
    Spot spot = spotAt(scene,hit.corners,hit.uv,d,width);
    Look s;
    s.albedo = m.base.xyz;
    s.roughness = m.base.w;
    s.emission = m.emission.xyz;
    s.metallic = m.emission.w;
    s.f0 = .04f;
    s.coat = m.coat.x;
    s.coatAlpha = max(m.coat.y*m.coat.y,.004f);
    s.normal = hit.normal;
    if (maps.base.image>=0) s.albedo *= readMap(scene,spot,maps.base).xyz;
    if (maps.emission.image>=0) s.emission *= readMap(scene,spot,maps.emission).xyz;
    if (maps.rough.image>=0) {
        float4 v = readMap(scene,spot,maps.rough);
        s.roughness *= v.y;
        s.metallic *= v.z;
    }
    if (maps.normal.image>=0) {
        float3 v = readMap(scene,spot,maps.normal).xyz*(255/127.5f)-128/127.5f;
        float size = clamp(length(v),.05f,1.f);
        v.xy *= maps.normal.strength;
        // Bumps too small to see make the surface look rougher instead.
        float lost = max((1-size)/size-.008f,0.f)*maps.normal.strength*maps.normal.strength;
        float alpha = s.roughness*s.roughness;
        s.roughness = sqrt(sqrt(min(alpha*alpha+min(2*lost,.25f),1.f)));
        float2x2 turn = float2x2(float2(maps.normal.turn.x,maps.normal.turn.z),float2(maps.normal.turn.y,maps.normal.turn.w));
        int set = maps.normal.set;
        float2 e1 = turn*(spot.b.uv[set]-spot.a.uv[set]), e2 = turn*(spot.c.uv[set]-spot.a.uv[set]);
        int side = e1.x*e2.y-e2.x*e1.y>0 ? 1 : 0;
        float4 t = spot.a.tangent[side]*spot.weights.x+spot.b.tangent[side]*spot.weights.y+spot.c.tangent[side]*spot.weights.z;
        // hit.normal faces the ray. On the back of a surface the map is turned over with it.
        Vertex a = scene.vertices[hit.corners.x], b = scene.vertices[hit.corners.y], c = scene.vertices[hit.corners.z];
        float3 front = a.normal*spot.weights.x+b.normal*spot.weights.y+c.normal*spot.weights.z;
        float back = dot(front,hit.normal)<0 ? -1.f : 1.f;
        float3 n = hit.normal, x = t.xyz-n*dot(t.xyz,n);
        if (dot(x,x)>1e-8f) {
            x = unit(x);
            float3 y = cross(n*back,x)*(t.w<0 ? -1.f : 1.f);
            s.normal = unit(x*(v.x*back)+y*(v.y*back)+n*max(v.z,.02f));
        }
    }
    s.albedo = min(s.albedo,1.f);
    s.roughness = clamp(s.roughness,.05f,1.f);
    return s;
}

// Skip what the images cut out. Partly transparent surfaces stop a ray by chance.
static Hit traceCut(thread const Scene& scene, float3 o, float3 d, float nearest, float width, float spread,
                    thread Random& random, constant Globals& g) {
    Hit hit;
    for (int layer=0;layer<64;++layer) {
        hit = trace(scene,o,d,nearest,g);
        if (!hit.found || hit.onGround || scene.maps[hit.surface].alphaMode==0) return hit;
        float solid = coverage(scene,hit.surface,hit.corners,hit.uv,d,width+spread*hit.distance);
        if (solid>=1 || (solid>0 && random.next()<solid)) return hit;
        nearest = hit.distance*(1+2e-6f)+1e-6f;
    }
    hit.found = false;
    return hit;
}

// Bright spots end where the smooth surface turns from the light, even if a
// normal map leans towards it. This fades them out before that edge.
static float turnedAway(float3 geometric, float3 shaded, float3 i) {
    float x = saturate(dot(geometric,i)/max(dot(shaded,i)*dot(geometric,shaded),1e-4f));
    return x>=1 ? 1.f : x*(1+x*(1-x));
}
#endif

static bool blocked(thread const Scene& scene, float3 o, float3 d, float nearest, constant Globals& g) {
    if (groundDistance(o,d,nearest,g)<INFINITY) return true;
    intersector<triangle_data> search;
    search.assume_geometry_type(geometry_type::triangle);
    search.force_opacity(forced_opacity::opaque);
    search.accept_any_intersection(true);
    return search.intersect(ray(o,d,nearest,INFINITY),scene.shape).type!=intersection_type::none;
}

#ifdef TEXTURED
static bool blockedCut(thread const Scene& scene, float3 o, float3 d, float nearest, float width,
                       thread Random& random, constant Globals& g) {
#ifdef CUTOUTS
    return traceCut(scene,o,d,nearest,width,.015f,random,g).found;
#else
    return blocked(scene,o,d,nearest,g);
#endif
}
#endif

// ---- one light path

static float tent(float u) {
    u *= 2;
    return u<1 ? sqrt(u)-1 : 1-sqrt(2-u);
}

static float3 sunDirection(thread Random& random, constant Globals& g) {
    float a = 2*PI*random.next(), r = sqrt(random.next())*.0075f;
    return unit(g.sun.xyz+g.sunX.xyz*(r*cos(a))+g.sunY.xyz*(r*sin(a)));
}

static float3 limited(float3 value, float limit) {
    float k = maxOf(value);
    return k>limit ? value*(limit/k) : value;
}

struct Path { float3 color, albedo, normal; float depth; };

static Path follow(int2 pixel, Spread spread, thread Random& random, thread const Scene& scene, constant Globals& g) {
    float t = spread.at(0);
    float3 eye = mix(g.eye[0].xyz,g.eye[1].xyz,t);
    float3 forward = unit(mix(g.forward[0].xyz,g.forward[1].xyz,t));
    float3 right = unit(mix(g.right[0].xyz,g.right[1].xyz,t));
    float3 up = unit(cross(right,forward));
    float2 size = float2(g.size);
    float jx = tent(spread.at(1)), jy = tent(spread.at(2));
    float px = ((pixel.x+.5f+jx*.8f)/size.x*2-1)*g.tanHalf*size.x/size.y;
    float py = (1-(pixel.y+.5f+jy*.8f)/size.y*2)*g.tanHalf;
    float lens = sqrt(spread.at(3))*g.aperture, turn = 2*PI*spread.at(4);
    float3 offset = right*(lens*cos(turn))+up*(lens*sin(turn));
    float3 o = eye+offset;
    float3 d = unit((forward+right*px+up*py)*g.focus-offset);

    Path path = {float3(0),float3(1),float3(0),1e6f};
    float3 throughput = 1;
    float nearest = .02f;
    bool clearView = true;  // seen directly or in a mirror
#ifdef TEXTURED
    // The ray as a cone. Many samples share a pixel, so each covers part of it.
    float width = 0, spreading = g.pixelAngle*.6f;
#endif
    for (int bounce=0;bounce<maxBounces;++bounce) {
#ifdef TEXTURED
        Hit hit = traceCut(scene,o,d,nearest,width,spreading,random,g);
#else
        Hit hit = trace(scene,o,d,nearest,g);
#endif
        if (clearView) {
            Meadow field = meadow(o,d,hit.found ? hit.distance : INFINITY,bounce ? 2.5f : 1.f,g);
            if (field.found) {
                path.color += bounce ? limited(throughput*field.light,12) : field.light;
                if (bounce==0) {
                    path.albedo = field.albedo+.02f;
                    path.normal = field.normal;
                    path.depth = field.distance;
                }
                break;
            }
        }
        if (!hit.found) {
            float3 light;
            if (bounce==0) {
                light = addTrees(d,addCloud(d,skyLookup(scene.clear,d),g),scene.clear,g);
                if (dot(d,g.sun.xyz)>.99995f) light += g.sunColor.xyz*40;
                path.color += light;
                // Close to the field's own albedo where the two meet, so that the
                // filter does not find an edge there.
                path.albedo = mix(.10f,1.f,sstep(-.002f,.022f,d.y));
            } else {
                light = addTrees(d,skyLookup(scene.sky,d),scene.clear,g);
                path.color += limited(throughput*light,12);
            }
            break;
        }
        if (hit.onGround && hit.distance>30) {
            // Air between the eye and the far field.
            float3 clear = exp(-hit.distance/11500*float3(.85f,1,1.22f));
            path.color += throughput*skyLookup(scene.clear,unit(float3(d.x,.035f,d.z)))*(1-clear)*.8f;
            throughput *= clear;
        }
#ifdef TEXTURED
        width += spreading*hit.distance;
        Look look = hit.onGround ? groundLook(hit.point,d,hit.distance,bounce==0,g) : imageLook(scene,hit,d,width);
        spreading += .5f*look.roughness*look.roughness;
#else
        Look look = hit.onGround ? groundLook(hit.point,d,hit.distance,bounce==0,g)
                                 : subjectLook(scene.surfaces[hit.surface],hit.point,hit.normal,bounce==0);
#endif
        if (dot(look.normal,-d)<.01f) look.normal = unit(look.normal-d*(dot(look.normal,d)+.02f));
        if (bounce==0) {
            path.albedo = look.albedo+.02f;
            path.normal = look.normal;
            path.depth = hit.distance;
        }
        clearView = bounce<2 && (look.roughness<.12f || look.coat>0);
        float3 glow = throughput*look.emission;
        path.color += bounce ? min(glow,float3(6)) : glow;

        Reflection surface(look,-d);
        nearest = 1e-4f+hit.distance*1e-6f;
        float3 sun = sunDirection(random,g);
        if (dot(hit.normal,sun)>0) {
            float3 f = surface.evaluate(sun).xyz;
#ifdef TEXTURED
            f *= turnedAway(hit.normal,look.normal,sun);
            if (maxOf(f)>0 && !blockedCut(scene,hit.start,sun,nearest,width,random,g))
#else
            if (maxOf(f)>0 && !blocked(scene,hit.start,sun,nearest,g))
#endif
                path.color += limited(throughput*f*g.sunColor.xyz,bounce ? 6 : 160);
        }

        float3 weight;
        float3 next = surface.sample(random,weight);
#ifdef TEXTURED
        // A leaning normal can send light into the surface. Losing it would leave
        // dark specks, so it leaves on the outside instead.
        float into = dot(next,hit.normal);
        if (into<=0) next = unit(next-hit.normal*(2*into-1e-3f));
#else
        if (dot(next,hit.normal)<=0) break;
#endif
        throughput *= weight;
        if (bounce>1) {
            float keep = min(.95f,maxOf(throughput));
            if (random.next()>keep) break;
            throughput /= keep;
        }
        if (maxOf(throughput)<1e-4f) break;
        o = hit.start;
        d = next;
    }
    if (!finiteBits(path.color.x+path.color.y+path.color.z) || maxOf(path.color)>1e6f) path.color = 0;
    return path;
}

// ---- kernels

kernel void sunlight(device float4& color [[buffer(0)]], constant Globals& g [[buffer(1)]]) {
    float3 seen = exp(-opticalDepth(float3(0,earth+200,0),g.sun.xyz,64));
    color = float4(seen*21*float3(1.16f,.97f,.68f),0);
}

kernel void skyTable(device float4* sky [[buffer(0)]], constant Globals& g [[buffer(1)]],
                     constant Job& job [[buffer(2)]], device float4* clear [[buffer(3)]],
                     uint2 id [[thread_position_in_grid]]) {
    int2 p(id.x,int(id.y)+job.row);
    float elevation = ((p.y+.5f)/skyHeight-.5f)*PI, azimuth = ((p.x+.5f)/skyWidth-.5f)*2*PI;
    float3 d(sin(azimuth)*cos(elevation),sin(elevation),cos(azimuth)*cos(elevation));
    float3 s = atmosphere(d,g.sun.xyz);
    int i = p.y*skyWidth+p.x;
    clear[i] = float4(d.y<0 ? s*float3(.42f,.40f,.38f) : s,0);
    sky[i] = d.y<0 ? clear[i] : float4(addCloud(d,s,g),0);
}

kernel void tracePaths(primitive_acceleration_structure shape [[buffer(0)]],
                       constant Globals& g [[buffer(1)]], constant Job& job [[buffer(2)]],
                       device const Vertex* vertices [[buffer(3)]],
                       device const packed_uint3* triangles [[buffer(4)]],
                       device const uint* surfaceOf [[buffer(5)]],
                       device const Surface* surfaces [[buffer(6)]],
                       device const float4* sky [[buffer(7)]], device const float4* clear [[buffer(8)]],
                       device Half* halves [[buffer(9)]],
#ifdef TEXTURED
                       device const Attributes* attributes [[buffer(10)]],
                       device const SurfaceMaps* maps [[buffer(11)]],
                       TextureList textures [[texture(0)]], SamplerList samplers [[sampler(0)]],
#endif
                       uint2 id [[thread_position_in_grid]]) {
    int2 pixel(id.x,int(id.y)+job.row);
    int index = pixel.y*g.size.x+pixel.x;
#ifdef TEXTURED
    Scene scene = {shape,vertices,triangles,surfaceOf,surfaces,sky,clear,attributes,maps,&textures,&samplers};
#else
    Scene scene = {shape,vertices,triangles,surfaceOf,surfaces,sky,clear};
#endif
    float3 color[2] = {0,0}, albedo[2] = {0,0}, normal[2] = {0,0};
    float invDepth[2] = {0,0};
    for (int s=job.firstSample;s<job.firstSample+job.samples;++s) {
        Random random(index,s,g.frame);
        Spread spread = {uint(s),hashInt(uint(index)^hashInt(uint(g.frame)+191u))};
        Path path = follow(pixel,spread,random,scene,g);
        int k = s&1;
        color[k] += path.color;
        albedo[k] += path.albedo;
        normal[k] += path.normal;
        invDepth[k] += 1/path.depth;
    }
    for (int k=0;k<2;++k) {
        device Half& h = halves[index*2+k];
        bool first = job.firstSample==0;
        h.color = (first ? float3(0) : float3(h.color))+color[k];
        h.albedo = (first ? float3(0) : float3(h.albedo))+albedo[k];
        h.normal = (first ? float3(0) : float3(h.normal))+normal[k];
        h.invDepth = (first ? 0 : h.invDepth)+invDepth[k];
    }
}

// ---- noise filter: compare small patches, weigh each half by the other

constant float darkest = .02f;

kernel void filterPrepare(device Half* halves [[buffer(0)]], constant Globals& g [[buffer(1)]],
                          constant Job& job [[buffer(2)]], device packed_float3* light [[buffer(3)]],
                          device packed_float3* variance [[buffer(4)]],
                          uint2 id [[thread_position_in_grid]]) {
    int i = (int(id.y)+job.row)*g.size.x+int(id.x);
    float k = 2.f/job.samples;
    float3 demodulated[2];
    for (int j=0;j<2;++j) {
        device Half& h = halves[i*2+j];
        h.color = float3(h.color)*k;
        h.albedo = float3(h.albedo)*k;
        h.normal = float3(h.normal)*k;
        h.invDepth *= k;
        demodulated[j] = float3(h.color)/max(float3(h.albedo),darkest);
        light[i*2+j] = demodulated[j];
    }
    float3 d = demodulated[0]-demodulated[1];
    variance[i] = d*d*.5f;
}

kernel void filterVariance(device const packed_float3* variance [[buffer(0)]], constant Globals& g [[buffer(1)]],
                           constant Job& job [[buffer(2)]], device packed_float3* smoothed [[buffer(3)]],
                           uint2 id [[thread_position_in_grid]]) {
    int2 p(id.x,int(id.y)+job.row);
    int2 lo = max(p-2,0), hi = min(p+2,g.size-1);
    float3 sum = 0;
    for (int y=lo.y;y<=hi.y;++y)
        for (int x=lo.x;x<=hi.x;++x) sum += float3(variance[y*g.size.x+x]);
    int2 span = hi-lo+1;
    smoothed[p.y*g.size.x+p.x] = sum/(span.x*span.y);
}

struct Feature { float3 albedo, normal; float invDepth; };

static Feature featureAt(device const Half* halves, int i) {
    device const Half& a = halves[i*2];
    device const Half& b = halves[i*2+1];
    return {(float3(a.albedo)+float3(b.albedo))*.5f,(float3(a.normal)+float3(b.normal))*.5f,
            (a.invDepth+b.invDepth)*.5f};
}

kernel void filterLight(device const Half* halves [[buffer(0)]], constant Globals& g [[buffer(1)]],
                        constant Job& job [[buffer(2)]], device const packed_float3* light [[buffer(3)]],
                        device const packed_float3* variance [[buffer(4)]],
                        device packed_float3* result [[buffer(5)]],
                        uint2 id [[thread_position_in_grid]]) {
    int w = g.size.x;
    int2 p(id.x,int(id.y)+job.row);
    int c = p.y*w+p.x;
    Feature here = featureAt(halves,c);
    float3 sum[2] = {0,0};
    float total[2] = {0,0};
    constexpr int reach = 6;
    for (int j=-reach;j<=reach;++j) for (int i=-reach;i<=reach;++i) {
        int2 q = p+int2(i,j);
        if (any(q<0) || any(q>=g.size)) continue;
        int at = q.y*w+q.x;
        Feature there = featureAt(halves,at);
        float3 dn = here.normal-there.normal, da = here.albedo-there.albedo;
        float z = here.invDepth, dz = z-there.invDepth;
        float feature = dot(dn,dn)/.02f+dot(da,da)/.006f+dz*dz/(z*z*.0025f+1e-10f);
        if (feature>6) continue;
        float2 gap = 0;
        int count = 0;
        for (int v=-1;v<=1;++v) for (int u=-1;u<=1;++u) {
            int2 a = p+int2(u,v), b = q+int2(u,v);
            if (any(a<0) || any(b<0) || any(a>=g.size) || any(b>=g.size)) continue;
            int m = a.y*w+a.x, n = b.y*w+b.x;
            float3 vm = variance[m], vn = variance[n];
            float3 expected = vm+min(vm,vn), scale = 1/((vm+vn)*.45f+1e-5f);
            for (int k=0;k<2;++k) {
                float3 d = float3(light[m*2+k])-float3(light[n*2+k]);
                gap[k] += dot(d*d-expected,scale);
            }
            ++count;
        }
        for (int k=0;k<2;++k) {
            float weight = exp(-max(0.f,gap[k]/(3*count))-feature);
            sum[k] += float3(light[at*2+1-k])*weight;
            total[k] += weight;
        }
    }
    result[c] = (sum[0]/total[0]+sum[1]/total[1])*.5f*max(here.albedo,darkest);
}

// ---- finish: glow, exposure, film curve, darker corners, grain

struct Blur { int2 size; float sigma; int vertical; };

kernel void shrink(device const packed_float3* image [[buffer(0)]], constant Globals& g [[buffer(1)]],
                   device packed_float3* small [[buffer(2)]], uint2 id [[thread_position_in_grid]]) {
    int width = g.size.x/4;
    float3 sum = 0;
    for (int y=0;y<4;++y) for (int x=0;x<4;++x)
        sum += limited(float3(image[(int(id.y)*4+y)*g.size.x+int(id.x)*4+x]),30);
    small[int(id.y)*width+int(id.x)] = sum/16;
}

kernel void blur(device const packed_float3* from [[buffer(0)]], constant Blur& b [[buffer(1)]],
                 device packed_float3* to [[buffer(2)]], uint2 id [[thread_position_in_grid]]) {
    int2 p = int2(id), axis = b.vertical ? int2(0,1) : int2(1,0);
    int reach = int(ceil(b.sigma*2.6f));
    float3 sum = 0;
    float total = 0;
    for (int i=-reach;i<=reach;++i) {
        int2 q = clamp(p+axis*i,int2(0),b.size-1);
        float weight = exp(-i*i/(2*b.sigma*b.sigma));
        sum += float3(from[q.y*b.size.x+q.x])*weight;
        total += weight;
    }
    to[p.y*b.size.x+p.x] = sum/total;
}

// Fit of the ACES reference and output transforms by Stephen Hill (MIT).
static float3 filmCurve(float3 c) {
    float3 a(dot(c,float3(.59719f,.35458f,.04823f)),
             dot(c,float3(.07600f,.90834f,.01566f)),
             dot(c,float3(.02840f,.13383f,.83777f)));
    a = (a*(a+.0245786f)-.000090537f)/(a*(.983729f*a+.432951f)+.238081f);
    return float3(dot(a,float3(1.60475f,-.53108f,-.07367f)),
                  dot(a,float3(-.10208f,1.10813f,-.00605f)),
                  dot(a,float3(-.00327f,-.07276f,1.07602f)));
}

static float3 enlarge(device const packed_float3* b, int width, int2 i, int2 j, float2 f) {
    return mix(mix(float3(b[i.y*width+i.x]),float3(b[i.y*width+j.x]),f.x),
               mix(float3(b[j.y*width+i.x]),float3(b[j.y*width+j.x]),f.x),f.y);
}

kernel void develop(device const packed_float3* image [[buffer(0)]], constant Globals& g [[buffer(1)]],
                    device const packed_float3* tight [[buffer(2)]], device const packed_float3* wide [[buffer(3)]],
                    device uchar4* pixels [[buffer(4)]], uint2 id [[thread_position_in_grid]]) {
    int2 p = int2(id), small = g.size/4;
    float2 at = clamp((float2(p)+.5f)/4-.5f,0.f,float2(small)-1.001f);
    int2 i = int2(at), j = min(i+1,small-1);
    float2 f = at-float2(i);
    int index = p.y*g.size.x+p.x;
    float3 c = mix(float3(image[index]),enlarge(tight,small.x,i,j,f)*.55f+enlarge(wide,small.x,i,j,f)*.45f,.080f);
    c *= g.exposure*float3(.985f,1,.90f);
    float2 corner = (float2(p)+.5f)/float2(g.size)-.5f;
    c *= 1-.42f*dot(corner,corner);
    c = pow(saturate(filmCurve(c)),1/2.2f);
    // A new pattern for every frame.
    float grain = (lattice(int3(p,2*g.frame+7))+lattice(int3(p,2*g.frame+8))-1)*.012f;
    uint3 v = uint3(saturate(c+grain)*255+.5f);
    pixels[index] = uchar4(v.z,v.y,v.x,255);
}
