#include "headlights.hpp"
#include "arms.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>

namespace fz {
namespace {
constexpr int shadowSize=512;
constexpr float reach=60.f;
constexpr char depthVertex[]=R"(#version 330 core
layout(location=0) in vec3 position;
uniform mat4 lightTransform,worldFromModel;
uniform bool hasModel;
void main(){
    vec4 world=hasModel?worldFromModel*vec4(position,1.):vec4(position,1.);
    gl_Position=lightTransform*world;
}
)";
constexpr char depthFragment[]=R"(#version 330 core
void main(){}
)";
constexpr char vertex[]=R"(#version 330 core
layout(location=0) in vec3 position;
layout(location=1) in vec3 color;
layout(location=2) in vec2 uv;
layout(location=3) in float kind;
layout(location=4) in float tile;
layout(location=5) in vec3 normal;
uniform bool litTerrain;
uniform vec4 sun;
uniform float solarAmbient;
uniform mat4 projection,lightTransform,worldFromModel;
uniform bool hasModel;
out vec3 point,albedo;
out vec2 texcoord;
out vec4 lightClip;
out float eyeDepth;
flat out float textureKind,tileId;
void main(){
    vec4 world=hasModel?worldFromModel*vec4(position,1.):vec4(position,1.);
    gl_Position=projection*world;
    lightClip=lightTransform*world;
    point=world.xyz; eyeDepth=gl_Position.w; albedo=color; texcoord=uv;
    if(litTerrain && dot(normal,normal)>.01){
        float direct=max(0.,dot(normal,sun.xyz))*sun.w;
        float ambient=solarAmbient+.055*max(0.,normal.y);
        albedo*=vec3(ambient+.32*direct,ambient+.29*direct,ambient+.04+.21*direct);
    }
    textureKind=kind; tileId=tile;
}
)";
constexpr char fragment[]=R"(#version 330 core
in vec3 point,albedo;
in vec2 texcoord;
in vec4 lightClip;
in float eyeDepth;
flat in float textureKind,tileId;
uniform vec3 origin,axis,ambient,tint;
uniform float strength;
uniform vec4 fog;
uniform sampler2D atlas,gameplayAtlas;
uniform bool hasGameplayAtlas;
uniform highp sampler2DShadow shadowMap;
uniform int contactCount;
uniform vec4 centers[16];
uniform vec4 facings[16];
uniform bool receivesContacts;
out vec4 color;

