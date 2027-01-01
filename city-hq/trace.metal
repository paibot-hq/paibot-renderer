// trace.metal : the entry for Metal. metal.mm puts port.h and trace.h in front of it
kernel void points(constant Globals& g [[buffer(0)]],device const Nd* nd [[buffer(1)]],device const V4* tw [[buffer(2)]],device const float* vx [[buffer(3)]],device const uint* ix [[buffer(4)]],device const int* mt [[buffer(5)]],
    device const In* ins [[buffer(6)]],device const int* ord [[buffer(7)]],device const Sty* sty [[buffer(8)]],device const float* road [[buffer(9)]],device const V4* sk [[buffer(10)]],device float* sums [[buffer(11)]],uint2 id [[thread_position_in_grid]]){
    Tracer t;t.g=&g;t.nd=nd;t.tw=tw;t.vx=vx;t.ix=ix;t.mt=mt;t.ins=ins;t.ord=ord;t.sty=sty;t.road=road;t.sk=sk;t.pixel(g.job.x+int(id.x),g.job.y+int(id.y),g.job.z,g.job.w,sums);}
