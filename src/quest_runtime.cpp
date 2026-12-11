#include <sstream>
// Native Quest presenter for the shared XR64 game world.
#ifndef XR_USE_PLATFORM_ANDROID
#define XR_USE_PLATFORM_ANDROID
#endif
#ifndef XR_USE_GRAPHICS_API_OPENGL_ES
#define XR_USE_GRAPHICS_API_OPENGL_ES
#endif
#include <jni.h>
#include <android/asset_manager.h>
#include <android/log.h>
#include <android_native_app_glue.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>

#include "world_renderer.hpp"
#include "online_drive.hpp"
#include "quest_audio.hpp"
#include "quest_wheel.hpp"
#include "map_navigation.hpp"
#include "render.hpp"
#include "xr_view.hpp"
#include "virtual_wheel.hpp"
#include "vr_menu_input.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
constexpr auto stereo = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
constexpr const char* logTag = "Forzageddon";
void check(XrResult result,const char* operation) {
    if(XR_FAILED(result))
        throw std::runtime_error(std::string(operation)+" returned OpenXR "+std::to_string(result));
}
#define XR_CALL(expr) check((expr), #expr)

template<class Function>
Function extension(XrInstance instance,const char* name) {
    PFN_xrVoidFunction address{};
    check(xrGetInstanceProcAddr(instance,name,&address),name);
    if(!address) throw std::runtime_error(std::string("OpenXR missing ")+name);
    return reinterpret_cast<Function>(address);
}

using Asset=std::unique_ptr<AAsset,decltype(&AAsset_close)>;
void extractAsset(AAssetManager* manager,const std::string& item,const std::filesystem::path& dest,std::uintmax_t expected) {
    Asset asset(AAssetManager_open(manager,item.c_str(),AASSET_MODE_STREAMING),AAsset_close);
    if(!asset) throw std::runtime_error("Missing APK asset "+item);
    std::filesystem::create_directories(dest.parent_path());
    auto temp=dest; temp+=".tmp";
    std::ofstream out(temp,std::ios::binary|std::ios::trunc);
    std::array<char,16384> data{};
    int n{};
    while((n=AAsset_read(asset.get(),data.data(),data.size()))>0) out.write(data.data(),n);
    out.close();
    if(n<0||!out||std::filesystem::file_size(temp)!=expected) throw std::runtime_error("Could not extract "+item);
    std::filesystem::rename(temp,dest);
}

std::filesystem::path copyAssets(ANativeActivity* activity) {
    const auto root=std::filesystem::path(activity->internalDataPath)/"assets";
    std::filesystem::create_directories(root);
    Asset index(AAssetManager_open(activity->assetManager,"runtime-files.txt",AASSET_MODE_BUFFER),AAsset_close);
    if(!index || !AAsset_getBuffer(index.get())) throw std::runtime_error("Missing APK runtime asset list");
    std::istringstream listing(std::string(static_cast<const char*>(AAsset_getBuffer(index.get())),
                                           AAsset_getLength(index.get())));
    std::string revision,previous,item;
    listing>>revision;
    std::ifstream(root/".revision")>>previous;
    std::uintmax_t expected;
    bool complete=true;
    while(listing>>expected>>item) {
        const auto dest=root/item;
        std::error_code ec;
        if(revision==previous && std::filesystem::file_size(dest,ec)==expected && !ec) continue;
        try {
            extractAsset(activity->assetManager,item,dest,expected);
        } catch(const std::exception& e) {
            if(item!="terrain/dyfi.rtin" && item!="traffic/fleet.bin") throw;
            // Procedural fallback geometry is available. Retry extraction on the next launch.
            complete=false;
            __android_log_print(ANDROID_LOG_WARN,logTag,"%s",e.what());
        }
    }
    if(complete && revision!=previous) std::ofstream(root/".revision",std::ios::trunc)<<revision;
    return root;
}

class Graphics {
public:
    EGLDisplay display{EGL_NO_DISPLAY};
    EGLConfig config{};
    EGLContext context{EGL_NO_CONTEXT};
    EGLSurface surface{EGL_NO_SURFACE};
    GLuint framebuffer{};
    std::unique_ptr<fz::WorldRenderer> renderer;

