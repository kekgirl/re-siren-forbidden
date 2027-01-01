// Included by gs_cpu_backend.cpp, after its helpers. Draws GS primitives with OpenGL into render targets that
// mirror local memory at a higher resolution. Local memory stays the reference for textures and transfers.
//
// Who holds the newest copy of each 8 KB page is tracked by version: ver = newest content, vramVer = what local
// memory holds, Target::ver = what a render target holds. Pages move between them only when someone needs them.

#include "runtime/gs/gs_hd_frame.h"
#include "runtime/ps2_widescreen.h"

extern "C"
{
    void *glfwCreateWindow(int, int, const char *, void *, void *);
    void glfwDestroyWindow(void *);
    void glfwWindowHint(int, int);
    void glfwDefaultWindowHints(void);
    void glfwMakeContextCurrent(void *);
    void *glfwGetCurrentContext(void);
    void (*glfwGetProcAddress(const char *))(void);
}

namespace
{
#if defined(_WIN32)
#define HD_API __stdcall
#else
#define HD_API
#endif
    using GLsize = ptrdiff_t;
#define HD_GL(X)                                                                                                       \
    X(void, Enable, unsigned)                                                                                          \
    X(void, Disable, unsigned)                                                                                         \
    X(void, Viewport, int, int, int, int)                                                                              \
    X(void, Scissor, int, int, int, int)                                                                               \
    X(void, ClearBufferfv, unsigned, int, const float *)                                                               \
    X(void, ColorMask, uint8_t, uint8_t, uint8_t, uint8_t)                                                             \
    X(void, DepthMask, uint8_t)                                                                                        \
    X(void, DepthFunc, unsigned)                                                                                       \
    X(void, BlendFuncSeparate, unsigned, unsigned, unsigned, unsigned)                                                 \
    X(void, BlendEquationSeparate, unsigned, unsigned)                                                                 \
    X(void, GenTextures, int, unsigned *)                                                                              \
    X(void, DeleteTextures, int, const unsigned *)                                                                     \
    X(void, BindTexture, unsigned, unsigned)                                                                           \
    X(void, ActiveTexture, unsigned)                                                                                   \
    X(void, TexParameteri, unsigned, unsigned, int)                                                                    \
    X(void, TexImage2D, unsigned, int, int, int, int, int, unsigned, unsigned, const void *)                           \
    X(void, TexSubImage2D, unsigned, int, int, int, int, int, unsigned, unsigned, const void *)                        \
    X(void, BlitFramebuffer, int, int, int, int, int, int, int, int, unsigned, unsigned)                               \
    X(void, GenFramebuffers, int, unsigned *)                                                                          \
    X(void, BindFramebuffer, unsigned, unsigned)                                                                       \
    X(void, DeleteFramebuffers, int, const unsigned *)                                                                 \
    X(void, FramebufferTexture2D, unsigned, unsigned, unsigned, unsigned, int)                                         \
    X(void, ReadPixels, int, int, int, int, unsigned, unsigned, void *)                                                \
    X(void, PixelStorei, unsigned, int)                                                                                \
    X(void, GenBuffers, int, unsigned *)                                                                               \
    X(void, BindBuffer, unsigned, unsigned)                                                                            \
    X(void, BufferData, unsigned, GLsize, const void *, unsigned)                                                      \
    X(void, BufferSubData, unsigned, GLsize, GLsize, const void *)                                                     \
    X(void, GenVertexArrays, int, unsigned *)                                                                          \
    X(void, BindVertexArray, unsigned)                                                                                 \
    X(void, EnableVertexAttribArray, unsigned)                                                                         \
    X(void, VertexAttribPointer, unsigned, int, unsigned, uint8_t, int, const void *)                                  \
    X(void, DrawArrays, unsigned, int, int)                                                                            \
    X(unsigned, CreateShader, unsigned)                                                                                \
    X(void, ShaderSource, unsigned, int, const char *const *, const int *)                                             \
    X(void, CompileShader, unsigned)                                                                                   \
    X(void, GetShaderiv, unsigned, unsigned, int *)                                                                    \
    X(void, GetShaderInfoLog, unsigned, int, int *, char *)                                                            \
    X(unsigned, CreateProgram, void)                                                                                   \
    X(void, AttachShader, unsigned, unsigned)                                                                          \
    X(void, LinkProgram, unsigned)                                                                                     \
    X(void, UseProgram, unsigned)                                                                                      \
    X(int, GetUniformLocation, unsigned, const char *)                                                                 \
    X(void, Uniform1i, int, int)                                                                                       \
    X(void, Uniform4fv, int, int, const float *)                                                                       \
    X(void, GetProgramiv, unsigned, unsigned, int *)                                                                   \
    X(void, GetProgramInfoLog, unsigned, int, int *, char *)                                                           \
    X(void *, FenceSync, unsigned, unsigned)                                                                           \
    X(unsigned, ClientWaitSync, void *, unsigned, uint64_t)                                                            \
    X(void, WaitSync, void *, unsigned, uint64_t)                                                                      \
    X(void, DeleteSync, void *)                                                                                        \
    X(void, DrawBuffers, int, const unsigned *)                                                                        \
    X(unsigned, CheckFramebufferStatus, unsigned)                                                                      \
    X(const char *, GetString, unsigned)                                                                               \
    X(unsigned, GetError, void)                                                                                        \
    X(void, Flush, void)
    struct HdGl
    {
#define HD_DECLARE(ret, name, ...) ret(HD_API *name)(__VA_ARGS__) = nullptr;
        HD_GL(HD_DECLARE)
#undef HD_DECLARE
        bool load(bool clip)
        {
            bool ok = true;
#define HD_LOAD(ret, name, ...) ok &= (name = reinterpret_cast<decltype(name)>(glfwGetProcAddress("gl" #name))) != nullptr;
            HD_GL(HD_LOAD)
#undef HD_LOAD
            // OpenGL 4.5. Macs stop at 4.1 and older cards at 3.3: there the pixel shader writes the depth instead.
            ClipControl = nullptr;
            if (clip)
                ClipControl = reinterpret_cast<decltype(ClipControl)>(glfwGetProcAddress("glClipControl"));
            DebugMessageCallback = reinterpret_cast<decltype(DebugMessageCallback)>(glfwGetProcAddress("glDebugMessageCallback"));
            return ok;
        }
        void(HD_API *ClipControl)(unsigned, unsigned) = nullptr;
        void(HD_API *DebugMessageCallback)(void(HD_API *)(unsigned, unsigned, unsigned, unsigned, int, const char *, const void *), const void *) = nullptr;
    };
    HdGl gl;

    // PS2X_GL_DEBUG=1: the driver says what it finds wrong or slow, each message once.
    void HD_API hdMessage(unsigned, unsigned type, unsigned id, unsigned severity, int, const char *text, const void *)
    {
        static std::unordered_map<unsigned, unsigned> seen;
        if (severity != 0x826B && seen[id]++ == 0) // not the plain notes
            std::fprintf(stderr, "[gl] type %x id %x: %s\n", type, id, text);
    }

    enum : unsigned
    {
        kGlTriangles = 4, kGlZero = 0, kGlOne = 1, kGlDstAlpha = 0x304, kGlOneMinusDstAlpha = 0x305, kGlSrc1Color = 0x88F9,
        kGlAdd = 0x8006, kGlMin = 0x8007, kGlMax = 0x8008, kGlBlend = 0xBE2, kGlDepthTest = 0xB71, kGlScissorTest = 0xC11, kGlDepthClamp = 0x864F,
        kGlNever = 0x200, kGlGreater = 0x204, kGlGequal = 0x206, kGlAlways = 0x207,
        kGlTexture2D = 0xDE1, kGlTexture0 = 0x84C0, kGlRgba8 = 0x8058, kGlRgba16f = 0x881A, kGlRgba32f = 0x8814, kGlDepth32f = 0x8CAC,
        kGlRgba = 0x1908, kGlByte = 0x1401, kGlFloat = 0x1406, kGlFramebuffer = 0x8D40, kGlColor0 = 0x8CE0, kGlDepth0 = 0x8D00,
        kGlColor = 0x1800, kGlDepth = 0x1801, kGlArrayBuffer = 0x8892, kGlStreamDraw = 0x88E0,
    };

    void *g_hdWindow = nullptr;
    int g_hdScale = 0;
    bool g_hdBetween = false;

    // Pictures handed to the window's thread.
    std::mutex g_hdFrameMutex;
    struct HdPicture
    {
        GSHdFrame frame;
        void *fence = nullptr;
    };
    std::array<HdPicture, 12> g_hdPictures;
    int g_hdLatest = -1, g_hdShown = -1, g_hdBefore = -1;
    using HdClock = std::chrono::steady_clock;
    std::deque<std::pair<int, HdClock::time_point>> g_hdNext; // pictures to come, and when

    const char *kHdVertex = R"(#version 330 core
layout(location=0) in vec4 pos;   // x, y (PS2 pixels), depth 0..1, fog 0..255
layout(location=1) in vec4 col;   // 0..255
layout(location=2) in vec3 stq;
layout(location=3) in vec4 bounds;
uniform vec4 u[9];
noperspective out vec4 c; noperspective out vec3 t; noperspective out float f; flat out vec4 lim;
#ifdef SHADER_DEPTH
noperspective out float z;
#define DEPTH 0.0
#else
#define DEPTH pos.z
#endif
void main(){ gl_Position=vec4(pos.xy*u[0].xy-1.0,DEPTH,1.0); c=col; t=stq; f=pos.w; lim=bounds;
#ifdef SHADER_DEPTH
  z=pos.z;
#endif
}
)";
    // u[0] 2/target size | u[1] texture size, texel mode, filter (2: one sample per PS2 texel) | u[2] wrap modes, tfx, tcc | u[3] region limits
    // u[4] fog colour, fog on | u[5] alpha test, reference, invert, force alpha bit | u[6] source factor constants, dest factor constants, factor source, fix
    // u[7] textured, palette scale of target textures, 16-bit alpha, pabe
    // u[8] letters: highest palette alpha (0 = not letters), colour
    const char *kHdFragment = R"(#version 330 core
uniform vec4 u[9];
uniform sampler2D tex;
noperspective in vec4 c; noperspective in vec3 t; noperspective in float f; flat in vec4 lim;
#ifdef SHADER_DEPTH
noperspective in float z;
#endif
layout(location=0,index=0) out vec4 o0; layout(location=0,index=1) out vec4 o1;
int wrap(int v,int size,int mode,int lo,int hi){
  if(mode==0) return v&(size-1);
  if(mode==1) return clamp(v,0,size-1);
  if(mode==2) return min(max(v,lo),hi);
  return (v&lo)|hi; }
vec4 fetch(int x,int y){
  ivec2 p=ivec2(wrap(x,int(u[1].x),int(u[2].x),int(u[3].x),int(u[3].y)),wrap(y,int(u[1].y),int(u[2].y),int(u[3].z),int(u[3].w)));
  if(u[7].y>0.0){ int k=int(u[7].y); vec4 v=texelFetch(tex,p*k+k/2,0); return vec4(clamp(v.rgb,0.0,1.0)*255.0,u[5].w>1.5?u[7].z:v.a*128.0); }
  return texelFetch(tex,p,0)*255.0; }
// Letters are small pictures of coverage, some with a black shadow. The outline is where the letter's own
// coverage crosses one half: find it between the texels with a cubic and draw it one real pixel wide.
vec2 cover(ivec2 i){ vec4 v=fetch(int(clamp(float(i.x)+0.5,lim.x,lim.z)),int(clamp(float(i.y)+0.5,lim.y,lim.w)));
  float a=v.a/u[8].x; return vec2(a*dot(v.rgb,u[8].yzw)/dot(u[8].yzw,u[8].yzw),a); }
vec4 cubic(float x){ return vec4(((-0.5*x+1.0)*x-0.5)*x,(1.5*x-2.5)*x*x+1.0,((-1.5*x+2.0)*x+0.5)*x,(0.5*x-0.5)*x*x); }
vec4 slope(float x){ return vec4((-1.5*x+2.0)*x-0.5,(4.5*x-5.0)*x,(-4.5*x+4.0)*x+0.5,(1.5*x-1.0)*x); }
vec4 letter(vec2 uv){
  vec2 p=uv-0.5; ivec2 i=ivec2(floor(p)); vec2 w=p-vec2(i);
  vec4 wx=cubic(w.x),wy=cubic(w.y),gx=slope(w.x),gy=slope(w.y); vec2 a=vec2(0.0); vec2 g=vec2(0.0);
  for(int y=0;y<4;++y){ vec2 r=vec2(0.0); float d=0.0;
    for(int x=0;x<4;++x){ vec2 v=cover(i+ivec2(x-1,y-1)); r+=v*wx[x]; d+=v.x*gx[x]; }
    a+=r*wy[y]; g+=vec2(d*wy[y],r.x*gy[y]); }
  vec2 d=vec2(abs(dFdx(uv.x))+abs(dFdy(uv.x)),abs(dFdx(uv.y))+abs(dFdy(uv.y)));
  float body=clamp(0.5+(a.x-0.58)/max(length(g*d),0.12),0.0,1.0);
  float all=clamp(max(a.y,body),0.0,1.0);
  return vec4(u[8].yzw*(body/max(all,0.001)),all*u[8].x); }
