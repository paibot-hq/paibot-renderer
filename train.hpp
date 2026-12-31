#pragma once

// Track components are built in city units (100 m). The moving vehicle is
// modelled in metres and transformed by the same banked frame as the rider.
struct RideMesh {
    Geometry& mesh;
    enum Finish { Running, Spine, Support, Yoke, Joint, Fastener,
                  Lacquer, Rubber, Chrome, Trim, Pad };

    // The shared city shader decodes this tag before normalising the normal.
    void vertex(float3 p,float3 n,Finish finish) {
        n.y = 0.8f*n.y-2.5f-2.f*finish;
        mesh.vertices.push_back({p,n});
    }
    void quad(uint32_t a,uint32_t b,uint32_t c,uint32_t d) {
        mesh.indices.insert(mesh.indices.end(),{a,b,c,c,b,d});
    }
    void face(float3 a,float3 b,float3 c,float3 d,Finish finish) {
        auto k = uint32_t(mesh.vertices.size());
        float3 n = normalize(cross(b-a,c-a));
        for (auto v : {a,b,c,d}) vertex(v,n,finish);
        quad(k,k+1,k+2,k+3);
    }
    void box(float3 p,float3 x,float3 y,float3 z,Finish finish) {
        for (float side : {-1.f,1.f}) {
            auto wall = [&](float3 d,float3 a,float3 b) {
                float3 o = p+side*d;
                face(o-side*a-b,o+side*a-b,o-side*a+b,o+side*a+b,finish);
            };
            wall(x,y,z);
            wall(y,z,x);
            wall(z,x,y);
        }
    }
    // Join consecutive rings, sharing vertices so steel highlights stay
    // continuous across longitudinal sections and across the closing seam.
    uint32_t ring(float3 center,float3 x,float3 y,float r,int sides,Finish finish) {
        auto base = uint32_t(mesh.vertices.size());
        for (int i=0;i<sides;++i) {
            float a = tau*i/sides;
            float3 n = x*cosf(a)+y*sinf(a);
            vertex(center+n*r,n,finish);
        }
        return base;
    }
    void join(uint32_t a,uint32_t b,int sides) {
        for (int i=0;i<sides;++i) {
            int j=(i+1)%sides;
            quad(a+i,a+j,b+i,b+j);
        }
    }
    void tube(float3 a,float3 b,float radius,Finish finish,int sides=10) {
        float3 axis = normalize(b-a);
        float3 x = normalize(cross(axis,fabsf(axis.y)<0.95f ? float3{0,1,0} : float3{0,0,1}));
        float3 y = cross(axis,x);
        auto lo = ring(a,x,y,radius,sides,finish);
        auto hi = ring(b,x,y,radius,sides,finish);
        join(lo,hi,sides);
        for (float side : {-1.f,1.f}) {
            auto k=uint32_t(mesh.vertices.size());
            float3 center=side<0 ? a : b;
            vertex(center,axis*side,finish);
            for (int i=0;i<sides;++i) {
                float angle=side*tau*i/sides;
                vertex(center+radius*(x*cosf(angle)+y*sinf(angle)),axis*side,finish);
                mesh.indices.insert(mesh.indices.end(),{k,k+1+uint32_t(i),k+1+uint32_t((i+1)%sides)});
            }
        }
    }
    // Two inclined legs and alternating diagonals below each bearing.
    void trestle(float3 seat,float3 right) {
        float3 up={0,1,0};
        float3 top=seat-0.025f*up;
        float3 across=normalize(float3{right.x,0,right.z});
        tube(seat,top,0.007f,Support);
        tube(top-0.019f*across,top+0.019f*across,0.0065f,Support);
        int bays=std::max(1,int(ceilf(top.y/0.27f)));
        auto joint=[&](int level,float side) {
            float t=float(level)/bays;
            float spread=0.015f+std::min(0.046f,top.y*0.04f)*t;
            return top-top.y*t*up+side*spread*across;
        };
        for (float side : {-1.f,1.f}) {
            auto foot=joint(bays,side);
            tube(joint(0,side),foot,0.0053f,Support);
            tube(foot,foot+0.013f*up,0.009f,Joint);
        }
        for (int i=1;i<=bays;++i) {
            float side=(i%2) ? 1.f : -1.f;
            tube(joint(i-1,side),joint(i,-side),0.0024f,Support,6);
            tube(joint(i,-1),joint(i,1),0.0028f,Support,6);
        }
    }
};

