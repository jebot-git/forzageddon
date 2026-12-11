#pragma once
#include "game.hpp"
#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>

namespace fz {
enum class MenuAction { Drive, Workshop, Online, Steering, Radio, Quit };
class MainMenu {
    bool visible, xr, stickHeld{};
    int selection{};
public:
    bool trackedWheel{}, saved{true};
    std::string_view radioTitle;
    std::string onlineLabel{"JOIN ONLINE"},onlineDetail;
    explicit MainMenu(bool show=true,bool headset=false):visible(show),xr(headset){}
    bool open() const { return visible; }
    void show() { visible=true; selection=0; stickHeld=false; }
    void back(Game& game) {
        if(!game.panelOpen())show();
        else if(game.closePanel()){show();selection=1;}
    }
    void shortcut(Game& game,Game::GaragePage page) {
        if(game.togglePanel(page)){show();selection=1;}
    }
    int rows() const { return xr?6:5; }
    int selected() const { return selection; }
    MenuAction item(int row) const {
        if(row==0)return MenuAction::Drive;
        if(row==1)return MenuAction::Workshop;
        if(row==2)return MenuAction::Online;
        if(xr && row==3)return MenuAction::Steering;
        return row==rows()-2?MenuAction::Radio:MenuAction::Quit;
    }
    void move(int delta) { selection=(selection+rows()+delta)%rows(); }
    void stick(float up) {
        if(std::abs(up)<.35f)stickHeld=false;
        if(!stickHeld && std::abs(up)>.65f){move(up>0?-1:1);stickHeld=true;}
    }
    MenuAction activate() {
        const auto action=item(selection);
        if(action==MenuAction::Drive || action==MenuAction::Workshop || action==MenuAction::Quit)visible=false;
        return action;
    }
    static constexpr float firstRow=309.f, stride=54.f, buttonHeight=45.f;
    float width(float canvas) const { return std::min(xr?390.f:406.f,canvas-36.f); }
    float left(float canvas) const { return xr?(canvas-width(canvas))*.5f:std::max(18.f,canvas*.065f); }
    bool point(float x,float y,float canvas) {
        if(x<left(canvas)+16 || x>left(canvas)+width(canvas)-16 || y<firstRow)return false;
        int row=int((y-firstRow)/stride);
        if(row>=rows() || y-firstRow-row*stride>buttonHeight)return false;
        selection=row;
        return true;
    }
};
}