void main(){
#ifdef SHADER_DEPTH
  gl_FragDepth=z;
#endif
  vec4 s=clamp(c,0.0,255.0);
  if(u[7].x>0.5){
    vec2 uv;
    if(u[1].z>0.5) uv=t.xy; else { float q=abs(t.z)>1.0e-8?t.z:1.0; uv=t.xy/q*u[1].xy; }
    uv=clamp(uv,lim.xy,lim.zw);
    vec4 x;
    if(u[7].y>0.0&&u[1].w>0.5&&u[1].w<1.5){ vec4 v=texture(tex,uv*u[7].y/vec2(textureSize(tex,0))); x=vec4(clamp(v.rgb,0.0,1.0)*255.0,u[5].w>1.5?u[7].z:v.a*128.0); }
    else if(u[8].x>0.0) x=letter(uv);
    else if(u[1].w>0.5){ vec2 p=uv-0.5; ivec2 i=ivec2(floor(p)); vec2 w=p-vec2(i);
      x=mix(mix(fetch(i.x,i.y),fetch(i.x+1,i.y),w.x),mix(fetch(i.x,i.y+1),fetch(i.x+1,i.y+1),w.x),w.y); }
    else x=fetch(int(uv.x),int(uv.y));
    int m=int(u[2].z); bool ta=u[2].w>0.5; vec4 v=s;
    if(m==0){ s.rgb=min(x.rgb*v.rgb/128.0,255.0); s.a=ta?min(x.a*v.a/128.0,255.0):v.a; }
    else if(m==1){ s.rgb=x.rgb; s.a=ta?x.a:v.a; }
    else { s.rgb=min(x.rgb*v.rgb/128.0+v.a,255.0); s.a=ta?(m==2?min(x.a+v.a,255.0):x.a):v.a; }
  }
  float a=floor(s.a+0.01);
  int test=int(u[5].x);
  if(test!=1){
    float r=u[5].y;
    bool ok=test==0?false:test==2?a<r:test==3?a<=r:test==4?a==r:test==5?a>=r:test==6?a>r:a!=r;
    if(ok==(u[5].z>0.5)) discard;
  }
  if(u[4].w>0.5){ float g=clamp(f,0.0,255.0); s.rgb=(s.rgb*g+u[4].rgb*(255.0-g))/255.0; }
  float wa=a;
  if(mod(u[5].w,2.0)>0.5&&wa<128.0) wa+=128.0;
  // Factors are k0 + k1*C, with C the source alpha or the fixed value.
  float C=u[6].w<0.0?a/128.0:u[6].w/128.0;
  vec4 k=u[6]; float ks=1.0,kd=0.0;
  if(k.z>-90.0){ ks=float(int(k.x)/4)-1.0+(float(int(k.x)%4)-1.0)*C; kd=float(int(k.y)/4)-1.0+(float(int(k.y)%4)-1.0)*C; }
  if(u[7].w>0.5&&a<128.0){ ks=1.0; kd=0.0; }
  o0=vec4(s.rgb/255.0*ks,wa/128.0); o1=vec4(vec3(kd),1.0);
}
)";
    const char *kHdQuad = R"(#version 330 core
uniform vec4 r[3]; // destination in clip space, source in 0..1
out vec2 uv;
void main(){ vec2 p=vec2(gl_VertexID==1||gl_VertexID>=4?1:0,gl_VertexID==2||gl_VertexID==3||gl_VertexID==5?1:0);
  if(gl_VertexID==3) p=vec2(0,1); if(gl_VertexID==4) p=vec2(1,0);
  gl_Position=vec4(mix(r[0].xy,r[0].zw,p),0.0,1.0); uv=mix(r[1].xy,r[1].zw,p); }
)";
    // r[2].x: 0 colour to target, 1 colour out of target, 2 value to depth, 3 depth out, 4 white (clamp pass), 5 picture
    const char *kHdQuadFragment = R"(#version 330 core
uniform vec4 r[3]; uniform sampler2D tex; in vec2 uv; layout(location=0) out vec4 o;
void main(){ int m=int(r[2].x); vec4 v=m==4?vec4(r[2].y):texture(tex,uv); gl_FragDepth=0.0;
  if(m==0) o=vec4(v.rgb,v.a*255.0/128.0);
  else if(m==1) o=vec4(clamp(v.rgb,0.0,1.0),clamp(v.a*128.0/255.0,0.0,1.0));
  else if(m==2) { gl_FragDepth=v.r; o=vec4(0); }
  else if(m==5) o=vec4(clamp(v.rgb,0.0,1.0),r[2].y<0.0?clamp(v.a*256.0/255.0,0.0,1.0):r[2].y);
  else o=v; }
)";

    bool hdWorks(); // at the end of this file
}

bool gsHdPrepare(int scale, bool between)
{
    g_hdBetween = between;
    if (scale <= 0 || g_hdWindow)
        return g_hdWindow != nullptr;
    void *const current = glfwGetCurrentContext();
    if (!current)
        return false;
    glfwDefaultWindowHints();
    glfwWindowHint(0x00020004, 0);     // GLFW_VISIBLE
    glfwWindowHint(0x00022008, 0x00032001); // core profile
    glfwWindowHint(0x00022007, std::getenv("PS2X_GL_DEBUG") != nullptr); // GLFW_CONTEXT_DEBUG
    // The best the driver offers that also draws right. PS2X_GL41=1 and PS2X_GL33=1 start lower.
    const int first = std::getenv("PS2X_GL33") ? 2 : std::getenv("PS2X_GL41") ? 1 : 0;
    for (int i = first; i < 3 && !g_hdWindow; ++i)
    {
        const int version[3][2] = {{4, 5}, {4, 1}, {3, 3}};
        glfwWindowHint(0x00022002, version[i][0]); // GLFW_CONTEXT_VERSION_MAJOR
        glfwWindowHint(0x00022003, version[i][1]); // GLFW_CONTEXT_VERSION_MINOR
        glfwWindowHint(0x00022006, i > 0);         // GLFW_OPENGL_FORWARD_COMPAT, which macOS asks for
        void *const window = glfwCreateWindow(16, 16, "gs", nullptr, current);
        if (!window)
            continue;
        glfwMakeContextCurrent(window);
        if (gl.load(i == 0) && hdWorks())
            g_hdWindow = window;
        glfwMakeContextCurrent(current);
        if (!g_hdWindow)
            glfwDestroyWindow(window);
    }
    g_hdScale = std::min(scale, 8);
    std::fprintf(stderr, "[hd] %s, scale %d\n", g_hdWindow ? "drawing with the graphics card" : "not available, drawing with the processor", g_hdScale);
    return g_hdWindow != nullptr;
}

void gsHdDisable()
{
    g_hdWindow = nullptr;
}

GSHdFrame gsHdAcquireFrame()
{
    std::lock_guard<std::mutex> lock(g_hdFrameMutex);
    const auto now = HdClock::now();
    static HdClock::time_point before = now;
    // A screen of about 60 Hz takes one each time: right at the edge, it would miss one and show another twice.
    const auto early = std::chrono::milliseconds(now - before > std::chrono::milliseconds(12) ? 6 : 0);
    before = now;
    bool taken = false;
    while (!g_hdNext.empty() && g_hdNext.front().second <= now + (taken ? std::chrono::milliseconds(0) : early))
        g_hdLatest = g_hdNext.front().first, g_hdNext.pop_front(), taken = true;
    if (static const bool stats = std::getenv("PS2X_HD_STATS") != nullptr; stats)
    {
        static HdClock::time_point since = now, last = now;
        static int shown = 0, longest = 0;
        if (g_hdLatest != g_hdShown)
            ++shown, longest = std::max(longest, int(std::chrono::duration_cast<std::chrono::milliseconds>(now - last).count())), last = now;
        if (now - since >= std::chrono::seconds(1))
        {
            std::fprintf(stderr, "[shown] %.1f pictures a second, longest %d ms\n", shown / std::chrono::duration<double>(now - since).count(), longest);
            since = now, shown = longest = 0;
        }
    }
    if (g_hdLatest < 0)
        return {};
    if (g_hdShown != g_hdLatest)
        g_hdBefore = g_hdShown; // the card may still be reading it
    g_hdShown = g_hdLatest;
    HdPicture &picture = g_hdPictures[g_hdShown];
    if (picture.fence)
        gl.WaitSync(picture.fence, 0, ~0ull);
    return picture.frame;
}

class GSHdRenderer
{
public:
    static constexpr uint32_t kPages = 512u;

    GSHdRenderer(uint8_t *vram, std::array<uint32_t (*)(uint8_t *, uint32_t, uint32_t, uint32_t, uint32_t), 64> read,
                 std::array<void (*)(uint8_t *, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t), 64> write)
        : m_vram(vram), m_read(read), m_write(write), S(g_hdScale)
    {
        glfwMakeContextCurrent(g_hdWindow);
        if (gl.ClipControl)
            gl.ClipControl(0x8CA1, 0x935F); // lower left, depth 0..1
        if (gl.DebugMessageCallback && std::getenv("PS2X_GL_DEBUG"))
        {
            gl.Enable(0x8242); // reported at the call itself
            gl.DebugMessageCallback(hdMessage, nullptr);
        }
        std::fprintf(stderr, "[hd] card: %s | %s\n", gl.GetString(0x1F01), gl.GetString(0x1F02));
        gl.Enable(kGlScissorTest);
        gl.Enable(kGlDepthClamp);
        gl.PixelStorei(0x0CF5, 4);
        m_program = program(kHdVertex, kHdFragment);
        m_uniform = gl.GetUniformLocation(m_program, "u");
        m_quadProgram = program(kHdQuad, kHdQuadFragment);
        m_quadUniform = gl.GetUniformLocation(m_quadProgram, "r");
        gl.GenVertexArrays(1, &m_quadVao);
        gl.GenVertexArrays(1, &m_vao);
        gl.BindVertexArray(m_vao);
        gl.GenBuffers(1, &m_vbo);
        gl.BindBuffer(kGlArrayBuffer, m_vbo);
        gl.BufferData(kGlArrayBuffer, kBufferBytes, nullptr, kGlStreamDraw);
        const int sizes[4] = {4, 4, 3, 4}, offsets[4] = {0, 16, 20, 32};
        for (unsigned i = 0; i < 4; ++i)
        {
            gl.EnableVertexAttribArray(i);
            gl.VertexAttribPointer(i, sizes[i], i == 1 ? kGlByte : kGlFloat, 0, sizeof(Vertex), reinterpret_cast<const void *>(size_t(offsets[i])));
        }
        invalidateAll(vram);
    }

    // Everything the game needs, tried once on this driver: both programs, and a drawing whose colour is read back.
    static void check()
    {
        while (gl.GetError()) // left by others
            ;
        program(kHdVertex, kHdFragment);
        const unsigned p = program(kHdQuad, kHdQuadFragment), color = texture(kGlRgba16f, 4, 4, true), depth = texture(kGlDepth32f, 4, 4, false);
        unsigned fbo = 0, vao = 0;
        gl.GenFramebuffers(1, &fbo);
        gl.BindFramebuffer(kGlFramebuffer, fbo);
        gl.FramebufferTexture2D(kGlFramebuffer, kGlColor0, kGlTexture2D, color, 0);
        gl.FramebufferTexture2D(kGlFramebuffer, kGlDepth0, kGlTexture2D, depth, 0);
        if (const unsigned state = gl.CheckFramebufferStatus(kGlFramebuffer); state != 0x8CD5)
            throw std::runtime_error("HD surfaces refused, state " + std::to_string(state));
        const float r[12] = {-1, -1, 1, 1, 0, 0, 1, 1, 4, 0.5f, 0, 0}; // a grey square everywhere
        gl.GenVertexArrays(1, &vao);
        gl.BindVertexArray(vao);
        gl.Viewport(0, 0, 4, 4);
        gl.UseProgram(p);
        gl.Uniform4fv(gl.GetUniformLocation(p, "r"), 3, r);
        gl.DrawArrays(kGlTriangles, 0, 6);
        float pixel[4] = {};
        gl.ReadPixels(3, 0, 1, 1, kGlRgba, kGlFloat, pixel);
        const unsigned error = gl.GetError();
        gl.DeleteFramebuffers(1, &fbo);
        for (unsigned t : {color, depth})
            gl.DeleteTextures(1, &t);
        if (error || std::fabs(pixel[0] - 0.5f) > 0.01f)
            throw std::runtime_error("HD drawing gives " + std::to_string(pixel[0]) + ", error " + std::to_string(error));
    }

    // Local memory was replaced or reset behind our back.
    void invalidateAll(uint8_t *vram)
    {
        m_vram = vram;
        for (uint32_t p = 0; p < kPages; ++p)
            m_ver[p] = m_vramVer[p] = m_texVer[p] = ++m_clock;
        m_verts.clear();
    }

    void draw(const GSPrimitiveBatch &batch, const uint32_t *clut, uint64_t clutKey)
    {
        const GSDrawState &s = batch.state;
        const auto &c = s.context;
        const bool indexed = s.prim.tme && (isFourBitIndexedPsm(c.tex0.psm) || isEightBitIndexedPsm(c.tex0.psm));
        const auto &x = c.tex0;
        const Key key{
            c.frame.fbp | uint64_t(c.frame.fbw) << 16 | uint64_t(c.frame.psm) << 24 | uint64_t(c.frame.fbmsk) << 32,
            c.zbuf.zbp | uint64_t(c.zbuf.psm) << 16 | uint64_t(c.zbuf.zmask) << 24 | uint64_t(c.fba & 1u) << 25 | uint64_t(s.pabe) << 26 | uint64_t(s.prim.tme) << 27 |
                uint64_t(s.prim.fge) << 28 | uint64_t(s.prim.abe) << 29 | uint64_t(s.prim.fst) << 30 | uint64_t(s.linearFilter) << 31 | uint64_t(s.prim.type == GS_PRIM_SPRITE) << 32,
            c.scissor.x0 | uint64_t(c.scissor.x1) << 16 | uint64_t(c.scissor.y0) << 32 | uint64_t(c.scissor.y1) << 48,
            c.test,
            s.prim.abe ? c.alpha : 0u,
            s.prim.fge ? s.fogR | uint64_t(s.fogG) << 8 | uint64_t(s.fogB) << 16 : 0u,
            s.prim.tme ? x.tbp0 | uint64_t(x.tbw) << 16 | uint64_t(x.psm) << 24 | uint64_t(x.tfx) << 32 | uint64_t(x.tcc) << 34 | uint64_t(s.textureWidth) << 36 | uint64_t(s.textureHeight) << 50 : 0u,
            s.prim.tme ? c.clamp : 0u,
            s.prim.tme ? s.texa.ta0 | uint64_t(s.texa.ta1) << 8 | uint64_t(s.texa.aem) << 16 : 0u,
            indexed ? clutKey : 0u};
        if (m_verts.empty() || key != m_key || m_verts.size() > 60000u)
        {
            flush();
            m_key = key;
            m_state = s;
            m_box = {1 << 30, 1 << 30, -(1 << 30), -(1 << 30)};
            m_uvMin = 1e9f;
            m_maxU = m_maxV = m_usedU = m_usedV = 0.0f;
            m_whole = false;
            if (indexed)
                std::memcpy(m_clut.data(), clut, sizeof(m_clut));
        }
        append(batch);
    }

    // Draws what is waiting.
    void flush()
    {
        if (m_verts.empty())
            return;
        drawBatch();
        m_verts.clear();
        m_key = {};
    }

    void submit()
    {
        flush();
        gl.Flush();
    }

