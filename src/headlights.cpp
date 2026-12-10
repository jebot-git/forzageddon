#include "headlights.hpp"
#include <stdexcept>

namespace fz {
namespace {
constexpr char vertex[]=R"(#version 330 core
layout(location=0) in vec3 position;
layout(location=1) in vec3 color;
layout(location=2) in vec2 uv;
layout(location=3) in float kind;
layout(location=4) in float tile;
uniform mat4 projection;
out vec3 point,albedo;
out vec2 texcoord;
flat out float textureKind,tileId;
void main(){
    gl_Position=projection*vec4(position,1);
    point=position; albedo=color; texcoord=uv; textureKind=kind; tileId=tile;
})";
constexpr char fragment[]=R"(#version 330 core
in vec3 point,albedo;
in vec2 texcoord;
flat in float textureKind,tileId;
uniform vec3 origin,axis;
uniform float strength;
uniform vec3 ambient;
uniform vec4 fog;
uniform sampler2D atlas;
out vec4 light;
void main(){
    vec3 delta=point-origin;
    float ahead=dot(delta.xz,axis.xz);
    if(ahead<0. || ahead>55.) discard;
    float lateral=dot(delta.xz,vec2(axis.z,-axis.x));
    float cone=(abs(lateral)-.68)/(1.25+.27*ahead);
    float vertical=(delta.y+.035*ahead)/(.72+.075*ahead);
    float beam=(1.-smoothstep(.48,1.,cone))*(1.-smoothstep(.35,1.,abs(vertical)));
    float fade=smoothstep(0.,2.,ahead)*(1.-smoothstep(8.,55.,ahead));
    vec3 surface=albedo;
    if(textureKind>2.5 && textureKind<3.5){
        vec2 tile=vec2(mod(tileId,8.),floor(tileId/8.));
        vec2 t=(tile*32.+2.5+fract(texcoord)*27.)/256.;
        surface*=textureGrad(atlas,t,dFdx(texcoord)*27./256.,dFdy(texcoord)*27./256.).rgb;
    }
    float power=beam*fade*strength;
    if(power<.001) discard;
    vec3 illuminated=surface*(ambient+vec3(1.,.88,.66)*power);
    light=vec4(mix(illuminated,fog.rgb,clamp(fog.a*ahead,0.,1.)),1.);

})";
GLuint compile(GLenum type,const char* text) {
    GLuint shader=glCreateShader(type);
    ironShaderSource(shader,text); glCompileShader(shader);
    GLint ok{}; glGetShaderiv(shader,GL_COMPILE_STATUS,&ok);
    if(!ok) {
        char log[1024]{}; glGetShaderInfoLog(shader,sizeof(log),nullptr,log);
        glDeleteShader(shader); throw std::runtime_error(std::string("Headlight shader: ")+log);
    }
    return shader;
}
}
Headlights::Headlights() {
    GLuint vs=compile(GL_VERTEX_SHADER,vertex),fs=compile(GL_FRAGMENT_SHADER,fragment);
    program=glCreateProgram(); glAttachShader(program,vs); glAttachShader(program,fs);
    glLinkProgram(program); glDeleteShader(vs); glDeleteShader(fs);
    GLint ok{};glGetProgramiv(program,GL_LINK_STATUS,&ok);
    if(!ok) throw std::runtime_error("Headlight shader link failed");
    projection=glGetUniformLocation(program,"projection"); origin=glGetUniformLocation(program,"origin");
    axis=glGetUniformLocation(program,"axis"); intensity=glGetUniformLocation(program,"strength");
    ambient=glGetUniformLocation(program,"ambient"); fog=glGetUniformLocation(program,"fog");
    glUseProgram(program); glUniform1i(glGetUniformLocation(program,"atlas"),1);
}
Headlights::~Headlights() {glDeleteProgram(program);}
void Headlights::draw(const iron::MeshFrame& frame,float strength,const iron::MeshRenderer::GpuMesh& terrain,const iron::MeshRenderer::GpuMesh& actors) {
    if(strength<.02f) return;
    glUseProgram(program);
    glUniformMatrix4fv(projection,1,GL_FALSE,frame.viewProjection.data());
    glUniform3f(origin,frame.lampOrigin.x,frame.lampOrigin.y,frame.lampOrigin.z);
    glUniform3f(axis,frame.lampAxis.x,0,frame.lampAxis.z);
    glUniform1f(intensity,strength);
    glUniform3f(ambient,frame.tint.x*frame.gain,frame.tint.y*frame.gain,frame.tint.z*frame.gain);
    glUniform4f(fog,frame.fog.x,frame.fog.y,frame.fog.z,frame.fogDensity);

    glDepthMask(GL_FALSE); glDepthFunc(GL_EQUAL);
    // Road junctions have coplanar strips. Brighten each visible texel once.
    glEnable(GL_BLEND); glBlendEquation(GL_MAX);
    for(const auto* mesh:{&terrain,&actors}) {
        glBindVertexArray(mesh->vao); glDrawArrays(GL_TRIANGLES,0,mesh->count);
    }
    glBlendEquation(GL_FUNC_ADD); glDisable(GL_BLEND); glDepthMask(GL_TRUE); glDepthFunc(GL_LEQUAL);
}
}
