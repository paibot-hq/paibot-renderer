#pragma once
#include "scene.hpp"
#include "empire.hpp"
#include <fstream>
#include <random>
#include <stdexcept>

namespace scene {
// One unit represents 100 metres. Coordinates are east and south of the scene centre.
// Roof elements add silhouettes and contact shadows, particularly during
// dives. A wall with normal.y == -1 uses the utility material.
static void roofFace(Geometry& mesh,float3 a,float3 b,float3 c,float3 d,float3 normal) {
    uint32_t k=mesh.vertices.size();
    for (auto point : {a,b,c,d}) mesh.vertices.push_back({point,normal});
    mesh.indices.insert(mesh.indices.end(),{k,k+1,k+2,k+2,k+1,k+3});
}

static void waterTank(Geometry& mesh, float3 base) {
    const float3 up={0,1,0};
    auto radial = [](int i) -> float3 {
        float angle=tau*i/14;
        return {cosf(angle),0,sinf(angle)};
    };
    // Steel plinth, timber barrel, retaining hoops and zinc cap.
    auto band = [&](float low,float high,float bottom,float top) {
        for (int i=0;i<14;++i) {
            auto a=radial(i), b=radial(i+1);
            auto side=normalize(a+b);
            roofFace(mesh,base+low*up+bottom*a,base+low*up+bottom*b,
                     base+high*up+top*a,base+high*up+top*b,float3{side.x,-1,side.z});
        }
    };
    band(0,0.019f,0.012f,0.012f);
    band(0.019f,0.061f,0.022f,0.022f);
    for (float h : {0.024f,0.048f}) band(h,h+0.001f,0.0227f,0.0227f);
    band(0.061f,0.074f,0.025f,0.0001f);
}

// Wall normals carry the building's height (decimetres), finish and
// colour variation to both vertex shaders. A single building has one grid
// of storeys, even at corners with different orientations.
struct Elevation {
    int type, palette;
    float height;
    Elevation(int id,float metres) : height(roundf(metres*10)*0.1f) {
        uint32_t h = uint32_t(id)*2654435761u;
        h ^= h>>16;
        palette = (h>>8)%24;
        type = height<36 ? (h%5<4 ? 0 : 1) :
               height<95 ? int(h%4) : 1+int(h%3);
    }
    float key() const {
        return 10000.f+5000.f*(type+4*palette)+roundf(height*10);
    }