    // The processor is about to read / change this rectangle of local memory.
    void cpuRead(uint32_t base, uint32_t bw, uint32_t psm, uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1, const char *why = "a read")
    {
        flush();
        m_why = why;
        m_whyBase = base, m_whyPsm = psm, m_whyRow = y1;
        std::bitset<kPages> need;
        eachPage(base, bw, psm, x0, y0, x1, y1, [&](uint32_t p) { need[p] = stale(p, readsTopByteOnly(psm)); });
        fetchPages(need);
    }
    void cpuWrite(uint32_t base, uint32_t bw, uint32_t psm, uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1)
    {
        flush();
        // An upload laid out unlike the drawing found there starts new texture memory: what is left of the drawing
        // around it is never shown, so it is dropped instead of being copied back.
        eachPage(base, bw, psm, x0, y0, x1, y1, [&](uint32_t p)
                 {
                     if (!stale(p, readsTopByteOnly(psm)))
                         return;
                     const Target *t = holder(p);
                     if (t && t->fbw != bw)
                         m_ver[p] = m_vramVer[p] = m_texVer[p] = ++m_clock; });
        cpuRead(base, bw, psm, x0, y0, x1, y1, "an upload");
        eachPage(base, bw, psm, x0, y0, x1, y1, [&](uint32_t p)
                 {
                     m_texVer[p] = ++m_clock;
                     if (m_vramVer[p] == m_ver[p]) // otherwise only the unused top byte changes under a 24-bit target
                         m_ver[p] = m_vramVer[p] = m_clock; });
    }
    void readAll()
    {
        flush();
        std::bitset<kPages> need;
        for (uint32_t p = 0; p < kPages; ++p)
            need[p] = stale(p, false);
        fetchPages(need);
    }

    void present(const GSPresentationRequest &request)
    {
        flush();
        catchUp();
        const GSPmodeState pmode = decodePmode(request.pmode);
        struct Circuit
        {
            bool on;
            GSFrameReg frame;
            GSDisplayReadOrigin origin;
            uint32_t w, h;
        } circuits[2];
        const uint64_t fb[2] = {request.dispfb1, request.dispfb2}, display[2] = {request.display1, request.display2};
        const bool enabled[2] = {pmode.enableCrt1, pmode.enableCrt2};
        uint32_t w = 0, h = 0;
        for (int i = 0; i < 2; ++i)
        {
            circuits[i].frame = decodeDisplayFrame(fb[i]);
            circuits[i].origin = decodeDisplayReadOrigin(fb[i]);
            decodeDisplaySize(display[i], circuits[i].w, circuits[i].h);
            circuits[i].on = enabled[i] && hasDisplaySetup(display[i], circuits[i].frame);
            if (circuits[i].on)
                w = std::max(w, circuits[i].w), h = std::max(h, circuits[i].h);
        }
        ++m_frame;
        const uint32_t shows = circuits[0].on ? circuits[0].frame.fbp : circuits[1].frame.fbp;
        const auto flipped = HdClock::now();
        const bool flip = shows != m_shownFbp[0];
        if (flip)
        {
            m_shownFbp = {shows, m_shownFbp[0]};
            m_ticks = request.vsyncTick - m_flipTick, m_flipTick = request.vsyncTick;
            // How long a picture of the game really lasts: 40 ms, more where the game itself is slow.
            const double lasted = std::chrono::duration<double>(flipped - m_flipped).count();
            m_flipped = flipped;
            if (lasted > 0.01 && lasted < 0.15)
                m_lasts += (lasted - m_lasts) * 0.15;
        }
        const size_t steps = flip && m_ticks < 6u ? m_phases.size() : 0u;
        // Already on its way, unless the game stopped changing pictures.
        const bool made = m_between && steps == 0u && !m_phases.empty() && request.vsyncTick - m_flipTick < 4u;
        for (size_t step = 0; w != 0u && !made && step < std::max<size_t>(steps, 1u); ++step)
        {
            int slot = 0;
            {
                std::lock_guard<std::mutex> lock(g_hdFrameMutex);
                while (g_hdNext.size() > 6u)
                    g_hdNext.pop_front();
                while (slot == g_hdLatest || slot == g_hdShown || slot == g_hdBefore ||
                       std::any_of(g_hdNext.begin(), g_hdNext.end(), [&](const auto &next) { return next.first == slot; }))
                    ++slot;
            }
            HdPicture &out = g_hdPictures[slot];
            const int pw = int(w) * S, ph = int(h) * S;
            if (out.frame.width != pw || out.frame.height != ph)
            {
                if (out.frame.texture)
                    drop(out.frame.texture);
                out.frame.texture = texture(kGlRgba8, pw, ph, true);
            }
            const float bg[4] = {float(request.bgcolor & 255u) / 255.0f, float((request.bgcolor >> 8) & 255u) / 255.0f, float((request.bgcolor >> 16) & 255u) / 255.0f, 1.0f};
            bindFbo(out.frame.texture, 0);
            gl.ColorMask(1, 1, 1, 1);
            gl.Scissor(0, 0, pw, ph);
            gl.ClearBufferfv(kGlColor, 0, bg);
            for (int i = 1; i >= 0; --i)
            {
                const Circuit &k = circuits[i];
                if (!k.on || (i == 1 && circuits[0].on && pmode.slbg))
                    continue;
                Target &t = target(false, k.frame.fbp, std::max(k.frame.fbw, 1u), k.frame.psm, int(k.origin.y + k.h));
                ensure(t, {int(k.origin.x), int(k.origin.y), int(k.origin.x + k.w) - 1, int(k.origin.y + k.h) - 1});
                bindFbo(out.frame.texture, 0);
                gl.Viewport(0, 0, pw, ph);
                gl.Scissor(0, 0, pw, ph);
                gl.Disable(kGlDepthTest);
                gl.ColorMask(1, 1, 1, 0);
                const bool mixes = i == 0 && circuits[1].on;
                if (mixes)
                {
                    gl.Enable(kGlBlend);
                    gl.BlendEquationSeparate(kGlAdd, kGlAdd);
                    gl.BlendFuncSeparate(0x302, 0x303, kGlOne, kGlZero); // source alpha
                }
                else
                    gl.Disable(kGlBlend);
                quad(steps ? t.mid[step] : t.tex, {0, 0, float(k.w) / w, float(k.h) / h},
                     {float(k.origin.x) / t.w, float(k.origin.y) / t.h, float(k.origin.x + k.w) / t.w, float(k.origin.y + k.h) / t.h}, 5, mixes ? (pmode.mmod ? pmode.alp / 255.0f : -1.0f) : 1.0f);
            }
            if (out.fence)
                gl.DeleteSync(out.fence);
            out.fence = gl.FenceSync(0x9117, 0);
            gl.Flush();
            out.frame.width = pw;
            out.frame.height = ph;
            out.frame.displayWidth = int(w);
            out.frame.displayHeight = int(h);
            out.frame.serial = ++m_serial;
            std::lock_guard<std::mutex> lock(g_hdFrameMutex);
            if (steps)
            {
                // Evenly spaced; slowly brought back to the game's own clock.
                const auto in = [](double seconds) { return std::chrono::duration_cast<HdClock::duration>(std::chrono::duration<double>(seconds)); };
                const auto wanted = flipped + in(0.006 + m_phases[step] * m_lasts), even = m_due + in(m_step * m_lasts);
                const double off = std::chrono::duration<double>(wanted - even).count();
                m_due = std::fabs(off) < 0.012 ? even + in(off * 0.05) : wanted;
                g_hdNext.emplace_back(slot, m_due);
            }
            else
                g_hdLatest = slot, g_hdNext.clear();
        }
        if (m_frame % 64u == 0u)
            forgetTextures(false);
        prepareSpares();
        if (m_contents.size() + m_parts.size() > 65536u) // learned again when needed
        {
            m_contents.clear();
            m_parts.clear();
        }
        if (m_frame % 50u == 0u && m_errors < 20u)
            if (const unsigned error = gl.GetError())
            {
                ++m_errors;
                std::fprintf(stderr, "[hd] graphics card error %x, textures %.0f MB\n", error, m_textureBytes / 1048576.0);
                if (error == 0x505 && S > 1) // out of memory
                    changeScale(S - 1);
            }
        static const bool stats = std::getenv("PS2X_HD_STATS") != nullptr;
        if (stats && m_frame % 50u == 0u)
        {
            std::fprintf(stderr, "[hd] 50 frames: draws %u vertices %u | textures made %u (%.1f ms) alive %zu %.0f MB | readbacks %u (%.1f ms) loads %u fills %u clamps %u | odd %x \n",
                         n.draws, n.vertices, n.textures, n.textureMs, m_textures.size(), m_textureBytes / 1048576.0, n.readbacks, n.readMs, n.loads, n.fills, n.clamps, n.odd);
            n = {};
        }
        watchCard();
    }

private:
    // A card too slow for the resolution gets fewer pixels instead of slowing the game down. Only while the game is late
    // and the card is what it waits for, and only if it helps. PS2X_KEEP_SCALE=1 turns this off.
    void watchCard()
    {
        if (!m_watch || (S <= 1 && !m_scaleBefore && !m_between))
            return;
        void *&mark = m_marks[m_frame % m_marks.size()]; // the end of an earlier picture
        if (mark)
        {
            m_behind += gl.ClientWaitSync(mark, 0, 0) == 0x911B; // not finished yet
            gl.DeleteSync(mark);
        }
        mark = gl.FenceSync(0x9117, 0);
        constexpr unsigned kWatched = 100;
        if (++m_watched < kWatched)
            return;
        const double now = nowMs(), picture = (now - m_watchSince) / kWatched, waited = m_waitMs / kWatched;
        const bool card = m_behind > kWatched / 2 || waited > picture * 0.4;
        const bool slow = picture > 23.0 && picture < 200.0 && card; // 20 ms each; longer is loading
        m_watched = m_behind = 0;
        m_waitMs = 0;
        m_watchSince = now;
        if (m_watchRest)
        {
            --m_watchRest;
            return;
        }
        if (m_scaleBefore)
        {
            if (slow && picture > m_pictureBefore * 0.93)
            {
                std::fprintf(stderr, "[hd] fewer pixels did not help\n");
                m_watch = ++m_watchFailed < 3; // another program may have held the card: tried again a minute later
                m_watchRest = 30;
                changeScale(m_scaleBefore);
                m_scaleBefore = 0;
                onlyReal();
                return;
            }
            m_scaleBefore = 0;
        }
        if (!slow)
            return;
        if (S <= 2 && m_between)
            return onlyReal();
        if (S <= 1)
            return;
        std::fprintf(stderr, "[hd] the graphics card is too slow for scale %d: %.1f ms a picture\n", S, picture);
        m_scaleBefore = S;
        m_pictureBefore = picture;
        changeScale(std::clamp(int(S * std::sqrt(21.0 / picture)), (S + 1) / 2, S - 1)); // far too slow: several steps at once
    }

    // The game's own speed comes before the pictures between.
    void onlyReal()
    {
        if (!m_between)
            return;
        std::fprintf(stderr, "[hd] no more pictures between: too much for this card\n");
        catchUp();
        m_phases.clear();
        m_between = false;
    }

    // Local memory takes over for a moment, then the targets are made again at the new size.
    void changeScale(int scale)
    {
        catchUp();
        readAll();
        for (auto &t : m_targets)
            for (unsigned tex : {t->tex, t->mid[0], t->mid[1], t->mid[2], t->mid[3]})
                if (tex)
                    gl.DeleteTextures(1, &tex);
        m_targets.clear();
        for (auto &f : m_fbos)
            gl.DeleteFramebuffers(1, &f.second);
        m_fbos.clear();
        for (unsigned copy : {m_copy, m_copyMid[0], m_copyMid[1], m_copyMid[2], m_copyMid[3]})
            if (copy)
                gl.DeleteTextures(1, &copy);
        m_copy = 0, m_copyMid = {}, m_copyW = m_copyH = 0;
        S = scale;
        std::fprintf(stderr, "[hd] scale %d\n", S);
    }

    struct Vertex
    {
        float x, y, z, fog;
        uint8_t col[4];
        float s, t, q;
        float bounds[4];
    };
    static_assert(sizeof(Vertex) == 48);
    static constexpr GLsize kBufferBytes = 16 << 20;
    using Key = std::array<uint64_t, 10>;
    struct Box
    {
        int x0, y0, x1, y1;
    };
    struct Target
    {
        bool depth = false;
        uint32_t fbp = 0, fbw = 0, psm = 0;
        int w = 0, h = 0; // PS2 pixels
        unsigned tex = 0;
        unsigned at(size_t i) const { return i ? mid[i - 1] : tex; }
        std::array<unsigned, 4> mid{}; // the same surface at moments before, see between()
        Box over{1 << 30, 1 << 30, -1, -1}; // where additive drawing may have left values above 1
        std::array<uint64_t, kPages> ver{};
    };
    struct Texture
    {
        unsigned tex = 0;
        uint64_t bytes = 0, used = 0;
        uint64_t size = 0;
    };
    struct Spares // textures of one size, ready to be filled
    {
        std::vector<unsigned> free;
        uint64_t asked = 0;
    };
    static constexpr uint64_t kSpareBytes = 256ull << 20;
    std::unordered_map<uint64_t, Spares> m_spares;
    uint64_t m_spareBytes = 0, m_sought = 0;
    struct Content
    {
        uint64_t version = 0, hash = 0;
    };

