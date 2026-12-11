#pragma once
#include "main_menu.hpp"
#include <SDL.h>

namespace fz {
// Called before normal keyboard shortcuts, including physical-keyboard input in PC VR.
inline bool handleMenuText(MainMenu& menu,const SDL_Event& event) {
    if(!menu.open() || !menu.editing())return false;
    if(event.type==SDL_TEXTINPUT) { menu.type(event.text.text);return true; }
    if(event.type!=SDL_KEYDOWN)return false;
    const auto code=event.key.keysym.scancode;
    const bool ctrl=(event.key.keysym.mod&KMOD_CTRL)!=0;
    if(ctrl && code==SDL_SCANCODE_A)menu.selectText();
    else if(ctrl && code==SDL_SCANCODE_V){
        if(char* text=SDL_GetClipboardText()){menu.type(text);SDL_free(text);}
    } else if(ctrl && code==SDL_SCANCODE_W)return false;
    else if(code==SDL_SCANCODE_BACKSPACE)menu.erase();
    else if(code==SDL_SCANCODE_ESCAPE)menu.cancel();
    else if(code==SDL_SCANCODE_RETURN || code==SDL_SCANCODE_KP_ENTER)menu.submitText();
    else if(code==SDL_SCANCODE_LEFT)menu.horizontal(-1);
    else if(code==SDL_SCANCODE_RIGHT)menu.horizontal(1);
    else if(code==SDL_SCANCODE_UP)menu.move(-1);
    else if(code==SDL_SCANCODE_DOWN)menu.move(1);
    return true;
}
inline void syncMenuText(const MainMenu& menu,bool& active) {
    bool editing=menu.open() && menu.editing();
    if(editing==active)return;
    if(editing)SDL_StartTextInput();else SDL_StopTextInput();
    active=editing;
}
}
