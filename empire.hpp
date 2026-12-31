#pragma once
#include "scene.hpp"

namespace scene {
// Local coordinates in metres along the street, vertically, and along the avenue.
// Vertical faces carry the finish in normal.y. See empireLight in city.shader.
struct Empire {
    Geometry& mesh;
    enum Finish { Stone=12, Window, Silver, Bronze, Recess, Beacon, Office, Shade, Sash, LitSash, Blind, Spandrel, Nickel };
    const float3 east=normalize(float3{1,0,0.554f}), south={-east.z,0,east.x}, up={0,1,0};

    float3 world(float3 p) const {
        return (float3{-4,p.y,284}+east*p.x+south*p.z)*0.01f;
    }
    void quad(float3 a,float3 b,float3 c,float3 d,float3 n,Finish finish) {
        float3 tag=east*n.x+south*n.z;
        tag.y=n.y>0 ? 1.25f : n.y<0 ? -1.f : float(finish);
        uint32_t i=mesh.vertices.size();
        for (auto p:{a,b,c,d}) mesh.vertices.push_back({world(p),tag});
        mesh.indices.insert(mesh.indices.end(),{i,i+1,i+2,i+2,i+1,i+3});
    }
    // Rectangle specified by its centre and three half-axes.
    void block(float3 centre,float3 x,float3 y,float3 z,Finish finish) {
        auto pair = [&](float3 u,float3 v,float3 w) {
            for (float sign:{-1.f,1.f}) {
                auto p=centre+w*sign;
                quad(p-u-v,p+u-v,p-u+v,p+u+v,normalize(w)*sign,finish);
            }
        };
        pair(x,y,z);
        pair(z,y,x);
        pair(x,z,y);
    }
    void drum(float low,float high,float r,float top,Finish finish,int count=32,float3 offset={}) {
        auto radial = [&](int i) {
            float a=tau*i/count;
            return float3{cosf(a),0,sinf(a)};
        };
        auto base=offset+up*low, cap=offset+up*high;
        for (int i=0;i<count;++i) {
            auto a=radial(i), b=radial(i+1);
            quad(base+r*a,base+r*b,cap+top*a,cap+top*b,normalize(a+b),finish);
            uint32_t k=mesh.vertices.size();
            for (auto p:{cap,cap+top*a,cap+top*b}) mesh.vertices.push_back({world(p),{0,1.25f,0}});
            mesh.indices.insert(mesh.indices.end(),{k,k+1,k+2});
        }
    }
    // The piers continue past each floor. The twin sashes and metal
    // spandrels sit behind the stone so that the reveals cast shadows.
    void storeys(float low,float high,int floors,int wide,int narrow,float pitch,float depth) {
        const float rise=(high-low)/floors;
        float halfWidth=wide*pitch*0.5f, halfDepth=narrow*pitch*0.5f;
        for (auto n:{float3{0,0,1},-float3{0,0,1},float3{1,0,0},float3{-1,0,0}}) {
            float3 u={n.z,0,-n.x};
            int count=n.z!=0 ? wide : narrow;
            float edge=n.z!=0 ? halfDepth : halfWidth;
            auto panel=[&](float x,float y,float z,float w,float h,Finish finish) {
                auto a=u*x+up*y+n*z;
                quad(a,a+u*w,a+up*h,a+u*w+up*h,n,finish);
            };
            auto strip=[&](float x,float w,float z,float start,float end,float thick,Finish finish) {
                block(u*x+up*((start+end)*0.5f)+n*(z+thick*0.5f),
                      u*(0.5f*w),up*((end-start)*0.5f),n*(0.5f*thick),finish);
            };
            float span=count*pitch, left=-span*0.5f;
            // The upper corner bays step out from the central shaft. Each
            // pier is owned by one grid line, including at changes of depth.
            auto plane=[&](int i) {
                int group=count>=9 ? 3 : count>=5 ? 2 : 1;
                return edge+(i<group || i>=count-group ? depth : 0.f);
            };
            float opening=pitch*0.674f, pier=pitch-opening;
            for (int i=0;i<=count;++i) {
                float a=plane(std::max(i-1,0)), b=plane(std::min(i,count-1));
                bool corner=i==0 || i==count;
                float width=corner ? pier*0.5f : pier;
                float centre=left+i*pitch+(i==0 ? width*0.5f : i==count ? -width*0.5f : 0);
                float z=std::max(a,b);
                bool major=corner || a!=b;
                float front=z+(major ? 1.12f : 0.68f);
                float tip=high+(major ? 1.78f : 1.02f);
                strip(centre,width,edge-0.12f,low,high+0.57f,z-edge+0.48f,Stone);
                strip(centre,width*0.76f,z+0.34f,low,tip-0.24f,front-z-0.34f,Stone);
                // Recessed chase between the vertical stone arrises.
                for (float side:{-1.f,1.f})
                    strip(centre+side*width*0.254f,width*0.204f,front-0.03f,
                          low,tip,major ? 0.31f : 0.205f,Stone);
                strip(centre,width*0.74f,front-0.01f,tip-0.16f,tip+0.02f,0.36f,Silver);
            }
            for (int i=0;i<count;++i) {
                float x=left+(i+0.5f)*pitch, z=plane(i);
                float reveal=z-0.24f;
                float half=opening*0.5f, mullion=0.205f;
                // Close each projecting bay below its terrace and run the
                // central mullion through every storey.
                strip(x,opening,edge-0.68f,low,high,z-edge+0.32f,Recess);
                strip(x,mullion*2.f,edge-0.14f,low,high+0.25f,z-edge+0.63f,Stone);
                strip(x,0.21f,z+0.46f,low,high+0.29f,0.14f,Stone);
                for (float side:{-1.f,1.f}) {
                    for (float jamb:{mullion+0.052f,half-0.052f})
                        strip(x+side*jamb,0.104f,reveal-0.03f,low,high,0.235f,Nickel);
                }
                for (int j=0;j<floors;++j) {
                    float y=low+j*rise;
                    float sill=y+1.10f, head=y+rise-0.22f;
                    strip(x,opening,reveal-0.05f,y,sill,0.21f,Spandrel);
                    strip(x,opening,reveal-0.05f,head,y+rise,0.23f,Bronze);
                    strip(x,opening,reveal+0.13f,sill-0.15f,sill+0.015f,0.44f,Bronze);
                    strip(x,opening,reveal+0.12f,head-0.036f,head+0.082f,0.31f,Bronze);
                    for (int side:{0,1}) {
                        unsigned seed=unsigned((i+count*side)*531+int(y*10)*97+int(n.x*33+n.z*11));
                        seed*=2654435761u;
                        seed^=seed>>16;
                        seed*=2246822519u;
                        auto glass=(seed>>24)<24 ? LitSash : (seed>>24)<63 ? Blind : Sash;
                        float start=x+(side ? mullion : -half);
                        float w=half-mullion;
                        panel(start,sill,reveal,w,head-sill,glass);
                        strip(start+w*0.5f,w,reveal+0.01f,head-1.03f,head-0.904f,0.16f,Nickel);
                    }
                }
                // Capped parapet and the recessed horizontal lighting gantry.
                strip(x,opening,z-0.29f,high-0.55f,high+0.53f,0.59f,Stone);
                strip(x,pitch,z+0.30f,high+0.43f,high+0.61f,0.32f,Bronze);
                strip(x,opening-0.18f,z+0.25f,high+0.57f,high+0.73f,0.18f,Stone);
                if (high>=267) {
                    strip(x,1.4f,z+0.60f,high-0.30f,high+0.20f,0.66f,Recess);
                    strip(x,1.24f,z+1.24f,high-0.18f,high+0.12f,0.14f,Silver);
                    strip(x,0.16f,z+1.26f,high-1.51f,high,0.11f,Bronze);
                }
            }
            // Solid corner returns span the offset between perpendicular
            // wings. Only one wall owns each return to avoid coincident faces.
            if (n.z!=0) {
                float reach=depth+1.04f;
                for (float side:{-1.f,1.f}) {
                    float centre=side*(span*0.5f+reach*0.5f);
                    strip(centre,reach,edge-0.04f,low,high+1.19f,reach+0.04f,Stone);
                    strip(centre,reach+0.07f,edge-0.07f,high+1.19f,high+1.34f,reach+0.19f,Silver);
                    for (float rib:{0.25f,0.75f}) {
                        float x=side*(span*0.5f+reach*rib);
                        strip(x,0.26f,edge+reach-0.03f,low,high+1.12f,0.17f,Stone);
                        strip(side*(span*0.5f+reach+0.045f),0.15f,edge+reach*rib-0.13f,
                              low,high+1.12f,0.26f,Stone);
                    }
                }
            }
            // Safety rails behind the stone parapet.
            if (high<320) {
                for (int j=-count;j<=count;++j)
                    strip(j*pitch*0.48f,0.08f,edge-0.52f,high,high+1.56f,0.09f,Bronze);
                strip(0,span*0.966f,edge-0.55f,high+1.46f,high+1.58f,0.16f,Bronze);
                for (int j=-1;j<=1;++j) {
                    float x=j*span*0.22f;
                    strip(x,2.35f,edge-2.05f,high,high+1.14f,1.16f,Bronze);
                    strip(x,2.45f,edge-2.08f,high+1.14f,high+1.26f,1.22f,Silver);
                }
            }
        }
        // Terrace slab above the last row of glazing.
        block(up*(high-0.18f),{halfWidth,0,0},up*0.18f,{0,0,halfDepth},Recess);
    }


