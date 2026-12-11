#pragma once

#include "graphics.hpp"
#include <SDL.h>
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <future>
#include <mutex>
#include <thread>
#include <utility>

namespace fz {
// One shared image and one pending frame. A compositor that stalls can delay
// the desktop mirror, while the OpenXR render context keeps submitting eyes.
class DesktopPreview {
public:
    ~DesktopPreview() { stop(); }

    bool start(SDL_Window* window,SDL_GLContext presentation) {
        glGenTextures(1,&texture);
        glBindTexture(GL_TEXTURE_2D,texture);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,imageWidth,imageHeight,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
        glBindTexture(GL_TEXTURE_2D,0);
        glGenFramebuffers(1,&captureFbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER,captureFbo);
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,texture,0);
        const bool complete=glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE;
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER,0);
        if(!complete) { stop(); return false; }
        glFlush();

        std::promise<bool> started;
        auto status=started.get_future();
        thread=std::thread([this,window,presentation,started=std::move(started)]() mutable {
            if(SDL_GL_MakeCurrent(window,presentation)!=0) { started.set_value(false); return; }
            SDL_GL_SetSwapInterval(0);
            GLuint readFbo{};
            glGenFramebuffers(1,&readFbo);
            glBindFramebuffer(GL_READ_FRAMEBUFFER,readFbo);
            glFramebufferTexture2D(GL_READ_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,texture,0);
            const bool ready=glCheckFramebufferStatus(GL_READ_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE;
            started.set_value(ready);
            if(ready) present(window);
            glDeleteFramebuffers(1,&readFbo);
            SDL_GL_MakeCurrent(window,nullptr);
        });
        if(!status.get()) { stop(); return false; }
        return true;
    }

    bool capture(int eyeWidth,int eyeHeight,int width,int height) {
        std::unique_lock lock(mutex,std::try_to_lock);
        if(!lock || pending || busy || width<=0 || height<=0) return false;
        if(consumed) {
            const auto result=glClientWaitSync(consumed,0,0);
            if(result!=GL_ALREADY_SIGNALED && result!=GL_CONDITION_SATISFIED) return false;
            glDeleteSync(consumed);
            consumed=nullptr;
        }
        GLint source{},readTarget{};
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&source);
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&readTarget);
        glBindFramebuffer(GL_READ_FRAMEBUFFER,source);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER,captureFbo);
        const float scale=std::min(float(imageWidth)/eyeWidth,float(imageHeight)/eyeHeight);
        const int w=std::max(1,int(eyeWidth*scale)),h=std::max(1,int(eyeHeight*scale));
        glBlitFramebuffer(0,0,eyeWidth,eyeHeight,0,0,w,h,GL_COLOR_BUFFER_BIT,GL_LINEAR);
        glBindFramebuffer(GL_READ_FRAMEBUFFER,readTarget);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER,source);
        const auto fence=glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE,0);
        if(!fence) return false;
        glFlush();
        frame={fence,w,h,width,height};
        pending=true;
        lock.unlock();
        mailbox.notify_one();
        return true;
    }

    unsigned framesPresented() const { return presented.load(std::memory_order_relaxed); }

    void stop() {
        if(thread.joinable()) {
            {
                std::lock_guard lock(mutex);
                stopping=true;
            }
            mailbox.notify_one();
            thread.join();
        }
        if(pending) glDeleteSync(frame.fence);
        if(consumed) glDeleteSync(consumed);
        if(captureFbo) glDeleteFramebuffers(1,&captureFbo);
        if(texture) glDeleteTextures(1,&texture);
        pending=false;
        consumed=nullptr;
        captureFbo=texture=0;
    }

private:
    struct Frame {
        GLsync fence{};
        int width{},height{},drawableWidth{},drawableHeight{};
    };
    static constexpr int imageWidth=720,imageHeight=792;
    Frame frame;
    GLsync consumed{};
    GLuint captureFbo{},texture{};
    std::mutex mutex;
    std::condition_variable mailbox;
    std::thread thread;
    bool pending{},busy{},stopping{};
    std::atomic<unsigned> presented{};

    void present(SDL_Window* window) {
        for(;;) {
            Frame next;
            {
                std::unique_lock lock(mutex);
                mailbox.wait(lock,[&]{return stopping || pending;});
                if(stopping) return;
                next=frame;
                pending=false;
                busy=true;
            }
            glWaitSync(next.fence,0,GL_TIMEOUT_IGNORED);
            glDeleteSync(next.fence);
            const float scale=std::min(float(next.drawableWidth)/next.width,float(next.drawableHeight)/next.height);
            const int w=int(next.width*scale),h=int(next.height*scale);
            const int x=(next.drawableWidth-w)/2,y=(next.drawableHeight-h)/2;
            if(w!=next.drawableWidth || h!=next.drawableHeight) {
                constexpr GLfloat black[]{0,0,0,1};
                glClearBufferfv(GL_COLOR,0,black);
            }
            glBlitFramebuffer(0,0,next.width,next.height,x,y,x+w,y+h,GL_COLOR_BUFFER_BIT,GL_LINEAR);
            const auto fence=glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE,0);
            // Publish the read fence before swapping so another eye can queue
            // as soon as the GPU no longer uses the shared texture.
            glFlush();
            if(!fence) glFinish();
            {
                std::lock_guard lock(mutex);
                consumed=fence;
                busy=false;
            }
            SDL_GL_SwapWindow(window);
            presented.fetch_add(1,std::memory_order_relaxed);
        }
    }
};
}