    // Real projecting piers and shadow lines along the two low passes.
    // Use the same bay widths and floor counts as the shared facade shader.
    void trim(Geometry& mesh,float3 a,float3 b,float3 n) const {
        float width = length(b-a);
        if (width<0.056f) return;
        float3 u=normalize(b-a), up={0,1,0};
        auto sill = [&](float3 p,float3 q,float depth,float thick) {
            float3 lip = n*depth, rise = up*thick;
            float3 wall = {n.x,-1,n.z};
            roofFace(mesh,p+lip,q+lip,p+lip+rise,q+lip+rise,wall);
            roofFace(mesh,p+rise,q+rise,p+lip+rise,q+lip+rise,float3{0,1.25f,0});
            roofFace(mesh,p,q,p+lip,q+lip,wall);
        };
        float storey = type==0 ? 3.18f : type==1 ? 3.65f : 3.98f;
        int floors = std::max(1,int(roundf(height/storey)));
        float pitch = a.y/floors;
        sill(a-0.006f*up,b-0.006f*up,0.0046f,0.005f);
        for (int j=1;j<floors;++j) {
            if (type==0 && j%4!=0) continue;
            if (type==1 && j%6!=0) continue;
            float3 delta = (pitch*j-0.001f)*up;
            sill(a-delta,b-delta,type<2 ? 0.0036f : 0.0015f,0.0017f);
        }
        float bay = type==0 ? 0.0274f : type==1 ? 0.0235f : type==2 ? 0.0165f : 0.0190f;
        float origin = dot(a,u);
        // A projecting entrance with two slender supports and a lit soffit.
        // Select only street-length elevations parallel to the avenue grid.
        float3 mid=(a+b)*0.5f-up*a.y;
        if (width>0.108f && fabsf(n.x)>0.78f && palette%3!=1) {
            float3 shade = mid+up*0.0375f;
            float3 w=u*std::min(width*0.32f,0.053f), throwOut=n*0.021f;
            float3 lip=up*0.0039f;
            roofFace(mesh,shade-w,shade+w,shade-w+throwOut,shade+w+throwOut,float3{0,1.25f,0});
            roofFace(mesh,shade-w-lip,shade+w-lip,shade-w+throwOut-lip,shade+w+throwOut-lip,float3{0,1.18f,0});
            roofFace(mesh,shade-w+throwOut,shade+w+throwOut,shade-w+throwOut-lip,shade+w+throwOut-lip,float3{n.x,-1.35f,n.z});
            for (float side : {-1.f,1.f}) {
                auto edge=shade+w*side;
                roofFace(mesh,edge,edge+throwOut,edge-lip,edge+throwOut-lip,float3{u.x*side,-1,u.z*side});
                float3 pole=edge+throwOut*0.87f-lip;
                float3 low=pole-pole.y*up;
                roofFace(mesh,pole-u*0.00072f,pole+u*0.00072f,low-u*0.00072f,low+u*0.00072f,float3{n.x,-1.35f,n.z});
            }
        }
        if (type==0) {
            // Cast stone sills break up the brickwork. Keep them clear of
            // short corner returns and reserve the ground floor for shops.
            for (float x=(ceilf((origin+0.010f)/bay-0.5f)+0.5f)*bay-origin;
                 x<width-0.010f;x+=bay) {
                for (int j=1;j<floors;++j) {
                    float3 base = a+u*x+up*(pitch*(j+0.18f)-a.y-0.0014f);
                    sill(base-0.0097f*u,base+0.0097f*u,0.0024f,0.0014f);
                }
            }
            // Exterior steel landings on a subset of older walk-ups.
            if (width>0.106f && width<0.46f && palette%3==0 && height<57 && fabsf(n.x)>0.8f) {
                float3 reach = n*0.011f;
                auto iron = [&](float3 a0,float3 b0,float3 w) {
                    roofFace(mesh,a0-w,a0+w,b0-w,b0+w,float3{n.x,-1.40f,n.z});
                };
                for (int j=1;j<floors;++j) {
                    float3 p=mid+up*(pitch*j+0.001f);
                    float3 rail = p+reach+up*0.011f;
                    float3 halfSpan=0.0274f*u;
                    roofFace(mesh,p-halfSpan,p+halfSpan,p+reach-halfSpan,p+reach+halfSpan,float3{0,1.25f,0});
                    iron(p+reach-halfSpan,p+reach+halfSpan,0.00094f*up);
                    iron(rail-halfSpan,rail+halfSpan,0.00041f*up);
                    for (int k=-8;k<=8;++k) {
                        float3 t=rail+float(k)*halfSpan/8.f;
                        iron(t,t-0.011f*up,0.00018f*u);
                    }
                    if (j+1==floors) break;
                    float3 ladder=p+0.005f*n;
                    float3 d=(j%2==0 ? 1.f : -1.f)*0.014f*u;
                    for (float side : {-1.f,1.f}) {
                        auto centre=ladder+side*0.0034f*n;
                        iron(centre-d,centre+d+up*pitch,up*0.00074f);
                    }
                    for (int k=1;k<11;++k) {
                        float3 tread=ladder-d+(2.f*d+up*pitch)*(k/11.f);
                        iron(tread-0.0034f*n,tread+0.0034f*n,up*0.00032f);
                    }
                }
            }
            return;
        }
        float depth = type==1 ? 0.003f : 0.00125f;
        float radius = type==1 ? 0.0026f : 0.00048f;
        float3 low = a-up*a.y, projection = n*depth;
        for (float x=ceilf((origin+radius)/bay)*bay-origin;x<width-radius;x+=bay) {
            float3 l=low+(x-radius)*u, r=low+(x+radius)*u;
            float3 h=up*(a.y-0.006f);
            roofFace(mesh,l+projection,r+projection,l+projection+h,r+projection+h,float3{n.x,-1,n.z});
            roofFace(mesh,l,l+projection,l+h,l+projection+h,float3{-u.x,-1,-u.z});
            roofFace(mesh,r,r+projection,r+h,r+projection+h,float3{u.x,-1,u.z});
        }
    }
};

// A rooftop condenser with a raised metal casing and a separate exhaust
// grille. Normal XZ on the horizontal grille stores its local coordinates.
static void condenser(Geometry& mesh,float3 base,float3 east,float3 south,float size) {
    float3 up={0,1,0};
    auto unit = [&](float3 origin,float w,float d,float h) {
        float3 top=origin+h*up;
        for (float side : {-1.f,1.f}) {
            auto panel = [&](float3 normal,float3 sideAxis) {
                float3 centre=origin+normal;
                roofFace(mesh,centre-sideAxis,centre+sideAxis,centre+h*up-sideAxis,
                         centre+h*up+sideAxis,normalize(normal)-up);
            };
            panel(east*w*side,south*d);
            panel(south*d*side,east*w);
        }
        roofFace(mesh,top-east*w-south*d,top+east*w-south*d,top-east*w+south*d,top+east*w+south*d,float3{0,1.25f,0});
    };
    unit(base,size*1.05f,size*0.58f,0.0025f);
    unit(base+0.0025f*up,size,0.53f*size,size*0.85f);
    unit(base+up*(size*0.85f+0.0025f),1.035f*size,0.56f*size,0.0014f);
    for (float sign : {-1.f,1.f}) {
        float3 center=base+up*(size*0.85f+0.0042f)+east*(sign*size*0.49f);
        uint32_t k=mesh.vertices.size();
        for (float z : {-1.f,1.f}) for (float x : {-1.f,1.f})
            mesh.vertices.push_back({center+(east*x+south*z)*(size*0.43f),{x,1.45f,z}});
        mesh.indices.insert(mesh.indices.end(),{k,k+1,k+2,k+2,k+1,k+3});
    }
}

static void addBuildings(Geometry& mesh, const std::string& path, bool distant, bool sunset) {
    std::ifstream input(path);
    if (!input) throw std::runtime_error("Cannot open " + path);
    float heightMetres;
    int bin, count, triangles;
    while (input >> bin) {
        if (!(input >> heightMetres >> count >> triangles)) throw std::runtime_error("Missing footprint header");
        if (count < 3 || count > 50000 || triangles != count-2 || !(heightMetres > 0))
            throw std::runtime_error("Invalid footprint");
        uint32_t first = mesh.vertices.size();
        bool landmark = bin == 1015862;
        if (landmark) heightMetres = 21;
        for (int i=0; i<count; ++i) {
            float x,z;
            if (!(input >> x >> z)) throw std::runtime_error("Missing footprint coordinate");
            mesh.vertices.push_back({{x*0.01f,heightMetres*0.01f,z*0.01f},{0,1,0}});
        }
        size_t roofStart = mesh.indices.size();
        for (int i=0; i<3*triangles; ++i) {
            unsigned index;
            if (!(input >> index) || index >= unsigned(count)) throw std::runtime_error("Invalid roof index");
            mesh.indices.push_back(first+index);
        }
        bool detailed = !distant && !landmark && heightMetres>14.f &&
                        length(mesh.vertices[first].position)<13.f;
        Elevation design(bin,heightMetres);
        auto location=mesh.vertices[first].position;
        float across=0.87469f*location.x+0.48469f*location.z;
        float along=0.87469f*location.z-0.48469f*location.x;
        bool nearRide = sunset && detailed && fabsf(along)<4.75f &&
                        std::min(fabsf(across-2.2f),fabsf(across+3.65f))<1.2f;
        for (int i=0; i<count; ++i) {
            float3 a = mesh.vertices[first+i].position, b = mesh.vertices[first+(i+1)%count].position;
            if (length(b-a)<0.00001f) continue;
            float3 n = normalize(float3{b.z-a.z,0,a.x-b.x});
            uint32_t k = mesh.vertices.size();
            float3 wall=n;
            if (landmark) wall.y=Empire::Stone;
            else if (sunset) wall.y=design.key();
            for (auto p : {a,b,float3{a.x,0,a.z},float3{b.x,0,b.z}}) mesh.vertices.push_back({p,wall});
            if (nearRide) design.trim(mesh,a,b,n);
            mesh.indices.insert(mesh.indices.end(),{k,k+1,k+2,k+2,k+1,k+3});
            if (detailed && length(b-a)>0.036f) {
                float3 up={0,0.008f,0}, inside=n*0.0032f;
                roofFace(mesh,a,b,a+up,b+up,float3{n.x,-1,n.z});
                roofFace(mesh,a+up,b+up,a+up-inside,b+up-inside,float3{0,1.25f,0});
                roofFace(mesh,a-inside,b-inside,a+up-inside,b+up-inside,float3{-n.x,-1,-n.z});
            }
        }
        if (landmark) empireState(mesh);
        else if (!distant && heightMetres>18) {
            // Keep mechanical penthouses inside the largest roof triangle.
            float largest = 0;
            float3 center{};
            for (int i=0; i<triangles; ++i) {
                auto corner = [&](int j) { return mesh.vertices[mesh.indices[3*i+j+roofStart]].position; };
                float3 a = corner(0), b = corner(1), c = corner(2);
                float perimeter = length(b-c)+length(a-c)+length(a-b);
                if (perimeter<=0) continue;
                float r = length(cross(b-a,c-a))/perimeter;
                if (r>largest) {
                    largest = r;
                    center = (a*length(b-c)+b*length(a-c)+c*length(a-b))/perimeter;
                }
            }
            if (largest>0.037f && heightMetres<118 && bin%6==0) {
                waterTank(mesh,center);
            } else if (largest>0.025f) {
                float scale = sunset ? std::min(0.146f,largest*(0.39f+0.43f*(bin%11)/10.f)) :
                                       std::min(0.115f,largest*0.8f);
                float3 east=sunset ? normalize(float3{1,0,0.554f}) : float3{1,0,0};
                float3 south={-east.z,0,east.x};
                float3 a=scale*east, b=scale*0.63f*south;
                float houseHeight = sunset ? std::min(0.047f,scale*(0.29f+0.38f*(bin%4)/3.f)) :
                                             std::min(0.052f,scale*0.8f);
                float3 top = center + float3{0,houseHeight,0};
                if (sunset && detailed && bin%4==1) {
                    for (float d : {-1.f,1.f}) {
                        float3 origin=center+south*(d*scale*0.3f);
                        condenser(mesh,origin,east,south,std::min(0.025f,scale*0.425f));
                    }
                    continue;
                }
                roofFace(mesh,top-a-b,top+a-b,top-a+b,top+a+b,float3{0,1,0});
                float3 sideTag={0,sunset ? 1.25f : 1.f,0};
                for (float sign : {-1.f,1.f}) {
                    roofFace(mesh,top+sign*a-b,top+sign*a+b,center+sign*a-b,center+sign*a+b,sign*east-sideTag);
                    roofFace(mesh,top+sign*b-a,top+sign*b+a,center+sign*b-a,center+sign*b+a,sign*south-sideTag);
                }
                if (sunset && detailed) {
                    float r=std::min(0.014f,scale*0.35f);
                    int units = std::clamp(int(scale/(r*1.2f)),1,2+bin%3);
                    for (int j=0;j<units;++j)
                        condenser(mesh,top+east*((j-0.5f*(units-1))*r*2.32f),east,south,r);
                    if (scale>0.047f && bin%3!=0) {
                        for (float sign : {-1.f,1.f}) {
                            float3 start=top+sign*b*0.57f+float3{0,0.002f,0};
                            float3 end=start-a*0.77f;
                            roofFace(mesh,start-0.002f*south,start+0.002f*south,
                                     end-0.002f*south,end+0.002f*south,float3{0,1.25f,0});
                        }
                    }
                }
            }
        }
    }
    if (!input.eof() || mesh.vertices.empty()) throw std::runtime_error("Invalid Midtown data");
}

// Give the road bed a sense of scale from the two low sections of the ride.
// Parked cars stay within their lane and leave the intersections clear.
static void traffic(Geometry& mesh,float3 a,float3 b,float width) {
    float metres = length(b-a)*100;
    if (metres < 34 || width<7 || length(a)>10) return;
    float3 heading = normalize(b-a);
    float3 side = cross(heading,float3{0,1,0});
    unsigned state = unsigned(100000+int(5390*a.x)+int(3070*a.z));
    auto random = [&]() {
        state = state*1664525u+1013904223u;
        return float(state>>16)/65536.f;
    };
    for (float sign : {-1.f,1.f}) {
        float3 x = sign*side, z = sign*heading;
        for (float m=13+9*random();m<metres-12;m+=8+random()*20) {
            float3 center = a+heading*(0.01f*m)+x*std::min(width*0.0023f,0.047f);
            auto panel = [&](float3 p,float3 u,float3 v,float style,float brightness) {
                uint32_t k=mesh.vertices.size();
                for (auto corner : {p-u-v,p+u-v,p-u+v,p+u+v})
                    mesh.vertices.push_back({corner,{0,style,brightness}});
                mesh.indices.insert(mesh.indices.end(),{k,k+1,k+2,k+2,k+1,k+3});
            };
            auto box = [&](float base, float top, float w, float d,float body,float roof) {
                float3 u = x*w, v = z*d;
                float3 c=center+float3{0,top,0}, dy={0,(base-top)*0.5f,0};
                panel(c,u,v,roof,1);
                for (float sign : {-1.f,1.f}) {
                    panel(c+dy+sign*u,dy,v,body,0.42f);
                    panel(c+dy+sign*v,dy,u,body,0.65f);
                }
            };
            float paint = floorf(random()*4)+4;
            box(0,0.0084f,0.0096f,0.023f,paint,paint);
            box(0.0084f,0.014f,0.0083f,0.012f,8,paint);
            if (paint==7) box(0.014f,0.016f,0.004f,0.0018f,6,6);
            for (float dir : {-1.f,1.f}) for (float lamp : {-1.f,1.f}) {
                uint32_t k=mesh.vertices.size();
                panel(center+dir*0.0232f*z+lamp*0.0068f*x+float3{0,0.005f,0},
                      x*0.0018f,float3{0,0.0012f,0},9,1);
                for (int j=0;j<4;j++) mesh.vertices[k+j].normal.x = -dir;
            }
        }
    }
}

// River coordinates use Manhattan's avenue grid, in 100 m units. The
// surveyed footprints take priority over the approximate waterfront.
static void waterfront(Geometry& mesh) {
    const float3 east = normalize(float3{1,0,0.556f}), south = {-east.z,0,east.x};
    struct Channel { float left, right; };
    constexpr int rows = 441;
    constexpr float step = 0.25f;
    std::array<Channel,rows> hudson, eastRiver;
    for (int i=0; i<rows; ++i) {
        float z = i*step-55;
        float west = -17.8f+std::clamp((z+18)*0.132f,0.f,3.3f)
                     +std::clamp((z-9)*0.43f,0.f,14.5f);
        float right = 14.6f + std::clamp((-z-8)*0.12f,0.f,2.f)
                      -std::clamp((z-10)*0.48f,0.f,9.5f);
        hudson[i] = {west-16.5f+1.4f*sinf(z*0.25f),west};
        eastRiver[i] = {right,right+7.6f+1.2f*cosf(z*0.4f)};
    }
    for (const auto& v : mesh.vertices) {
        float x = dot(v.position,east);
        int row = int((dot(v.position,south)+55)/step);
        for (int j=std::max(0,row-2); j<=std::min(rows-1,row+2); ++j) {
            for (auto* river : {&hudson[j],&eastRiver[j]}) {
                if (x < (river->left+river->right)*0.5f)
                    river->left = std::max(river->left,x+0.23f);
                else
                    river->right = std::min(river->right,x-0.23f);
            }
        }
    }
    std::mt19937 rng(314159);
    auto unit = [&]() { return float(rng()>>8)/16777216.f; };
    auto point = [&](float x,float z) { return x*east+z*south; };
    // Extend the ground beyond the river ends, where it fades to the horizon.
    for (float sign : {-1.f,1.f}) {
        auto land = [&](float x,float z) { return point(x,sign*z)+float3{0,-0.003f,0}; };
        roofFace(mesh,land(-90,55),land(90,55),land(-90,90),land(90,90),float3{0,1,0});
    }
    // Tile the surface edge to edge. A second ground plane just 10 cm
    // below the rivers lost the depth test intermittently at glancing angles.
    for (int i=1; i<rows; ++i) {
        float z = i*step-55;
        auto strip = [&](Channel a,Channel b,bool water) {
            float3 offset = {0,-0.003f,0};
            float3 tag = {0,water ? 3.f : 1.f,0};
            roofFace(mesh,point(a.left,z-step)+offset,point(a.right,z-step)+offset,
                     point(b.left,z)+offset,point(b.right,z)+offset,tag);
        };
        auto h0 = hudson[i-1], h1 = hudson[i];
        auto e0 = eastRiver[i-1], e1 = eastRiver[i];
        strip({-90,h0.left},{-90,h1.left},false);
        strip(h0,h1,true);
        strip({h0.right,e0.left},{h1.right,e1.left},false);
        strip(e0,e1,true);
        strip({e0.right,90},{e1.right,90},false);
    }
    for (const auto& channel : {&hudson,&eastRiver}) {
        for (int i=1; i<rows; ++i) {
            float z = i*step-55;
            auto b = (*channel)[i];
            if (i%3 || fabsf(z)>49) continue;
            // Low detail blocks on the opposite bank supply real parallax
            // beyond the footprint dataset. Their heights are illustrative.
            float sign = channel==&hudson ? -1.f : 1.f;
            float bank = sign<0 ? b.left : b.right;
            for (int j=0; j<11; ++j) {
                if (unit()<0.19f) continue;
                float x = bank+sign*(0.95f+j*0.86f+0.25f*unit());
                if (x>19 && x<31 && z>-11 && z<22) continue;
                float3 base = point(x,z+0.10f*unit());
                float h = 0.08f+0.32f*unit();
                if (unit()<0.045f) h += 0.95f*unit();
                float3 top = base+float3{0,h,0};
                float3 w = east*(0.13f+0.24f*unit()), d = south*(0.13f+0.18f*unit());
                roofFace(mesh,top-w-d,top+w-d,top-w+d,top+w+d,float3{0,1,0});
                for (float side : {-1.f,1.f}) {
                    roofFace(mesh,base+side*w-d,base+side*w+d,top+side*w-d,top+side*w+d,side*east);
                    roofFace(mesh,base+side*d-w,base+side*d+w,top+side*d-w,top+side*d+w,side*south);
                }
            }
        }
    }
}

static Geometry midtown(const std::string& path, bool golden=false) {
    Geometry mesh;
    auto dir = path.substr(0,path.find_last_of('/')+1);
    addBuildings(mesh,path,false,golden);
    addBuildings(mesh,dir+"skyline.txt",true,golden);
    if (golden) waterfront(mesh);
    std::ifstream streets(dir+"streets.txt");
    if (!streets) throw std::runtime_error("Cannot open streets.txt");
    float x1,z1,x2,z2,metres;
    while (streets >> x1 >> z1 >> x2 >> z2 >> metres) {
        float3 a = {x1*0.01f,-0.001f,z1*0.01f}, b = {x2*0.01f,-0.001f,z2*0.01f};
        if (golden) traffic(mesh,a,b,metres);
        float3 side = normalize(float3{a.z-b.z,0,b.x-a.x})*metres*0.005f;
        uint32_t k = mesh.vertices.size();
        // Roads use the normal slot for local coordinates in metres.
        for (float sign : {-1.f,1.f}) {
            mesh.vertices.push_back({a+sign*side,{sign,2,0}});
            mesh.vertices.push_back({b+sign*side,{sign,2,100*length(b-a)}});
        }
        mesh.indices.insert(mesh.indices.end(),{k,k+1,k+2,k+2,k+1,k+3});
    }
    if (!golden) {
        uint32_t start = mesh.vertices.size();
        for (int z : {-1,1}) for (int x : {-1,1})
            mesh.vertices.push_back({{75.f*x,-0.003f,75.f*z},{0,1,0}});
        mesh.indices.insert(mesh.indices.end(),{start,start+2,start+1,start+1,start+2,start+3});
    }
    return mesh;
}
} // namespace scene

