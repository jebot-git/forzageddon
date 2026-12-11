#include "wheel.hpp"
#include <SDL.h>
#include <string_view>

namespace fz {
Wheel::Wheel() {
    if (const char* path=std::getenv("FZ_WHEEL_CONFIG"); path && *path) {
        configPath=path;
    } else {
        mapping.load("wheel.cfg");
        if(const char* xdg=std::getenv("XDG_CONFIG_HOME"); xdg && *xdg)
            configPath=std::filesystem::path(xdg)/"forzageddon/wheel.cfg";
        else if(const char* home=std::getenv("HOME"); home && *home)
            configPath=std::filesystem::path(home)/".config/forzageddon/wheel.cfg";
    }
    if(!configPath.empty()) mapping.load(configPath);
    initialized = SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) == 0;
    if (initialized) SDL_AddEventWatch(watchButton, this);
}
Wheel::~Wheel() {
    if (initialized) SDL_DelEventWatch(watchButton, this);
    stopFeedback();
    drainOutput();
    {
        std::lock_guard lock(outputMutex);
        closing=true;
    }
    outputChanged.notify_one();
    if(worker.joinable()) worker.join();
    closeStick();
    if (pad) SDL_GameControllerClose(pad);
    for (auto peripheral : peripherals) if (peripheral) SDL_JoystickClose(peripheral);
    if (hapticsReady) SDL_QuitSubSystem(SDL_INIT_HAPTIC);
    if (initialized) SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER);
}

int SDLCALL Wheel::watchButton(void* context, SDL_Event* event) {
    auto& wheel = *static_cast<Wheel*>(context);
    if(event->type==SDL_JOYDEVICEADDED || event->type==SDL_JOYDEVICEREMOVED ||
       event->type==SDL_CONTROLLERDEVICEREMAPPED) wheel.devicesChanged.store(true);
    if (event->type != SDL_JOYBUTTONDOWN) return 1;
    std::lock_guard lock(wheel.buttonMutex);
    if (event->jbutton.which != wheel.watching) return 1;
    // Capture taps between display frames, including when XR64 consumes the SDL queue.
    for (size_t i = 0; i < wheel.mapping.commandButtons.size(); ++i)
        if (event->jbutton.button == wheel.mapping.commandButtons[i]) wheel.presses |= 1u << i;
    return 1;
}

WheelCommands Wheel::commands() {
    std::lock_guard lock(buttonMutex);
    auto commands = navigation.take(presses);
    presses = 0;
    const auto controller = padNavigation.take();
    commands.cycle |= controller.cycle;
    commands.recover |= controller.recover;
    commands.recenter |= controller.recenter;
    commands.restart |= controller.restart;
    commands.guide |= controller.guide;
    commands.shiftDown |= controller.shiftDown;
    commands.shiftUp |= controller.shiftUp;
    commands.menuUp=controller.menuUp;
    commands.menuDown=controller.menuDown;
    commands.menuAccept=controller.menuAccept;
    return commands;
}

void Wheel::disarm() {
    std::lock_guard lock(buttonMutex);
    watching = -1;
    presses = 0;
    navigation = {};
    armed = false;
}