    void open(const XrGraphicsRequirementsOpenGLESKHR& requirements,const fz::Scene& scene,const std::filesystem::path& assets) {
        display=eglGetDisplay(EGL_DEFAULT_DISPLAY);
        if(display==EGL_NO_DISPLAY||!eglInitialize(display,nullptr,nullptr)||!eglBindAPI(EGL_OPENGL_ES_API))
            throw std::runtime_error("Cannot initialize EGL");
        constexpr EGLint attributes[]{EGL_RENDERABLE_TYPE,EGL_OPENGL_ES3_BIT_KHR,EGL_SURFACE_TYPE,EGL_WINDOW_BIT|EGL_PBUFFER_BIT,
            EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_ALPHA_SIZE,8,EGL_NONE};
        EGLint configs{};
        if(!eglChooseConfig(display,attributes,&config,1,&configs)||configs<1)
            throw std::runtime_error("Cannot choose an OpenGL ES 3 EGLConfig");
        constexpr EGLint ctx[]{EGL_CONTEXT_CLIENT_VERSION,3,EGL_NONE};
        context=eglCreateContext(display,config,EGL_NO_CONTEXT,ctx);
        constexpr EGLint size[]{EGL_WIDTH,16,EGL_HEIGHT,16,EGL_NONE};
        surface=eglCreatePbufferSurface(display,config,size);
        if(context==EGL_NO_CONTEXT||surface==EGL_NO_SURFACE||!eglMakeCurrent(display,surface,surface,context))
            throw std::runtime_error("Cannot bind the OpenGL ES 3 context");
        GLint major{},minor{};
        glGetIntegerv(GL_MAJOR_VERSION,&major);
        glGetIntegerv(GL_MINOR_VERSION,&minor);
        if(XR_MAKE_VERSION(major,minor,0)<requirements.minApiVersionSupported)
            throw std::runtime_error("OpenGL ES version below the headset runtime minimum");
        renderer=std::make_unique<fz::WorldRenderer>(scene,assets);
        glGenFramebuffers(1,&framebuffer);
        glEnable(GL_DEPTH_TEST);
    }
    ~Graphics() {
        if(renderer) {
            renderer.reset();
            glDeleteFramebuffers(1,&framebuffer);
        }
        if(display!=EGL_NO_DISPLAY) {
            eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
            if(surface!=EGL_NO_SURFACE) eglDestroySurface(display,surface);
            if(context!=EGL_NO_CONTEXT) eglDestroyContext(display,context);
            eglTerminate(display);
        }
    }
    void draw(GLuint color,GLuint depth,int width,int height,const avp::Matrix& projection,
              const avp::Matrix& seatProjection) {
        glBindFramebuffer(GL_FRAMEBUFFER,framebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,color,0);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,depth);
        if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)
            throw std::runtime_error("Incomplete eye framebuffer");
        renderer->draw(projection,width,height,&seatProjection);
        const GLenum unused=GL_DEPTH_ATTACHMENT;
        glInvalidateFramebuffer(GL_FRAMEBUFFER,1,&unused);
        glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,0,0);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,0);
        glBindFramebuffer(GL_FRAMEBUFFER,0);
        glFlush();
    }
};