    uint8_t *m_vram;
    std::array<uint32_t (*)(uint8_t *, uint32_t, uint32_t, uint32_t, uint32_t), 64> m_read;
    std::array<void (*)(uint8_t *, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t), 64> m_write;
    int S;
    unsigned m_program = 0, m_quadProgram = 0, m_vao = 0, m_quadVao = 0, m_vbo = 0;
    int m_uniform = -1, m_quadUniform = -1;
    GLsize m_offset = 0;
    uint64_t m_clock = 0, m_frame = 0;
    std::array<uint64_t, kPages> m_ver{}, m_vramVer{}, m_texVer{}, m_solidVer{};
    std::array<uint64_t, kPages> m_early{}; // version of a page brought back before anyone asked
    std::array<uint32_t, kPages> m_solid{}, m_solidMask{};
    std::vector<std::unique_ptr<Target>> m_targets;
    std::unordered_map<uint64_t, unsigned> m_fbos;
    std::unordered_map<uint64_t, Texture> m_textures;
    std::unordered_map<uint64_t, Content> m_contents;
    std::unordered_map<uint64_t, std::array<uint32_t, 2>> m_parts; // width and height in use
    uint64_t m_textureBytes = 0;
    unsigned m_errors = 0;
    std::array<void *, 2> m_marks{};
    bool m_watch = !std::getenv("PS2X_KEEP_SCALE");
    unsigned m_watched = 0, m_behind = 0;
    unsigned m_watchRest = 0, m_watchFailed = 0;
    int m_scaleBefore = 0;
    double m_waitMs = 0, m_watchSince = 0, m_pictureBefore = 0;
    Key m_key{};
    GSDrawState m_state{};
    std::array<uint32_t, 256> m_clut{};
    std::vector<Vertex> m_verts;
    Box m_box{};
    float m_uvMin = 0, m_maxU = 0, m_maxV = 0;
    float m_usedU = 0, m_usedV = 0; // triangles: the part of the texture they show, unless m_whole
    bool m_whole = false, m_partU = false, m_partV = false;
    std::vector<uint32_t> m_pixels;
    std::vector<float> m_floats;
    unsigned m_copy = 0, m_small[2]{};
    std::array<unsigned, 4> m_copyMid{};
    bool m_between = g_hdBetween;
    std::array<uint32_t, 2> m_shownFbp{~0u, ~0u}; // the last two pictures shown, newest first
    uint32_t m_drawnFbp = ~0u;
    std::vector<Vertex> m_past, m_now, m_midVerts; // triangles of the picture before and of this one; this one's at each moment of m_phases
    std::vector<std::function<void(size_t)>> m_later; // see each()
    std::vector<float> m_phases; // moments to draw, from the picture before (0) to this one (1)
    float m_nextPhase = 5.0f / 12.0f, m_step = 5.0f / 12.0f;
    uint64_t m_flipTick = 0, m_ticks = 0; // when the game last changed pictures, and how long the one before stayed
    HdClock::time_point m_due{}, m_flipped{};
    double m_lasts = 0.04;
    uint64_t m_serial = 0;
    std::vector<uint64_t> m_pastHash, m_nowHash;
    std::vector<int> m_pastHead, m_pastNext;
    std::array<unsigned, 3> m_followed{};
    std::vector<size_t> m_lost;
    struct Place // a point of this picture, and where it was in the one before
    {
        float x, y, z;
        uint32_t picture = 0;
        float dx, dy, dz, ratio; // to where it was before; its 1/w then, over now
    };
    std::vector<Place> m_places;
    uint32_t m_picture = 0, m_placed = 0;
    size_t m_follow = 0; // where the next triangle should be in m_past
    int m_copyW = 0, m_copyH = 0;
    const char *m_why = "";
    uint32_t m_whyBase = 0, m_whyPsm = 0, m_whyRow = 0;
    struct
    {
        unsigned draws = 0, vertices = 0, textures = 0, readbacks = 0, loads = 0, fills = 0, clamps = 0, odd = 0;
        double textureMs = 0, readMs = 0;
    } n;

    static double nowMs()
    {
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }

    static unsigned program(const char *vs, const char *fs)
    {
        const unsigned p = gl.CreateProgram();
        for (auto [kind, body] : {std::pair{0x8B31u, vs}, {0x8B30u, fs}})
        {
            std::string source = body;
            if (!gl.ClipControl)
                source.insert(source.find('\n') + 1, "#define SHADER_DEPTH\n");
            const char *const text = source.c_str();
            const unsigned s = gl.CreateShader(kind);
            gl.ShaderSource(s, 1, &text, nullptr);
            gl.CompileShader(s);
            int ok = 0;
            gl.GetShaderiv(s, 0x8B81, &ok);
            if (!ok)
            {
                char log[2048] = {};
                gl.GetShaderInfoLog(s, sizeof(log), nullptr, log);
                throw std::runtime_error(std::string("HD shader: ") + log);
            }
            gl.AttachShader(p, s);
        }
        gl.LinkProgram(p);
        int ok = 0;
        gl.GetProgramiv(p, 0x8B82, &ok);
        if (!ok)
        {
            char log[2048] = {};
            gl.GetProgramInfoLog(p, sizeof(log), nullptr, log);
            throw std::runtime_error(std::string("HD shaders together: ") + log);
        }
        return p;
    }

    static unsigned texture(unsigned format, int w, int h, bool linear)
    {
        unsigned t = 0;
        gl.GenTextures(1, &t);
        gl.BindTexture(kGlTexture2D, t);
        const bool depth = format == kGlDepth32f;
        gl.TexImage2D(kGlTexture2D, 0, int(format), w, h, 0, depth ? 0x1902 : kGlRgba, format == kGlRgba8 ? kGlByte : kGlFloat, nullptr);
        gl.TexParameteri(kGlTexture2D, 0x813D, 0); // one level
        for (unsigned k : {0x2800u, 0x2801u})
            gl.TexParameteri(kGlTexture2D, k, linear ? 0x2601 : 0x2600);
        for (unsigned k : {0x2802u, 0x2803u})
            gl.TexParameteri(kGlTexture2D, k, 0x812F); // clamp to edge
        return t;
    }

    void bindFbo(unsigned color, unsigned depth)
    {
        unsigned &f = m_fbos[uint64_t(color) << 32 | depth];
        if (f)
        {
            gl.BindFramebuffer(kGlFramebuffer, f);
            return;
        }
        gl.GenFramebuffers(1, &f);
        gl.BindFramebuffer(kGlFramebuffer, f);
        gl.FramebufferTexture2D(kGlFramebuffer, kGlColor0, kGlTexture2D, color, 0);
        gl.FramebufferTexture2D(kGlFramebuffer, kGlDepth0, kGlTexture2D, depth, 0);
        const unsigned draw = color ? kGlColor0 : 0u; // some drivers refuse a depth-only surface otherwise
        gl.DrawBuffers(1, &draw);
    }

    // A surface drawn on goes away: its name can come back for another one.
    void drop(unsigned &tex)
    {
        for (auto it = m_fbos.begin(); it != m_fbos.end();)
            if (unsigned(it->first >> 32) == tex || unsigned(it->first) == tex)
            {
                gl.DeleteFramebuffers(1, &it->second);
                it = m_fbos.erase(it);
            }
            else
                ++it;
        gl.DeleteTextures(1, &tex);
        tex = 0;
    }

    // dst and src are fractions of the whole surface, top row first.
    void quad(unsigned tex, std::array<float, 4> dst, std::array<float, 4> src, int mode, float extra = 0.0f)
    {
        const float r[12] = {dst[0] * 2 - 1, dst[1] * 2 - 1, dst[2] * 2 - 1, dst[3] * 2 - 1, src[0], src[1], src[2], src[3], float(mode), extra, 0, 0};
        gl.UseProgram(m_quadProgram);
        gl.BindVertexArray(m_quadVao);
        gl.BindTexture(kGlTexture2D, tex);
        gl.Uniform4fv(m_quadUniform, 3, r);
        gl.DrawArrays(kGlTriangles, 0, 6);
    }

    template <typename F>
    static void eachPage(uint32_t base, uint32_t bw, uint32_t psm, uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1, F &&f)
    {
        uint32_t ws = 6u, hs = 5u;
        psmPageShift(psm, ws, hs);
        const uint32_t stride = (bw * 64u) >> ws;
        for (uint32_t y = y0 >> hs; y <= y1 >> hs; ++y)
            for (uint32_t x = x0 >> ws; x <= x1 >> ws; ++x)
            {
                const uint32_t p = base / 32u + y * stride + x;
                f(p % kPages);
                if (base % 32u)
                    f((p + 1u) % kPages);
            }
    }

    static bool is24(uint32_t psm) { return psm == GS_PSM_CT24 || psm == GS_PSM_Z24; }
    static float depthScale(uint32_t psm) { return psm == GS_PSM_Z32 ? 4294967296.0f : psm == GS_PSM_Z24 ? 16777216.0f : 65536.0f; }

    Target *holder(uint32_t p)
    {
        for (auto &t : m_targets)
            if (t->ver[p] == m_ver[p])
                return t.get();
        return nullptr;
    }

    // Local memory misses drawing in this page. A 24-bit target never changes the top bytes.
    bool stale(uint32_t p, bool topOnly)
    {
        if (m_vramVer[p] == m_ver[p])
            return false;
        const Target *t = holder(p);
        return t && !(topOnly && is24(t->psm));
    }

    Target &target(bool depth, uint32_t fbp, uint32_t fbw, uint32_t psm, int height)
    {
        const int h = height > 512 ? 1024 : 512;
        for (size_t i = 0; i < m_targets.size(); ++i)
        {
            Target &t = *m_targets[i];
            if (t.depth == depth && t.fbp == fbp && t.fbw == fbw && t.psm == psm && t.h >= h)
            {
                if (i)
                    std::swap(m_targets[i], m_targets[i / 2]);
                return t;
            }
        }
        auto t = std::make_unique<Target>();
        t->depth = depth;
        t->fbp = fbp;
        t->fbw = fbw;
        t->psm = psm;
        t->w = int(fbw) * 64;
        t->h = h;
        t->tex = texture(depth ? kGlDepth32f : kGlRgba16f, t->w * S, t->h * S, !depth);
        for (size_t i = 0; i < m_phases.size(); ++i)
            t->mid[i] = texture(depth ? kGlDepth32f : kGlRgba16f, t->w * S, t->h * S, !depth);
        bindFbo(depth ? 0 : t->tex, depth ? t->tex : 0);
        std::fprintf(stderr, "[hd] target %s %x/%u/%u, %d x %d, state %x\n", depth ? "depth" : "colour", fbp, fbw, psm, t->w * S, t->h * S, gl.CheckFramebufferStatus(kGlFramebuffer));
        m_targets.push_back(std::move(t));
        return *m_targets.back();
    }

    template <typename F>
    static void eachTargetPage(const Target &t, Box b, F &&f)
    {
        uint32_t ws = 6u, hs = 5u;
        psmPageShift(t.psm, ws, hs);
        b.x0 = std::max(b.x0, 0), b.y0 = std::max(b.y0, 0), b.x1 = std::min(b.x1, t.w - 1), b.y1 = std::min(b.y1, t.h - 1);
        for (int y = b.y0 >> hs; y <= b.y1 >> hs; ++y)
            for (int x = b.x0 >> ws; x <= b.x1 >> ws; ++x)
                f((t.fbp + uint32_t(y) * t.fbw + uint32_t(x)) % kPages, x, y, 1 << ws, 1 << hs);
    }

    // Brings local memory up to date for these pages.
    void fetchPages(std::bitset<kPages> need)
    {
        if (need.none())
            return;
        // Each copy waits for the card, and textures are sent one after another: take the drawing that follows at once.
        for (auto &held : m_targets)
        {
            bool run = false;
            for (uint32_t i = 0, count = held->fbw * uint32_t(held->h) / 32u; i < count; ++i)
            {
                const uint32_t p = (held->fbp + i) % kPages;
                run = m_vramVer[p] != m_ver[p] && held->ver[p] == m_ver[p] && (run || need[p]);
                if (run && !need[p])
                {
                    need[p] = true;
                    m_early[p] = m_ver[p];
                }
            }
        }
        static const bool trace = std::getenv("PS2X_HD_TRACE") != nullptr;
        if (trace)
        {
            std::string list;
            for (uint32_t p = 0; p < kPages; ++p)
                if (need[p])
                    list += (list.empty() ? "" : ",") + std::to_string(p);
            std::fprintf(stderr, "[hd] frame %llu reads back for %s (block %x format %u rows %u): pages %.80s\n", (unsigned long long)m_frame, m_why, m_whyBase, m_whyPsm, m_whyRow, list.c_str());
        }
        const double start = nowMs();
        for (auto &held : m_targets)
        {
            Target &t = *held;
            Box b{1 << 30, 1 << 30, -1, -1};
            eachTargetPage(t, {0, 0, t.w - 1, t.h - 1}, [&](uint32_t p, int x, int y, int pw, int ph)
                           {
                               if (need[p] && m_vramVer[p] != m_ver[p] && t.ver[p] == m_ver[p])
                                   b = {std::min(b.x0, x * pw), std::min(b.y0, y * ph), std::max(b.x1, x * pw + pw - 1), std::max(b.y1, y * ph + ph - 1)}; });
            if (b.x1 < 0)
                continue;
            unsigned &small = m_small[t.depth];
            if (!small)
                small = texture(t.depth ? kGlRgba32f : kGlRgba8, 1024, 1024, false);
            const int w = b.x1 - b.x0 + 1, h = b.y1 - b.y0 + 1;
            gl.BindFramebuffer(kGlFramebuffer, 0);
            bindFbo(small, 0);
            gl.Viewport(0, 0, w, h);
            gl.Scissor(0, 0, w, h);
            gl.Disable(kGlBlend);
            gl.Disable(kGlDepthTest);
            gl.ColorMask(1, 1, 1, 1);
            quad(t.tex, {0, 0, 1, 1}, {float(b.x0) / t.w, float(b.y0) / t.h, float(b.x1 + 1) / t.w, float(b.y1 + 1) / t.h}, t.depth ? 3 : 1);
            if (t.depth)
                m_floats.resize(size_t(w) * h * 4);
            else
                m_pixels.resize(size_t(w) * h);
            const double asked = nowMs();
            gl.ReadPixels(0, 0, w, h, kGlRgba, t.depth ? kGlFloat : kGlByte, t.depth ? static_cast<void *>(m_floats.data()) : m_pixels.data());
            m_waitMs += nowMs() - asked;
            const uint32_t base = GSInternal::framePageBaseToBlock(t.fbp);
            const bool sixteen = !t.depth && (t.psm == GS_PSM_CT16 || t.psm == GS_PSM_CT16S);
            const double scale = depthScale(t.psm), top = scale - 1.0;
            eachTargetPage(t, b, [&](uint32_t p, int px, int py, int pw, int ph)
                           {
                               if (!need[p] || m_vramVer[p] == m_ver[p] || t.ver[p] != m_ver[p])
                                   return;
                               for (int y = py * ph; y < py * ph + ph; ++y)
                                   for (int x = px * pw; x < px * pw + pw; ++x)
                                   {
                                       const size_t at = size_t(y - b.y0) * w + (x - b.x0);
                                       uint32_t v = t.depth ? uint32_t(std::min(double(m_floats[at * 4]) * scale, top)) : m_pixels[at];
                                       if (sixteen)
                                           v = Rgba8888ToRgba5551(v);
                                       m_write[t.psm & 63u](m_vram, base, t.fbw, uint32_t(x), uint32_t(y), v);
                                   }
                               m_vramVer[p] = m_ver[p];
                               m_texVer[p] = ++m_clock; });
            ++n.readbacks;
        }
        n.readMs += nowMs() - start;
    }