    // Rings and short radio aerials on collars around the observation levels.
    void collar(float y,float r,int count,float height) {
        drum(y,y+0.28f,r,r,Recess);
        drum(y+0.28f,y+0.44f,r+0.14f,r+0.14f,Silver);
        for (int i=0;i<count;++i) {
            float a=tau*i/count;
            float3 n={cosf(a),0,sinf(a)}, u={-n.z,0,n.x};
            block(n*(r-0.14f)+up*(y+height*0.5f),u*0.103f,up*(height*0.5f),n*0.12f,Bronze);
            block(n*(r-0.14f)+up*(y+height),u*0.14f,up*0.18f,n*0.13f,Silver);
        }
    }

    // Each diagonal is a prism. Keep the centre open so that background
    // light and the sky remain visible through the radio structure.
    void mast() {
        drum(379,381.2f,4.16f,4.16f,Bronze);
        drum(381.2f,382,4.42f,4.42f,Silver);
        drum(382,419,0.69f,0.45f,Recess,12);
        auto stage=[&](float low,float high,float base,float cap,int bays) {
            auto corner=[&](int i,int j) {
                float t=float(j)/bays, a=tau*i/4;
                float r=base+t*(cap-base);
                return float3{r*cosf(a),low+t*(high-low),r*sinf(a)};
            };
            auto brace=[&](float3 a,float3 b,float radius,Finish finish) {
                float3 along=normalize(b-a);
                float3 reference=fabsf(along.z)>0.99f ? float3{0,1,0} : float3{0,0,1};
                float3 axis=normalize(cross(along,reference));
                auto side=normalize(cross(along,axis));
                // The Y component holds a finish ID, so project brace normals
                // into the horizontal plane, as for the adjacent steel fins.
                for (auto v:{axis,side}) {
                    float3 n={v.x,0,v.z};
                    float3 w=radius*cross(along,v);
                    for (float sign:{-1.f,1.f}) {
                        float3 delta=radius*sign*v;
                        quad(a-w+delta,a+w+delta,b-w+delta,b+w+delta,
                             length(n)>0.01f ? normalize(n)*sign : up,finish);
                    }
                }
            };
            for (int i=0;i<4;++i) {
                brace(corner(i,0),corner(i,bays),0.175f,Silver);
                for (int j=0;j<bays;++j) {
                    float3 a=corner(i,j), b=corner((i+1)%4,j);
                    brace(a,b,0.105f,Bronze);
                    brace(a,corner((i+1)%4,j+1),0.09f,Silver);
                    brace(b,corner(i,j+1),0.084f,Bronze);
                    if ((i+j)%3==0) {
                        float3 offset=normalize(float3{a.x,0,a.z});
                        brace(a,a+offset*0.74f,0.105f,Recess);
                        auto foot=a+offset*0.74f;
                        brace(foot,foot+up*2.25f,0.115f,Silver);
                    }
                }
            }
        };
        stage(382,397,3.05f,2.64f,4);
        stage(397,419,2.18f,1.55f,6);
        for (float y:{382.f,396.6f,403.6f,411.f,418.8f}) {
            float r=y<398 ? 3.6f : y<405 ? 2.95f : 2.44f;
            drum(y,y+0.34f,r,r,Bronze,16);
            collar(y+0.35f,r,12,1.14f);
        }
        drum(419,429,1.02f,0.8f,Silver,12);
        drum(429,436.6f,0.76f,0.58f,Bronze,12);
        drum(436.6f,443,0.37f,0.26f,Silver,8);
        for (float y:{424.f,430.f,436.f}) drum(y,y+0.47f,1.21f,1.21f,Bronze,12);
        drum(442.7f,443.2f,0.41f,0.32f,Beacon,8);
    }

