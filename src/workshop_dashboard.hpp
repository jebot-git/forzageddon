#pragma once

#include "hud_canvas.hpp"
#include "workshop_layout.hpp"
#include <string>

namespace fz {
// Text receives its available width in Canvas pixels. The caller measures the
// actual native glyph advances, including mixed-case vehicle descriptions.
template<class Text>
void drawWorkshop(Canvas& c,const Game& g,bool touch,const Text& text) {
    using iron::Vec3;
    constexpr Vec3 dark{.047f,.060f,.064f},sheet{.069f,.086f,.09f},raised{.12f,.144f,.147f},
                   rule{.24f,.28f,.28f},paper{.96f,.95f,.89f},silver{.73f,.78f,.76f},ember{1,.46f,.19f};
    const auto layout=WorkshopLayout::forAspect(c.w/720.f);
    const auto [left,top,previewWidth,previewHeight]=layout.preview;
    const auto [right,ry,rw,rh]=layout.tuning;
    const int id=g.catalog, group=workshopGroup(g.tuneRow);
    const auto& spec=carSpec(id);
    const bool locked=g.browsingLocked();
    const auto partLock=g.partLock();
    const auto tune=g.previewTune();
    auto box=[&](WorkshopRect r,Vec3 color,float d=.88f) {c.box(r.x,r.y,r.w,r.h,color,d);};
    auto arrow=[&](WorkshopRect r,bool next,Vec3 color) {
        const float cx=r.x+r.w*.5f,cy=r.y+r.h*.5f,dx=next?4.f:-4.f;
        c.line({cx-dx,cy-7},{cx+dx,cy},2.4f,color,.71f);
        c.line({cx+dx,cy},{cx-dx,cy+7},2.4f,color,.71f);
    };
    auto button=[&](WorkshopRect r,std::string_view name,Vec3 color) {
        box(r,raised,.83f);
        text(r.x+10,r.y+r.h*.64f,name,13,color,true,r.w-20);
    };

    c.box(0,0,c.w,76,dark);
    c.box(0,74,c.w,2,rule,.85f);
    c.box(left,23,5,39,ember,.82f);
    text(left+15,55,"GARAGE",34,paper,true,layout.inner*.3f);
    const auto career=layout.pageButton(false),back=layout.pageButton(true);
    if(layout.inner>670)
        text(career.x-161,48,std::to_string(g.unlockedCars())+" / "+std::to_string(carCount)+" CARS OWNED",
             13,silver,true,149);
    button(career,"CAREER",paper);
    button(back,"BACK",paper);

    c.box(left,ry,previewWidth,top-ry,dark);
    text(left+13,111,spec.category,14,silver,false,previewWidth-184);
    const std::string catalogue=std::to_string(id+1)+" / "+std::to_string(carCount);
    text(left+previewWidth-151,111,catalogue,13,silver,true,54);
    text(left+12,149,spec.name,35,paper,true,previewWidth-112);
    for(bool next:{false,true}) {
        auto r=layout.carButton(next);
        box(r,raised,.82f);
        arrow(r,next,paper);
    }

    const float statsY=top+previewHeight;
    c.box(left,statsY,previewWidth,82,dark);
    const float col=previewWidth/3;
    const std::string values[]{std::to_string(int(std::lround(ratedPowerKw(tune,id))))+" kW",
                               std::to_string(int(std::lround(vehicleMass(g.previewSetup(),id))))+" kg",
                               driveName(driveLayout(tune,id))};
    const bool trial=!partLock.empty();
    std::array metrics{trial && g.tuneRow==int(TuneItem::Engine)?"PREVIEW OUTPUT":"ENGINE OUTPUT",
                       "VEHICLE MASS",trial && g.tuneRow==int(TuneItem::Drive)?"PREVIEW DRIVE":"DRIVETRAIN"};
    for(int i=0;i<3;++i) {
        const float x=left+i*col;
        if(i) c.box(x,statsY+15,1.3f,52,rule,.8f);
        text(x+12,statsY+27,metrics[i],12,silver,true,col-21);
        text(x+12,statsY+63,values[i],27,paper,true,col-21);
    }
    for(bool paint:{false,true}) {
        const auto r=layout.finish(paint);
        box(r,sheet);
        text(r.x+13,r.y+21,paint?"PAINT":"STAGE SETUP",11,silver,true,r.w-24);
        float tx=r.x+13;
        if(paint) {
            c.box(tx,r.y+33,17,17,g.previewPaint(),.72f);
            tx+=24;
        }
        const auto value=paint?(locked?"VERMILION":g.paintName()):(locked?"TARMAC":g.setupName());
        text(tx,r.y+49,value,18,paper,true,r.x+r.w-tx-(locked?8:28));
        if(!locked) arrow({r.x+r.w-29,r.y+24,22,32},true,silver);
    }

    c.box(right,ry,rw,rh,dark);
    text(right+17,ry+36,"TUNING",24,paper,true,rw*.53f);
    const int start=workshopGroups[group],end=workshopGroups[group+1];
    const int partIndex=int(std::find(workshopRows.begin()+start,workshopRows.begin()+end,g.tuneRow)-workshopRows.begin())-start;
    const auto partCount="PART "+std::to_string(partIndex+1)+" / "+std::to_string(end-start);
    text(right+rw-100,ry+33,partCount,12,silver,true,86);
    constexpr std::array tabNames{"Powertrain","Chassis","Body"};
    for(int i=0;i<3;++i) {
        const auto r=layout.tab(i);
        box(r,i==group?raised:sheet);
        text(r.x+9,r.y+25,tabNames[i],16,i==group?paper:silver,i==group,r.w-15);
        c.box(r.x,r.y+r.h-3,r.w-1,3,i==group?ember:rule,.77f);
    }
    for(int index=start;index<end;++index) {
        const int row=workshopRows[index];
        const bool selected=row==g.tuneRow;
        const auto r=layout.part(index-start);
        if(selected) {
            box(r,raised,.83f);
            c.box(r.x,r.y,4,r.h,ember,.76f);
        } else c.box(r.x,r.y+r.h-1,r.w,1,rule,.82f);
        const auto name=g.optionName(row),value=g.optionValue(row);
        if(rw<335) {
            text(r.x+10,r.y+15,name,10,selected?ember:silver,true,r.w-20);
            text(r.x+10,r.y+36,value,16,paper,selected,r.w-20);
        } else {
            const float division=r.w*.36f;
            text(r.x+11,r.y+28,name,12,selected?ember:silver,true,division-15);
            text(r.x+division+3,r.y+28,value,15,paper,selected,r.w-division-11);
        }
    }
    if(group==2 && !locked) {
        const auto& damage=g.car.damage;
        float y=267;
        text(right+24,y+12,"BODY CONDITION",14,silver,true,rw-42);
        text(right+24,y+48,damage.flooded?"Flooded":damage.totalled?"Total loss":
             std::to_string(int(std::ceil(damage.integrity*100)))+"%",26,paper,true,rw-48);
        std::array levels{damage.front,damage.rear,damage.left,damage.right};
        constexpr std::array names{"FRONT","REAR","LEFT","RIGHT"};
        for(int i=0;i<4;++i) {
            const float px=right+24+i*(rw-42)*.25f,length=(rw-57)/16;
            text(px,y+85,names[i],10,silver,true,(rw-48)*.24f);
            for(int j=0;j<3;++j) c.box(px+j*(length+1),y+96,length,5,levels[i]>j?ember:rule,.75f);
        }
    }

    c.box(right+14,487,rw-28,143,sheet,.85f);
    if(locked) {
        text(right+25,516,"VEHICLE LOCKED",14,ember,true,rw-50);
        text(right+25,557,g.career.carProgress(id),23,paper,true,rw-50);
        text(right+25,607,"Driving "+std::string(carSpec(g.car.modelIndex).name),14,silver,false,rw-50);
    } else {
        const auto previous=layout.option(false),next=layout.option(true);
        text(right+25,516,trial?"LOCKED PART":g.optionName(g.tuneRow),14,ember,true,rw-50);
        box(previous,raised,.8f); box(next,raised,.8f);
        arrow(previous,false,paper);arrow(next,true,paper);
        text(previous.x+previous.w+8,578,g.optionValue(g.tuneRow),22,paper,true,next.x-previous.x-previous.w-16);
        text(right+25,618,trial?partLock:"Fitted to "+std::string(spec.name),14,trial?ember:silver,false,rw-50);
    }

    c.box(0,660,c.w,60,dark);
    c.box(left,660,layout.inner,2,rule,.82f);
    const float guideX=left+5,mid=right+6;
    const char* carControls=locked?(touch?"Right stick  Browse cars":"1 / 4  Browse cars"):
                          touch?"Right stick  Car     Y  Stage     A / RT  Paint":"1 / 4  Car     2  Stage     3  Paint";
    text(guideX,686,carControls,14,paper,true,previewWidth-10);
    text(guideX,708,touch?"Steering / left stick  Rotate":"A / D or drag car  Rotate",
         13,silver,false,previewWidth-10);
    const char* partControls=locked?(touch?"Left stick  Browse parts and tabs":"Up / Down  Browse parts and tabs"):
                           touch?"Left stick  Parts and tabs     Grips  Change":"Up / Down  Parts and tabs     Left / Right  Change";
    text(mid,686,partControls,14,paper,true,rw-14);
    text(mid,708,touch?"X  Career     B / LT  Back":"Tab  Career     Esc  Back",
         13,silver,false,rw-14);
}
}
