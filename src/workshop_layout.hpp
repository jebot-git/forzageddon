#pragma once

#include "driving.hpp"
#include <algorithm>
#include <array>

namespace fz {
struct WorkshopRect {
    float x,y,w,h;
    bool contains(float px,float py) const {
        return px>=x && px<x+w && py>=y && py<y+h;
    }
};

// The simulation and the pointer use the same order as the parts list.
inline constexpr std::array workshopRows{
    int(TuneItem::Engine),int(TuneItem::Gearbox),int(TuneItem::Drive),int(TuneItem::FinalDrive),
    int(TuneItem::Shifting),int(TuneItem::Differential),int(TuneItem::Tires),int(TuneItem::Suspension),
    int(TuneItem::Brakes),int(TuneItem::Steering),int(TuneItem::AntiRoll),int(TuneItem::Count)
};
static_assert(workshopRows.size()==int(TuneItem::Count)+1);
inline constexpr std::array workshopGroups{0,6,11,int(workshopRows.size())};
inline int workshopNextRow(int row,int delta) {
    auto it=std::find(workshopRows.begin(),workshopRows.end(),row);
    const int count=int(workshopRows.size());
    const int index=it==workshopRows.end()?0:int(it-workshopRows.begin());
    return workshopRows[(index+count+delta%count)%count];
}
inline int workshopGroup(int row) {
    const auto index=std::find(workshopRows.begin(),workshopRows.end(),row)-workshopRows.begin();
    return index<workshopGroups[1]?0:index<workshopGroups[2]?1:2;
}

// Canvas coordinates in a 720-high local view. The showroom and its UI use
// the same clear aperture in flat projection and on the stereo panel.
struct WorkshopLayout {
    float margin,inner,gutter;
    WorkshopRect preview,tuning;
    static WorkshopLayout forAspect(float aspect) {
        const float canvas=720.f*aspect;
        const float inner=std::min(canvas*.94f,1450.f);
        const float margin=(canvas-inner)*.5f;
        const float gutter=std::clamp(inner*.018f,10.f,24.f);
        const float tuningWidth=std::min(inner*.42f,465.f);
        const float previewWidth=inner-gutter-tuningWidth;
        return {margin,inner,gutter,{margin,163,previewWidth,330},
                {margin+previewWidth+gutter,87,tuningWidth,558}};
    }
    WorkshopRect carButton(bool next) const {
        return {preview.x+preview.w-(next?42.f:86.f),96,40,52};
    }
    WorkshopRect pageButton(bool back) const {
        return {margin+inner-(back?83.f:181.f),24,back?83.f:92.f,38};
    }
    WorkshopRect tab(int group) const {
        const float width=(tuning.w-32)/3;
        return {tuning.x+16+group*width,140,width,39};
    }
    WorkshopRect part(int index) const { return {tuning.x+14,189.f+46.f*index,tuning.w-28,45}; }
    WorkshopRect option(bool next) const {
        return {tuning.x+(next?tuning.w-54:16),547,38,51};
    }
    WorkshopRect finish(bool paint) const {
        const float width=(preview.w-6)*.5f;
        return {preview.x+(paint?width+6:0),581,width,64};
    }
};
enum class WorkshopAction { None, PreviousCar, NextCar, Stage, Paint, SelectRow, PreviousOption, NextOption, Career, Back };
struct WorkshopHit { WorkshopAction action{WorkshopAction::None}; int row{}; };
inline WorkshopHit workshopHit(float x,float y,float canvasWidth,int tuneRow) {
    const auto layout=WorkshopLayout::forAspect(canvasWidth/720.f);
    using enum WorkshopAction;
    if(layout.carButton(false).contains(x,y)) return {PreviousCar};
    if(layout.carButton(true).contains(x,y)) return {NextCar};
    if(layout.pageButton(false).contains(x,y)) return {Career};
    if(layout.pageButton(true).contains(x,y)) return {Back};
    if(layout.finish(false).contains(x,y)) return {Stage};
    if(layout.finish(true).contains(x,y)) return {Paint};
    if(layout.option(false).contains(x,y)) return {PreviousOption};
    if(layout.option(true).contains(x,y)) return {NextOption};
    for(int group=0;group<3;++group)
        if(layout.tab(group).contains(x,y)) return {SelectRow,workshopRows[workshopGroups[group]]};
    const int group=workshopGroup(tuneRow);
    for(int i=workshopGroups[group];i<workshopGroups[group+1];++i)
        if(layout.part(i-workshopGroups[group]).contains(x,y)) return {SelectRow,workshopRows[i]};
    return {};
}
}
