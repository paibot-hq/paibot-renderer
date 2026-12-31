#define GL_GLEXT_PROTOTYPES
#include <SDL2/SDL.h>
#include <SDL2/SDL_opengl.h>
#include <glm/gtc/type_ptr.hpp>
#include <tiny_obj_loader.h>
#include <filesystem>
#include <iostream>
#include <optional>
#include <unistd.h>
#include "city.hpp"
#include "gltf.hpp"
#include "liberty.hpp"
#ifdef PAIBOT_CUDA
#include "cuda_lighting.hpp"
#endif
#include "projection.hpp"

using namespace scene;
using namespace std;
namespace fs = std::filesystem;

static Geometry loadOBJ(const string& file) {
    tinyobj::ObjReader reader;
    if (!reader.ParseFromFile(file)) throw runtime_error(file+": "+reader.Error());
    auto& attr = reader.GetAttrib();
    Geometry model;
    float3 lo(INFINITY), hi(-INFINITY);
    for (const auto& shape : reader.GetShapes()) {
        for (auto index : shape.mesh.indices) {
            auto i = index.vertex_index, j = index.normal_index;
            if (i < 0 || 3*size_t(i)+2 >= attr.vertices.size()) throw runtime_error("Invalid position");
            float3 p = glm::make_vec3(&attr.vertices[3*i]);
            float3 n(0);
            if (j >= 0 && 3*size_t(j)+2 < attr.normals.size()) n = glm::make_vec3(&attr.normals[3*j]);
            lo = glm::min(lo,p);
            hi = glm::max(hi,p);
            model.indices.push_back(model.vertices.size());
            model.vertices.push_back({p,n});
        }
    }
    float3 span = hi-lo;
    float extent = std::max({span.x,span.y,span.z});
    if (!(extent>0) || model.indices.size()%3) throw runtime_error("Invalid OBJ");
    for (auto& v : model.vertices) v.position = (v.position-0.5f*(lo+hi))*(3.f/extent);
    for (size_t i=0; i<model.vertices.size(); i+=3) {
        auto v = &model.vertices[i];
        float3 normal = cross(v[1].position-v[0].position,v[2].position-v[0].position);
        if (length(normal)==0) normal = {0,1,0};
        for (int j=0; j<3; ++j) if (length(v[j].normal)==0) v[j].normal = normalize(normal);
    }
    return model;
}

static string readText(const fs::path& path) {
    ifstream in(path);
    if (!in) throw runtime_error("Cannot read "+path.string());
    return {istreambuf_iterator<char>(in),istreambuf_iterator<char>()};
}

static GLuint pipeline(const fs::path& dir, bool golden) {
    string src = string(golden?"#define GOLDEN 1\n":"#define GOLDEN 0\n")+readText(dir/"shaders.glsl");
    string include = "#include \"city.shader\"";
    src.replace(src.find(include),include.size(),readText(dir/"city.shader"));
    GLuint program = glCreateProgram();
    char log[4096]{};
    GLint ok;
    for (GLenum stage : {GL_VERTEX_SHADER,GL_FRAGMENT_SHADER}) {
        GLuint shader = glCreateShader(stage);
        const char *code[] = {"#version 330 core\n",stage==GL_VERTEX_SHADER ? "#define VERTEX\n" : "",src.c_str()};
        glShaderSource(shader,3,code,nullptr);
        glCompileShader(shader);
        glGetShaderiv(shader,GL_COMPILE_STATUS,&ok);
        if (!ok) {
            glGetShaderInfoLog(shader,sizeof(log),nullptr,log);
            throw runtime_error(log);
        }
        glAttachShader(program,shader);
        glDeleteShader(shader);
    }
    glLinkProgram(program);
    glGetProgramiv(program,GL_LINK_STATUS,&ok);
    if (!ok) {
        glGetProgramInfoLog(program,sizeof(log),nullptr,log);
        throw runtime_error(log);
    }
    return program;
}

struct Mesh {
    GLuint vao;
    GLsizei count;
    Mesh(const Geometry& g, GLuint instances, size_t start) : count(g.indices.size()) {
        GLuint buffers[2];
        glGenBuffers(2,buffers);
        glGenVertexArrays(1,&vao);
        glBindVertexArray(vao);
        glBindBuffer(GL_ARRAY_BUFFER,buffers[0]);
        glBufferData(GL_ARRAY_BUFFER,g.vertices.size()*sizeof(Vertex),g.vertices.data(),GL_STATIC_DRAW);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,buffers[1]);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER,count*sizeof(uint32_t),g.indices.data(),GL_STATIC_DRAW);
        glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,sizeof(Vertex),nullptr);
        glVertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,sizeof(Vertex),(void*)offsetof(Vertex,normal));
        glBindBuffer(GL_ARRAY_BUFFER,instances);
        size_t base = start*sizeof(Instance);
        glVertexAttribPointer(2,4,GL_FLOAT,GL_FALSE,sizeof(Instance),(void*)base);
        glVertexAttribPointer(3,4,GL_FLOAT,GL_FALSE,sizeof(Instance),(void*)(base+offsetof(Instance,color)));
        for (int i=0; i<4; ++i) glEnableVertexAttribArray(i);
        glVertexAttribDivisor(2,1);
        glVertexAttribDivisor(3,1);
    }
    void draw(int instances) const {
        glBindVertexArray(vao);
        glDrawElementsInstanced(GL_TRIANGLES,count,GL_UNSIGNED_INT,nullptr,instances);
    }
};