    void crown() {
        // Public terrace, perimeter fence, lift machinery and fluted mast.
        for (auto n:{float3{0,0,1},-float3{0,0,1},float3{1,0,0},float3{-1,0,0}}) {
            float3 u={n.z,0,-n.x};
            float edge=n.z!=0 ? 10.8f : 16.42f, span=n.z!=0 ? 16.42f : 10.8f;
            for (int j=-12;j<=12;++j)
                block(n*edge+u*(span*j/12.f)+up*321.6f,u*0.065f,up*1.5f,n*0.07f,Bronze);
            for (float h:{321.4f,322.95f})
                block(n*edge+up*h,u*span,up*0.065f,n*0.07f,Silver);
            for (int j=-3;j<=3;++j)
                block(n*(edge-0.52f)+u*(span*j/4.f)+up*320.65f,u*0.41f,up*0.32f,n*0.28f,Recess);
        }
        drum(320,324,9.8f,9.8f,Window);
        drum(324,325,10,10,Silver);
        drum(325,331,9.1f,8.3f,Silver);
        collar(324.96f,9.85f,28,3.45f);
        drum(327.2f,327.7f,8.94f,8.91f,Bronze);
        drum(329.5f,330,8.61f,8.58f,Bronze);
        drum(331,332,8.4f,8.4f,Bronze);
        // The mast below the transmitter has vertical glazing between
        // four projecting groups of metal-clad piers.
        drum(332,367,6.45f,6.45f,Window);
        for (int i=0;i<32;++i) {
            float a=tau*i/32;
            float3 n={cosf(a),0,sinf(a)}, u={-n.z,0,n.x};
            int rib=std::min(i%8,8-i%8);
            float tip=rib==0 ? 366.4f : rib==1 ? 362.6f : rib==2 ? 358.7f : 366.8f;
            float reach=rib<3 ? 3.74f-rib*1.04f : 0.29f;
            float width=rib<3 ? 0.52f : 0.084f;
            block(n*(6.32f+reach*0.5f)+up*((332+tip)*0.5f),
                  u*width,up*((tip-332)*0.5f),n*(reach*0.5f),Silver);
            if (rib<3) {
                float3 edge=n*(6.32f+reach);
                // Return the cladding around the projecting ribs, leaving
                // a dark groove down each face and a lip over each joint.
                for (float side:{-1.f,1.f})
                    block(edge+u*(side*width*0.68f)+up*((332+tip)*0.5f),
                          u*(width*0.23f),up*((tip-332)*0.5f),n*0.115f,Silver);
                for (int j=1;j<11;++j) {
                    float y=332+j*3.18f;
                    if (y<tip-0.3f)
                        block(edge+up*y,u*(width+0.021f),up*0.052f,n*0.15f,Bronze);
                }
                block(edge+up*(tip-0.27f),u*(width+0.065f),up*0.145f,n*0.13f,Bronze);
                for (float y:{336.f,343.2f,350.4f,357.6f})
                    block(edge+up*y,u*(width+0.05f),up*0.072f,n*0.18f,Recess);
            }
        }
        for (int j=0;j<11;++j)
            drum(332+3.18f*j,332.13f+3.18f*j,6.54f,6.54f,Bronze);
        drum(366.85f,368,7.8f,7.8f,Bronze);
        drum(368,370,7.12f,7.12f,Window);
        drum(370,371,7.38f,7.38f,Silver);
        drum(371,375,6.68f,6.68f,Window);
        drum(375,376.5f,7.05f,7.05f,Bronze);
        drum(376.5f,380,6.82f,4.12f,Silver);
        for (int j=0;j<24;++j) {
            float a=tau*j/24;
            float3 n={cosf(a),0,sinf(a)}, u={-n.z,0,n.x};
            block(n*6.73f+up*373.f,u*0.09f,up*2.f,n*0.145f,Silver);
        }
        collar(367.98f,7.73f,22,1.48f);
        collar(375.84f,7.17f,24,1.14f);
        mast();
    }
};

static void empireState(Geometry& mesh) {
    Empire tower{mesh};
    tower.storeys(21,78,16,15,9,6.35f,1.9f);
    tower.storeys(78,93,4,13,8,6.35f,1.8f);
    tower.storeys(93,111,5,11,7,6.35f,1.7f);
    tower.storeys(111,267,42,9,6,6.35f,1.7f);
    tower.storeys(267,302,9,7,5,6.35f,1.54f);
    tower.storeys(302,320,5,6,4,5.60f,1.12f);
    tower.crown();
}
} // namespace scene