// Project roofs vertically to measure how much sky a point can see.
// Raster lighting also uses a second view sheared along the sun direction.
namespace scene {
constexpr int shadowSize = 4096;
constexpr int roofSize = 3072;
static vector<float> cityHeights(const Geometry& mesh, bool overhead) {
    int side = overhead ? roofSize : shadowSize;
    vector<float> map(side*side,0);
    auto project = [=](float3 p) -> float3 {
        if (!overhead) {
            p.x += 2.4f*p.y;
            p.z -= 2.0f*p.y;
        }
        return {(p.x+16)*(side/32.f)-0.5f,(p.z+16)*(side/32.f)-0.5f,p.y};
    };
    for (size_t i=0; i<mesh.indices.size(); i+=3) {
        // Road, car and ride vertices carry material attributes in normal.y.
        if (overhead) {
            float tag = mesh.vertices[mesh.indices[i]].normal.y;
            if (tag<0.5f || tag>1.5f) continue;
        }
        auto vertex = [&](size_t j) { return project(mesh.vertices[mesh.indices[i+j]].position); };
        float3 a = vertex(0), b = vertex(1), c = vertex(2);
        if (a.z<=0 && b.z<=0 && c.z<=0) continue;
        int left = std::max(0,int(ceilf(std::min({a.x,b.x,c.x}))));
        int right = std::min(side-1,int(floorf(std::max({a.x,b.x,c.x}))));
        int top = std::max(0,int(ceilf(std::min({a.y,b.y,c.y}))));
        int bottom = std::min(side-1,int(floorf(std::max({a.y,b.y,c.y}))));
        float3 ab = b-a, ac = c-a;
        float det = ab.x*ac.y-ac.x*ab.y;
        if (fabsf(det)<0.00001f) continue;
        for (int y=top; y<=bottom; ++y) {
            for (int x=left; x<=right; ++x) {
                float u = ((x-a.x)*ac.y-(y-a.y)*ac.x)/det;
                float v = ((y-a.y)*ab.x-(x-a.x)*ab.y)/det;
                if (u>=0 && v>=0 && u+v<=1) {
                    float& pixel = map[y*side+x];
                    pixel = std::max(pixel,a.z+u*ab.z+v*ac.z);
                }
            }
        }
    }
    return map;
}
} // namespace scene