static vector<float> lightingMap(const Geometry& mesh,bool overhead,bool cuda) {
    if (!cuda) return cityHeights(mesh,overhead);
#ifdef PAIBOT_CUDA
    vector<LightPoint> points;
    points.reserve(mesh.vertices.size());
    for (const auto& v:mesh.vertices)
        points.push_back({v.position.x,v.position.y,v.position.z,v.normal.y});
    return cudaHeights(points,mesh.indices,overhead?roofSize:shadowSize,overhead);
#else
    throw runtime_error("Build with make cuda to enable CUDA");
#endif
}

static void run(SDL_Window *window, World& world, const string& obj, int frames, bool smoke, bool bench, bool smooth, bool cuda, bool portrait) {
    const int width = portrait ? scene::height : scene::width;
    const int height = portrait ? scene::width : scene::height;
    fs::path dir = fs::read_symlink("/proc/self/exe").parent_path();
    GLuint program = pipeline(dir,world.sunset);
    glUseProgram(program);
    GLuint instances, texture;
    glGenBuffers(1,&instances);
    glGenTextures(1,&texture);
    glBindTexture(GL_TEXTURE_2D,texture);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    auto model = world.photo ? skylineMesh(dir/"midtown.depth") :
                 world.liberty ? libertyIsland(dir/"liberty.glb") :
                 world.city ? midtown(dir/"midtown.txt",world.sunset) : obj.empty() ? knot() : fs::path(obj).extension()==".glb" ? loadGLB(obj) : loadOBJ(obj);
    if (world.ride) world.course.addRails(model);
    if (world.city || world.photo) {
        auto pixels = readText(dir/(world.photo ? "midtown-projection.rgba" : world.sunset ? "orbit-materials.rgba" : "materials.rgba"));
        int w = world.photo ? 1800 : world.sunset ? 3232 : 2508, h = world.photo ? 941 : world.sunset ? 2172 : 1254;
        if (pixels.size()!=size_t(w*h*4)) throw runtime_error("Invalid city texture");
        GLuint appearance;
        glActiveTexture(GL_TEXTURE2);
        glGenTextures(1,&appearance);
        glBindTexture(GL_TEXTURE_2D,appearance);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,world.photo ? GL_LINEAR : GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D,0,GL_SRGB8_ALPHA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
        if (world.city) glGenerateMipmap(GL_TEXTURE_2D);
        glActiveTexture(GL_TEXTURE0);
    }
    if (world.city) {
        {
            auto roofs = lightingMap(model,true,cuda);
            GLuint roofMap;
            glActiveTexture(GL_TEXTURE3);
            glGenTextures(1,&roofMap);
            glBindTexture(GL_TEXTURE_2D,roofMap);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
            glTexImage2D(GL_TEXTURE_2D,0,GL_R32F,roofSize,roofSize,0,GL_RED,GL_FLOAT,roofs.data());
            glActiveTexture(GL_TEXTURE0);
        }
        auto map = lightingMap(model,false,cuda);
        glTexImage2D(GL_TEXTURE_2D,0,GL_R32F,shadowSize,shadowSize,0,GL_RED,GL_FLOAT,map.data());
        int sw = world.sunset ? 8688 : 2048, sh = world.sunset ? 724 : 512;
        auto skyData = readText(dir/(world.sunset ? "horizon.rgba" : "evening.rgba"));
        if (skyData.size()!=size_t(sw*sh*4)) throw runtime_error("Invalid horizon texture");
        GLuint skyMap;
        glActiveTexture(GL_TEXTURE1);
        glGenTextures(1,&skyMap);
        glBindTexture(GL_TEXTURE_2D,skyMap);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D,0,world.sunset?GL_SRGB8_ALPHA8:GL_RGBA8,sw,sh,0,GL_RGBA,GL_UNSIGNED_BYTE,skyData.data());
        glActiveTexture(GL_TEXTURE0);
    } else glTexImage2D(GL_TEXTURE_2D,0,GL_R32F,1,1,0,GL_RED,GL_FLOAT,nullptr);
    Mesh subject(model,instances,0), tiles(column(),instances,1);
    optional<Mesh> car;
    if (world.ride) car.emplace(leadCar(),instances,0);
    vector<Instance> data(capacity+1);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    auto location = [&](const char *name) { return glGetUniformLocation(program,name); };
    glUniform1i(location("rooftops"),3);
    glUniform1i(location("city"),world.city);
    glUniform1i(location("liberty"),world.liberty);
    glUniform1i(location("photo"),world.photo);
    glUniform1i(location("appearance"),2);
    glUniform1i(location("evening"),1);
    GLint vp = location("vp"), eyeTime = location("eyeTime"), pixels = location("height"), sky = location("backdrop");
    auto draw = [&](float t,int w,int h) {
        auto frame = world.prepare(data.data(),w,h,t);
        glViewport(0,0,w,h);
        glClear(GL_DEPTH_BUFFER_BIT);
        glBindBuffer(GL_ARRAY_BUFFER,instances);
        glBufferData(GL_ARRAY_BUFFER,(1+world.visible)*sizeof(Instance),data.data(),GL_STREAM_DRAW);
        glUniformMatrix4fv(vp,1,GL_FALSE,glm::value_ptr(frame.vp));
        glUniform4fv(eyeTime,1,glm::value_ptr(frame.eyeTime));
        glUniform1f(pixels,h);
        glUniform1f(location("screenWidth"),w);
        glUniform1i(sky,0);
        if (car) glUniformMatrix4fv(location("train"),1,GL_FALSE,glm::value_ptr(frame.train));
        subject.draw(1);
        if (car) car->draw(1);
        if (world.visible) {
            glEnable(GL_CULL_FACE);
            tiles.draw(world.visible);
            glDisable(GL_CULL_FACE);
        }
        glUniform1i(sky,1);
        glDrawArrays(GL_TRIANGLES,0,3);
        if (glGetError()!=GL_NO_ERROR) throw runtime_error("OpenGL draw failed");
    };
    if (frames) {
        vector<uint8_t> image(width*height*4);
        Shutter shutter(image.size(),smooth);
        glReadBuffer(GL_BACK);
        for (int i=0; i<frames; ++i) {
            for (int j=0; j<shutter.count; ++j) {
                draw(shutter.timeAt(i,frames,j),width,height);
                glReadPixels(0,0,width,height,GL_BGRA,GL_UNSIGNED_BYTE,image.data());
                if (glGetError()!=GL_NO_ERROR) throw runtime_error("OpenGL readback failed");
                shutter.collect(image,j);
            }
            for (int y=height-1; y>=0; --y)
                if (fwrite(image.data()+y*width*4,4,width,stdout)!=width) throw runtime_error("Frame output failed");
        }
        return;
    }
    if (bench) {
        for (bool cull : {false,true}) {
            world.cull = cull;
            draw(0,width,height);
            glFinish();
            double begin = SDL_GetTicks64();
            for (int i=0; i<120; ++i) draw(tau*i/120,width,height);
            glFinish();
            fprintf(stderr,"%s: %.1f fps at 1920x1080\n",world.city?"Midtown":cull?"culled":"full",120000.0/(SDL_GetTicks64()-begin));
            if (world.city || world.photo || !world.showGrid) break;
        }
        return;
    }
    SDL_GL_SetSwapInterval(1);
    bool frozen = false;
    float t = 0;
    auto last = SDL_GetTicks64(), start = last;
    int count = 0;
    for (;;) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type==SDL_QUIT) return;
            if (!world.ride && e.type==SDL_MOUSEMOTION && (e.motion.state & SDL_BUTTON_LMASK)) {
                world.yaw -= 0.009f*e.motion.xrel;
                world.pitch = std::clamp(world.pitch+0.006f*e.motion.yrel,-1.44f,1.44f);
            }
            if (!world.ride && e.type==SDL_MOUSEWHEEL)
                world.distance = std::clamp(world.distance*expf(-0.12f*e.wheel.y),world.city?0.3f:3.f,32.f);
            if (e.type!=SDL_KEYDOWN) continue;
            switch (e.key.keysym.sym) {
                case SDLK_ESCAPE: return;
                case SDLK_SPACE: if (!e.key.repeat) frozen = !frozen; break;
                case SDLK_g: if (!world.city) world.showGrid = !world.showGrid; break;
                case SDLK_r: world.resetCamera(); t=0; break;
            }
        }
        auto now = SDL_GetTicks64();
        float dt = std::min(100.f,float(now-last))*0.001f;
        auto keys = SDL_GetKeyboardState(nullptr);
        world.held = 0;
        if (SDL_GetWindowFlags(window)&SDL_WINDOW_INPUT_FOCUS)
            for (char key : std::string("wasdqe"))
                if (keys[SDL_GetScancodeFromKey(key)]) world.hold(std::string(1,key).c_str(),true);
        world.navigate(dt,t);
        if (!frozen && !world.flying) t += dt*tau/world.seconds();
        last = now;
        int w,h;
        SDL_GL_GetDrawableSize(window,&w,&h);
        if (w<=0 || h<=0) { SDL_Delay(20); continue; }
        draw(t,w,h);
        SDL_GL_SwapWindow(window);
        ++count;
        if (smoke && count>=3) return;
        if (now-start>=500) {
            char title[128];
            snprintf(title,sizeof(title),"paibot-renderer  •  %.1f fps  •  %d × %d",count*1000.0/(now-start),w,h);
            SDL_SetWindowTitle(window,title);
            start = now;
            count = 0;
        }
    }
}