struct Buttons {
    fz::Controls car;
    std::array<fz::TrackedGrip,2> grips{};
    float shiftStick{},catalogStick{},rightTrigger{},leftTrigger{};
    bool cycle{},recover{},menu{},recenter{},restart{};
};
class Touch {
    XrActionSet actions{};
    XrAction shiftDown{},shiftUp{},steer{},pedals{},throttle{},brake{},handbrake{},boost{},cycle{},recover{},menu{},recenter{},restart{};
    XrSession session{};
    std::array<XrAction,2> gripPoses{};
    std::array<XrSpace,2> gripSpaces{};
    std::array<bool,2> squeezed{};
    bool paddlesPrimed{};
    XrAction shiftStick{},catalogStick{};
    bool boolean(XrAction action,bool press) const {
        XrActionStateGetInfo info{XR_TYPE_ACTION_STATE_GET_INFO};
        info.action=action;
        XrActionStateBoolean state{XR_TYPE_ACTION_STATE_BOOLEAN};
        XR_CALL(xrGetActionStateBoolean(session,&info,&state));
        return state.isActive&&state.currentState&&(!press||state.changedSinceLastSync);
    }
    float axis(XrAction action) const {
        XrActionStateGetInfo info{XR_TYPE_ACTION_STATE_GET_INFO};
        info.action=action;
        XrActionStateFloat state{XR_TYPE_ACTION_STATE_FLOAT};
        XR_CALL(xrGetActionStateFloat(session,&info,&state));
        return state.isActive?state.currentState:0.f;
    }
public:
    void open(XrInstance instance,XrSession xrSession) {
        session=xrSession;
        XrActionSetCreateInfo create{XR_TYPE_ACTION_SET_CREATE_INFO};
        std::snprintf(create.actionSetName,sizeof create.actionSetName,"drive");
        std::snprintf(create.localizedActionSetName,sizeof create.localizedActionSetName,"Driving");
        XR_CALL(xrCreateActionSet(instance,&create,&actions));
        std::vector<XrActionSuggestedBinding> bindings;
        auto path=[&](const char* name) {
            XrPath id{};
            XR_CALL(xrStringToPath(instance,name,&id));
            return id;
        };
        auto bind=[&](XrAction& action,XrActionType type,const char* name,const char* title,const char* source) {
            XrActionCreateInfo info{XR_TYPE_ACTION_CREATE_INFO};
            info.actionType=type;
            std::snprintf(info.actionName,sizeof info.actionName,"%s",name);
            std::snprintf(info.localizedActionName,sizeof info.localizedActionName,"%s",title);
            XR_CALL(xrCreateAction(actions,&info,&action));
            bindings.push_back({action,path(source)});
        };
        const auto analog=XR_ACTION_TYPE_FLOAT_INPUT,button=XR_ACTION_TYPE_BOOLEAN_INPUT;
        bind(shiftDown,analog,"shift_down","Left shift paddle","/user/hand/left/input/squeeze/value");
        bind(shiftUp,analog,"shift_up","Right shift paddle","/user/hand/right/input/squeeze/value");
        bind(steer,analog,"steer","Steering","/user/hand/left/input/thumbstick/x");
        bind(pedals,analog,"pedals","Combined pedals","/user/hand/right/input/thumbstick/y");
        bind(throttle,analog,"throttle","Accelerator","/user/hand/right/input/trigger/value");
        bind(brake,analog,"brake","Brake and reverse","/user/hand/left/input/trigger/value");
        bind(handbrake,button,"handbrake","Handbrake","/user/hand/right/input/a/click");
        bind(boost,button,"boost","Boost","/user/hand/right/input/b/click");
        bind(cycle,button,"cycle","Next event","/user/hand/left/input/x/click");
        bind(recover,button,"recover","Recover car","/user/hand/left/input/y/click");
        bind(menu,button,"menu","Pause and controls","/user/hand/left/input/menu/click");
        bind(recenter,button,"recenter","Recenter seat","/user/hand/left/input/thumbstick/click");
        bind(restart,button,"restart","Restart event","/user/hand/right/input/thumbstick/click");
        bind(shiftStick,analog,"shift_stick","Gear selector","/user/hand/left/input/thumbstick/y");
        bind(catalogStick,analog,"garage_catalog","Garage car selection","/user/hand/right/input/thumbstick/x");
        bind(gripPoses[0],XR_ACTION_TYPE_POSE_INPUT,"left_grip","Left controller grip","/user/hand/left/input/grip/pose");
        bind(gripPoses[1],XR_ACTION_TYPE_POSE_INPUT,"right_grip","Right controller grip","/user/hand/right/input/grip/pose");
        XrInteractionProfileSuggestedBinding suggest{XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
        suggest.interactionProfile=path("/interaction_profiles/oculus/touch_controller");
        suggest.countSuggestedBindings=static_cast<uint32_t>(bindings.size());
        suggest.suggestedBindings=bindings.data();
        XR_CALL(xrSuggestInteractionProfileBindings(instance,&suggest));
        XrSessionActionSetsAttachInfo attach{XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO};
        attach.countActionSets=1;
        attach.actionSets=&actions;
        XR_CALL(xrAttachSessionActionSets(session,&attach));
        for(size_t hand=0;hand<gripSpaces.size();++hand) {
            XrActionSpaceCreateInfo space{XR_TYPE_ACTION_SPACE_CREATE_INFO};
            space.action=gripPoses[hand];
            space.poseInActionSpace.orientation.w=1.f;
            XR_CALL(xrCreateActionSpace(session,&space,&gripSpaces[hand]));
        }
    }
    void clearPaddles() { squeezed={}; paddlesPrimed=false; }
    Buttons sample(XrSpace base,XrTime time,bool steeringPoses) {
        XrActiveActionSet active{actions,XR_NULL_PATH};
        XrActionsSyncInfo sync{XR_TYPE_ACTIONS_SYNC_INFO};
        sync.countActiveActionSets=1;
        sync.activeActionSets=&active;
        auto result=xrSyncActions(session,&sync);
        if(result==XR_SESSION_NOT_FOCUSED) { clearPaddles(); return {}; }
        check(result,"xrSyncActions");
        Buttons b;
        auto stick=[](float v) { float m=std::max(0.f,(std::abs(v)-.10f)/.90f); return std::copysign(m,v); };
        b.car.steer=stick(axis(steer));
        float alt=stick(axis(pedals));
        b.rightTrigger=axis(throttle);
        b.leftTrigger=axis(brake);
        b.car.throttle=std::max(0.f,alt);
        b.car.brake=std::max(0.f,-alt);
        const auto previousSqueeze=squeezed;
        squeezed[0]=axis(shiftDown)>(squeezed[0] ? .35f : .65f);
        squeezed[1]=axis(shiftUp)>(squeezed[1] ? .35f : .65f);
        b.car.shiftDown=paddlesPrimed && squeezed[0] && !previousSqueeze[0];
        b.car.shiftUp=paddlesPrimed && squeezed[1] && !previousSqueeze[1];
        paddlesPrimed=true;
        b.shiftStick=axis(shiftStick);
        b.catalogStick=axis(catalogStick);
        if(steeringPoses) {
            b.grips[0].held=squeezed[0];
            b.grips[1].held=squeezed[1];
            constexpr auto tracked=XR_SPACE_LOCATION_POSITION_VALID_BIT|XR_SPACE_LOCATION_POSITION_TRACKED_BIT;
            for(size_t hand=0;hand<gripSpaces.size();++hand) {
                XrActionStateGetInfo get{XR_TYPE_ACTION_STATE_GET_INFO};
                get.action=gripPoses[hand];
                XrActionStatePose state{XR_TYPE_ACTION_STATE_POSE};
                XrSpaceLocation location{XR_TYPE_SPACE_LOCATION};
                if(xrGetActionStatePose(session,&get,&state)!=XR_SUCCESS || !state.isActive ||
                   xrLocateSpace(gripSpaces[hand],base,time,&location)!=XR_SUCCESS) continue;
                auto& grip=b.grips[hand];
                const auto p=location.pose.position;
                grip.x=p.x; grip.y=p.y; grip.z=p.z;
                grip.tracked=(location.locationFlags&tracked)==tracked;
            }
        }
        b.car.handbrake=boolean(handbrake,false);
        b.car.boost=boolean(boost,false);
        b.cycle=boolean(cycle,true); b.recover=boolean(recover,true); b.menu=boolean(menu,true);
        b.recenter=boolean(recenter,true); b.restart=boolean(restart,true);
        return b;
    }
    void closeSpaces() {
        for(auto& space:gripSpaces) {
            if(space) xrDestroySpace(space);
            space=XR_NULL_HANDLE;
        }
    }
    void close() {
        if(actions) xrDestroyActionSet(actions);
        actions=XR_NULL_HANDLE;
    }
};

struct Eye {
    XrSwapchain chain{};
    int32_t width{},height{};
    GLuint depth{};
    std::vector<XrSwapchainImageOpenGLESKHR> images;
};

class Quest {
    android_app* app;
    fz::QuestWheel wheel;
    fz::Game game;
    fz::OnlineDrive online;
    fz::MainMenu menu{true,true};
    const std::filesystem::path assets;
    fz::QuestAudio audio;
    fz::Scene scene;
    Graphics graphics;
    Touch touch;
    fz::SeatedView seat;
    fz::VirtualWheel virtualWheel;
    fz::VrMenuInput menuInput;
    XrInstance instance{};
    XrSystemId system{};
    XrSession session{};
    XrSpace local{},head{};
    XrSessionState state{XR_SESSION_STATE_UNKNOWN};
    bool resumed{},windowFocused{true},running{},quit{},recenterRequested{true};
    bool touchNeedsNeutral{true};
    XrTime lastTime{},spaceChange{};
    double remainder{};
    std::array<Eye,2> eyes{};