// Front fairing and lap restraint. Coordinates are seat-local: +Z is
// forward, +Y is above the rail and the passenger is centred on X.
static Geometry leadCar() {
    Geometry mesh;
    RideMesh car{mesh};
    using M = RideMesh;
    const float3 up={0,1,0}, right={1,0,0}, forward={0,0,1};
    // Compound curvature, a rolled front lip and raised shoulders. Keep
    // the paint, pinstripes and panel seams on one surface to avoid z fighting.
    auto shell = [](float x,float a) -> float3 {
        float q = x*x;
        float haunch = expf(-powf((fabsf(x)-0.73f)*5.5f,2.f));
        return {x,0.579f+0.154f*sinf(a)+0.029f*q+0.117f*haunch,
                0.982f-0.120f*q+0.24f*cosf(a)};
    };
    constexpr int steps=112, rings=64;
    for (int i=0;i<=steps;++i) {
        float x=1.9f*(float(i)/steps-0.5f);
        auto k=uint32_t(mesh.vertices.size());
        for (int j=0;j<rings;++j) {
            float a=tau*j/rings;
            float3 dx=shell(x+0.001f,a)-shell(x-0.001f,a);
            float3 dy=shell(x,a+0.001f)-shell(x,a-0.001f);
            car.vertex(shell(x,a),normalize(cross(dx,dy)),M::Lacquer);
        }
        if (i) car.join(k-rings,k,rings);
    }
    for (float side : {-1.f,1.f}) {
        // Hinged anchor housings and two swept, padded grips.
        float3 bracket={side*0.424f,0.773f,0.954f};
        car.box(bracket-0.041f*up,0.094f*right,0.041f*up,0.104f*forward,M::Trim);
        car.box(bracket,0.076f*right,0.024f*up,0.084f*forward,M::Chrome);
        for (float x : {-0.048f,0.048f}) {
            float3 bolt=bracket+float3{x,0.024f,-0.052f};
            car.tube(bolt,bolt+0.003f*up,0.016f,M::Trim,20);
            car.tube(bolt+0.003f*up,bolt+0.012f*up,0.0115f,M::Chrome,6);
            car.tube(bolt+0.012f*up,bolt+0.0128f*up,0.0055f,M::Trim,6);
        }
        float3 a=bracket+0.018f*up, b={side*0.302f,1.091f,0.684f};
        car.tube(a,b,0.025f,M::Chrome,24);
        auto grip = [&](float t) { return a+t*(b-a); };
        car.tube(grip(0.28f),grip(0.90f),0.035f,M::Rubber,28);
        for (float t : {0.26f,0.90f})
            car.tube(grip(t),grip(t+0.025f),0.037f,M::Chrome,24);
        float3 bend={side*0.246f,1.104f,0.66f};
        car.tube(b,bend,0.026f,M::Chrome,24);
        car.tube(bend,bend-side*0.085f*right,0.026f,M::Chrome,24);
        car.tube(b,b-0.029f*forward,0.035f,M::Trim,24);
        car.tube(b-0.029f*forward,b-0.038f*forward,0.016f,M::Chrome,6);
    }
    // Soft central pad, rounded shoulders and two stitched seams.
    float3 pad={0,1.104f,0.658f};
    car.tube(pad-0.212f*right,pad+0.212f*right,0.049f,M::Pad,48);
    for (float sign : {-1.f,1.f}) {
        auto band = [&](float x,float width,float radius,M::Finish finish) {
            car.tube(pad+sign*x*right,pad+sign*(x+width)*right,radius,finish,48);
        };
        band(0.184f,0.005f,0.050f,M::Lacquer);
        band(0.205f,0.011f,0.050f,M::Trim);
        band(0.216f,0.009f,0.041f,M::Chrome);
    }
    return mesh;
}