vec4 surface(){
    // Match XR64's WorldVertex material selectors, including emission in alpha.
    if(textureKind>2.5 && textureKind<3.5){
        vec2 tile=vec2(mod(tileId,8.),floor(tileId/8.));
        vec2 uv=(tile*32.+2.5+fract(texcoord)*27.)/256.;
        return textureGrad(atlas,uv,dFdx(texcoord)*27./256.,dFdy(texcoord)*27./256.)*vec4(albedo,1.);
    }
    if(textureKind>1.5 && textureKind<2.5) return texture(atlas,texcoord)*vec4(albedo,1.);
    if(textureKind>.5 && textureKind<1.5)
        return vec4(hasGameplayAtlas ? texture(gameplayAtlas,texcoord).rgb : vec3(1.),0.);
    return vec4(albedo,0.);
}
// Sample above upward-facing receivers as well so shallow ridges soften
// headlight shadows while taller obstacles can still block both samples.
uniform mat4 lightTransform;
float visibility(vec4 clip){
    vec3 sc=clip.xyz/clip.w*.5+.5;
    if(any(lessThanEqual(sc,vec3(0.))) || any(greaterThanEqual(sc,vec3(1.)))) return 1.;
    return texture(shadowMap,vec3(sc.xy,sc.z-.00016));
}
float beam(bool groundReceiver){
    vec3 delta=point-origin;
    float ahead=dot(delta,axis);
    if(ahead<=0. || ahead>=60.) return 0.;
    vec3 right=normalize(vec3(axis.z,0.,-axis.x));
    float side=dot(delta,right),height=dot(delta,cross(axis,right));
    // Two dipped beams share a soft horizon cut-off. The lobes overlap at a distance.
    float width=.38+.31*ahead;
    float angle=abs(abs(side)-.66)/width;
    float horizontal=1.-smoothstep(.38,1.,angle);
    float upper=1.-smoothstep(.08+.015*ahead,.26+.042*ahead,height);
    float lower=smoothstep(-.40-.44*ahead,-.26-.16*ahead,height);
    float falloff=smoothstep(.15,1.35,ahead)*(1.-smoothstep(7.,60.,ahead))/(1.+.014*ahead);
    float direct=horizontal*upper*lower*falloff;
    if(direct<=0.) return 0.;
    float visible=visibility(lightClip);
    if(groundReceiver && visible<1.)
        visible=mix(visible,visibility(lightClip+.20*lightTransform[1]),.85);
    return strength*direct*visible;
}
float contactShade() {
    if(!receivesContacts) return 1.;
    vec3 n=cross(dFdx(point),dFdy(point));
    if(n.y*n.y<.35*dot(n,n)) return 1.;
    float shade=1.;
    for(int i=0;i<contactCount;++i) {
        vec3 delta=point-centers[i].xyz;
        vec4 f=facings[i];
        if(abs(delta.y)>.68 || dot(delta.xz,delta.xz)>dot(f.zw,f.zw)) continue;
        vec2 local=vec2(dot(delta.xz,vec2(f.y,-f.x)),dot(delta.xz,f.xy))/f.zw;
        shade=min(shade,1.-centers[i].w*(1.-smoothstep(.42,1.,dot(local,local))));
    }
    return shade;
}
void main(){
    if(textureKind<2.5 && tileId>.5 && !gl_FrontFacing) discard;
    vec4 paint=surface();
    vec3 face=cross(dFdx(point),dFdy(point));
    bool groundReceiver=receivesContacts && face.y*face.y>.55*dot(face,face);
    float power=strength>0. ? beam(groundReceiver) : 0.;
    vec3 base=textureKind>.5 && textureKind<1.5 ? tint : ambient;
    vec3 lit=paint.rgb*(base+vec3(1.,.89,.71)*power)*contactShade();
    if(paint.a>0.){
        vec3 emitter=pow(max(paint.rgb,vec3(0)),vec3(2.2));
        float peak=max(.02,max(emitter.r,max(emitter.g,emitter.b)));
        lit=pow(pow(max(lit,vec3(0)),vec3(2.2))+emitter*(.85*paint.a/peak),vec3(1./2.2));
    }
    // Apply the same eye-space transmission to ambient, headlights and emissive paint.
    float transmission=floor(clamp(1.-fog.a*max(0.,eyeDepth),0.,1.)*255.)/255.;
    color=vec4(mix(fog.rgb,lit,transmission),1.);
}
)";
GLuint compile(GLenum type,const char* text) {
    GLuint shader=glCreateShader(type);
    ironShaderSource(shader,text); glCompileShader(shader);
    GLint ok{}; glGetShaderiv(shader,GL_COMPILE_STATUS,&ok);
    if(!ok) {
        char log[4096]{}; glGetShaderInfoLog(shader,sizeof(log),nullptr,log);
        glDeleteShader(shader); throw std::runtime_error(std::string("Headlight shader: ")+log);
    }
    return shader;
}
GLuint link(const char* vs,const char* fs) {
    const GLuint v=compile(GL_VERTEX_SHADER,vs);
    GLuint f{};
    try {f=compile(GL_FRAGMENT_SHADER,fs);} catch(...) {glDeleteShader(v); throw;}
    const GLuint program=glCreateProgram(); glAttachShader(program,v); glAttachShader(program,f);
    glLinkProgram(program); glDeleteShader(v); glDeleteShader(f);
    GLint ok{};glGetProgramiv(program,GL_LINK_STATUS,&ok);
    if(!ok) {
        char log[4096]{}; glGetProgramInfoLog(program,sizeof(log),nullptr,log);
        glDeleteProgram(program); throw std::runtime_error(std::string("Headlight program: ")+log);
    }
    return program;
}
avp::Matrix lampProjection(iron::Vec3 p,iron::Vec3 axis) {
    const auto right=iron::Vec3{axis.z,0,-axis.x}*(1.f/std::hypot(axis.x,axis.z));
    const auto up=iron::cross(axis,right);
    const avp::Matrix view{right.x,up.x,axis.x,0,right.y,up.y,axis.y,0,right.z,up.z,axis.z,0,
                          -iron::dot(right,p),-iron::dot(up,p),-iron::dot(axis,p),1};
    constexpr float near=.40f;
    avp::Matrix proj{};
    proj[0]=1.20f; proj[5]=1.7f; proj[10]=(reach+near)/(reach-near); proj[11]=1;
    proj[14]=-2*reach*near/(reach-near);
    return avp::multiply(proj,view);
}
void drawSlices(std::span<const Headlights::Slice> slices,GLint model,GLint hasModel) {
    GLuint bound=0;
    const avp::Matrix* current=nullptr;
    glUniform1i(hasModel,0);
    for(const auto& part:slices) {
        if(!part.count) continue;
        if(bound!=part.vao) {bound=part.vao; glBindVertexArray(bound);}
        if(current!=part.model) {
            if(bool(current)!=bool(part.model)) glUniform1i(hasModel,part.model!=nullptr);
            current=part.model;
            if(current) glUniformMatrix4fv(model,1,GL_FALSE,current->data());
        }
        glDrawArrays(GL_TRIANGLES,part.first,part.count);
    }
}
}
Headlights::Headlights() {
    colorProgram=link(vertex,fragment);
    depthProgram=link(depthVertex,depthFragment);
    projection=glGetUniformLocation(colorProgram,"projection");
    lightProjection=glGetUniformLocation(colorProgram,"lightTransform");
    depthProjection=glGetUniformLocation(depthProgram,"lightTransform");
    drawModel=glGetUniformLocation(colorProgram,"worldFromModel");
    drawHasModel=glGetUniformLocation(colorProgram,"hasModel");
    shadowModel=glGetUniformLocation(depthProgram,"worldFromModel");
    shadowHasModel=glGetUniformLocation(depthProgram,"hasModel");
    origin=glGetUniformLocation(colorProgram,"origin"); axis=glGetUniformLocation(colorProgram,"axis");
    intensity=glGetUniformLocation(colorProgram,"strength"); ambient=glGetUniformLocation(colorProgram,"ambient");
    fog=glGetUniformLocation(colorProgram,"fog"); tint=glGetUniformLocation(colorProgram,"tint");
    hasAtlas=glGetUniformLocation(colorProgram,"hasGameplayAtlas");
    litTerrain=glGetUniformLocation(colorProgram,"litTerrain");
    sun=glGetUniformLocation(colorProgram,"sun"); solarAmbient=glGetUniformLocation(colorProgram,"solarAmbient");
    contactCount=glGetUniformLocation(colorProgram,"contactCount"); centers=glGetUniformLocation(colorProgram,"centers[0]");
    facings=glGetUniformLocation(colorProgram,"facings[0]"); receivesContacts=glGetUniformLocation(colorProgram,"receivesContacts");
    glUseProgram(colorProgram);
    glUniform1i(glGetUniformLocation(colorProgram,"gameplayAtlas"),0);
    glUniform1i(glGetUniformLocation(colorProgram,"atlas"),1);
    glUniform1i(glGetUniformLocation(colorProgram,"shadowMap"),2);
    glGenTextures(1,&shadowTexture); glBindTexture(GL_TEXTURE_2D,shadowTexture);
    glTexImage2D(GL_TEXTURE_2D,0,GL_DEPTH_COMPONENT24,shadowSize,shadowSize,0,GL_DEPTH_COMPONENT,GL_UNSIGNED_INT,nullptr);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_COMPARE_MODE,GL_COMPARE_REF_TO_TEXTURE);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_COMPARE_FUNC,GL_LEQUAL);
    GLint oldDraw{},oldRead{};
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&oldDraw); glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&oldRead);
    glGenFramebuffers(1,&shadowFbo); glBindFramebuffer(GL_FRAMEBUFFER,shadowFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_TEXTURE_2D,shadowTexture,0);
    const GLenum noColor=GL_NONE; glDrawBuffers(1,&noColor); glReadBuffer(GL_NONE);
    const bool ready=glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE;
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER,oldDraw); glBindFramebuffer(GL_READ_FRAMEBUFFER,oldRead);
    if(!ready) throw std::runtime_error("Incomplete headlight depth framebuffer");
}
Headlights::~Headlights() {
    glDeleteFramebuffers(1,&shadowFbo); glDeleteTextures(1,&shadowTexture);
    glDeleteProgram(depthProgram); glDeleteProgram(colorProgram);
}
void Headlights::setContacts(const std::array<Contact,maxContacts>& contacts,int count) {
    std::array<float,maxContacts*4> positions{};
    std::array<float,maxContacts*4> axes{};
    for(int i=0;i<count;++i) {
        std::copy(contacts[i].center.begin(),contacts[i].center.end(),positions.begin()+4*i);
        std::copy(contacts[i].facing.begin(),contacts[i].facing.end(),axes.begin()+4*i);
        std::copy(contacts[i].extent.begin(),contacts[i].extent.end(),axes.begin()+4*i+2);
    }
    glUseProgram(colorProgram);
    glUniform1i(contactCount,count);
    glUniform4fv(centers,count,positions.data());
    glUniform4fv(facings,count,axes.data());
}
void Headlights::setSun(iron::Vec3 direction,float direct,float ambient) {
    glUseProgram(colorProgram);
    glUniform4f(sun,direction.x,direction.y,direction.z,direct); glUniform1f(solarAmbient,ambient);
}
void Headlights::prepare(const iron::MeshFrame& f,const Mesh& t,const Mesh& a) {
    const Slice terrain{t.vao,0,t.count},actors{a.vao,0,a.count};
    prepare(f,std::span(&terrain,1),std::span(&actors,1));
}
void Headlights::draw(const iron::MeshFrame& f,float strength,const Mesh& t,const Mesh& a) {
    const Slice terrain{t.vao,0,t.count},actors{a.vao,0,a.count};
    draw(f,strength,std::span(&terrain,1),std::span(&actors,1));
}
void Headlights::prepare(const iron::MeshFrame& frame,std::span<const Slice> terrain,std::span<const Slice> actors) {
    lampMatrix=lampProjection(frame.lampOrigin,frame.lampAxis);
    GLint target{};
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&target);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER,shadowFbo);
    glViewport(0,0,shadowSize,shadowSize);
    glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE); glDepthFunc(GL_LEQUAL);
    glDisable(GL_CULL_FACE); glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(2.f,3.f);
    glClear(GL_DEPTH_BUFFER_BIT);
    glUseProgram(depthProgram); glUniformMatrix4fv(depthProjection,1,GL_FALSE,lampMatrix.data());
    drawSlices(terrain,shadowModel,shadowHasModel); drawSlices(actors,shadowModel,shadowHasModel);
    glDisable(GL_POLYGON_OFFSET_FILL);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER,target);
}
void Headlights::draw(const iron::MeshFrame& frame,float strength,std::span<const Slice> terrain,std::span<const Slice> actors) {
    glUseProgram(colorProgram);
    glUniformMatrix4fv(projection,1,GL_FALSE,frame.viewProjection.data());
    glUniformMatrix4fv(lightProjection,1,GL_FALSE,lampMatrix.data());
    glUniform3f(origin,frame.lampOrigin.x,frame.lampOrigin.y,frame.lampOrigin.z);
    glUniform3f(axis,frame.lampAxis.x,frame.lampAxis.y,frame.lampAxis.z);
    glUniform1f(intensity,strength);
    glUniform3f(tint,frame.tint.x,frame.tint.y,frame.tint.z);
    glUniform1i(hasAtlas,frame.atlas!=0);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D,frame.atlas);
    glUniform3f(ambient,frame.tint.x*frame.gain,frame.tint.y*frame.gain,frame.tint.z*frame.gain);
    glUniform4f(fog,frame.fog.x,frame.fog.y,frame.fog.z,frame.fogDensity);
    glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D,frame.psxAtlas);
    glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D,shadowTexture);
    glUniform1i(receivesContacts,1); glUniform1i(litTerrain,1); drawSlices(terrain,drawModel,drawHasModel);
    glUniform1i(receivesContacts,0); glUniform1i(litTerrain,0); drawSlices(actors,drawModel,drawHasModel);
}
}
