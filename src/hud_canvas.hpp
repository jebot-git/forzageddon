#pragma once
#include "render.hpp"
#include <cmath>

namespace fz {
struct Point {float x,y;};
class Canvas {
    iron::WorldMesh& mesh;
    const Camera& cam;
public:
    float w,layer=1;
    bool stereo{};
    Canvas(iron::WorldMesh& m,const Camera& c):mesh(m),cam(c),w(720*c.aspect){}
    void vertex(Point p,iron::Vec3 col,float depth) {
        // At the far end of Dyfi a world coordinate is quantized to about
        // 0.5 mm. Keep adjacent overlay layers distinct in both eye matrices.
        float d=stereo ? 2.2f+.24f*depth*layer : depth*layer;
        mesh.push_back({cam.eye + cam.forward*d + cam.right*((p.x-w*.5f)/360*cam.slope*d)
                        + cam.up*((360-p.y)/360*cam.slope*d), col});
    }
    void tri(Point a,Point b,Point c,iron::Vec3 col,float d=.76f) {
        vertex(a,col,d); vertex(b,col,d); vertex(c,col,d);
    }
    void box(float x,float y,float width,float height,iron::Vec3 col,float d=.9f) {
        Point a{x,y},b{x+width,y},c{x+width,y+height},e{x,y+height};
        tri(a,b,c,col,d); tri(a,c,e,col,d);
    }
    void line(Point a,Point b,float width,iron::Vec3 col,float d=.74f) {
        float dx=b.x-a.x,dy=b.y-a.y,len=std::hypot(dx,dy);
        if (len<.01f) return;
        dx*=width/(2*len);dy*=width/(2*len);
        const Point p{a.x-dy,a.y+dx},q{b.x-dy,b.y+dx},r{b.x+dy,b.y-dx},s{a.x+dy,a.y-dx};
        tri(p,q,r,col,d);tri(p,r,s,col,d);
    }
};
}