    // Makes the target hold the newest content of this area.
    void ensure(Target &t, Box area)
    {
        std::bitset<kPages> need;
        bool any = false;
        eachTargetPage(t, area, [&](uint32_t p, int, int, int, int)
                       {
                           if (t.ver[p] != m_ver[p])
                           {
                               any = true;
                               need[p] = m_vramVer[p] != m_ver[p]; } });
        if (!any)
            return;
        m_why = "another target";
        fetchPages(need);
        struct Fill
        {
            Box b;
            uint32_t value;
        };
        std::vector<Fill> fills;
        Box load{1 << 30, 1 << 30, -1, -1};
        std::vector<Box> pages;
        const uint32_t used = is24(t.psm) ? 0xFFFFFFu : 0xFFFFFFFFu;
        const bool wide = t.psm == GS_PSM_CT32 || t.psm == GS_PSM_Z32 || is24(t.psm);
        eachTargetPage(t, area, [&](uint32_t p, int x, int y, int pw, int ph)
                       {
                           if (t.ver[p] == m_ver[p])
                               return;
                           t.ver[p] = m_ver[p];
                           const Box b{x * pw, y * ph, x * pw + pw - 1, y * ph + ph - 1};
                           if (wide && m_solidVer[p] == m_ver[p] && (m_solidMask[p] & used) == used)
                           {
                               const uint32_t v = m_solid[p] & used;
                               if (!fills.empty() && fills.back().value == v && fills.back().b.y0 == b.y0 && fills.back().b.x1 + 1 == b.x0)
                                   fills.back().b.x1 = b.x1;
                               else
                                   fills.push_back({b, v});
                               return;
                           }
                           pages.push_back(b);
                           load = {std::min(load.x0, b.x0), std::min(load.y0, b.y0), std::max(load.x1, b.x1), std::max(load.y1, b.y1)}; });
        n.fills += unsigned(fills.size());
        if (!fills.empty())
            each([this, &t, fills](size_t at)
                 {
                     bindFbo(t.depth ? 0 : t.at(at), t.depth ? t.at(at) : 0);
                     gl.ColorMask(1, 1, 1, 1);
                     gl.DepthMask(1);
                     for (size_t i = 0; i < fills.size(); ++i)
                     {
                         Fill f = fills[i];
                         while (i + 1 < fills.size() && fills[i + 1].value == f.value && fills[i + 1].b.x0 == f.b.x0 && fills[i + 1].b.x1 == f.b.x1 && fills[i + 1].b.y0 == f.b.y1 + 1)
                             f.b.y1 = fills[++i].b.y1;
                         gl.Scissor(f.b.x0 * S, f.b.y0 * S, (f.b.x1 - f.b.x0 + 1) * S, (f.b.y1 - f.b.y0 + 1) * S);
                         const uint32_t v = f.value;
                         const float value[4] = {t.depth ? float(v) / depthScale(t.psm) : float(v & 255u) / 255.0f, float((v >> 8) & 255u) / 255.0f, float((v >> 16) & 255u) / 255.0f,
                                                 is24(t.psm) ? 1.0f : float(v >> 24) / 128.0f};
                         gl.ClearBufferfv(t.depth ? kGlDepth : kGlColor, 0, value);
                     } });
        if (pages.empty())
            return;
        ++n.loads;
        const int w = load.x1 - load.x0 + 1, h = load.y1 - load.y0 + 1;
        const uint32_t base = GSInternal::framePageBaseToBlock(t.fbp);
        const bool sixteen = !wide && !t.depth;
        if (t.depth)
            m_floats.assign(size_t(w) * h * 4, 0.0f);
        else
            m_pixels.assign(size_t(w) * h, 0u);
        for (const Box &b : pages)
            for (int y = b.y0; y <= b.y1; ++y)
                for (int x = b.x0; x <= b.x1; ++x)
                {
                    const size_t at = size_t(y - load.y0) * w + (x - load.x0);
                    uint32_t v = m_read[t.psm & 63u](m_vram, base, t.fbw, uint32_t(x), uint32_t(y));
                    if (t.depth)
                        m_floats[at * 4] = float(v) / depthScale(t.psm);
                    else
                        m_pixels[at] = sixteen ? Rgba5551ToRgba8888(static_cast<u16>(v)) : is24(t.psm) ? (v | 0x80000000u) : v;
                }
        catchUp();
        gl.ColorMask(1, 1, 1, 1);
        gl.DepthMask(1);
        unsigned temp = texture(t.depth ? kGlRgba32f : kGlRgba8, w, h, !t.depth);
        gl.TexSubImage2D(kGlTexture2D, 0, 0, 0, w, h, kGlRgba, t.depth ? kGlFloat : kGlByte, t.depth ? static_cast<const void *>(m_floats.data()) : m_pixels.data());
        gl.Disable(kGlBlend);
        gl.Viewport(0, 0, t.w * S, t.h * S);
        if (t.depth)
        {
            gl.Enable(kGlDepthTest);
            gl.DepthFunc(kGlAlways);
        }
        else
            gl.Disable(kGlDepthTest);
        for (unsigned surface : {t.tex, t.mid[0], t.mid[1], t.mid[2], t.mid[3]})
        for (const Box &b : pages)
        {
            if (!surface)
                break;
            bindFbo(t.depth ? 0 : surface, t.depth ? surface : 0);
            gl.Scissor(b.x0 * S, b.y0 * S, (b.x1 - b.x0 + 1) * S, (b.y1 - b.y0 + 1) * S);
            quad(temp, {float(load.x0) / t.w, float(load.y0) / t.h, float(load.x1 + 1) / t.w, float(load.y1 + 1) / t.h}, {0, 0, 1, 1}, t.depth ? 2 : 0);
        }
        drop(temp);
    }

    void append(const GSPrimitiveBatch &batch)
    {
        const GSDrawState &s = batch.state;
        const auto &c = s.context;
        const float zs = 1.0f / depthScale(c.zbuf.psm);
        const float tw = float(s.textureWidth), th = float(s.textureHeight);
        auto make = [&](const GSVertex &v, const GSVertex &color, float x, float y)
        {
            Vertex o;
            o.x = x;
            o.y = y;
            o.z = float(v.z * double(zs));
            o.fog = v.fog;
            o.col[0] = color.r, o.col[1] = color.g, o.col[2] = color.b, o.col[3] = color.a;
            if (s.prim.fst)
                o.s = v.u / 16.0f, o.t = v.v / 16.0f, o.q = 1.0f;
            else
                o.s = v.s, o.t = v.t, o.q = v.q;
            o.bounds[0] = o.bounds[1] = -1e9f;
            o.bounds[2] = o.bounds[3] = 1e9f;
            return o;
        };
        auto cover = [&](float x0, float y0, float x1, float y1)
        {
            m_box.x0 = std::min(m_box.x0, int(std::floor(std::max(x0, -8192.0f))));
            m_box.y0 = std::min(m_box.y0, int(std::floor(std::max(y0, -8192.0f))));
            m_box.x1 = std::max(m_box.x1, int(std::ceil(std::min(x1, 8192.0f))));
            m_box.y1 = std::max(m_box.y1, int(std::ceil(std::min(y1, 8192.0f))));
        };
        const GSVertex *v = batch.vertices.data();
        if (batch.vertexCount == 3u)
        {
            const float ox = float(c.xyoffset.ofx >> 4), oy = float(c.xyoffset.ofy >> 4);
            Vertex o[3];
            for (int i = 0; i < 3; ++i)
            {
                o[i] = make(v[i], s.prim.iip ? v[i] : v[2], v[i].x - ox, v[i].y - oy);
                m_verts.push_back(o[i]);
                if (s.prim.fst)
                    m_uvMin = std::min({m_uvMin, o[i].s, o[i].t}), m_maxU = std::max(m_maxU, o[i].s), m_maxV = std::max(m_maxV, o[i].t);
                const float q = s.prim.fst ? 1.0f : o[i].q, u = s.prim.fst ? o[i].s : o[i].s / q * tw, t = s.prim.fst ? o[i].t : o[i].t / q * th;
                m_whole |= !(q > 0.0f && u >= 0.0f && t >= 0.0f && u <= tw && t <= th); // it repeats, or is behind the camera
                m_usedU = std::max(m_usedU, u), m_usedV = std::max(m_usedV, t);
            }
            cover(std::min({o[0].x, o[1].x, o[2].x}), std::min({o[0].y, o[1].y, o[2].y}), std::max({o[0].x, o[1].x, o[2].x}), std::max({o[0].y, o[1].y, o[2].y}));
            return;
        }
        const int ox = c.xyoffset.ofx >> 4, oy = c.xyoffset.ofy >> 4;
        if (batch.vertexCount == 2u && s.prim.type == GS_PRIM_SPRITE)
        {
            // Whole pixels, as the processor renderer draws them: 2D pictures are made of touching sprites.
            float x0 = float(int(v[0].x) - ox), y0 = float(int(v[0].y) - oy), x1 = float(int(v[1].x) - ox), y1 = float(int(v[1].y) - oy);
            float u0, v0, u1, v1;
            if (s.prim.fst)
                u0 = float(v[0].u >> 4), v0 = float(v[0].v >> 4), u1 = float(v[1].u >> 4), v1 = float(v[1].v >> 4);
            else
            {
                const float q0 = fabsQ(v[0].q), q1 = fabsQ(v[1].q);
                u0 = v[0].s / q0 * tw, v0 = v[0].t / q0 * th, u1 = v[1].s / q1 * tw, v1 = v[1].t / q1 * th;
            }
            if (x1 < x0)
                std::swap(x0, x1);
            if (y1 < y0)
                std::swap(y0, y1);
            x1 = std::max(x1, x0 + 1.0f);
            y1 = std::max(y1, y0 + 1.0f);
            if (!s.prim.tme && fillPages(batch, {int(x0), int(y0), int(x1) - 1, int(y1) - 1}))
                return;
            // Unfiltered, the PS2 reads the texture at the start of each pixel: with up to one texel too many it draws one
            // texel per pixel and never reaches the last one, which belongs to the next picture of the atlas.
            if (!s.linearFilter && u1 - u0 > x1 - x0 && u1 - u0 <= x1 - x0 + 1.0f)
                u1 = u0 + x1 - x0;
            if (!s.linearFilter && v1 - v0 > y1 - y0 && v1 - v0 <= y1 - y0 + 1.0f)
                v1 = v0 + y1 - y0;
            // Over a wide scene, texts and their frames are drawn in front of everything, for 4:3: narrower around the middle,
            // the stretched picture shows them as they were. What covers the whole width (fades) stays, and the squares of
            // film grain take more of their texture instead.
            if (g_ps2WideScale < 1.0f && g_ps2Scene.load(std::memory_order_relaxed) && v[1].z >= 16777214.0 && s.prim.abe && !(s.prim.tme && !s.prim.fst))
            {
                const float left = float(c.scissor.x0), right = float(c.scissor.x1 + 1), middle = (left + right) * 0.5f;
                if (s.prim.tme && s.textureWidth == 128 && s.textureHeight == 128 && x1 - x0 == 64.0f && u1 - u0 == 64.0f)
                {
                    const float taken = std::min(64.0f / g_ps2WideScale, 128.0f);
                    u0 *= (128.0f - taken) / 64.0f, u1 = u0 + taken;
                }
                else if (s.prim.tme ? s.textureWidth >= 256 : x0 > left || x1 < right)
                    x0 = middle + (x0 - middle) * g_ps2WideScale, x1 = middle + (x1 - middle) * g_ps2WideScale;
            }
            Vertex o = make(v[1], v[1], x0, y0);
            if (!s.prim.fst)
                o.q = 1.0f;
            // Bilinear samples stay inside the sprite's own texels, or neighbours in the atlas would bleed in.
            // A picture that repeats has no such neighbours: past its edge comes its other side.
            auto limits = [](float a, float b, float size, float &lo, float &hi)
            {
                if (std::min(a, b) < -1.0f || std::max(a, b) > size + 1.0f)
                    return;
                lo = std::min(a, b) + 0.5f, hi = std::max(a, b) - 0.5f;
                if (lo > hi)
                    lo = hi = (a + b) * 0.5f;
            };
            if (s.linearFilter || isFourBitIndexedPsm(c.tex0.psm))
                limits(u0, u1, tw, o.bounds[0], o.bounds[2]), limits(v0, v1, th, o.bounds[1], o.bounds[3]);
            const float su = s.prim.fst ? 1.0f : 1.0f / tw, sv = s.prim.fst ? 1.0f : 1.0f / th;
            auto corner = [&](bool right, bool bottom)
            {
                o.x = right ? x1 : x0, o.y = bottom ? y1 : y0;
                o.s = (right ? u1 : u0) * su, o.t = (bottom ? v1 : v0) * sv;
                m_verts.push_back(o);
            };
            corner(0, 0), corner(1, 0), corner(0, 1), corner(0, 1), corner(1, 0), corner(1, 1);
            m_uvMin = std::min({m_uvMin, u0, v0, u1, v1});
            m_maxU = std::max({m_maxU, u0, u1});
            m_maxV = std::max({m_maxV, v0, v1});
            cover(x0, y0, x1, y1);
            return;
        }
        // Points and lines: one PS2 pixel thick.
        const GSVertex &a = v[0], &b = v[batch.vertexCount - 1u];
        float ax = float(int(a.x) - ox) + 0.5f, ay = float(int(a.y) - oy) + 0.5f, bx = float(int(b.x) - ox) + 0.5f, by = float(int(b.y) - oy) + 0.5f;
        if (g_ps2WideScale < 1.0f && g_ps2Scene.load(std::memory_order_relaxed) && b.z >= 16777214.0 && !s.prim.tme) // as for texts, above
        {
            const float middle = float(c.scissor.x0 + c.scissor.x1 + 1) * 0.5f;
            ax = middle + (ax - middle) * g_ps2WideScale, bx = middle + (bx - middle) * g_ps2WideScale;
        }
        const bool flat = std::fabs(bx - ax) >= std::fabs(by - ay);
        const float nx = flat ? 0.0f : 0.5f, ny = flat ? 0.5f : 0.0f;
        if (flat)
            (ax <= bx ? ax : bx) -= 0.5f, (ax <= bx ? bx : ax) += 0.5f;
        else
            (ay <= by ? ay : by) -= 0.5f, (ay <= by ? by : ay) += 0.5f;
        const GSVertex &ca = s.prim.iip ? a : b;
        const Vertex o[4] = {make(a, ca, ax - nx, ay - ny), make(a, ca, ax + nx, ay + ny), make(b, b, bx - nx, by - ny), make(b, b, bx + nx, by + ny)};
        for (int i : {0, 1, 2, 2, 1, 3})
            m_verts.push_back(o[i]);
        m_uvMin = -1.0f;
        m_whole = true;
        cover(std::min(ax, bx) - 1, std::min(ay, by) - 1, std::max(ax, bx) + 1, std::max(ay, by) + 1);
    }

