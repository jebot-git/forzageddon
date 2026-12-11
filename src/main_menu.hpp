#pragma once
#include "game.hpp"
#include "wheel_common.hpp"
#include "driver_identity.hpp"
#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>

namespace fz {
class OnlineDrive;
enum class MenuAction { None, Drive, Workshop, Online, Profiles, Replays, Steering, Radio, Quit };
enum class MenuPage { Home, Server, Cardiff, Profiles, Drivers, Identity, Statistics, Replays, Clip, ConfirmDelete, Keyboard };
enum class MenuField { Address, Name, Registration };
struct MenuLine { std::string label,detail; int icon{-1}; };

class MainMenu {
    bool visible, xr, stickHeld{}, sideHeld{}, uppercase{}, replaceInput{}, creating{};
    int selection{}, firstDriver{}, driverCount{};
    MenuPage page{MenuPage::Home},returnPage{MenuPage::Home};
    MenuField field{MenuField::Address};
    DriverIdentity draft;
    std::string buffer,endpoint,notice;
    std::vector<std::string> clips;
    std::vector<int> cardiffSites;
    size_t firstClip{}, clip{};
    bool wheelHints{}, completedRace{}, watching{}, wheelTurnHeld{true}, gasHeld{true}, brakeHeld{true};
    static constexpr int pageSize=5, clipsPerPage=4;
    void enter(MenuPage target,int selected=0);
    void beginEdit(MenuField);
    void acceptText();
    void keyPress();
public:
    bool trackedWheel{}, saved{true};
    std::string_view radioTitle;
    std::string onlineDetail;
    bool connected{};
    explicit MainMenu(bool show=true,bool headset=false):visible(show),xr(headset){}
    bool open() const { return visible; }
    bool editing() const { return page==MenuPage::Keyboard; }
    MenuPage currentPage() const { return page; }
    void show() { visible=true; page=MenuPage::Home;selection=0;stickHeld=sideHeld=false;notice.clear(); }
    void back(Game& game) {
        if(game.sharedRace.phase!=OnlineRacePhase::None){game.requestLeave();return;}
        if(!game.panelOpen())show();
        else if(game.closePanel()){
            if(page==MenuPage::Statistics){visible=true;selection=4;}
            else {show();selection=1;}
        }
    }
    void shortcut(Game& game,Game::GaragePage destination) {
        if(game.sharedRace.phase!=OnlineRacePhase::None){game.requestLeave();return;}
        if(game.togglePanel(destination)){show();selection=1;}
    }
    void refreshPlayback(Game&);
    bool playbackInput(Game&,bool accept,bool back,int seek);
    // Sample every frame so a held driving pedal cannot confirm a newly opened menu.
    WheelCommands wheel(const Controls&,WheelCommands,bool focused,Game&,bool physicalWheel=false);
    int rows() const {
        switch(page) {
        case MenuPage::Home:return xr?8:7;
        case MenuPage::Server:return 4;
        case MenuPage::Cardiff:return int(cardiffSites.size())+1;
        case MenuPage::Replays:return 2+int(completedRace)+int(std::min<size_t>(clipsPerPage,clips.size()-firstClip))+(clips.size()>clipsPerPage);
        case MenuPage::Clip:return 3;
        case MenuPage::ConfirmDelete:return 2;
        case MenuPage::Profiles:return 5;
        case MenuPage::Drivers:return std::min(pageSize,driverCount-firstDriver)+(driverCount>pageSize?1:0)+1;
        case MenuPage::Identity:return 5;
        case MenuPage::Statistics:return 6;
        case MenuPage::Keyboard:return (keyCount()+columns-1)/columns;
        }
        return 0;
    }
    int selected() const { return selection; }
    MenuAction item(int row) const {
        if(page!=MenuPage::Home)return MenuAction::None;
        if(row==0)return MenuAction::Drive;
        if(row==1)return MenuAction::Workshop;
        if(row==2)return MenuAction::Online;
        if(row==3)return MenuAction::Profiles;
        if(row==4)return MenuAction::Replays;
        if(xr && row==5)return MenuAction::Steering;
        return row==rows()-2?MenuAction::Radio:MenuAction::Quit;
    }
    void move(int delta) {
        if(editing()) {
            int target=(selection/columns+delta+rows())%rows();
            selection=std::min(target*columns+selection%columns,keyCount()-1);
        } else if(page==MenuPage::Statistics) {
            selection=4+(selection-4+2+delta%2)%2;
        } else selection=(selection+rows()+delta%rows())%rows();
    }
    void horizontal(int delta) { if(editing()) selection=(selection+keyCount()+delta)%keyCount(); }
    void stick(float up,float side=0.f) {
        if(std::abs(up)<.35f)stickHeld=false;
        if(!stickHeld && std::abs(up)>.65f){move(up>0?-1:1);stickHeld=true;}
        if(std::abs(side)<.35f)sideHeld=false;
        if(!sideHeld && std::abs(side)>.65f){horizontal(side>0?1:-1);sideHeld=true;}
    }
    MenuAction activate() {
        const auto action=item(selection);
        if(action==MenuAction::Drive || action==MenuAction::Workshop || action==MenuAction::Quit)visible=false;
        return action;
    }
    MenuAction choose(Game&,OnlineDrive&);
    bool cancel();
    void type(std::string_view text);
    void erase();
    void selectText() { replaceInput=true; }
    void submitText() { if(editing())acceptText(); }
    static constexpr float firstRow=256.f, stride=49.f, buttonHeight=43.f;
    float width(float canvas) const { return std::min(xr?390.f:406.f,canvas-36.f); }
    float left(float canvas) const { return xr?(canvas-width(canvas))*.5f:std::max(18.f,canvas*.065f); }
    bool point(float x,float y,float canvas) {
        float inner=x-left(canvas)-16,innerWidth=width(canvas)-32;
        if(inner<0 || inner>=innerWidth || y<firstRow)return false;
        int row=int((y-firstRow)/stride);
        if(row>=rows() || y-firstRow-row*stride>buttonHeight)return false;
        int target=editing()?row*columns+int(inner*columns/innerWidth):row;
        if(editing() && target>=keyCount())return false;
        if(page==MenuPage::Statistics && row<4)return false;
        selection=target;
        return true;
    }
    static constexpr int columns=8;
    static constexpr std::string_view letters="abcdefghijklmnopqrstuvwxyz0123456789-.:_'";
    static constexpr int keyCount() {return int(letters.size())+6;}
    std::string keyLabel(int key) const;
    std::string_view title() const;
    std::string subtitle(const Game&) const;
    std::string_view hint(bool touch) const;
    MenuLine line(const Game&,int row) const;
    static std::string defaultEndpoint(const Game&);
};
}