void Wheel::open() {
    int fallback = -1;
    int chosen = -1;
    const int count = SDL_NumJoysticks();
    for (int i = 0; i < count; ++i) {
        const char* name = SDL_JoystickNameForIndex(i);
        if (!mapping.device.empty()) {
            if (name && std::string(name).find(mapping.device) != std::string::npos) { chosen = i; break; }
            continue;
        }
        auto type = SDL_JoystickGetDeviceType(i);
        if (type == SDL_JOYSTICK_TYPE_WHEEL) { chosen = i; break; }
        const auto auxiliary=[&](const std::string& match) {
            return name && !match.empty() && std::string_view(name).find(match)!=std::string_view::npos;
        };
        if (type==SDL_JOYSTICK_TYPE_UNKNOWN && fallback<0 && !SDL_IsGameController(i) &&
            !auxiliary(mapping.pedalDevice) && !auxiliary(mapping.shifterDevice) && !auxiliary(mapping.handbrakeDevice))
            fallback=i;
    }
    if (chosen < 0) chosen = fallback;
    if (chosen < 0) return;
    stick = SDL_JoystickOpen(chosen);
    if (stick && mapping.trace) {
        SDL_Log("Wheel %s: %d axes, %d buttons", SDL_JoystickName(stick), SDL_JoystickNumAxes(stick), SDL_JoystickNumButtons(stick));
        traces[0].reset();
    }
    if (stick && mapping.forceGain>0.f && !hapticsReady)
        hapticsReady=SDL_InitSubSystem(SDL_INIT_HAPTIC)==0;
    if (stick && hapticsReady && SDL_JoystickIsHaptic(stick)>0) {
        force=SDL_HapticOpenFromJoystick(stick);
        if (force && (SDL_HapticQuery(force)&SDL_HAPTIC_CONSTANT)) {
            SDL_HapticEffect effect{};
            effect.type=SDL_HAPTIC_CONSTANT;
            forceDirection=effect.constant.direction.type=SDL_HAPTIC_STEERING_AXIS;
            effect.constant.length=125;
            forceEffect=SDL_HapticNewEffect(force,&effect);
            if (forceEffect<0) {
                forceDirection=effect.constant.direction.type=SDL_HAPTIC_CARTESIAN;
                effect.constant.direction.dir[0]=1;
                forceEffect=SDL_HapticNewEffect(force,&effect);
            }
            if (forceEffect>=0 && (SDL_HapticQuery(force)&SDL_HAPTIC_AUTOCENTER))
                SDL_HapticSetAutocenter(force,0);
        }
    }
    armed = false;
}

void Wheel::InputTrace::reset() {
    axes.fill(-100000);
    buttons.fill(false);
}

void Wheel::InputTrace::sample(SDL_Joystick* device) {
    if (!device) return;
    const char* name=SDL_JoystickName(device);
    for (int i=0;i<std::min<int>(SDL_JoystickNumAxes(device),axes.size());++i) {
        const int value=SDL_JoystickGetAxis(device,i);
        if (std::abs(value-axes[i])>1200) {
            SDL_Log("%s axis %d = %d",name,i,value);
            axes[i]=value;
        }
    }
    for (int i=0;i<std::min<int>(SDL_JoystickNumButtons(device),buttons.size());++i) {
        const bool down=SDL_JoystickGetButton(device,i);
        if (down!=buttons[i]) {
            SDL_Log("%s button %d %s",name,i,down ? "down" : "up");
            buttons[i]=down;
        }
    }
}

void Wheel::closeStick() {
    if (force) SDL_HapticClose(force);
    force=nullptr;
    forceEffect=-1;
    if (stick) SDL_JoystickClose(stick);
    stick=nullptr;
}

Controls Wheel::samplePad() {
    if (!pad) return {};
    const auto axis=[&](SDL_GameControllerAxis a) { return SDL_GameControllerGetAxis(pad,a)/32768.f; };
    const auto button=[&](SDL_GameControllerButton b) { return SDL_GameControllerGetButton(pad,b)!=0; };
    Controls result;
    result.steer=WheelMapping::deadzone(axis(SDL_CONTROLLER_AXIS_LEFTX),.13f);
    result.throttle=WheelMapping::deadzone(std::max(0.f,axis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT)),.06f);
    result.brake=WheelMapping::deadzone(std::max(0.f,axis(SDL_CONTROLLER_AXIS_TRIGGERLEFT)),.06f);
    result.handbrake=button(SDL_CONTROLLER_BUTTON_A);
    result.boost=button(SDL_CONTROLLER_BUTTON_B);
    constexpr SDL_GameControllerButton buttons[]{SDL_CONTROLLER_BUTTON_DPAD_RIGHT,SDL_CONTROLLER_BUTTON_Y,
        SDL_CONTROLLER_BUTTON_RIGHTSTICK,SDL_CONTROLLER_BUTTON_X,SDL_CONTROLLER_BUTTON_START,
        SDL_CONTROLLER_BUTTON_LEFTSHOULDER,SDL_CONTROLLER_BUTTON_RIGHTSHOULDER,
        SDL_CONTROLLER_BUTTON_DPAD_UP,SDL_CONTROLLER_BUTTON_DPAD_DOWN,SDL_CONTROLLER_BUTTON_A};
    for (size_t i=0;i<std::size(buttons);++i) padNavigation.sample(i,button(buttons[i]),padArmed);
    if (!padArmed && wheelReleased(result)) padArmed=true;
    return padArmed ? result : Controls{};
}