    // A plain sprite over whole pages (screen and depth clears) only records the value: the page takes it when
    // it is next used, in whichever format. The game clears depth by drawing colour over the depth buffer.
    bool fillPages(const GSPrimitiveBatch &batch, Box b)
    {
        const GSDrawState &s = batch.state;
        const auto &c = s.context;
        const uint32_t mask = c.frame.fbmsk;
        if (!m_verts.empty() || s.prim.abe || s.prim.fge || (c.test & 1u) || ((c.test >> 14) & 1u) || ((c.test >> 17) & 3u) != 1u ||
            !(c.frame.psm == GS_PSM_CT32 || c.frame.psm == GS_PSM_CT24) || !(mask == 0u || mask == 0xFF000000u) || !(c.zbuf.zmask || c.zbuf.psm == GS_PSM_Z24 || c.zbuf.psm == GS_PSM_Z32))
            return false;
        b = {std::max<int>(b.x0, c.scissor.x0), std::max<int>(b.y0, c.scissor.y0), std::min<int>(b.x1, c.scissor.x1), std::min<int>(b.y1, c.scissor.y1)};
        if (b.x0 > b.x1 || b.y0 > b.y1)
            return true;
        if (b.x0 % 64 || b.y0 % 32 || (b.x1 + 1) % 64 || (b.y1 + 1) % 32)
            return false;
        const GSVertex &v = batch.vertices[1];
        const uint32_t keep = (mask | (c.frame.psm == GS_PSM_CT24 ? 0xFF000000u : 0u));
        const uint32_t color = pack32(v.r, v.g, v.b, (c.fba & 1u) ? (v.a | 0x80u) : v.a);
        const uint32_t bw = std::max(c.frame.fbw, 1u);
        bool ok = true;
        // Masked alpha needs the newest alpha in local memory.
        if (keep)
            eachPage(GSInternal::framePageBaseToBlock(c.frame.fbp), bw, 0u, b.x0, b.y0, b.x1, b.y1, [&](uint32_t p) { ok &= !stale(p, true); });
        if (!ok)
            return false;
        auto fill = [&](uint32_t base, uint32_t value, uint32_t kept)
        {
            eachPage(GSInternal::framePageBaseToBlock(base), bw, 0u, b.x0, b.y0, b.x1, b.y1, [&](uint32_t p)
                     {
                         uint32_t *words = reinterpret_cast<uint32_t *>(m_vram + p * 8192u);
                         if (m_solidVer[p] != m_ver[p] || m_vramVer[p] != m_ver[p] || ((m_solid[p] ^ value) & ~kept) || (~kept & ~m_solidMask[p]))
                             for (int i = 0; i < 2048; ++i)
                                 words[i] = (words[i] & kept) | (value & ~kept);
                         m_solid[p] = value;
                         m_solidMask[p] = ~kept;
                         m_ver[p] = m_vramVer[p] = m_solidVer[p] = m_texVer[p] = ++m_clock; });
        };
        fill(c.frame.fbp, color, keep);
        if (!c.zbuf.zmask)
            fill(c.zbuf.zbp, uint32_t(v.z), c.zbuf.psm == GS_PSM_Z24 ? 0xFF000000u : 0u);
        return true;
    }

public:
    static uint64_t mix(uint64_t h, uint64_t v)
    {
        h = (h ^ v) * 0x9E3779B97F4A7C15ull;
        return h ^ (h >> 29);
    }
private:
    static uint64_t hashBytes(const uint8_t *p, size_t bytes)
    {
        uint64_t h[4] = {1, 2, 3, 4};
        for (size_t i = 0; i < bytes; i += 32)
            for (int k = 0; k < 4; ++k)
            {
                uint64_t v;
                std::memcpy(&v, p + i + k * 8, 8);
                h[k] = (h[k] ^ v) * 0x9E3779B97F4A7C15ull;
                h[k] ^= h[k] >> 32;
            }
        return mix(mix(h[0], h[1]), mix(h[2], h[3]));
    }

    // Hash of the 256-byte blocks a texture covers.
    uint64_t contentHash(uint32_t tbp, uint32_t tbw, uint32_t psm, uint32_t w, uint32_t h)
    {
        static const uint8_t t32[4][8] = {{0, 1, 4, 5, 16, 17, 20, 21}, {2, 3, 6, 7, 18, 19, 22, 23}, {8, 9, 12, 13, 24, 25, 28, 29}, {10, 11, 14, 15, 26, 27, 30, 31}};
        static const uint8_t t16[8][4] = {{0, 2, 8, 10}, {1, 3, 9, 11}, {4, 6, 12, 14}, {5, 7, 13, 15}, {16, 18, 24, 26}, {17, 19, 25, 27}, {20, 22, 28, 30}, {21, 23, 29, 31}};
        uint64_t hash = 0;
        const bool like32 = psm == GS_PSM_CT32 || psm == GS_PSM_CT24 || psm == GS_PSM_T8 || readsTopByteOnly(psm), like16 = psm == GS_PSM_T4 || psm == GS_PSM_CT16;
        if (!like32 && !like16)
        {
            eachPage(tbp, tbw, psm, 0, 0, w - 1, h - 1, [&](uint32_t p) { hash = mix(hash, hashBytes(m_vram + p * 8192u, 8192u)); });
            return hash;
        }
        uint32_t ws = 6u, hs = 5u;
        psmPageShift(psm, ws, hs);
        const uint32_t stride = (tbw * 64u) >> ws, bw = (1u << ws) / (like32 ? 8u : 4u), bh = (1u << hs) / (like32 ? 4u : 8u);
        for (uint32_t y = 0; y < h; y += bh)
            for (uint32_t x = 0; x < w; x += bw)
            {
                const uint32_t bx = (x & ((1u << ws) - 1u)) / bw, by = (y & ((1u << hs) - 1u)) / bh;
                const uint32_t block = tbp + ((y >> hs) * stride + (x >> ws)) * 32u + (like32 ? t32[by][bx] : t16[by][bx]);
                hash = mix(hash, hashBytes(m_vram + (block % 16384u) * 256u, 256u));
            }
        return hash;
    }

    // Making a texture takes the driver ten times longer than filling it, and turning around can ask for a thousand in
    // a second. Those no longer used are filled again, and a few are made ahead at each picture.
    unsigned spare(uint32_t w, uint32_t h)
    {
        Spares &spares = m_spares[uint64_t(w) << 32 | h];
        ++spares.asked;
        if (spares.free.empty() && std::exchange(m_sought, m_frame) != m_frame)
            forgetTextures(true);
        if (spares.free.empty())
            return texture(kGlRgba8, int(w), int(h), false);
        const unsigned tex = spares.free.back();
        spares.free.pop_back();
        m_spareBytes -= uint64_t(w) * h * 4u;
        gl.BindTexture(kGlTexture2D, tex);
        return tex;
    }

    // Those not used for a while; or, to have some to fill again, all of the last pictures in the sizes that ran out:
    // the game keeps loading other pictures to the same places.
    void forgetTextures(bool scarce)
    {
        for (auto it = m_textures.begin(); it != m_textures.end();)
        {
            const Texture &old = it->second;
            // Films make a new picture 25 times a second: kept for long, they filled a small card's memory.
            if (old.tex && old.used + (scarce ? 3u : m_textureBytes > 768ull << 20 || old.bytes >= 1u << 20 ? 30u : 200u) < m_frame && (!scarce || m_spares[old.size].free.size() < 8u))
            {
                m_textureBytes -= old.bytes;
                if (scarce || (old.bytes < 1u << 20 && m_spareBytes < kSpareBytes))
                {
                    m_spares[old.size].free.push_back(old.tex);
                    m_spareBytes += old.bytes;
                }
                else
                    gl.DeleteTextures(1, &old.tex);
                it = m_textures.erase(it);
            }
            else
                ++it;
        }
    }

    void prepareSpares()
    {
        for (int made = 0; made < 2 && m_spareBytes < kSpareBytes / 2; ++made)
        {
            std::pair<const uint64_t, Spares> *most = nullptr; // the size that would run out first
            for (auto &sized : m_spares)
                if (sized.second.asked > 8u && (!most || sized.second.asked * (most->second.free.size() + 1) > most->second.asked * (sized.second.free.size() + 1)))
                    most = &sized;
            const uint32_t w = most ? uint32_t(most->first >> 32) : 0u, h = most ? uint32_t(most->first) : 0u;
            if (!most || most->second.free.size() > most->second.asked / 2u || uint64_t(w) * h * 4u >= 1u << 20)
                return;
            most->second.free.push_back(texture(kGlRgba8, int(w), int(h), false));
            m_spareBytes += uint64_t(w) * h * 4u;
        }
    }

    // Nearly all textures: a block of 16 x 16 or 32 x 16 points at a time, its place looked up once.
    void indexed(uint32_t tbp, uint32_t tbw, uint32_t w, uint32_t h, bool four)
    {
        const uint32_t across = four ? 32u : 16u, size = PS2_GS_VRAM_SIZE;
        for (uint32_t y = 0; y < h; y += 16u)
            for (uint32_t x = 0; x < w; x += across)
            {
                const uint32_t start = four ? GSPSMT4::addrPSMT4(tbp, tbw, x, y) : GSPSMT8::addrPSMT8(tbp, tbw, x, y);
                const uint32_t right = std::min(across, w - x), down = std::min(16u, h - y);
                for (uint32_t v = 0; v < down; ++v)
                {
                    uint32_t *out = &m_pixels[size_t(y + v) * w + x];
                    if (four)
                        for (uint32_t u = 0; u < right; ++u)
                        {
                            const uint32_t at = start + GSPSMT4::columnTable4[v][u];
                            out[u] = m_clut[(m_vram[(at >> 1) % size] >> ((at & 1u) * 4u)) & 15u];
                        }
                    else
                        for (uint32_t u = 0; u < right; ++u)
                            out[u] = m_clut[m_vram[(start + GSPSMT8::columnTable8[v][u]) % size]];
                }
            }
    }

    // The GL texture for the current batch; scaled is set when it is a copy of a render target.
    unsigned batchTexture(bool &scaled)
    {
        scaled = false;
        const GSDrawState &s = m_state;
        const auto &c = s.context;
        const auto &x = c.tex0;
        uint32_t w = uint32_t(std::max<int>(s.textureWidth, 1)), h = uint32_t(std::max<int>(s.textureHeight, 1));
        const bool regionU = (c.clamp & 2u) != 0u, regionV = ((c.clamp >> 2) & 2u) != 0u;
        // Only the part in use: movies sit in a corner of a 1024 x 1024 texture.
        if ((s.prim.fst || s.prim.type == GS_PRIM_SPRITE) && m_uvMin >= 1.0f - 1.0f * (s.prim.type == GS_PRIM_SPRITE))
        {
            w = std::min(w, (uint32_t(m_maxU) + 64u) & ~63u);
            h = std::min(h, (uint32_t(m_maxV) + 64u) & ~63u);
        }
        const bool four = isFourBitIndexedPsm(x.psm), eight = isEightBitIndexedPsm(x.psm);
        const uint64_t palette = four || eight ? hashBytes(reinterpret_cast<const uint8_t *>(m_clut.data()), four ? 64 : 1024) : m_key[8];
        // The game declares textures larger than they are, and other ones lie around them in memory: with those counted
        // in, the same picture looked new nearly every time. How much is really shown is learned for each palette.
        m_partU = m_partV = false;
        if (s.prim.type != GS_PRIM_SPRITE && !m_whole && !regionU && !regionV && w * h > 4096u)
        {
            auto &part = m_parts[mix(mix(palette, uint64_t(w) << 32 | h), uint64_t(x.tbw) << 8 | x.psm)];
            const auto grow = [](uint32_t &known, uint32_t &size, float used)
            {
                const uint32_t step = std::max(size / 8u, 16u);
                known = std::max(known, std::min(size, (uint32_t(used) + 1u + step) / step * step));
                const bool less = known < size;
                size = known;
                return less;
            };
            m_partU = grow(part[0], w, m_usedU);
            m_partV = grow(part[1], h, m_usedV);
        }
        if (regionU)
            w = std::min<uint32_t>(1024u, ((c.clamp & 1u) ? (((c.clamp >> 4) & 0x3FFu) | ((c.clamp >> 14) & 0x3FFu)) : ((c.clamp >> 14) & 0x3FFu)) + 1u);
        if (regionV)
            h = std::min<uint32_t>(1024u, (((c.clamp >> 2) & 1u) ? (((c.clamp >> 24) & 0x3FFu) | ((c.clamp >> 34) & 0x3FFu)) : ((c.clamp >> 34) & 0x3FFu)) + 1u);

        // One declared past the end of the memory would go on with the picture on screen: never what is shown.
        std::bitset<kPages> need;
        eachPage(x.tbp0, x.tbw, x.psm, 0, 0, w - 1, h - 1, [&](uint32_t p) { need[p] = p >= x.tbp0 / 32u && (stale(p, readsTopByteOnly(x.psm)) || (m_early[p] == m_ver[p] && holder(p))); }); // copied early: the sharp picture is still the one to use
        if (need.any())
        {
            if ((x.psm == GS_PSM_CT32 || x.psm == GS_PSM_CT24) && x.tbp0 % 32u == 0u)
                for (auto &held : m_targets)
                    if (!held->depth && held->fbp == x.tbp0 / 32u && held->fbw == x.tbw && (held->psm == GS_PSM_CT32 || held->psm == GS_PSM_CT24))
                    {
                        Target &t = *held;
                        ensure(t, {0, 0, int(w) - 1, int(h) - 1});
                        if (m_copyW != t.w || m_copyH != t.h)
                        {
                            catchUp();
                            for (unsigned copy : {m_copy, m_copyMid[0], m_copyMid[1], m_copyMid[2], m_copyMid[3]})
                                if (copy)
                                    drop(copy);
                            m_copy = texture(kGlRgba16f, (m_copyW = t.w) * S, (m_copyH = t.h) * S, true);
                            for (unsigned &copy : m_copyMid)
                                copy = m_between ? texture(kGlRgba16f, t.w * S, t.h * S, true) : 0u;
                        }
                        const int cw = std::min<int>(w, t.w) * S, ch = std::min<int>(h, t.h) * S;
                        each([this, &t, cw, ch](size_t i)
                             {
                                 const unsigned copy = i ? m_copyMid[i - 1] : m_copy;
                                 bindFbo(copy, 0);
                                 const unsigned into = m_fbos[uint64_t(copy) << 32];
                                 bindFbo(t.at(i), 0);
                                 gl.BindFramebuffer(0x8CA9, into); // draw side
                                 gl.Disable(kGlScissorTest);
                                 gl.BlitFramebuffer(0, 0, cw, ch, 0, 0, cw, ch, 0x4000, 0x2600);
                                 gl.Enable(kGlScissorTest); });
                        scaled = true;
                        n.odd |= 1u;
                        return m_copy;
                    }
            n.odd |= 2u;
            m_why = "a texture";
            fetchPages(need);
        }

        uint64_t newest = 0;
        eachPage(x.tbp0, x.tbw, x.psm, 0, 0, w - 1, h - 1, [&](uint32_t p) { newest = std::max(newest, m_texVer[p]); });
        const uint64_t shape = mix(mix(m_key[6] & 0xFFFFFFFFull, uint64_t(w) << 32 | h), 7u);
        Content &content = m_contents[shape];
        if (content.version != newest)
            content = {newest, contentHash(x.tbp0, x.tbw, x.psm, w, h)};
        const uint64_t id = mix(mix(mix(content.hash, (uint64_t(w) << 32 | h) + x.psm * 65536ull), palette), x.tbw);
        Texture &out = m_textures[id];
        out.used = m_frame;
        if (out.tex)
            return out.tex;
        const double start = nowMs();
        m_pixels.resize(size_t(w) * h);
        const auto read = m_read[x.psm & 63u];
        if (x.psm == GS_PSM_T8 || x.psm == GS_PSM_T4)
            indexed(x.tbp0, x.tbw, w, h, x.psm == GS_PSM_T4);
        else
        for (uint32_t v = 0; v < h; ++v)
            for (uint32_t u = 0; u < w; ++u)
            {
                const uint32_t raw = read(m_vram, x.tbp0, x.tbw, u, v);
                m_pixels[size_t(v) * w + u] = four || eight ? m_clut[raw & 255u]
                                              : x.psm == GS_PSM_CT32 || x.psm == GS_PSM_CT24 ? applyTexa(s.texa, x.psm, raw)
                                              : x.psm == GS_PSM_CT16 || x.psm == GS_PSM_CT16S ? applyTexa(s.texa, x.psm, Rgba5551ToRgba8888(static_cast<u16>(raw)))
                                                                                             : raw;
            }
        out.tex = spare(w, h);
        out.size = uint64_t(w) << 32 | h;
        gl.TexSubImage2D(kGlTexture2D, 0, 0, 0, int(w), int(h), kGlRgba, kGlByte, m_pixels.data());
        out.bytes = uint64_t(w) * h * 4u;
        m_textureBytes += out.bytes;
        ++n.textures;
        n.textureMs += nowMs() - start;
        return out.tex;
    }

