#include "wheel.hpp"
#include "virtual_wheel.hpp"
#include <SDL.h>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <limits>

int main() {
    if (SDL_InitSubSystem(SDL_INIT_JOYSTICK) != 0) { std::cerr << SDL_GetError(); return 1; }
    const auto configPath = std::filesystem::temp_directory_path() /
        ("fz-virtual-wheel-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".cfg");
    SDL_setenv("FZ_WHEEL_CONFIG", configPath.string().c_str(), 1);
    // Select the test device even when the host running CTest has a racing rig attached.
    std::ofstream(configPath) << "device=Virtual\n";
    int failures = 0;
    auto check = [&](bool ok, const char* message) { if (!ok) { ++failures; std::cerr << message << '\n'; } };
    {
        fz::WheelFeedbackModel model;
        fz::Car car;
        car.wheels[0].aligningMoment=50.f;
        car.wheels[1].aligningMoment=17.5f;
        check(model.sample(car,100,false,.4f,false).torque==.2f,"Front tire moments determine steering force");
        check(model.sample(car,100,false,.4f,true).torque==-.2f,"Force inversion preserves gain");
        car.wheels[0].aligningMoment=-200.f;
        check(model.sample(car,100,false,.3f,false).torque==-.3f,"Force is bounded by the configured gain");
        car.wheels[0].aligningMoment=std::numeric_limits<float>::quiet_NaN();
        check(model.sample(car,100,false,1.f,false).torque==0.f,"Invalid torque samples stay neutral");
        car={};
        const auto start=std::numeric_limits<std::uint32_t>::max()-4;
        check(model.sample(car,start,true,.5f,false).lowRumble==.85f,"Impact starts rumble immediately");
        check(model.sample(car,start+20u,false,.5f,false).torque>0.f,"Impact pulse survives clock wrap");
        check(model.sample(car,start+180u,false,.5f,false).lowRumble==0.f,"Impact pulse expires at 180 ms");
        model.sample(car,500,true,1.f,false);
        model.reset();
        const auto resumed=model.sample(car,525,false,1.f,false);
        check(resumed.torque==0.f && resumed.lowRumble==0.f && resumed.highRumble==0.f,
              "Disarming discards the impact pulse before resuming");
    }
    {
        fz::VirtualWheel wheel;
        std::array<fz::TrackedGrip,2> grips{{{-.2f,1.f,-.4f,true,false},{.2f,1.f,-.4f,true,false}}};
        auto read=[&](bool enabled=true) { return wheel.steer(grips,1.f,0.f,enabled); };
        check(!read(),"Released grips leave normal steering available");
        grips[0].held=grips[1].held=true;
        check(read().value_or(5.f)==0.f,"Grabbing with level hands centers the virtual wheel");
        grips[0].y=1.2f;
        grips[1].y=.8f;
        check(read().value_or(0.f)>.6f,"Clockwise hand rotation steers right");
        for(auto& grip:grips) { grip.x+=.6f; grip.y+=.45f; grip.z+=.15f; }
        check(read().value_or(0.f)>.6f,"Moving both hands together leaves the steering angle intact");
        const auto heldAngle=read();
        grips[0].tracked=false;
        check(read()==heldAngle,"One tracked hand retains the wheel during occlusion");
        grips[1].tracked=false;
        check(read()==heldAngle,"Both occluded hands retain the wheel while squeezed");
        grips[0].tracked=grips[1].tracked=true;
        grips[0].x+=.14f;
        check(read()==heldAngle,"Reacquiring a displaced pose preserves steering");
        grips[0].held=grips[1].held=false;
        check(!read(),"Releasing the final grip gives steering back to the stick");

        grips={{{-.2f,1.f,-.4f,true,true},{.2f,1.f,-.4f,false,false}}};
        check(read().value_or(5.f)==0.f,"Left hand can acquire with no right pose");
        grips[0].x=-.14f;
        grips[0].y=1.14f;
        const auto oneHandTurn=read();
        check(oneHandTurn.value_or(0.f)>.6f,"Left hand alone turns clockwise");
        grips[1]={0.f,1.2f,-.4f,true,true};
        check(read()==oneHandTurn,"Joining at another point on the rim leaves the wheel steady");
        grips[0].held=false;
        check(read()==oneHandTurn,"Releasing the initial hand preserves the steering angle");
        grips[0].x=.15f;
        grips[0].y=1.05f;
        grips[1].x=.14f;
        grips[1].y=1.14f;
        check(read().value_or(0.f)>.99f,"Right hand can keep turning as the left is repositioned");
        grips[1].x=.2f;
        grips[1].y=1.f;
        check(read().value_or(0.f)>.99f,"Extra travel at lock keeps a bounded wheel angle");
        grips[1].x=.14f;
        grips[1].y=1.14f;
        check(read().value_or(2.f)<.5f,"Turning away from lock immediately unwinds the wheel");
        const auto beforeHandoff=read();
        grips[0].held=true;
        grips[1].held=false;
        check(read()==beforeHandoff,"A same-frame handoff keeps the current steering");
        grips[0].held=false;
        read();
        grips={{{1.f,1.f,-.2f,true,true},{1.f,1.f,.2f,true,true}}};
        check(wheel.steer(grips,0.f,1.f,true).value_or(5.f)==0.f,"A yawed seat still centers the wheel");
        grips[0].y=.82f;
        grips[1].y=1.18f;
        check(wheel.steer(grips,0.f,1.f,true).value_or(0.f)<-.5f,"Rotating counterclockwise in the yawed seat steers left");
        check(!read(false),"A menu or physical wheel disables gestures immediately");
        grips={{{0.f,1.2f,-.5f,true,true},{}}};
        const std::array<float,2> hub{0.f,1.f};
        check(wheel.steer(grips,1,0,true,hub).value_or(5.f)==0.f,
              "Held single grip acquires when returning from a menu");
        grips[0].x=.1414f;
        grips[0].y=1.1414f;
        check(wheel.steer(grips,1,0,true,hub).value_or(0.f)>.6f,
              "A one-handed grab at twelve o'clock turns about the visible wheel hub");
        check(wheel.shift(1.f,true)==0 && wheel.shift(0.f,true)==0 &&
              wheel.shift(1.f,true)==1 && wheel.shift(1.f,true)==0 &&
              wheel.shift(0.f,true)==0 && wheel.shift(-1.f,true)==-1,
              "Gear selector requires neutral and emits one shift per movement");
        check(wheel.shift(0.f,false)==0 && wheel.shift(.9f,true)==0,
              "A held gear selector cannot shift after leaving a menu");
    }
    {
        fz::Wheel wheel;
        check(!wheel.virtualWheelEnabled() && wheel.setVirtualWheel(true),"Tracked steering is off by default and can be saved");
        fz::WheelMapping stored;
        stored.load(configPath);
        check(stored.virtualWheel && stored.device=="Virtual","Persisting steering choice preserves wheel mapping");
        check(wheel.setVirtualWheel(false),"Touch stick choice can be saved");
        stored.load(configPath);
        check(!stored.virtualWheel,"Saved Touch stick choice survives reload");
    }
    auto attach = [] { return SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_WHEEL, 4, 9, 1); };
    int index = attach();
    SDL_Joystick* rig = index < 0 ? nullptr : SDL_JoystickOpen(index);
    if (!rig) { std::cerr << SDL_GetError(); return 1; }
    auto set = [&](int i, Sint16 value) { check(SDL_JoystickSetVirtualAxis(rig, i, value) == 0, "virtual axis"); };
    auto button = [&](int index, bool down) {
        check(SDL_JoystickSetVirtualButton(rig, index, down) == 0, "virtual button");
    };
    auto buttons = [&](bool down) {
        for (int i = 0; i < 2; ++i) SDL_JoystickSetVirtualButton(rig, i, down);
    };
    {
        fz::Wheel wheel;
        set(1, 32767); set(2, 32767); wheel.sample(true);
        check(wheel.hasPhysicalSteering(),"An attached mapped steering axis can take priority");
        SDL_JoystickSetVirtualHat(rig,0,SDL_HAT_UP);
        wheel.sample(true);
        check(wheel.commands().menuUp,"Wheel hat navigates menus");
        wheel.sample(true);
        check(!wheel.commands().menuUp,"Held wheel hat repeated");
        SDL_JoystickSetVirtualHat(rig,0,SDL_HAT_DOWN);
        wheel.sample(true);
        check(wheel.commands().menuDown,"Wheel hat changes direction");
        SDL_JoystickSetVirtualHat(rig,0,SDL_HAT_CENTERED);
        for (int i = 2; i <= 8; ++i) button(i, true);
        wheel.sample(true);
        auto commands = wheel.commands();
        check(commands.cycle && commands.recover && commands.recenter && commands.restart && commands.guide && commands.shiftDown && commands.shiftUp,
              "navigation buttons and shift paddles map to distinct commands");
        wheel.sample(true);
        check(!wheel.commands().cycle, "held button emits one cycle");
        for (int i = 2; i <= 8; ++i) button(i, false);
        wheel.sample(true);
        button(2, true); SDL_JoystickUpdate(); button(2, false); SDL_JoystickUpdate();
        wheel.sample(true);
        check(wheel.commands().cycle && !wheel.commands().cycle, "short press between frames fires exactly once");
        set(0, -18000); set(1, -32768); set(2, 6000); buttons(true);
        auto simultaneous = wheel.sample(true);
        check(simultaneous.steer < -0.5f && simultaneous.throttle > 0.99f, "left steering and full throttle");
        check(simultaneous.brake > 0.35f && simultaneous.brake < 0.45f, "independent proportional braking");
        check(simultaneous.handbrake && simultaneous.boost, "held wheel buttons");
        button(2, true); wheel.sample(true);
        check(wheel.sample(false).throttle == 0.f && !wheel.sample(true).boost, "focus loss disarms wheel");
        set(1, 32767); set(2, 32767); buttons(false); wheel.sample(true);
        check(!wheel.commands().cycle, "pending and held cycle discarded across focus change");
        button(2, false); wheel.sample(true); button(2, true); wheel.sample(true);
        check(wheel.commands().cycle, "released navigation button fires again");
        set(1, -32768); check(wheel.sample(true).throttle > 0.99f, "pedal release rearms");
        SDL_JoystickDetachVirtual(index);
        check(wheel.sample(true).throttle == 0.f && !wheel.hasPhysicalSteering(),
              "Disconnect clears held pedal and restores tracked steering availability");
        SDL_JoystickClose(rig);
        index = attach(); rig = SDL_JoystickOpen(index);
        if (!rig) { std::cerr << SDL_GetError(); return 1; }
        button(2, true); set(1, 32767); set(2, 32767); wheel.sample(true);
        check(!wheel.commands().cycle, "held navigation button at hotplug does not select an event");
        set(0, 13000); check(wheel.sample(true).steer > 0.3f, "hotplugged wheel resumes");
    }
    std::ofstream(configPath) << "device=Virtual\nsteer=1\nsteer_invert=1\ncombined=3\ncombined_invert=1\nsteer_deadzone=.10\ncycle=8\nguide=-1\n";
    {
        fz::Wheel wheel;
        set(1, 2000); set(3, 0); wheel.sample(true);
        button(8, true); button(6, true); wheel.sample(true);
        auto remapped = wheel.commands();
        check(remapped.cycle && !remapped.guide, "command remap and disable");
        set(3, -32768); auto forwards = wheel.sample(true);
        check(forwards.throttle == 1.f && forwards.brake == 0.f && forwards.steer == 0.f, "combined pedal and steering deadzone");
        set(3, 32767); set(1, 18000); auto braking = wheel.sample(true);
        check(braking.throttle == 0.f && braking.brake == 1.f && braking.steer < -0.45f, "inverted steering and combined brake");
    }
#if SDL_VERSION_ATLEAST(2,24,0)
    SDL_VirtualJoystickDesc peripheral{};
    peripheral.version=SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
    peripheral.type=SDL_JOYSTICK_TYPE_UNKNOWN;
    peripheral.naxes=3;
    peripheral.nbuttons=10;
    peripheral.name="Test standalone racing controls";
    const int peripheralIndex=SDL_JoystickAttachVirtualEx(&peripheral);
    SDL_Joystick* aux=SDL_JoystickOpen(peripheralIndex);
    std::ofstream(configPath) << "device=Virtual\npedal_device=standalone racing\nshifter_device=standalone racing\n"
                                 "handbrake_device=standalone racing\nthrottle=0\nbrake=1\nhandbrake_axis=2\n"
                                 "handbrake=-1\ngear_reverse=5\ngear_1=6\ngear_2=7\n";
    check(aux, "standalone pedal/shifter/handbrake attached");
    if (aux) {
        fz::Wheel wheel;
        for(int i=0;i<3;++i) SDL_JoystickSetVirtualAxis(aux,i,32767);
        check(wheel.sample(true).selectedGear==0,"released H-pattern switches select neutral");
        SDL_JoystickSetVirtualAxis(aux,0,-32768);
        SDL_JoystickSetVirtualAxis(aux,1,12500);
        SDL_JoystickSetVirtualAxis(aux,2,0);
        SDL_JoystickSetVirtualButton(aux,7,1);
        auto input=wheel.sample(true);
        check(input.throttle>.99f && input.brake>.25f && input.handbrakePressure>.45f && input.selectedGear==2,
              "separate device controls pedals, analog handbrake and direct gear selection");
        SDL_JoystickSetVirtualButton(aux,5,1);
        check(wheel.sample(true).selectedGear==0,"ambiguous H-pattern switches disengage gears");
        SDL_JoystickSetVirtualButton(aux,7,0);
        check(wheel.sample(true).selectedGear==-1,"mapped reverse switch drives reverse selection");
        SDL_JoystickDetachVirtual(peripheralIndex);
        check(wheel.sample(true).throttle==0.f,"disconnect clears separate pedal");
        SDL_JoystickClose(aux);
    }
    struct Motors {
        std::atomic<Uint16> low{},high{};
        std::thread::id samplingThread=std::this_thread::get_id();
        std::atomic<bool> workerOutput{};
        int success{};
    } motors;
    SDL_VirtualJoystickDesc controller{};
    controller.version=SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
    controller.type=SDL_JOYSTICK_TYPE_GAMECONTROLLER;
    controller.naxes=SDL_CONTROLLER_AXIS_MAX;
    controller.nbuttons=SDL_CONTROLLER_BUTTON_MAX;
    controller.name="Test mapping controller";
    controller.userdata=&motors;
    controller.Rumble=[](void* data,Uint16 low,Uint16 high) {
        auto& output=*static_cast<Motors*>(data);
        output.workerOutput=std::this_thread::get_id()!=output.samplingThread;
        output.low=low;
        output.high=high;
        return output.success;
    };
    const int controllerIndex=SDL_JoystickAttachVirtualEx(&controller);
    SDL_Joystick* pad=SDL_JoystickOpen(controllerIndex);
    std::ofstream(configPath) << "device=Unplugged wheel\ngamepad_device=Test mapping controller\n";
    check(pad && SDL_IsGameController(controllerIndex),"SDL recognizes virtual controller");
    if(pad) {
        // Some sdl2-compat releases pass the SDL2 callback's int result through
        // to SDL3 as a bool. Probe the virtual device to honor either convention.
        if(SDL_JoystickRumble(pad,1,1,10)!=0) {
            motors.success=1;
            SDL_JoystickRumble(pad,1,1,10);
        }
        SDL_JoystickRumble(pad,0,0,0);
        fz::Wheel wheel;
        SDL_JoystickSetVirtualAxis(pad,SDL_CONTROLLER_AXIS_TRIGGERLEFT,-32768);
        SDL_JoystickSetVirtualAxis(pad,SDL_CONTROLLER_AXIS_TRIGGERRIGHT,-32768);
        wheel.sample(true);
        SDL_JoystickSetVirtualAxis(pad,SDL_CONTROLLER_AXIS_TRIGGERRIGHT,32767);
        SDL_JoystickSetVirtualAxis(pad,SDL_CONTROLLER_AXIS_LEFTX,-18000);
        SDL_JoystickSetVirtualButton(pad,SDL_CONTROLLER_BUTTON_A,1);
        SDL_JoystickSetVirtualButton(pad,SDL_CONTROLLER_BUTTON_LEFTSHOULDER,1);
        SDL_JoystickSetVirtualButton(pad,SDL_CONTROLLER_BUTTON_DPAD_UP,1);
        const auto input=wheel.sample(true);
        auto commands=wheel.commands();
        check(input.throttle>.99f && input.steer<-.45f && input.handbrake && commands.shiftDown,
              "controller triggers, stick, handbrake and shift paddle drive without a wheel");
        check(commands.menuAccept && commands.menuUp && !commands.menuDown,
              "D-pad Up and A supply independent menu actions");
        SDL_JoystickSetVirtualButton(pad,SDL_CONTROLLER_BUTTON_DPAD_UP,0);
        SDL_JoystickSetVirtualButton(pad,SDL_CONTROLLER_BUTTON_DPAD_DOWN,1);
        wheel.sample(true);
        commands=wheel.commands();
        check(commands.menuDown && !commands.menuAccept && !commands.menuUp,
              "D-pad Down emits one action and held A does not repeat");
        wheel.feedback({},true,true);
        for(int i=0;i<200 && (!motors.workerOutput || !motors.high);++i) SDL_Delay(1);
        check(motors.workerOutput && motors.low>0 && motors.high>0,"impact sends low and high frequency controller rumble");
        wheel.sample(false);
        for(int i=0;i<200 && motors.high;++i) SDL_Delay(1);
        check(motors.low==0 && motors.high==0,"focus loss clears rumble");
        SDL_JoystickDetachVirtual(controllerIndex);
        SDL_JoystickClose(pad);
    }
#endif
    SDL_JoystickDetachVirtual(index);
    SDL_JoystickClose(rig);
    SDL_QuitSubSystem(SDL_INIT_JOYSTICK);
    std::filesystem::remove(configPath);
    return failures ? 1 : 0;
}