void Wheel::queueOutput(const Output& output) {
    if(!worker.joinable()) worker=std::thread(&Wheel::runOutput,this);
    {
        std::lock_guard lock(outputMutex);
        pending=output;
    }
    outputChanged.notify_one();
}

void Wheel::runOutput() {
    bool padRunning=false,stickRunning=false;
    std::unique_lock lock(outputMutex);
    for(;;) {
        outputChanged.wait(lock,[&]{return pending.has_value() || closing;});
        if(closing) return;
        auto out=*pending;
        pending.reset();
        writing=true;
        lock.unlock();
        if(out.force && SDL_JoystickGetAttached(out.forceOwner)) {
            if(out.stop) SDL_HapticStopEffect(out.force,out.effect);
            else if(SDL_HapticUpdateEffect(out.force,out.effect,&out.torque)==0)
                SDL_HapticRunEffect(out.force,out.effect,1);
        }
        const Uint32 lease=out.stop ? 0 : 100;
        const bool running=out.low || out.high;
        if(out.pad && (running || padRunning) && SDL_GameControllerGetAttached(out.pad))
            SDL_GameControllerRumble(out.pad,out.low,out.high,lease);
        if(out.stick && (running || stickRunning) && SDL_JoystickGetAttached(out.stick))
            SDL_JoystickRumble(out.stick,out.low,out.high,lease);
        padRunning=out.pad && running;
        stickRunning=out.stick && running;
        lock.lock();
        writing=false;
        outputChanged.notify_all();
    }
}

void Wheel::drainOutput() {
    std::unique_lock lock(outputMutex);
    outputChanged.wait(lock,[&]{return !writing && !pending;});
}

void Wheel::stopFeedback() {
    if (!feedbackActive) return;
    Output out;
    out.pad=padRumble ? pad : nullptr;
    out.stick=stickRumble ? stick : nullptr;
    out.force=forceEffect>=0 ? force : nullptr;
    out.forceOwner=stick;
    out.effect=forceEffect;
    out.stop=true;
    queueOutput(out);
    impactUntil=nextFeedback=0;
    feedbackActive=false;
}