    // A 16-colour picture whose palette is one colour at any strength, from clear to solid, is a set of letters.
    void findLetters(float (&out)[4]) const
    {
        static const bool on = !std::getenv("PS2X_HD_TEXT") || std::atoi(std::getenv("PS2X_HD_TEXT")) != 0;
        const auto part = [&](int i, int k) { return float(m_clut[i] >> (8 * k) & 255u); };
        int best = 0, levels = 0;
        bool clear = false;
        for (int i = 0; i < 16; ++i)
        {
            clear |= part(i, 3) == 0.0f;
            if ((part(i, 0) + part(i, 1) + part(i, 2)) * part(i, 3) > (part(best, 0) + part(best, 1) + part(best, 2)) * part(best, 3))
                best = i;
        }
        const float top = part(best, 3), r = part(best, 0), g = part(best, 1), b = part(best, 2), size = r * r + g * g + b * b;
        if (!on || !clear || top < 64.0f || size < 64.0f * 64.0f)
            return;
        for (int i = 0; i < 16; ++i)
        {
            const float a = part(i, 3), k = (part(i, 0) * r + part(i, 1) * g + part(i, 2) * b) / size;
            if (a > 0.0f && (std::fabs(part(i, 0) - k * r) > 8.0f || std::fabs(part(i, 1) - k * g) > 8.0f || std::fabs(part(i, 2) - k * b) > 8.0f || k > 1.05f || a > top + 2.0f))
                return;
            levels += k > 0.5f && a > 0.0f && a < top;
        }
        if (levels >= 4)
            out[0] = top, out[1] = r, out[2] = g, out[3] = b;
    }

    // siren's red water moves its picture's green into the alpha of the depth buffer's pages, one page after another,
    // seen as 16-bit pixels: columns 0-7 go to 8-15, and so on, and the mask keeps all but the top byte.
    bool copiesGreenToAlpha() const
    {
        const GSDrawState &s = m_state;
        const auto &c = s.context;
        const auto &x = c.tex0;
        const bool copies = c.alpha == 0x8000000064ull || !s.prim.abe; // (source - destination) * 1 + destination
        const bool passes = (c.test & 0xC001u) == 0u || (c.test & 0xF00Fu) == 0x1001u; // all, or colour only
        if (m_verts.size() != 24u || s.prim.type != GS_PRIM_SPRITE || !s.prim.tme || !s.prim.fst || s.prim.fge || s.linearFilter || !copies || !passes ||
            c.frame.psm != GS_PSM_CT16 || x.psm != GS_PSM_CT16 || c.frame.fbmsk != 0x3FFFu || c.frame.fbw != 1u || x.tbw != 1u || x.tbp0 % 32u ||
            (c.fba & 1u) || (!c.zbuf.zmask && !(c.test & 1u)) || ((c.test >> 17) & 3u) != 1u || (c.test >> 14 & 1u) || c.clamp ||
            c.scissor.x0 || c.scissor.y0 || c.scissor.x1 < 63 || c.scissor.y1 < 63 ||
            !x.tcc || x.tfx > 1u || s.texa.ta0 >= 128u || s.texa.ta1 < 128u || s.texa.aem)
            return false;
        for (int i = 0; i < 24; ++i)
        {
            const Vertex &v = m_verts[i];
            const int k = i % 6;
            const float right = k == 1 || k >= 4 ? 8.0f : 0.0f, bottom = k == 2 || k == 3 || k == 5 ? 64.0f : 0.0f, u = float(i / 6 * 16) + right;
            if (std::fabs(v.x - u - 8.0f) > 0.01f || std::fabs(v.y - bottom) > 0.01f || std::fabs(v.s - u) > 0.51f || std::fabs(v.t - bottom) > 0.51f)
                return false;
            for (int j = 0; j < 4 && x.tfx == 0u; ++j)
                if (v.col[j] != 128u)
                    return false;
        }
        return true;
    }

    // Done in local memory, where the top byte of a depth page always is: drawn, each page would wait for the card twice.
    bool copyGreenToAlpha(uint32_t from, uint32_t to)
    {
        from %= kPages, to %= kPages;
        bool shared = false; // a target with an alpha of its own
        for (auto &t : m_targets)
            shared |= t->ver[to] == m_ver[to] && !is24(t->psm);
        if (from == to || (shared && m_vramVer[to] != m_ver[to]))
            return false;
        if (stale(from, false))
        {
            std::bitset<kPages> need;
            need[from] = true;
            m_why = "green to alpha";
            fetchPages(need); // brings the pages that follow, too
        }
        const uint32_t *in = reinterpret_cast<const uint32_t *>(m_vram + from * 8192u);
        uint32_t *out = reinterpret_cast<uint32_t *>(m_vram + to * 8192u);
        for (int i = 0; i < 2048; ++i)
            out[i] = (out[i] & 0xFFFFFFu) | (in[i] & 0xFF00u) << 16;
        m_solidMask[to] &= 0xFFFFFFu;
        m_texVer[to] = ++m_clock;
        if (shared)
            m_ver[to] = m_vramVer[to] = m_clock;
        return true;
    }

    static float across(const Vertex &v, bool fst) { return fst || !(v.q > 0.0f) ? v.s : v.s / v.q; }
    static float down(const Vertex &v, bool fst) { return fst || !(v.q > 0.0f) ? v.t : v.t / v.q; }

    // The game makes 25 pictures a second. The same drawing goes to two or more other sets of surfaces, with every
    // triangle part of the way from where it was in the picture before: 60 evenly spaced moments a second. A triangle is known by its place in the
    // drawing order and the part of the texture it shows.
    void between(const GSDrawState &s, uint32_t fbp)
    {
        if ((fbp == m_shownFbp[0] || fbp == m_shownFbp[1]) && fbp != m_drawnFbp) // the next picture starts
        {
            m_drawnFbp = fbp;
            m_past.swap(m_now), m_pastHash.swap(m_nowHash);
            m_now.clear(), m_nowHash.clear();
            m_follow = 0;
            ++m_picture;
            m_placed = 0;
            m_pastHead.assign(1u << 14, -1);
            m_pastNext.resize(m_pastHash.size());
            for (int i = int(m_pastHash.size()) - 1; i >= 0; --i)
                m_pastNext[i] = std::exchange(m_pastHead[m_pastHash[i] & 0x3FFFu], i);
            static const bool stats = std::getenv("PS2X_HD_STATS") != nullptr;
            if (stats && m_frame % 50u < 2u)
                std::fprintf(stderr, "[between] %zu triangles, %u followed, %u joined, %u not\n", m_pastHash.size(), m_followed[0], m_followed[1], m_followed[2]);
            m_followed = {};
            plan();
        }
        m_midVerts.clear();
        for (size_t i = 0; i < m_phases.size(); ++i)
            m_midVerts.insert(m_midVerts.end(), m_verts.begin(), m_verts.end());
        if (s.prim.type != GS_PRIM_TRIANGLE && s.prim.type != GS_PRIM_TRISTRIP && s.prim.type != GS_PRIM_TRIFAN)
            return;
        const bool fst = s.prim.fst || !s.prim.tme;
        const uint64_t kind = uint64_t(s.prim.tme) | uint64_t(s.prim.fst) << 1 | uint64_t(s.prim.abe) << 2 | uint64_t(s.textureWidth) << 8 | uint64_t(s.textureHeight) << 24;
        m_lost.clear();
        const auto same = [&](const Vertex *a, const Vertex *b)
        {
            for (int k = 0; k < 3 && s.prim.tme; ++k)
                if (std::fabs(across(a[k], fst) - across(b[k], fst)) > 0.002f || std::fabs(down(a[k], fst) - down(b[k], fst)) > 0.002f)
                    return false;
            return true;
        };
        for (size_t at = 0; at + 2 < m_verts.size(); at += 3)
        {
            const Vertex *v = &m_verts[at];
            uint64_t hash = mix(kind, 1u);
            for (int k = 0; k < 3 && s.prim.tme; ++k)
                hash = mix(hash, uint64_t(uint32_t(_mm_cvtss_si32(_mm_set_ss(across(v[k], fst) * 256.0f)))) << 32 | uint32_t(_mm_cvtss_si32(_mm_set_ss(down(v[k], fst) * 256.0f))));
            m_now.insert(m_now.end(), v, v + 3);
            m_nowHash.push_back(hash);
            int found = -1;
            if (m_follow < m_pastHash.size() && (m_pastHash[m_follow] == hash || (s.prim.tme && same(v, &m_past[m_follow * 3]))))
                found = int(m_follow);
            else if (!m_pastHash.empty())
            {
                int tries = 0;
                for (int i = m_pastHead[hash & 0x3FFFu]; i >= 0 && tries < 256; i = m_pastNext[i], ++tries)
                    if (m_pastHash[i] == hash && (found < 0 || std::abs(i - int(m_follow)) < std::abs(found - int(m_follow))))
                        found = i;
            }
            bool good = found >= 0;
            Place mid[3];
            for (int k = 0; k < 3 && good; ++k)
            {
                const Vertex &a = m_past[size_t(found) * 3 + k], &b = v[k];
                good = std::fabs(a.x - b.x) < 96.0f && std::fabs(a.y - b.y) < 96.0f;
                const float ratio = !fst && a.q > 0.0f && b.q > 0.0f ? a.q / b.q : 1.0f;
                good &= ratio > 0.43f && ratio < 2.33f;
                mid[k] = {b.x, b.y, b.z, m_picture, a.x - b.x, a.y - b.y, a.z - b.z, ratio};
            }
            if (found >= 0)
                m_follow = size_t(found) + 1;
            else
                ++m_follow;
            if (good)
            {
                for (int k = 0; k < 3; ++k)
                    move(at + k, fst, &mid[k]);
                ++m_followed[0];
            }
            else
                m_lost.push_back(at);
        }
        // A new triangle touching known ones moves with them, or a crack would open.
        for (size_t at : m_lost)
        {
            bool joined = false;
            for (size_t k = at; k < at + 3; ++k)
                joined |= move(k, fst, nullptr);
            ++m_followed[joined ? 1 : 2];
        }
    }

    // The moments of the picture starting now.
    void plan()
    {
        catchUp();
        const size_t had = m_phases.size();
        m_phases.clear();
        if (m_ticks < 2u || m_ticks > 5u) // 50 a second already, or nothing moving
        {
            m_nextPhase = m_step;
            return;
        }
        m_step = std::fabs(m_lasts - 0.04) < 0.0015 ? 5.0f / 12.0f : float(std::clamp(1.0 / 60.0 / m_lasts, 0.25, 0.5));
        for (; m_nextPhase < 1.001f && m_phases.size() < 4u; m_nextPhase += m_step)
            m_phases.push_back(std::min(m_nextPhase, 1.0f));
        m_nextPhase = std::clamp(m_nextPhase - 1.0f, 0.01f, m_step);
        for (size_t i = had; i < m_phases.size(); ++i) // not drawn for the picture before
            for (auto &t : m_targets)
            {
                if (!t->mid[i])
                    t->mid[i] = texture(t->depth ? kGlDepth32f : kGlRgba16f, t->w * S, t->h * S, !t->depth);
                const auto bind = [&](unsigned tex) { bindFbo(t->depth ? 0 : tex, t->depth ? tex : 0); };
                bind(t->mid[i]);
                const unsigned into = m_fbos[t->depth ? uint64_t(t->mid[i]) : uint64_t(t->mid[i]) << 32];
                bind(t->tex);
                gl.BindFramebuffer(0x8CA9, into); // draw side
                gl.Disable(kGlScissorTest);
                gl.ColorMask(1, 1, 1, 1);
                gl.DepthMask(1);
                gl.BlitFramebuffer(0, 0, t->w * S, t->h * S, 0, 0, t->w * S, t->h * S, t->depth ? 0x100 : 0x4000, 0x2600);
                gl.Enable(kGlScissorTest);
            }
    }