int main(int argc,char **argv) try {
    World world;
    int frames = 0;
    bool smoke = false, bench = false, smooth = false, cuda = false, portrait = false;
    string obj;
    for (int i=1; i<argc; ++i) {
        string arg = argv[i];
        if (arg=="--nyc") world.city = true;
        else if (arg=="--photo") world.sunset = true;
        else if (arg=="--liberty") world.liberty = true;
        else if (arg=="--coaster") world.ride = true;
        else if (arg=="--dolly") world.photo = true;
        else if (arg=="--rt") throw runtime_error("--rt requires the macOS Metal backend");
        else if (arg=="--plain") world.showGrid = false;
        else if (arg=="--portrait") portrait = true;
        else if (arg=="--cuda") cuda = true;
        else if (arg=="--smooth") smooth = true;
        else if (arg=="--bench") bench = true;
        else if (arg=="--smoke") smoke = true;
        else if (arg=="--frames" && i+1<argc) {
            frames = stoi(argv[++i]);
            if (frames<=0 || isatty(STDOUT_FILENO)) throw runtime_error("Pipe positive --frames output to ffmpeg");
        } else if (fs::path(arg).extension()==".obj" || fs::path(arg).extension()==".glb") obj = arg;
        else throw runtime_error("Usage: ./paibot-renderer [--nyc | --photo | --dolly | --coaster | --liberty | model.obj | model.glb] [--plain] [--cuda] [--smoke | --frames N [--portrait] [--smooth] | --bench]");
    }
    if (int(world.city)+int(world.sunset)+int(world.ride)+int(world.liberty)+int(world.photo)+int(!obj.empty())>1)
        throw runtime_error("Choose one city mode or an OBJ file");
    if (!obj.empty()) world.showGrid=false;
    if (world.liberty) {
        world.ride=true;
        world.course=Coaster(true);
    }
    world.sunset |= world.ride;
    world.city |= world.sunset;
    if (cuda && !world.city) throw runtime_error("--cuda needs --nyc, --photo, --coaster or --liberty");
#ifndef PAIBOT_CUDA
    if (cuda) throw runtime_error("CUDA disabled in this build. Use make cuda and ./paibot-renderer-cuda");
#endif
    world.resetCamera();
    if (portrait && (!frames || bench)) throw runtime_error("Use --portrait with --frames");
    if (smooth && (!frames || bench)) throw runtime_error("Use --smooth with --frames");
    bool hidden = bench || frames;
    if (hidden && !getenv("DISPLAY") && !getenv("WAYLAND_DISPLAY")) SDL_setenv("SDL_VIDEODRIVER","offscreen",0);
    if (SDL_Init(SDL_INIT_VIDEO)) throw runtime_error(SDL_GetError());
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION,3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE,24);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER,1);
    auto flags = SDL_WINDOW_OPENGL | (hidden ? SDL_WINDOW_HIDDEN : SDL_WINDOW_RESIZABLE);
    SDL_Window *window = nullptr;
    SDL_GLContext context = nullptr;
    for (int msaa : {samples,0}) {
        SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS,msaa>0);
        SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES,msaa);
        window = SDL_CreateWindow("paibot-renderer",SDL_WINDOWPOS_CENTERED,SDL_WINDOWPOS_CENTERED,
                                  hidden?(portrait?height:width):960,hidden?(portrait?width:height):540,flags);
        if (!window) continue;
        context = SDL_GL_CreateContext(window);
        if (context) break;
        SDL_DestroyWindow(window);
    }
    if (!context) throw runtime_error(SDL_GetError());
    fprintf(stderr,"%s\n",glGetString(GL_RENDERER));
    run(window,world,obj,frames,smoke,bench,smooth,cuda,portrait);
    SDL_GL_DeleteContext(context);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
} catch (const exception& e) {
    fprintf(stderr,"%s\n",e.what());
    SDL_Quit();
    return 1;
}
