#pragma once
#include "train.hpp"

// Included inside scene after the vector and mesh types have been defined.
struct Coaster {
    // Manhattan grid east, south, rail height, all in metres. Last connects
    // back to the first. The long drops follow Fifth and Seventh Avenues.
    static constexpr int count = 33;
    inline static constexpr std::array<float3,count> anchors = {{
        {-344,515,381},{-270,436,408},{-160,391,373},{-47,384,337},
        {69,373,322},{157,348,317},{208,302,298},{220,231,267},
        {220,107,179},{220,-30,64},{220,-143,19},{220,-218,24},
        {220,-321,88},{222,-424,179},{226,-535,310},{178,-643,351},
        {78,-709,370},{-44,-735,346},{-169,-704,279},{-276,-620,225},
        {-342,-508,194},{-364,-412,137},{-365,-286,48},{-365,-178,27},
        {-365,-61,44},{-365,65,134},{-360,155,185},{-386,245,222},
        {-457,303,261},{-517,382,238},{-521,477,251},{-476,551,301},
        {-412,555,342}
    }};
    static constexpr float duration = 48;
    struct Sample { float3 point; float arrival; };
    struct Pose { float3 point, forward, right, up; };
    vector<Sample> samples;

    bool harbor = false;
    explicit Coaster(bool liberty=false) : harbor(liberty) {
        // A closed fictional ride in local east, south, height coordinates.
        // The torch is on the rider's right on the outbound pass.
        const float3 island[] = {
            {-39,92,66},{-32,63,73},{-26,32,84},{-21,6,90},
            {-14,-25,91},{4,-66,72},{42,-107,35},{104,-128,11},
            {156,-106,7},{184,-58,16},{171,12,29},{126,60,36},
            {70,64,54},{36,31,68},{25,-8,64},{35,-46,34},
            {21,-103,13},{-21,-135,24},{-72,-145,50},{-116,-122,61},
            {-144,-63,38},{-157,6,11},{-139,103,7},{-88,164,16},
            {-40,166,36},{-38,129,54}
        };
        auto* knots=liberty ? island : anchors.data();
        int total=liberty ? int(sizeof(island)/sizeof(*island)) : count;
        // Integrate travel time along the cubic, using the full 3D arc length.
        // Heights affect speed without changing the track or frame spacing.
        constexpr int steps = 180;
        samples.reserve(count*steps+1);
        auto world = [=](float3 p) -> float3 {
            if (liberty) return float3{p.x,p.z,p.y}*0.01f;
            constexpr float c=0.87469f, s=0.48469f;
            return float3{c*p.x-s*p.y,p.z,s*p.x+c*p.y}*0.01f;
        };
        float seconds = 0;
        for (int i=0; i<total; ++i) {
            float3 a=knots[(i+total-1)%total], b=knots[i];
            float3 c=knots[(i+1)%total], d=knots[(i+2)%total];
            float3 m=normalize(c-a)*length(c-b), n=normalize(d-b)*length(c-b);
            for (int j=0;j<steps;++j) {
                float t=float(j)/steps;
                float3 p = b + t*(m+t*(3.f*(c-b)-2.f*m-n+t*(2.f*(b-c)+m+n)));
                float speed = liberty ? sqrtf(300.f+19.62f*std::max(0.f,96-p.z)) : sqrtf(28.f*28.f+19.62f*std::max(0.f,416-p.z));
                float3 pos=world(p);
                if (!samples.empty()) seconds+=100.f*length(pos-samples.back().point)/speed;
                samples.push_back({pos,seconds});
            }
        }
        seconds+=100.f*length(samples.front().point-samples.back().point)/29.f;
        samples.push_back({samples.front().point,seconds});
        for (auto& item : samples) item.arrival /= seconds;
    }

    float3 at(float t) const {
        t -= floorf(t);
        auto it = std::upper_bound(samples.begin(),samples.end(),t,
            [](float f,const Sample& p) { return f<p.arrival; });
        if (it==samples.end()) return samples.front().point;
        auto& a = it[-1];
        return a.point + (it->point-a.point)*((t-a.arrival)/(it->arrival-a.arrival));
    }