    // The game draws a surface several times over, light after colour, and keeps what is at the same depth: a point
    // goes to one place only, the first found for it.
    bool move(size_t at, bool fst, const Place *to)
    {
        const Vertex &v = m_verts[at];
        if (m_places.empty())
            m_places.resize(1u << 17);
        uint32_t bits[3];
        std::memcpy(bits, &v, sizeof(bits));
        size_t i = size_t(mix(mix(bits[0], bits[1]), bits[2])) & (m_places.size() - 1);
        while (m_places[i].picture == m_picture && !(m_places[i].x == v.x && m_places[i].y == v.y && m_places[i].z == v.z))
            i = (i + 1) & (m_places.size() - 1);
        Place &place = m_places[i];
        const bool known = place.picture == m_picture;
        if (!known)
        {
            if (m_placed > m_places.size() / 2)
                return false;
            ++m_placed;
            place = to ? *to : Place{v.x, v.y, v.z, m_picture, 0.0f, 0.0f, 0.0f, 1.0f};
        }
        for (size_t i = 0; i < m_phases.size(); ++i)
        {
            Vertex &o = m_midVerts[i * m_verts.size() + at];
            const float f = m_phases[i], all = 1.0f - f + f * place.ratio, back = (1.0f - f) / all; // even in space, not on the screen
            o.x += place.dx * back, o.y += place.dy * back, o.z += place.dz * back;
            if (!fst)
                o.q *= place.ratio / all, o.s *= place.ratio / all, o.t *= place.ratio / all;
        }
        return known;
    }

    // Does it on the real surfaces (0) now, and on those of each moment (1...) later, one moment after the other: going
    // from one surface to another for each drawing took most of the card's time.
    template <typename F>
    void each(F &&work)
    {
        work(size_t(0));
        if (!m_phases.empty())
            m_later.emplace_back(std::forward<F>(work));
    }

    void catchUp()
    {
        for (size_t i = 1; i <= m_phases.size() && !m_later.empty(); ++i)
            for (auto &work : m_later)
                work(i);
        m_later.clear();
    }

    void drawBatch()
    {
        const GSDrawState &s = m_state;
        const auto &c = s.context;
        if (m_between)
        {
            between(s, c.frame.fbp);
            for (const Vertex &v : m_midVerts) // the part of the surface both take
            {
                m_box.x0 = std::min(m_box.x0, int(std::floor(std::max(v.x, -8192.0f)))), m_box.x1 = std::max(m_box.x1, int(std::ceil(std::min(v.x, 8192.0f))));
                m_box.y0 = std::min(m_box.y0, int(std::floor(std::max(v.y, -8192.0f)))), m_box.y1 = std::max(m_box.y1, int(std::ceil(std::min(v.y, 8192.0f))));
            }
        }
        const Box area{std::max<int>(m_box.x0, c.scissor.x0), std::max<int>(m_box.y0, c.scissor.y0), std::min<int>(m_box.x1, c.scissor.x1), std::min<int>(m_box.y1, c.scissor.y1)};
        const uint32_t ztst = (c.test >> 17) & 3u;
        if (area.x0 > area.x1 || area.y0 > area.y1 || ztst == 0u)
            return;
        if (copiesGreenToAlpha() && copyGreenToAlpha(c.tex0.tbp0 / 32u, c.frame.fbp))
            return;
        bool scaled = false;
        const unsigned tex = s.prim.tme ? batchTexture(scaled) : 0u;
        const uint32_t fbw = std::max(c.frame.fbw, 1u);
        float letters[4] = {};
        if (tex && !scaled && s.prim.type == GS_PRIM_SPRITE && s.prim.abe && c.tex0.tcc && isFourBitIndexedPsm(c.tex0.psm))
            findLetters(letters);

        // Alpha test, as passes over the same vertices: who is kept, and what they write.
        struct Pass
        {
            int test;
            bool invert, rgb, alpha, depth;
        } passes[2];
        int count = 1;
        passes[0] = {1, false, true, true, true};
        if (c.test & 1u)
        {
            const int atst = int((c.test >> 1) & 7u), fail = int((c.test >> 12) & 3u);
            const Pass failed{atst == 0 ? 1 : atst, atst != 0, fail == 1 || fail == 3, fail == 1, fail == 2};
            passes[0].test = atst;
            if (atst == 0)
                passes[0] = failed;
            else if (atst != 1 && fail != 0)
                passes[count++] = failed;
            if (atst == 0 && fail == 0)
                return;
        }
        if ((c.test >> 14) & 1u)
            n.odd |= 4u; // destination alpha test: not done
        const bool writesDepth = !c.zbuf.zmask;
        const bool usesDepth = ztst != 1u || writesDepth;

        Target &color = target(false, c.frame.fbp, fbw, c.frame.psm, area.y1 + 1);
        Target *depth = usesDepth ? &target(true, c.zbuf.zbp, fbw, c.zbuf.psm, color.h) : nullptr;
        ensure(color, area);
        if (depth)
            ensure(*depth, area);

        // Blending: (A - B) * C + D, as a factor for the source and one for the destination.
        float ks = 9.0f, kd = 5.0f, source = -99.0f; // 1 and 0, unused
        unsigned sf = kGlOne, df = kGlZero;
        bool additive = false, over = false;
        const uint32_t A = c.alpha & 3u, B = (c.alpha >> 2) & 3u, C = (c.alpha >> 4) & 3u, D = (c.alpha >> 6) & 3u;
        if (s.prim.abe)
        {
            const int s1 = int(A == 0u) - int(B == 0u), s0 = D == 0u, d1 = int(A == 1u) - int(B == 1u), d0 = D == 1u;
            source = 0.0f;
            additive = d0 == 1 && d1 >= 0 && s1 >= 0;
            over = !(s1 == 1 && d1 == -1 && s0 == 0 && d0 == 1) && !(d0 == 0 && d1 == 0);
            if (C == 1u)
            {
                // The factor is the destination's own alpha.
                ks = float((s1 == 0 ? s0 : s1 < 0 && s0 == 0 ? -1 : 1) + 1) * 4.0f + 1.0f;
                sf = s1 == 0 ? kGlOne : s0 == 0 ? kGlDstAlpha : s1 < 0 ? kGlOneMinusDstAlpha : kGlOne;
                df = d1 == 0 ? (d0 ? kGlOne : kGlZero) : d0 == 0 ? kGlDstAlpha : d1 < 0 ? kGlOneMinusDstAlpha : kGlOne;
                if ((s1 > 0 && s0) || (d1 != 0 && d1 > 0 && d0) || (d1 < 0 && !d0))
                    n.odd |= 8u;
            }
            else
            {
                ks = float((s0 + 1) * 4 + s1 + 1);
                kd = float((d0 + 1) * 4 + d1 + 1);
                df = kGlSrc1Color;
            }
        }
        Box &bright = color.over;
        if (s.prim.abe && bright.x0 <= area.x1 && bright.x1 >= area.x0 && bright.y0 <= area.y1 && bright.y1 >= area.y0 && !additive && !(A == 2u && B == 2u))
        {
            // The PS2 stops at white after each primitive; do the same before mixing with what is there. All of the
            // bright part at once, so that the next drawings find nothing left to do.
            each([this, &color, box = bright](size_t i)
                 {
                     bindFbo(color.at(i), 0);
                     gl.Viewport(0, 0, color.w * S, color.h * S);
                     gl.Scissor(box.x0 * S, box.y0 * S, (box.x1 - box.x0 + 1) * S, (box.y1 - box.y0 + 1) * S);
                     gl.ColorMask(1, 1, 1, 0);
                     gl.Disable(kGlDepthTest);
                     gl.Enable(kGlBlend);
                     gl.BlendFuncSeparate(kGlOne, kGlOne, kGlOne, kGlOne);
                     gl.BlendEquationSeparate(kGlMin, kGlMin);
                     quad(0, {0, 0, 1, 1}, {0, 0, 1, 1}, 4, 1.0f);
                     gl.BlendEquationSeparate(kGlMax, kGlMax);
                     quad(0, {0, 0, 1, 1}, {0, 0, 1, 1}, 4, 0.0f); });
            bright = {1 << 30, 1 << 30, -1, -1};
            ++n.clamps;
        }

        const GLsize bytes = GLsize(m_verts.size() * sizeof(Vertex));
        if (m_offset + bytes * 5 > kBufferBytes)
            catchUp();
        gl.BindVertexArray(m_vao);
        gl.BindBuffer(kGlArrayBuffer, m_vbo);
        if (m_offset + bytes * 5 > kBufferBytes)
        {
            gl.BufferData(kGlArrayBuffer, kBufferBytes, nullptr, kGlStreamDraw);
            m_offset = 0;
        }
        gl.BufferSubData(kGlArrayBuffer, m_offset, bytes, m_verts.data());
        if (!m_phases.empty())
            gl.BufferSubData(kGlArrayBuffer, m_offset + bytes, bytes * GLsize(m_phases.size()), m_midVerts.data());
        const uint32_t mask = c.frame.fbmsk;
        const bool alphaWrites = (mask >> 24) != 0xFFu && !is24(c.frame.psm);
        const bool target24 = scaled && c.tex0.psm == GS_PSM_CT24;
        // The card's own filter reads past the edge of a target. A picture that repeats there has to start again at its
        // first texel: siren draws the clouds of its last sky this way.
        const bool wraps = scaled && s.prim.type == GS_PRIM_SPRITE && (m_uvMin < -1.0f || m_maxU > float(s.textureWidth) + 1.0f || m_maxV > float(s.textureHeight) + 1.0f);
        struct Ready
        {
            std::array<float, 36> u;
            bool colors[4], depth;
        } ready[2];
        for (int i = 0; i < count; ++i)
        {
            const Pass &p = passes[i];
            ready[i].u = {
                2.0f / color.w, 2.0f / color.h, 0, 0,
                float(s.textureWidth), float(s.textureHeight), s.prim.fst ? 1.0f : 0.0f, s.linearFilter ? (wraps ? 2.0f : 1.0f) : 0.0f,
                m_partU ? 1.0f : float(c.clamp & 3u), m_partV ? 1.0f : float((c.clamp >> 2) & 3u), float(c.tex0.tfx), c.tex0.tcc ? 1.0f : 0.0f,
                float((c.clamp >> 4) & 0x3FFu), float((c.clamp >> 14) & 0x3FFu), float((c.clamp >> 24) & 0x3FFu), float((c.clamp >> 34) & 0x3FFu),
                float(s.fogR), float(s.fogG), float(s.fogB), s.prim.fge ? 1.0f : 0.0f,
                float(p.test), float((c.test >> 4) & 255u), p.invert ? 1.0f : 0.0f, ((c.fba & 1u) ? 1.0f : 0.0f) + (target24 ? 2.0f : 0.0f),
                ks, kd, source, s.prim.abe && C == 2u ? float((c.alpha >> 32) & 255u) : -1.0f,
                s.prim.tme ? 1.0f : 0.0f, scaled ? float(S) : 0.0f, float(s.texa.ta0), s.prim.abe && s.pabe ? 1.0f : 0.0f,
                letters[0], letters[1], letters[2], letters[3]};
            const bool colors[4] = {p.rgb && (mask & 0xFFu) != 0xFFu, p.rgb && (mask >> 8 & 0xFFu) != 0xFFu, p.rgb && (mask >> 16 & 0xFFu) != 0xFFu, p.alpha && alphaWrites};
            std::copy(colors, colors + 4, ready[i].colors);
            ready[i].depth = p.depth && writesDepth;
        }
        const int first = int(m_offset / GLsize(sizeof(Vertex))), many = int(m_verts.size());
        each([this, &color, depth, area, blends = bool(s.prim.abe), sf, df, ztst, tex, scaled, ready0 = ready[0], ready1 = ready[1], count, first, many](size_t at)
             {
                 bindFbo(color.at(at), depth ? depth->at(at) : 0u);
                 gl.Viewport(0, 0, color.w * S, color.h * S);
                 gl.Scissor(area.x0 * S, area.y0 * S, (area.x1 - area.x0 + 1) * S, (area.y1 - area.y0 + 1) * S);
                 if (blends)
                 {
                     gl.Enable(kGlBlend);
                     gl.BlendEquationSeparate(kGlAdd, kGlAdd);
                     gl.BlendFuncSeparate(sf, df, kGlOne, kGlZero);
                 }
                 else
                     gl.Disable(kGlBlend);
                 if (depth)
                 {
                     gl.Enable(kGlDepthTest);
                     gl.DepthFunc(ztst == 1u ? kGlAlways : ztst == 2u ? kGlGequal : kGlGreater);
                 }
                 else
                     gl.Disable(kGlDepthTest);
                 gl.BindVertexArray(m_vao);
                 gl.UseProgram(m_program);
                 gl.BindTexture(kGlTexture2D, scaled && at ? m_copyMid[at - 1] : tex); // also when there is none: the surface drawn on must never stay bound
                 for (int i = 0; i < count; ++i)
                 {
                     const Ready &r = i ? ready1 : ready0;
                     gl.Uniform4fv(m_uniform, 9, r.u.data());
                     gl.ColorMask(r.colors[0], r.colors[1], r.colors[2], r.colors[3]);
                     gl.DepthMask(r.depth);
                     gl.DrawArrays(kGlTriangles, first + many * int(at), many);
                 } });
        m_offset += bytes * GLsize(1 + m_phases.size());
        ++n.draws;
        n.vertices += unsigned(m_verts.size());
        if (over)
            bright = {std::min(bright.x0, area.x0), std::min(bright.y0, area.y0), std::max(bright.x1, area.x1), std::max(bright.y1, area.y1)};
        eachTargetPage(color, area, [&](uint32_t p, int, int, int, int) { color.ver[p] = m_ver[p] = m_texVer[p] = ++m_clock; });
        if (depth && writesDepth && (passes[0].depth || count > 1))
            eachTargetPage(*depth, area, [&](uint32_t p, int, int, int, int) { depth->ver[p] = m_ver[p] = m_texVer[p] = ++m_clock; });
    }
};

namespace
{
    bool hdWorks()
    {
        try
        {
            GSHdRenderer::check();
            return true;
        }
        catch (const std::exception &error)
        {
            std::fprintf(stderr, "[hd] this way of drawing does not work here: %s\n", error.what());
            return false;
        }
    }
}