void Wheel::feedback(const Car& car,bool driving,bool impact) {
    if (!driving || (!(armed && (stickRumble || forceEffect>=0)) && !(padArmed && padRumble))) { stopFeedback(); return; }
    const Uint32 now=SDL_GetTicks();
    if (impact) impactUntil=now+180;
    if (feedbackActive && !SDL_TICKS_PASSED(now,nextFeedback) && !impact) return;
    nextFeedback=now+33;
    feedbackActive=true;
    const float speed=std::hypot(car.vx,car.vz);
    float slip=0.f, roughness=0.f;
    for (const auto& tire : car.wheels) if(tire.grounded) {
        slip=std::max(tire.slip,slip);
        roughness+=std::clamp((tire.rollingResistance-.014f)*8.f,0.f,.5f)*.25f;
    }
    const float hit=impactUntil && !SDL_TICKS_PASSED(now,impactUntil) ? .85f : 0.f;
    const float motion=std::clamp(speed/17.f,0.f,1.f);
    Output out;
    if (forceEffect>=0 && armed) {
        const float moment=car.wheels[0].aligningMoment+car.wheels[1].aligningMoment;
        const float texture=roughness*motion*.4f*std::sin(float(now%1000)*.061f);
        const float sign=mapping.forceInvert ? -1.f : 1.f;
        const float kick=hit>0.f ? hit*.45f*std::sin(float(180-(impactUntil-now))*.055f) : 0.f;
        const float torque=std::clamp(moment/135.f+texture+kick,-1.f,1.f)*sign*mapping.forceGain;
        auto& effect=out.torque;
        effect.type=SDL_HAPTIC_CONSTANT;
        effect.constant.direction.type=forceDirection;
        effect.constant.direction.dir[0]=1;
        effect.constant.length=125;
        effect.constant.level=static_cast<Sint16>(torque*32767.f);
        out.force=force;
        out.forceOwner=stick;
        out.effect=forceEffect;
    }
    const auto motor=[&](float v) { return static_cast<Uint16>(std::clamp(v,0.f,1.f)*mapping.rumbleGain*65535.f); };
    const Uint16 low=motor(hit+slip*.5f+roughness*motion);
    const Uint16 high=motor(hit*.75f+roughness*motion*.8f+slip*motion*.2f);
    out.low=low;
    out.high=high;
    out.pad=padRumble && padArmed ? pad : nullptr;
    out.stick=stickRumble && armed ? stick : nullptr;
    queueOutput(out);
}

void Wheel::discover() {
    bool replaceFallback=false;
    if(stick && mapping.device.empty() && SDL_JoystickGetType(stick)==SDL_JOYSTICK_TYPE_UNKNOWN) {
        const int count=SDL_NumJoysticks();
        for(int i=0;i<count;++i)
            if(SDL_JoystickGetDeviceType(i)==SDL_JOYSTICK_TYPE_WHEEL) { replaceFallback=true; break; }
    }
    if (stick && (replaceFallback || !SDL_JoystickGetAttached(stick))) {
        stopFeedback();
        drainOutput();
        closeStick();
        disarm();
    }
    if (pad && !SDL_GameControllerGetAttached(pad)) {
        stopFeedback();
        drainOutput();
        SDL_GameControllerClose(pad);
        pad=nullptr;
        padArmed=false;
        padNavigation={};
    }
    if (!stick) open();
    if (!pad) for (int i=0;i<SDL_NumJoysticks();++i) {
        const char* name=SDL_JoystickNameForIndex(i);
        if (!mapping.padDevice.empty() && (!name || std::string_view(name).find(mapping.padDevice)==std::string_view::npos)) continue;
        if (SDL_IsGameController(i) && (!stick || SDL_JoystickGetDeviceInstanceID(i)!=SDL_JoystickInstanceID(stick))) {
            pad=SDL_GameControllerOpen(i);
            if (pad) break;
        }
    }
    const std::string* names[]{&mapping.pedalDevice,&mapping.shifterDevice,&mapping.handbrakeDevice};
    for (size_t slot=0;slot<peripherals.size();++slot) {
        auto& peripheral=peripherals[slot];
        if (peripheral && !SDL_JoystickGetAttached(peripheral)) {
            SDL_JoystickClose(peripheral);
            peripheral=nullptr;
            disarm();
        }
        if (peripheral || names[slot]->empty()) continue;
        for (int i=0;i<SDL_NumJoysticks();++i) {
            const char* name=SDL_JoystickNameForIndex(i);
            if (!name || std::string_view(name).find(*names[slot])==std::string_view::npos) continue;
            peripheral=SDL_JoystickOpen(i);
            if (peripheral) {
                disarm();
                traces[slot+1].reset();
                if (mapping.trace) SDL_Log("Rig peripheral %s: %d axes, %d buttons",name,SDL_JoystickNumAxes(peripheral),SDL_JoystickNumButtons(peripheral));
                break;
            }
        }
    }
#if SDL_VERSION_ATLEAST(2,0,18)
    padRumble=pad && mapping.rumbleGain>0 && SDL_GameControllerHasRumble(pad);
    stickRumble=stick && forceEffect<0 && mapping.rumbleGain>0 && SDL_JoystickHasRumble(stick);
#else
    padRumble=pad && mapping.rumbleGain>0 && SDL_GameControllerRumble(pad,0,0,0)==0;
    stickRumble=stick && forceEffect<0 && mapping.rumbleGain>0 && SDL_JoystickRumble(stick,0,0,0)==0;
#endif
}

