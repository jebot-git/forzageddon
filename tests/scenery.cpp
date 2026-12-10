#include "game.hpp"
#include "materials.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>

int main() {
    using namespace fz;
    const auto world=staticWorld();
    std::array<int,int(Material::Count)> use{};
    for(const auto& v:world) {
        if(v.textured!=3) continue;
        int tile=int(v.oneSided);
        if(tile<0 || tile>=int(use.size()) || !std::isfinite(v.u+v.v)) return 1;
        ++use[tile];
    }
    const auto dry=materialAtlas(0,0),wet=materialAtlas(1,0),snow=materialAtlas(0,1);
    auto sample=[&](Material mat,int x,int y) { return 4*((int(mat)/8*32+2+y)*256+int(mat)%8*32+2+x); };
    if(dry.size()!=256*256*4 || wet.size()!=dry.size() || snow.size()!=dry.size()) return 1;
    auto road=sample(Material::Asphalt,4,19), wall=sample(Material::Brick,7,3), window=sample(Material::LitGlass,18,8);
    if(!(wet[road]<dry[road] && dry[road]<snow[road] && wet[wall]==dry[wall] && dry[window+3]>0)) return 1;
    Game game;
    iron::WorldMesh roadside;
    for(const auto& actor:game.mayhem.actors)
        if(actor.kind==ActorKind::Lamp || actor.kind==ActorKind::Sign) appendRoadside(roadside,actor);
    int textured=0;
    for(int count:use) textured+=count/3;
    for(const auto& v:roadside) if(v.textured==3) ++use.at(int(v.oneSided));
    if(std::any_of(use.begin(),use.end(),[](int count){return count==0;})) return 1;
    const auto triangles=(world.size()+roadside.size())/3;
    std::cout<<world.size()/3<<" static triangles + "<<roadside.size()/3<<" roadside triangles, "
             <<textured<<" textured static triangles\n";
    // Includes both fixed and moveable scenery; the separate sky has 412 triangles.
    return triangles<=22000 && textured>7000 ? 0 : 1;
}
