#include "render.hpp"
#include "region_map.hpp"
#include <cmath>

namespace fz {
void Dashboard::appendEventSigns(iron::WorldMesh& mesh,const Camera& cam,const Game& g,bool touch) const {
    if (g.mode!=Mode::Roam || g.eventPanelOpen()) return;
    const auto& sites=raceSites();
    const int nearby=g.nearbyRaceSite();
    for (size_t i=0;i<sites.size();++i) {
        const auto& site=sites[i];
        const float dx=cam.eye.x-site.start.x,dz=cam.eye.z-site.start.z;
        if (std::hypot(dx,dz)>115.f) continue;
        // Set the post beside the starting grid and turn its lettering toward the viewer.
        const float side=site.mode==Mode::Junction?-6.f:5.8f;
        const float sinYaw=std::sin(site.start.yaw),cosYaw=std::cos(site.start.yaw);
        const float x=site.start.x+side*cosYaw+4.f*sinYaw;
        const float z=site.start.z-side*sinYaw+4.f*cosYaw;
        const float y=groundHeight(x,z),nx=cam.eye.x-x,nz=cam.eye.z-z;
        const float len=std::max(.01f,std::hypot(nx,nz));
        const iron::Vec3 front{nx/len,0,nz/len},right{-nz/len,0,nx/len},origin{x,y,z};
        auto vertex=[&](float u,float v,float depth,iron::Vec3 tint) {
            mesh.push_back({origin+right*u+iron::Vec3{0,v,0}+front*depth,tint});
        };
        auto box=[&](float l,float b,float r,float t,float depth,iron::Vec3 tint) {
            vertex(l,b,depth,tint); vertex(l,t,depth,tint); vertex(r,t,depth,tint);
            vertex(l,b,depth,tint); vertex(r,t,depth,tint); vertex(r,b,depth,tint);
        };
        const auto kind=mapPins()[i].kind;
        const auto accent=cartography::color(kind);
        box(-.09f,0,.09f,3.8f,0,{.32f,.34f,.33f});
        box(-2.2f,2.4f,2.2f,3.95f,.025f,{.055f,.08f,.095f});
        box(-2.2f,3.78f,2.2f,3.95f,.045f,accent);
        auto line=[&](std::string_view text,float base,float height,iron::Vec3 col) {
            float advance=0;
            for (unsigned char ch:text) advance+=display[ch>=32 && ch<127?ch-32:0].advance+20;
            const float scale=std::min(height/700.f,3.97f/std::max(1.f,advance));
            float offset=-advance*scale*.5f;
            for (unsigned char ch:text) {
                const auto& glyph=display[ch>=32 && ch<127?ch-32:0];
                for (auto pt:glyph.points) vertex(offset+pt[0]*scale,base+pt[1]*scale,.066f,col);
                offset+=(glyph.advance+20)*scale;
            }
        };
        line(site.name,3.11f,.36f,{.96f,.94f,.87f});
        line(int(i)==nearby?(touch?"R CLICK  ENTER EVENT":"ENTER  JOIN EVENT"):pinLabel(kind),2.65f,.235f,accent);
    }
}
}