bool Wheel::hasPhysicalSteering() const {
    return stick && SDL_JoystickGetAttached(stick) && mapping.steer>=0 && mapping.steer<SDL_JoystickNumAxes(stick);
}

Controls Wheel::sample(bool focused,bool preferPhysicalSteering) {
    if (!initialized) return {};
    if (devicesChanged.exchange(false)) discover();
    if (!focused) {
        stopFeedback();
        disarm();
        padArmed=false;
        padNavigation={};
        return {};
    }
    const bool rig=stick || std::any_of(peripherals.begin(),peripherals.end(),[](auto p){return p!=nullptr;});
    if(!rig && !pad) return {};
    SDL_JoystickUpdate();
    Controls controller=samplePad();
    if(!rig) return controller;
    auto* pedals=mapping.pedalDevice.empty() ? stick : peripherals[0];
    auto* shifter=mapping.shifterDevice.empty() ? stick : peripherals[1];
    auto* handbrake=mapping.handbrakeDevice.empty() ? stick : peripherals[2];
    const auto hasAxis = [](SDL_Joystick* device,int i) { return device && i>=0 && i<SDL_JoystickNumAxes(device); };
    const auto axis = [](SDL_Joystick* device,int i) {
        int raw = SDL_JoystickGetAxis(device,i);
        return raw / (raw < 0 ? 32768.f : 32767.f);
    };
    const auto pressed = [](SDL_Joystick* device,int button) {
        return device && button>=0 && button<SDL_JoystickNumButtons(device) && SDL_JoystickGetButton(device,button);
    };
    const auto button = [&](int i) { return pressed(stick,i); };
    if (mapping.trace) {
        traces[0].sample(stick);
        for (size_t slot=0;slot<peripherals.size();++slot) {
            const auto prior=peripherals.begin()+slot;
            if(peripherals[slot]!=stick && std::find(peripherals.begin(),prior,peripherals[slot])==prior)
                traces[slot+1].sample(peripherals[slot]);
        }
    }
    Controls controls;
    if (hasAxis(stick,mapping.steer)) controls.steer = mapping.steering(axis(stick,mapping.steer));
    if (mapping.combined >= 0) {
        if (hasAxis(pedals,mapping.combined)) mapping.splitPedals(controls, axis(pedals,mapping.combined));
    } else {
        if (hasAxis(pedals,mapping.throttle)) controls.throttle = mapping.pedal(axis(pedals,mapping.throttle), mapping.throttleInvert, mapping.throttleHalf);
        if (hasAxis(pedals,mapping.brake)) controls.brake = mapping.pedal(axis(pedals,mapping.brake), mapping.brakeInvert, mapping.brakeHalf);
    }
    controls.handbrake=pressed(handbrake,mapping.handbrake);
    if (hasAxis(handbrake,mapping.handbrakeAxis))
        controls.handbrakePressure=mapping.pedal(axis(handbrake,mapping.handbrakeAxis),mapping.handbrakeInvert,mapping.handbrakeHalf);
    controls.selectedGear=mapping.selectedGear([&](int i){return pressed(shifter,i);});
    controls.boost = button(mapping.boost);
    for (size_t i = 0; i < mapping.commandButtons.size(); ++i)
        navigation.sample(i, button(mapping.commandButtons[i]), armed);
    if (!armed && wheelReleased(controls)) {
        armed = true;
        const auto id = stick ? SDL_JoystickInstanceID(stick) : -1;
        std::lock_guard lock(buttonMutex);
        watching = id;
    }
    if(preferPhysicalSteering && hasPhysicalSteering()) controller.steer=0.f;
    return armed ? mergeControls(controller,controls) : controller;
}
}
