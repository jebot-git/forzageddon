#include "crash_effects.hpp"
#include "materials.hpp"
#include "mayhem.hpp"
#include <algorithm>
#include <array>
#include <cmath>

namespace fz {
namespace {
using iron::Vec3;
using iron::WorldMesh;
constexpr float tau=2*iron::pi;
float saturate(float t) { return std::clamp(t,0.f,1.f); }
float hash(unsigned n) {
    n=(n^(n>>16))*0x45d9f3bu;
    n=(n^(n>>16))*0x45d9f3bu;
    return float((n^(n>>16))>>8)/16777216.f;
}
iron::WorldVertex ember(Vec3 p,Vec3 color) {
    // The lens tile's central emissive texel keeps flame visible through night shading.
    return {p,color,.54f,.52f,3,float(Material::Lamp)};
}
void cloud(WorldMesh& mesh,Vec3 eye,Vec3 center,float radius,unsigned seed,float heat,float age) {
    if(radius<.045f || iron::length(center-eye)<radius*1.25f) return;
    constexpr int sides=7;
    const bool lit=heat>0;
    Vec3 bottom=lit?Vec3{1,.87f+.13f*heat,.64f+.31f*heat}:Vec3{.145f,.125f,.112f};
    Vec3 top=lit?Vec3{.78f,.52f+.28f*heat,.36f+.21f*heat}:Vec3{.40f,.38f,.34f};
    auto surface=[&](Vec3 pos,Vec3 color) {
        Vec3 local=(pos-center)*(1.f/radius);
        float u=.34f*local.x+.27f*local.z+hash(seed)+age*.12f;
        float v=.58f*local.y-.21f*local.z+hash(seed+53)-age*.40f;
        return iron::WorldVertex{pos,color,u,v,3,float(lit?Material::Flame:Material::Smoke)};
    };
    auto low=surface(center+Vec3{0,-radius*.78f,0},bottom);
    auto high=surface(center+Vec3{0,radius,0},top);
    std::array<iron::WorldVertex,sides> lower,upper;
    float phase=tau*hash(seed);
    for(int j=0;j<sides;++j) {
        float a=phase+tau*j/sides,jitter=hash(seed+13*j);
        float r=radius*(.79f+.21f*jitter);
        lower[j]=surface(center+Vec3{r*std::cos(a),radius*(-.30f-.18f*jitter),r*std::sin(a)},
                        bottom*(.74f+.26f*jitter));
        a+=.39f; r*=.89f;
        upper[j]=surface(center+Vec3{r*std::cos(a),radius*(.28f+.24f*jitter),r*std::sin(a)},
                        top*(.61f+.39f*jitter));
    }
    for(int j=0;j<sides;++j) {
        int k=(j+1)%sides;
        mesh.insert(mesh.end(),{low,lower[j],lower[k],lower[j],upper[j],lower[k],
                                lower[k],upper[j],upper[k],upper[j],high,upper[k]});
    }
}
}
void appendExplosion(WorldMesh& mesh,const Explosion& e,Vec3 eye) {
    const float t=e.age,scale=std::clamp(e.radius*.42f,1.3f,3.8f);
    const Vec3 origin{e.x,e.y,e.z};
    const unsigned seed=unsigned(std::abs(e.x)*83)+unsigned(std::abs(e.z)*197)+(e.player?13:71);
    // Stagger the lobes so the leading flash reveals rolling flame, then rising soot.
    for(unsigned i=0;i<9;++i) {
        const float h=hash(seed+7*i),age=t-i*.013f;
        if(age<0) continue;
        float a=tau*(i*.382f+h*.16f);
        Vec3 radial{std::cos(a),0,std::sin(a)};
        float rise=age*(1.9f+.95f*h);
        float spread=1.f-std::exp(-7.f*age);
        Vec3 center=origin+radial*(spread*scale*(i==0?.04f:.24f+.40f*h));
        center.y+=rise+scale*(i==0?.16f:.07f+.12f*h)*spread;
        float fuel=saturate(1-age/(.48f+.31f*h));
        float r=scale*(.44f+.26f*h)*(.18f+.93f*spread)*std::sqrt(fuel);
        if(fuel>.01f) cloud(mesh,eye,center,r,seed+31*i,.10f+.90f*fuel,age);
        if(i%2==0 && age>.16f) {
            float smokeAge=age-.16f;
            float size=scale*(.36f+.13f*h)*saturate(smokeAge*6.f)
                      *saturate((Explosion::duration-t)*3.2f);
            center.y+=.54f+smokeAge*(1.3f+.55f*h);
            center.x+=smokeAge*.57f;
            cloud(mesh,eye,center,size,seed+31*i+5,0,age);
        }
    }
    // Folded bodywork tumbles beyond the bright core. Each shard has two faces
    // with different normals and colors so its rotation reads in either eye.
    for(unsigned i=0;i<6;++i) {
        float a=tau*(float(i)/6.f+.13f*hash(seed+i));
        Vec3 outward{std::cos(a),0,std::sin(a)},side{-outward.z,0,outward.x};
        float impulse=3.3f+2.7f*hash(seed+9*i);
        Vec3 center=origin+outward*(.42f+t*impulse);
        center.y+=t*(4.9f+hash(seed+i+85)*3.1f)-4.9f*t*t;
        float spin=2.f*a+t*(5.f+8.f*hash(seed+i+94));
        float width=(i<2?.53f:.29f)*saturate((Explosion::duration-t)*7.f);
        Vec3 span=side*width;
        Vec3 bent=(outward*std::cos(spin)+Vec3{0,std::sin(spin),0})*(width*.70f);
        Vec3 crease=(outward*(-std::sin(spin))+Vec3{0,std::cos(spin),0})*(width*.21f);
        iron::WorldVertex left{center-span,{.13f,.15f,.17f}},right{center+span,{.24f,.27f,.28f}},
                         edge{center+bent-span*.31f,{.59f,.61f,.61f}},
                         fold{center-bent+crease+span*.43f,{.30f,.24f,.20f}};
        mesh.insert(mesh.end(),{left,right,edge,left,fold,right});
    }
    for(unsigned i=0;i<25;++i) {
        float h=hash(seed+i*11),life=.38f+.77f*h;
        if(t>=life) continue;
        float a=tau*hash(seed+i*17+1);
        Vec3 velocity{std::cos(a)*(3.1f+7.f*h),3.7f+6.6f*hash(seed+i+8),std::sin(a)*(3.1f+7.f*h)};
        Vec3 tip=origin+velocity*t+Vec3{0,-5.7f*t*t,0};
        Vec3 tail=tip-velocity*(.016f+.039f*(1.f-t/life));
        Vec3 side{-.019f*std::sin(a),.017f,.019f*std::cos(a)};
        auto spark=ember(tip,{1,.84f,.39f});
        mesh.insert(mesh.end(),{spark,ember(tail+side,{1,.44f,.06f}),ember(tail-side,{.94f,.21f,.025f})});
    }
}
}