    Pose rider(float t) const { return pose(t+(harbor ? 0.f : 0.074f)); }

    Pose pose(float t) const {
        float3 p = at(t);
        float3 f = normalize(at(t+0.00065f)-at(t-0.00065f));
        float3 r = normalize(cross(f,float3{0,1,0}));
        float3 ahead=normalize(at(t+0.006f)-p), behind=normalize(p-at(t-0.006f));
        float roll=(harbor ? 0.64f : 0.97f)*tanhf((harbor ? 2.8f : 4.4f)*dot(ahead-behind,r));
        float3 u = normalize(cross(r,f))*cosf(roll) + r*sinf(roll);
        return {p,f,cross(f,u),u};
    }

    // Uniform distance rather than uniform time keeps sleeper spacing
    // constant through the drops. Close each sweep with its first ring.
    void addRails(Geometry& mesh) const {
        using M = RideMesh;
        M rail{mesh};
        vector<float> arc(samples.size(),0);
        for (size_t k=1;k<samples.size();++k)
            arc[k]=arc[k-1]+length(samples[k].point-samples[k-1].point);
        auto along = [&](int index,int divisions) {
            if (!index) return pose(0);
            float dist = arc.back()*(float(index)/divisions);
            auto k = std::lower_bound(arc.begin(),arc.end(),dist)-arc.begin();
            float t = (dist-arc[k-1])/(arc[k]-arc[k-1]);
            return pose(samples[k-1].arrival+t*(samples[k].arrival-samples[k-1].arrival));
        };
        int spans = int(roundf(arc.back()/0.144f));
        int ties = 8*spans;
        int steps = ties*3;
        auto sweep = [&](float side,float level,float r,int sides,M::Finish material) {
            uint32_t first=0, previous=0;
            for (int i=0;i<steps;++i) {
                auto frame=along(i,steps);
                float3 center=frame.point+side*frame.right+level*frame.up;
                auto k=rail.ring(center,frame.right,frame.up,r,sides,material);
                if (!i) first=k;
                else rail.join(previous,k,sides);
                previous=k;
            }
            rail.join(previous,first,sides);
        };
        for (float side : {-1.f,1.f})
            sweep(side*0.0082f,0,0.00088f,16,M::Running);
        sweep(0,-0.0073f,0.00305f,12,M::Spine);

        for (int i=0;i<ties;++i) {
            auto frame=along(i,ties);
            auto point = [&](float x,float y,float z) {
                return frame.point+frame.right*x+frame.up*y+frame.forward*z;
            };
            for (float side : {-1.f,1.f}) {
                // Angled welded yoke with a separate seat under each rail.
                float3 a=point(0,-0.0065f,0), b=point(side*0.0082f,-0.0015f,0);
                float3 y=normalize(cross(frame.forward,b-a));
                // Narrow web and two rolled lips catch separate highlights
                // and cast contact shadows along the underside of the yoke.
                float3 centre=(a+b)*0.5f, across=(b-a)*0.5f;
                rail.box(centre,across,y*0.00072f,frame.forward*0.00037f,M::Yoke);
                for (float edge:{-1.f,1.f})
                    rail.box(centre+y*edge*0.00068f,across,y*0.00013f,frame.forward*0.00116f,M::Yoke);
                rail.box(b,frame.right*0.00122f,frame.up*0.00069f,frame.forward*0.00163f,M::Spine);
                rail.tube(b+frame.up*0.00050f,b+frame.up*0.00095f,
                          0.00108f,M::Joint,8);
            }
            if (i%8==0) {
                float3 a=point(0,-0.0073f,-0.00065f), b=a+frame.forward*0.0013f;
                rail.tube(a,b,0.00367f,M::Joint,16);
                for (int k=0;k<8;++k) {
                    float theta=tau*(k+0.5f)/8;
                    float3 delta=(frame.right*cosf(theta)+frame.up*sinf(theta))*0.00334f;
                    rail.tube(a+delta-frame.forward*0.00019f,a+delta,0.00019f,M::Fastener,6);
                }
            }
            if (i%24==0)
                rail.trestle(point(0,-0.0094f,0),frame.right);
        }
    }
};