    void quiet() {
        wheel.pause();
        touch.clearPaddles();
        virtualWheel.reset();
        virtualWheel.shift(0.f,false);
        touchNeedsNeutral=true;
        menuInput={};
        audio.update(game,{},false);
        online.update(game,false);
        lastTime=0;
        remainder=0;
    }
    void command(int32_t cmd) {
        if(cmd==APP_CMD_RESUME) resumed=true;
        if(cmd==APP_CMD_PAUSE||cmd==APP_CMD_STOP) {resumed=false;quiet();game.flushProfileStatistics();}
        if(cmd==APP_CMD_GAINED_FOCUS) windowFocused=true;
        if(cmd==APP_CMD_LOST_FOCUS) {windowFocused=false;quiet();}
    }
    void androidEvents(int timeout) {
        android_poll_source* source{};
        for(;;) {
            int fd{},events{};
            int result=ALooper_pollOnce(timeout,&fd,&events,reinterpret_cast<void**>(&source));
            if(result==ALOOPER_POLL_ERROR) throw std::runtime_error("Android event loop failed");
            if(result<0) return;
            if(source) source->process(app,source);
            if(app->destroyRequested) return;
            timeout=0;
        }
    }
    void initialize() {
        auto loader=extension<PFN_xrInitializeLoaderKHR>(XR_NULL_HANDLE,"xrInitializeLoaderKHR");
        XrLoaderInitInfoAndroidKHR androidLoader{XR_TYPE_LOADER_INIT_INFO_ANDROID_KHR};
        androidLoader.applicationVM=app->activity->vm;
        androidLoader.applicationContext=app->activity->clazz;
        XR_CALL(loader(reinterpret_cast<XrLoaderInitInfoBaseHeaderKHR*>(&androidLoader)));

        XrInstanceCreateInfoAndroidKHR androidInfo{XR_TYPE_INSTANCE_CREATE_INFO_ANDROID_KHR};
        androidInfo.applicationVM=app->activity->vm;
        androidInfo.applicationActivity=app->activity->clazz;
        const char* extensions[]{XR_KHR_ANDROID_CREATE_INSTANCE_EXTENSION_NAME,XR_KHR_OPENGL_ES_ENABLE_EXTENSION_NAME};
        XrInstanceCreateInfo create{XR_TYPE_INSTANCE_CREATE_INFO};
        create.next=&androidInfo;
        std::snprintf(create.applicationInfo.applicationName,XR_MAX_APPLICATION_NAME_SIZE,"Forzageddon");
        std::snprintf(create.applicationInfo.engineName,XR_MAX_ENGINE_NAME_SIZE,"XR64");
        create.applicationInfo.applicationVersion=6;
        create.applicationInfo.engineVersion=1;
        create.applicationInfo.apiVersion=XR_MAKE_VERSION(1,0,0);
        create.enabledExtensionCount=2;
        create.enabledExtensionNames=extensions;
        XR_CALL(xrCreateInstance(&create,&instance));
        XrSystemGetInfo info{XR_TYPE_SYSTEM_GET_INFO};
        info.formFactor=XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
        XR_CALL(xrGetSystem(instance,&info,&system));
        XrGraphicsRequirementsOpenGLESKHR req{XR_TYPE_GRAPHICS_REQUIREMENTS_OPENGL_ES_KHR};
        auto requirements=extension<PFN_xrGetOpenGLESGraphicsRequirementsKHR>(instance,"xrGetOpenGLESGraphicsRequirementsKHR");
        XR_CALL(requirements(instance,system,&req));
        graphics.open(req,scene,assets);
        XrGraphicsBindingOpenGLESAndroidKHR binding{XR_TYPE_GRAPHICS_BINDING_OPENGL_ES_ANDROID_KHR};
        binding.display=graphics.display; binding.config=graphics.config; binding.context=graphics.context;
        XrSessionCreateInfo sessionInfo{XR_TYPE_SESSION_CREATE_INFO};
        sessionInfo.next=&binding;
        sessionInfo.systemId=system;
        XR_CALL(xrCreateSession(instance,&sessionInfo,&session));
        XrReferenceSpaceCreateInfo space{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
        space.poseInReferenceSpace.orientation.w=1;
        space.referenceSpaceType=XR_REFERENCE_SPACE_TYPE_LOCAL;
        XR_CALL(xrCreateReferenceSpace(session,&space,&local));
        space.referenceSpaceType=XR_REFERENCE_SPACE_TYPE_VIEW;
        XR_CALL(xrCreateReferenceSpace(session,&space,&head));
        touch.open(instance,session);
        createEyes();
        __android_log_print(ANDROID_LOG_INFO,logTag,"XR64 Quest stereo initialized, eyes %d x %d",eyes[0].width,eyes[0].height);
    }
    void createEyes() {
        uint32_t count{};
        XR_CALL(xrEnumerateSwapchainFormats(session,0,&count,nullptr));
        std::vector<int64_t> formats(count);
        XR_CALL(xrEnumerateSwapchainFormats(session,count,&count,formats.data()));
        int64_t format{};
        for(int64_t suggestion:{GL_RGBA8,GL_SRGB8_ALPHA8}) {
            if(std::find(formats.begin(),formats.end(),suggestion)!=formats.end()) {
                format=suggestion;
                break;
            }
        }
        if(!format) throw std::runtime_error("Headset has no RGBA8 eye swapchain format");
        XR_CALL(xrEnumerateViewConfigurationViews(instance,system,stereo,0,&count,nullptr));
        if(count!=2) throw std::runtime_error("Quest requires two primary stereo views");
        std::array<XrViewConfigurationView,2> config;
        config.fill({XR_TYPE_VIEW_CONFIGURATION_VIEW});
        XR_CALL(xrEnumerateViewConfigurationViews(instance,system,stereo,2,&count,config.data()));
        for(size_t i=0;i<eyes.size();i++) {
            Eye& eye=eyes[i];
            eye.width=static_cast<int32_t>(config[i].recommendedImageRectWidth);
            eye.height=static_cast<int32_t>(config[i].recommendedImageRectHeight);
            XrSwapchainCreateInfo sc{XR_TYPE_SWAPCHAIN_CREATE_INFO};
            sc.usageFlags=XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT|XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
            sc.format=format; sc.width=eye.width; sc.height=eye.height;
            sc.sampleCount=sc.faceCount=sc.arraySize=sc.mipCount=1;
            XR_CALL(xrCreateSwapchain(session,&sc,&eye.chain));
            XR_CALL(xrEnumerateSwapchainImages(eye.chain,0,&count,nullptr));
            eye.images.resize(count,{XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_ES_KHR});
            XR_CALL(xrEnumerateSwapchainImages(eye.chain,count,&count,
                reinterpret_cast<XrSwapchainImageBaseHeader*>(eye.images.data())));
            glGenRenderbuffers(1,&eye.depth);
            glBindRenderbuffer(GL_RENDERBUFFER,eye.depth);
            glRenderbufferStorage(GL_RENDERBUFFER,GL_DEPTH_COMPONENT24,eye.width,eye.height);
        }
    }
    void xrEvents() {
        XrEventDataBuffer event{XR_TYPE_EVENT_DATA_BUFFER};
        for(;;) {
            XrResult result=xrPollEvent(instance,&event);
            if(result==XR_EVENT_UNAVAILABLE) return;
            check(result,"xrPollEvent");
            if(event.type==XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING) {quit=true;return;}
            if(event.type==XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING) {
                auto& change=reinterpret_cast<const XrEventDataReferenceSpaceChangePending&>(event);
                if(change.referenceSpaceType==XR_REFERENCE_SPACE_TYPE_LOCAL) spaceChange=change.changeTime;
            }
            if(event.type==XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) {
                auto& change=reinterpret_cast<const XrEventDataSessionStateChanged&>(event);
                state=change.state;
                if(state==XR_SESSION_STATE_READY) {
                    XrSessionBeginInfo begin{XR_TYPE_SESSION_BEGIN_INFO};
                    begin.primaryViewConfigurationType=stereo;
                    XR_CALL(xrBeginSession(session,&begin));
                    running=true;
                } else if(state==XR_SESSION_STATE_STOPPING) {
                    quiet();
                    XR_CALL(xrEndSession(session));
                    running=false;
                } else if(state==XR_SESSION_STATE_EXITING||state==XR_SESSION_STATE_LOSS_PENDING) {
                    quit=true;
                    return;
                } else if(state!=XR_SESSION_STATE_FOCUSED) quiet();
            }
            event={XR_TYPE_EVENT_DATA_BUFFER};
        }
    }
    XrTime lastUIFrame{};
    void advance(XrTime time) {
        const float inputDt=lastUIFrame?float(std::clamp(double(time-lastUIFrame)*1.e-9,0.,.1)):0.f;
        lastUIFrame=time;
        const bool focused=resumed&&windowFocused&&state==XR_SESSION_STATE_FOCUSED;
        menu.refreshPlayback(game);
        const bool menuFrame=menu.open(),panelFrame=game.panelOpen();
        Buttons input{};
        if(focused) {
            wheel.poll();
            const bool virtualMode=wheel.virtualWheelEnabled();
            const bool physicalSteering=wheel.hasPhysicalSteering();
            input=touch.sample(local,time,virtualMode && !physicalSteering && !game.panelOpen() && !menu.open() && !game.eventPanelOpen());
            const bool eventPanel=game.eventPanelOpen();
            const bool ui=menuFrame || panelFrame || eventPanel || game.replayPlaying();
            const auto touchButtons=menuInput.sample(ui,input.car.handbrake,input.car.boost,
                                                       input.rightTrigger,input.leftTrigger);
            input.car.handbrake=touchButtons.handbrake;
            input.car.boost=touchButtons.boost;
            input.car.throttle=std::max(input.car.throttle,touchButtons.throttle);
            input.car.brake=std::max(input.car.brake,touchButtons.brake);
            input.restart|=touchButtons.accept;
            input.menu|=touchButtons.back;
            fz::routeTouchX(game,menuFrame,input.cycle,input.recenter,input.restart);
            if(touchNeedsNeutral) {
                if(input.car.throttle<.12f&&input.car.brake<.12f&&!input.car.handbrake&&!input.car.boost)
                    touchNeedsNeutral=false;
                input={};
            }
            const auto physicalInput=wheel.controls();
            auto buttons=menu.wheel(physicalInput,wheel.commands(),focused,game,physicalSteering);
            input.cycle|=buttons.cycle;
            input.recover|=buttons.recover;
            input.recenter|=buttons.recenter;
            input.restart|=buttons.restart;
            input.menu|=buttons.guide;
            if(menu.open()){
                virtualWheel.reset();
                virtualWheel.shift(0.f,false);
                menu.trackedWheel=wheel.virtualWheelEnabled();
                menu.stick(input.shiftStick,input.car.steer);
                if(input.menu)menu.cancel();
                if(input.cycle || buttons.shiftDown || buttons.menuUp)menu.move(-1);
                if(input.recover || buttons.shiftUp || buttons.menuDown)menu.move(1);
                if(input.restart && !input.menu){
                    switch(menu.choose(game,online)){
                    case fz::MenuAction::Drive: break;
                    default: break;
                    case fz::MenuAction::Workshop: game.openPanel(fz::Game::GaragePage::Workshop,true); break;
                    case fz::MenuAction::Radio: game.toggleRadio(); break;
                    case fz::MenuAction::Steering:
                        menu.trackedWheel=!menu.trackedWheel;
                        menu.saved=wheel.setVirtualWheel(menu.trackedWheel);
                        break;
                    case fz::MenuAction::Quit: quit=true; break;
                    }
                }
            } else if (!menu.playbackInput(game,input.restart,input.menu,int(input.recover || buttons.shiftUp)-int(input.cycle || buttons.shiftDown)) &&
                       (game.panelOpen() || !online.eventInput(game,input.restart,input.menu || input.cycle || input.recover,input.recenter))) {
                if(input.menu)menu.back(game);
                const bool drivingInput=!game.panelOpen() && !menuFrame && !menu.open() && !game.eventPanelOpen();
                const bool useVirtual=virtualMode && drivingInput && !physicalSteering && seat.ready() &&
                                      !input.recenter && !recenterRequested;
                if(virtualMode && drivingInput && physicalSteering) input.car.steer=0.f;
                const auto [seatRightX,seatRightZ]=seat.seatRightXZ();
                if(const auto steer=virtualWheel.steer(input.grips,seatRightX,seatRightZ,useVirtual,seat.wheelHub(game.car.modelIndex))) input.car.steer=*steer;
                const int trackedShift=virtualWheel.shift(input.shiftStick,useVirtual);
                const bool gripPaddles=game.panelOpen() || !virtualMode || physicalSteering;
                if(!gripPaddles) input.car.shiftDown=input.car.shiftUp=false;
                input.car=fz::mergeControls(input.car,physicalInput);
                if(game.workshopOpen()) {
                    game.workshopSticks(input.shiftStick,input.catalogStick);
                    game.rotateShowroom(input.car.steer*1.7f*inputDt);
                }
                game.garageButtons(game.panelOpen(),input.car.handbrake,input.car.boost);
                game.paddles(game.panelOpen(),input.car.shiftDown||buttons.shiftDown||trackedShift<0,
                                  input.car.shiftUp||buttons.shiftUp||trackedShift>0);
                input.car.shiftDown=input.car.shiftUp=false;
                if(input.recenter) {
                    if(game.panelOpen()) game.nextGaragePage();
                    else recenterRequested=true;
                }
                if(game.panelOpen()) {
                    if(!(input.restart && game.confirmMap()))game.service(input.cycle,input.recover,input.restart);
                }
                else {
                    if(input.cycle) game.nextEvent();
                    else if(input.restart) {
                        game.interact();
                    }
                    else if(input.recover) game.recover();
                }
            }
        }
        constexpr double step=1./120.;
        const bool driving=focused&&!panelFrame&&!menuFrame&&!menu.open()&&!game.panelOpen()&&!game.eventPanelOpen();
        const bool wasTotalled=game.car.damage.totalled;
        const int crashes=game.mayhem.score.crashes;
        const bool wasPlaying=game.replayPlaying();
        if(driving&&lastTime) {
            remainder+=std::clamp(double(time-lastTime)*1.e-9,0.,.10);
            while(remainder>=step) {
                const bool playback=game.replayPlaying();
                game.step(input.car,static_cast<float>(step));
                if(playback && !game.replayPlaying()){menu.refreshPlayback(game);remainder=0;break;}
                remainder-=step;
            }
        } else remainder=0;
        lastTime=driving?time:0;
        wheel.feedback(game.car,driving && !wasPlaying && !game.replayPlaying(),
                       (!wasTotalled && game.car.damage.totalled) || game.mayhem.score.crashes>crashes);
        audio.update(game,input.car,driving && !game.replayPlaying());
        online.update(game,driving);
    }
    bool project(XrTime time,std::array<XrCompositionLayerProjectionView,2>& layers) {
        XrViewLocateInfo locate{XR_TYPE_VIEW_LOCATE_INFO};
        locate.viewConfigurationType=stereo; locate.displayTime=time; locate.space=local;
        XrViewState validity{XR_TYPE_VIEW_STATE};
        std::array<XrView,2> views;
        views.fill({XR_TYPE_VIEW});
        uint32_t count{};
        XR_CALL(xrLocateViews(session,&locate,&validity,2,&count,views.data()));
        constexpr auto valid=XR_VIEW_STATE_ORIENTATION_VALID_BIT|XR_VIEW_STATE_POSITION_VALID_BIT;
        if(count!=2||(validity.viewStateFlags&valid)!=valid) {
            quiet();
            return false;
        }
        if(spaceChange&&time>=spaceChange) {recenterRequested=true;spaceChange=0;}
        advance(time);
        if(!seat.ready()||recenterRequested) {
            XrSpaceLocation center{XR_TYPE_SPACE_LOCATION};
            XR_CALL(xrLocateSpace(head,local,time,&center));
            constexpr auto tracked=XR_SPACE_LOCATION_ORIENTATION_VALID_BIT|XR_SPACE_LOCATION_POSITION_VALID_BIT;
            if((center.locationFlags&tracked)!=tracked) return false;
            seat.recenter(center.pose);
            virtualWheel.reset();
            recenterRequested=false;
        }
        auto camera=(game.replayPlaying() || game.crashShotActive())?fz::replayCamera(game,1.f):fz::seatCamera(game);
        auto headPose=views[0].pose;
        headPose.position={(views[0].pose.position.x+views[1].pose.position.x)*.5f,
                           (views[0].pose.position.y+views[1].pose.position.y)*.5f,
                           (views[0].pose.position.z+views[1].pose.position.z)*.5f};
        const auto notificationView=seat.headCamera(camera,headPose);
        if(menu.open()) {
            menu.radioTitle=audio.radioTitle(game.car.x,game.car.z);
            menu.connected=online.enabled();
            menu.onlineDetail=online.status();
        }
        graphics.renderer->update(scene,camera,game,{game.panelOpen(),false,true,true,menu.open()?&menu:nullptr,wheel.virtualWheelEnabled()},&notificationView);
        for(size_t i=0;i<eyes.size();i++) {
            const auto& eye=eyes[i];
            uint32_t index{};
            XrSwapchainImageAcquireInfo acq{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
            XR_CALL(xrAcquireSwapchainImage(eye.chain,&acq,&index));
            XrSwapchainImageWaitInfo wait{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
            wait.timeout=XR_INFINITE_DURATION;
            XR_CALL(xrWaitSwapchainImage(eye.chain,&wait));
            XrSwapchainImageReleaseInfo release{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
            try {
                graphics.draw(eye.images.at(index).image,eye.depth,eye.width,eye.height,
                              seat.projection(camera,views[i]),seat.projectionForSeat(views[i]));
            } catch(...) {
                xrReleaseSwapchainImage(eye.chain,&release);
                throw;
            }
            XR_CALL(xrReleaseSwapchainImage(eye.chain,&release));
            layers[i]={XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW};
            layers[i].pose=views[i].pose;
            layers[i].fov=views[i].fov;
            layers[i].subImage.swapchain=eye.chain;
            layers[i].subImage.imageRect.extent={eye.width,eye.height};
        }
        return true;
    }
    void frame() {
        XrFrameWaitInfo wait{XR_TYPE_FRAME_WAIT_INFO};
        XrFrameState frame{XR_TYPE_FRAME_STATE};
        XR_CALL(xrWaitFrame(session,&wait,&frame));
        XrFrameBeginInfo begin{XR_TYPE_FRAME_BEGIN_INFO};
        XR_CALL(xrBeginFrame(session,&begin));
        if(!frame.shouldRender) quiet();
        std::array<XrCompositionLayerProjectionView,2> views{};
        bool visible=frame.shouldRender&&project(frame.predictedDisplayTime,views);
        XrCompositionLayerProjection layer{XR_TYPE_COMPOSITION_LAYER_PROJECTION};
        layer.space=local;
        layer.viewCount=2;
        layer.views=views.data();
        const auto* base=reinterpret_cast<const XrCompositionLayerBaseHeader*>(&layer);
        XrFrameEndInfo end{XR_TYPE_FRAME_END_INFO};
        end.displayTime=frame.predictedDisplayTime;
        end.environmentBlendMode=XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
        end.layerCount=visible?1:0;
        end.layers=visible?&base:nullptr;
        XR_CALL(xrEndFrame(session,&end));
    }
public:
    explicit Quest(android_app* app):app(app),wheel(app->activity),assets(copyAssets(app->activity)),
        audio(assets),scene(assets) {
        game.useGarageFile(std::filesystem::path(app->activity->internalDataPath)/"garage.cfg");
        app->userData=this;
        app->onAppCmd=[](android_app* a,int32_t cmd){static_cast<Quest*>(a->userData)->command(cmd);};
        app->onInputEvent=[](android_app* a,AInputEvent* e)->int32_t {
            auto* runtime=static_cast<Quest*>(a->userData);
            return runtime->resumed&&runtime->windowFocused&&runtime->state==XR_SESSION_STATE_FOCUSED&&runtime->wheel.event(e);
        };
    }
    ~Quest() {
        game.flushProfileStatistics();
        app->onAppCmd=nullptr; app->onInputEvent=nullptr; app->userData=nullptr;
        for(auto& eye:eyes) {
            if(eye.depth) glDeleteRenderbuffers(1,&eye.depth);
            if(eye.chain) xrDestroySwapchain(eye.chain);
        }
        touch.closeSpaces();
        if(head) xrDestroySpace(head);
        if(local) xrDestroySpace(local);
        if(session) xrDestroySession(session);
        touch.close();
        if(instance) xrDestroyInstance(instance);
    }
    void run() {
        while(!resumed&&!app->destroyRequested) androidEvents(-1);
        if(app->destroyRequested) return;
        initialize();
        while(!app->destroyRequested&&!quit) {
            androidEvents(running?0:30);
            if(app->destroyRequested) break;
            xrEvents();
            if(running&&!quit) frame();
            else if(!quit) online.update(game,false);
        }
    }
};
}

void android_main(android_app* app) {
    auto* vm=app->activity->vm;
    JNIEnv* env{};
    const bool attach=vm->GetEnv(reinterpret_cast<void**>(&env),JNI_VERSION_1_6)==JNI_EDETACHED;
    if(attach&&vm->AttachCurrentThread(&env,nullptr)!=JNI_OK) {
        __android_log_print(ANDROID_LOG_ERROR,logTag,"Cannot attach native game thread");
        ANativeActivity_finish(app->activity);
        return;
    }
    try {
        Quest game(app);
        game.run();
    } catch(const std::exception& e) {
        __android_log_print(ANDROID_LOG_ERROR,logTag,"%s",e.what());
    }
    if(!app->destroyRequested) ANativeActivity_finish(app->activity);
    if(attach) vm->DetachCurrentThread();
}
