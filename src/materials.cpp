#include "materials.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace fz {
namespace {
using iron::Vec3;
#include "surface_detail.inc"
Vec3 blend(Vec3 a,Vec3 b,float t) { return a+(b-a)*t; }
float grain(int x,int y,int seed) {
    std::uint32_t h=std::uint32_t(x)*73856093u ^ std::uint32_t(y)*19349663u ^ std::uint32_t(seed)*83492791u;
    h^=h>>16; h*=0x85ebca6bu; h^=h>>13;
    return (h&255)/255.f;
}
// Periodic, smooth noise for the rolling knots of hot gas and soot.
float billow(float x,float y,int frequency,int seed) {
    x*=frequency; y*=frequency;
    int ix=int(std::floor(x)),iy=int(std::floor(y));
    float fx=x-ix,fy=y-iy;
    fx=fx*fx*(3-2*fx); fy=fy*fy*(3-2*fy);
    auto tap=[&](int a,int b){return grain(((ix+a)%frequency+frequency)%frequency,
                                           ((iy+b)%frequency+frequency)%frequency,seed);};
    return std::lerp(std::lerp(tap(0,0),tap(1,0),fx),std::lerp(tap(0,1),tap(1,1),fx),fy);
}
struct Pigment { Vec3 color; float emission{}; };
Pigment texel(Material material,int x,int y,float wet,float snow) {
    const float noise=grain(x,y,int(material)), fleck=noise-.5f;
    const Vec3 white{1,1,1};
    switch(material) {
    case Material::Brick: {
        int row=y/4,col=(x+7*(row%2))%28;
        if(y%4==0 || col%14==0) return {Vec3{.68f,.70f,.68f}*(.96f+.06f*noise)};
        float kiln=.82f+.16f*grain(col/14,row,7)+.12f*fleck;
        return {Vec3{1,.94f,.87f}*kiln};
    }
    case Material::Siding: {
        constexpr float corrugation[]{.65f,.85f,.96f,.86f};
        const bool bolt=y%14==1 && x%7==1;
        return {white*(bolt?.49f:corrugation[x%4]+.08f*fleck)};
    }
    case Material::Plaster: case Material::Concrete:
        return {white*(.90f+.13f*fleck-(y==0?.14f:0)-(noise<.03f?.22f:0))};
    case Material::Glass: case Material::LitGlass: {
        if(x==0||x==27||y==0||y==27||x==13||x==14||y==13) return {{.16f,.21f,.22f}};
        if(x==1||y==1||x==15||y==14) return {{.46f,.49f,.45f}};
        if(material==Material::LitGlass && x>14 && y<13)
            return {Vec3{.99f,.77f,.43f}*(.88f+.10f*noise),.68f};
        const int reflection=(x+(28-y)/2)%24;
        return {blend({.24f,.36f,.42f},{.65f,.75f,.73f},.12f+.47f*y/27.f+(reflection<5?.23f:0))};
    }
    case Material::Paving: {
        const int row=y/14;
        const int col=(x+7*(row%2))%14;
        const float tone=(col==0 || y%14==0)?.78f:.90f+.07f*grain(col/7,row,4);
        return {white*(tone+.055f*fleck)};
    }
    case Material::CityFacade: {
        // A whole bay per tile keeps upper storeys and their sills on one surface.
        if(y==0 || y==1 || (y==6 && x>=5 && x<=22))return {white*.76f};
        if(x>=7 && x<=20 && y>=7 && y<=22){
            if(x==7 || x==20 || y==7 || y==22 || y==17 || x==14)return {{.35f,.38f,.37f}};
            return {blend({.24f,.32f,.35f},{.58f,.70f,.75f},(y-7)/15.f)};
        }
        return {white*(.92f+.07f*fleck)};
    }
    case Material::Shutter:
        if(x<2||x>25||y==0) return {{.26f,.30f,.30f}};
        return {white*((y%3==0?.58f:y%3==1?.84f:.76f)+.05f*fleck)};
    case Material::Door:
        if(x==0||x>25||y>25||y<2) return {{.27f,.32f,.31f}};
        if(x>4&&x<22&&y>16&&y<24) return {{.33f,.47f,.48f}};
        if(x>19&&x<24&&y==12) return {{.88f,.84f,.68f}};
        return {Vec3{.64f,.68f,.61f}*(.87f+.09f*noise)};
    case Material::Steel:
        return {white*((x==0 || y==0?.59f:.87f)+.08f*fleck-((x==2||x==25)&&y%7==1?.22f:0))};
    case Material::Plate:
        return {white*((x+2*y)%7<2?.97f:.72f)+Vec3{0,.01f,.025f}};
    case Material::Bark: {
        const float furrow=barkDetail[y*28+x]/127.f;
        return {white*(.80f+.30f*furrow+.035f*fleck)};
    }
    case Material::Water: {
        float u=x/28.f,v=y/28.f;
        float warp=billow(u,v,3,179);
        float glint=billow(u+.15f*warp,2*v,6,36);
        float pool=billow(2*u,v+.07f*warp,3,71);
        float shimmer=std::max(0.f,glint-.64f)*(.20f+.26f*pool);
        return {white*(.87f+.075f*pool+.045f*glint+shimmer)};
    }
    case Material::Shingle: case Material::Verge: {
        const float cobble=grain(x/2,(y+(x/3)%2)/2,219);
        Vec3 sand=material==Material::Shingle?Vec3{.63f,.66f,.62f}:Vec3{.51f,.51f,.43f};
        float stones=.93f+.13f*fleck+.16f*(cobble-.5f)+(noise>.93f?.07f:0.f);
        if (material==Material::Shingle) stones=.94f+.30f*shingleDetail[y*28+x]/127.f+.035f*fleck;
        return {blend(sand*stones,sand*stones*.71f,wet*.65f)};
    }
    case Material::Leaves: {
        float leaf=billow(x/28.f,y/28.f,7,92);
        return {white*(.80f+.21f*leaf+.065f*fleck)};
    }
    case Material::Twill:
        return {white*(.90f+.07f*float((x+y*2)%7<3)+.025f*fleck)};
    case Material::Plaid: {
        const float weft=(x%14<5?.19f:0.f)+(y%14<5?.22f:0.f);
        return {white*((x%14==7 || y%14==8)?1.f:.92f-weft)};
    }
    case Material::Stripes:
        return {white*((y%14<4?.62f:.97f)+.025f*fleck)};
    case Material::Canvas:
        return {white*(.95f+.025f*((x+y)%2)+.020f*fleck)};
    case Material::Vinyl: {
        const float u=x/28.f,v=y/28.f;
        const float pebble=billow(u,v,7,271),grain=billow(u,v,13,284);
        return {white*(.71f+.26f*pebble+.075f*grain)};
    }
    case Material::BrushedAlloy: {
        const float u=x/28.f,v=y/28.f;
        const float strokes=std::cos(6.283185f*(v*6.f+.13f*billow(u,v,3,382)));
        return {Vec3{.96f,.98f,1.f}*(.85f+.075f*strokes+.08f*billow(u,v,4,383))};
    }
    case Material::Walnut: {
        const float u=x/28.f,v=y/28.f;
        const float figure=billow(u,v,3,427);
        const float rings=.5f+.5f*std::cos(6.283185f*(3.f*v+.32f*std::sin(6.283185f*u)+.36f*figure));
        return {Vec3{1.f,.94f,.81f}*(.68f+.24f*rings+.10f*figure)};
    }
    case Material::Needles: {
        const float cluster=grain(x/3,(y+x%4)/3,7);
        return {white*(.71f+.25f*cluster+.11f*fleck)};
    }
    case Material::Stone:
        return {white*(.73f+.23f*grain((x+y/4)/5,y/3,63)+.14f*fleck)};
    case Material::Lamp:
        if(x<2||x>25||y<3||y>24) return {{.48f,.51f,.48f}};
        return {Vec3{1.f,.85f,.60f}*(x%4==0?.89f:.98f),.84f};
    case Material::Masonry: {
        const int row=y/4, column=(x+5*(row%2))/9;
        float stone=.88f+.12f*grain(column,row,19)+.1f*fleck;
        if (y%4==0 || (x+5*(row%2))%9==0) stone*=.77f;
        return {white*stone};
    }
    case Material::Slate: {
        const int row=y/4, col=(x+3*(row%2))%7;
        float tile=.8f+.17f*grain((x+3*(row%2))/7,row,33);
        return {white*tile*(y%4==0?.58f:col==0?.82f:1.f)+Vec3{0,.006f,.014f}};
    }
    case Material::Checkers:
        return {white*(((x/7 + y/7) % 2) ? .13f : .96f)};
    case Material::Flame: case Material::Smoke: {
        float u=x/28.f,v=y/28.f,warp=billow(u,v,3,44)*.35f;
        float density=.70f*billow(u+warp,v,4,236)+.23f*billow(u,v+warp,7,643)+.07f*noise;
        if(material==Material::Smoke) return {white*(.42f+.58f*density)};
        float t=std::clamp((density-.25f)*2.1f,0.f,1.f);
        Vec3 paint=t<.45f?blend({.24f,.079f,.034f},{.93f,.25f,.055f},t/.45f):
                          blend({.93f,.25f,.055f},{1,.96f,.78f},(t-.45f)/.55f);
        return {paint,.04f+.90f*t*t};
    }
    case Material::Tar:
        return {white*((x==0 || y==0?.53f:.80f)+.12f*fleck)};
    default: {
        bool asphalt=material==Material::Asphalt,gravel=material==Material::Gravel;
        // Interpolate the larger patches so tarmac has fine aggregate without a square grid.
        float fx=(x%4)/4.f,fy=(y%4)/4.f;
        auto broad=[&](int dx,int dy){return grain((x/4+dx)%7,(y/4+dy)%7,18);};
        float grains=(1-fy)*((1-fx)*broad(0,0)+fx*broad(1,0))+fy*((1-fx)*broad(0,1)+fx*broad(1,1));
        if(gravel) grains=.6f*grains+.4f*grain(x/2,y/2,20);
        Vec3 base=asphalt?Vec3{.32f,.326f,.33f}:gravel?Vec3{.68f,.64f,.55f}:Vec3{.72f,.73f,.57f};
        float detail=asphalt?.085f:gravel?.145f:.11f;
        base=base*(.88f+.19f*grains+detail*fleck);
        if(asphalt)base=base*(.985f+.035f*billow(x/28.f,y/28.f,6,9));
        if(gravel) base=base*(1.f+.25f*gravelDetail[y*28+x]/127.f);
        if(material==Material::Moor) base=base*(1.f+.28f*moorDetail[y*28+x]/127.f);
        base=blend(base,base*.67f+Vec3{.01f,.02f,.034f},wet);
        if(asphalt && wet>.1f) base=base+Vec3{.035f,.060f,.076f}*(wet*grains);
        float coverage=std::clamp(snow*(1.12f+.40f*grains)-(.20f+.15f*noise),0.f,.97f);
        return {blend(base,Vec3{.89f,.92f,.93f}*(.97f+.06f*fleck),coverage)};
    }}
}
}
std::vector<unsigned char> materialAtlas(float wetness,float snowCover) {
    std::vector<unsigned char> pixels(256*256*4);
    for(int id=0;id<int(Material::Count);++id) {
        for(int y=0;y<32;++y) for(int x=0;x<32;++x) {
            // Extend the edge into the two-pixel gutter for XR64's mip sampling.
            auto p=texel(Material(id),std::clamp(x-2,0,27),std::clamp(y-2,0,27),wetness,snowCover);
            int i=4*((id/8*32+y)*256+id%8*32+x);
            for(float c:{p.color.x,p.color.y,p.color.z,p.emission})
                pixels[i++]=static_cast<unsigned char>(std::lround(255*std::clamp(c,0.f,1.f)));
        }
    }
    return pixels;
}
iron::Vec3 horizonColor(const Environment& e) {
    const float twilight=std::clamp(1-std::abs(e.sunY)/.32f,0.f,1.f);
    auto horizon=blend({.12f,.16f,.24f},{.78f,.84f,.83f},e.daylight);
    horizon=blend(horizon,{.93f,.58f,.39f},twilight*.80f);
    return blend(horizon,blend({.14f,.18f,.22f},{.69f,.74f,.76f},e.daylight),std::min(1.f,.82f*e.cloud+.22f*e.fog));
}
}
