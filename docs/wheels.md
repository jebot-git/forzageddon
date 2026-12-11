# Steering wheels and pedals

On desktop and in PCVR, connect a wheel that SDL2 exposes as a joystick. Release both pedals and driving buttons once after connecting or returning focus. If a driver reports pedal positions only after the first movement, press and release each pedal. The game checks for new devices and clears wheel input when a device disconnects. Keyboard and XR controls can drive alongside the wheel.

## Tracked steering in VR

In the OpenXR main menu, set **Steering** to **Tracked wheel**. Squeeze either controller grip to take the rim and move that hand around the wheel to steer. Keep one grip held while releasing and repositioning the other hand. If tracking drops while a grip is held, steering keeps its last angle until tracking returns. Release both grips to return to stick steering.

The right trigger accelerates and the left trigger brakes. **A** is the handbrake and **B** is boost. In manual mode, tap the left thumbstick up or down to shift while keeping both grips held. With a physical steering axis connected, that axis takes priority. The tracked steering choice stays saved for when you disconnect it.

You can also set `virtual_wheel=1` in `wheel.cfg`. On Linux the menu saves to the profile named by `FZ_WHEEL_CONFIG`, or to `$XDG_CONFIG_HOME/forzageddon/wheel.cfg` (normally `~/.config/forzageddon/wheel.cfg`). The per-user profile overrides any launch-directory profile. On Quest the menu saves to the app’s internal profile. Set `virtual_wheel=0` to select Touch stick steering again.

## Desktop mapping

The default selects the first SDL wheel, then an unclassified joystick if necessary. Axis 0 steers, axis 1 accelerates and axis 2 brakes. Each pedal defaults to +32767 at rest and −32768 at full travel. Button 0 is the handbrake and button 1 is boost. Brake and throttle remain independent when the hardware provides separate axes.

Use `cycle` to pin the next circuit, rally or crash junction in free roam. Drive to the sign, slow to a stop and press `restart` to view the event. Press it again to join. During a run, `cycle` opens the leave-event prompt. Navigation buttons trigger on press and can be used from the seated driving position.

| Action | Profile key | Desktop button index | Standalone Android key code |
| --- | --- | ---: | --- |
| Pin next event / leave current event | `cycle` | 2 | 99 (X) |
| Recover car | `recover` | 3 | 100 (Y) |
| Recenter headset view | `recenter` | 4 | 102 (L1) |
| Enter site / confirm | `restart` | 5 | 103 (R1) |
| Open main menu / go back | `guide` | 6 | 108 (START) |

Place `wheel.cfg` in the launch directory or set `FZ_WHEEL_CONFIG` to a file path. The file is read at startup. This example selects a wheel by a case-sensitive substring of its SDL name and enables logging. `trace=1` prints raw values for the first 16 axes and changes for the first 32 buttons. Move one control at a time to identify its index and resting endpoint.

```ini
device=Wheel
trace=1
steer=0
throttle=1
brake=2
handbrake=0
boost=1
cycle=2
recover=3
recenter=4
restart=5
guide=6
shift_down=7
shift_up=8
throttle_invert=1
brake_invert=1
steer_deadzone=0.045
pedal_deadzone=0.035
```

- Set `steer_invert=1` when right lock reads negative. Set `throttle_invert=0` or `brake_invert=0` for a pedal that starts at the negative endpoint.
- Set `throttle_half=1` or `brake_half=1` for pedals that start at the centre of a signed axis. Inversion chooses the active half.
- For a single shared pedal axis, set `combined` to its index. Positive travel accelerates and negative travel brakes. `combined_invert=1` swaps the two. A shared axis can express only one pedal at a time.
- Axis and button indexes start at zero. Set an index to `-1` to disable it. Deadzones range from `0` to `0.95` as a fraction of control travel. Values outside the deadzone scale to full deflection.

## Quest standalone

### Logitech G29 over USB (experimental)

Connect the powered wheel through a USB-C host/data adapter, open the game and grant Android access to the wheel. The driver claims the Logitech HID interface directly in the app. A supported G29 that initially identifies as a Driving Force wheel switches to native mode and may prompt again. Release the pedals and buttons, centre the D-pad and put an attached shifter in neutral to enable input after connecting or returning to the game.

The wheel steers, the accelerator and brake work independently, and the paddles shift. Cross applies the handbrake or confirms a menu choice. Circle boosts, Square cycles events, Triangle recovers, L2 recenters, R2 interacts and Options opens the menu. The D-pad and paddles navigate menus. Steering forces use front-tire aligning moments, surface texture and impacts. The game stops sending torque when leaving driving mode or losing focus.

Use `g29.cfg` in the same internal or external files directory as `wheel.cfg`. Its axis indices are 0 for steering, 1 for accelerator, 2 for brake and 3 for clutch. The clutch can operate a proportional handbrake with `handbrake_axis=3`. To enable an attached H-pattern shifter, set `gear_1` through `gear_6` to 12 through 17 and `gear_reverse=18`. Paddles are the default. `force_gain` defaults to 0.35, and 0 disables motor commands during driving. `force_invert=1` reverses torque direction.

Port0r v0.2.7 reports G29 input and force feedback on Quest. Its wheel implementation is private. Forzageddon implements its own transport using Android USB Host, documented G29 input captures and the Linux driver’s command format. Physical compatibility and torque direction still need a powered G29 test. [Port0r release](https://github.com/jacquesdupontd/port0r/releases/tag/v0.2.7) · [Android USB Host](https://developer.android.com/develop/connectivity/usb/host) · [G29 report captures](https://github.com/vapor-autos/g29py/blob/main/docs/button-map.md) · [Linux Logitech force feedback](https://github.com/torvalds/linux/blob/master/drivers/hid/hid-lg4ff.c)

### Other Android input devices

Quest also reads Android joystick motion events and gamepad key events. Move the steering axis with the pedals released once after connecting so the game can identify the wheel. OpenXR Touch input continues to work independently.

Android steering selects `AXIS_WHEEL` (21), then `AXIS_X` (0). Throttle tries `GAS` (22), `THROTTLE` (19) and `RTRIGGER` (18). Brake tries `BRAKE` (23), then `LTRIGGER` (17). Buttons use Android key codes 96 (A, handbrake) and 97 (B, boost). The driver-reported motion range establishes pedal endpoints. The default assumes the low endpoint is released. NDK axis IDs and button key codes differ from SDL indices. [Android NDK input constants](https://developer.android.com/ndk/reference/group/input)

Quest accepts the same file keys. `device` matches the Android device name. `steer`, `throttle` and `brake` default to `-2` for automatic selection. `trace=1` prints the matched device and selected axis IDs to `adb logcat -s FZWheel`. After launching the installed game once, copy a profile to app-specific external storage and restart the game.

```sh
adb push wheel.cfg /sdcard/Android/data/io.github.jebotgit.forzageddon/files/wheel.cfg
```

A debuggable installation also accepts an internal profile through `run-as`. Internal settings override external settings.

```sh
adb shell run-as io.github.jebotgit.forzageddon mkdir -p files
adb shell run-as io.github.jebotgit.forzageddon tee files/wheel.cfg < wheel.cfg
```

Desktop input was exercised through an SDL virtual wheel, including simultaneous analog pedals, shared pedals, button navigation, reconnect and focus changes. The Quest Pro passed on-device synthetic G29 steering, pedal, button and force-command tests, including a round trip through the Java/native bridge. USB enumeration with a real G29 and physical motor response remain unverified.


## Shift paddles and workshop

Map `shift_down` and `shift_up` to the left and right paddle button indices. SDL defaults to 7 and 8. Android defaults to the L2 and R2 button key codes (104 and 105). In manual mode each press shifts one gear. Selecting reverse requires a nearly stationary car. Neutral disconnects engine torque. In the workshop, turn the wheel to rotate the preview and use the paddles to change the selected part. The handbrake and nitro buttons move between parts, and the recenter button cycles the workshop, roster, guide and region map. On the map, use either paddle to select a waypoint. The restart button pins the selected race or travels to the selected garage. At a race sign, press it to inspect the event and again to start solo.

## Separate devices and force feedback on Linux

Set the optional device names to case-sensitive substrings of the SDL device names. Each role defaults to the steering wheel when its device setting is omitted. Axis and button indices are local to the selected device. Use `trace=1` to see the raw controls for each selected device.

```ini
device=Steering Wheel
pedal_device=USB Pedals
throttle=0
brake=1
shifter_device=USB Shifter
gear_reverse=6
gear_1=0
gear_2=1
gear_3=2
gear_4=3
gear_5=4
gear_6=5
handbrake_device=USB Handbrake
handbrake=-1
handbrake_axis=0
handbrake_invert=1
handbrake_half=0
force_gain=0.35
force_invert=0
rumble_gain=0.65
```

With any `gear_*` key configured, the H-pattern takes over gear selection and releasing the gear selects neutral. Reverse uses the accelerator. The gearbox rejects unsafe direction changes and over-rev shifts. Set the handbrake's axis index for proportional rear braking or use `handbrake` for a button.

Linux wheels exposing SDL constant-force effects receive steering torque from the front contact patches, plus road texture and crash kick. Set `force_gain` or `rumble_gain` between 0 and 1, with 0 disabling that effect. Set `force_invert=1` if the wheel pulls into a turn. Compatible gamepads receive separate low- and high-frequency rumble.

Linux desktop and PCVR discover SDL devices at startup and on hotplug. When multiple gamepads are connected, set `gamepad_device` to a case-sensitive substring of the desired SDL name. Compatible feedback devices receive output on a worker thread. Left stick steers, right trigger accelerates, left trigger brakes, A uses the handbrake, and B boosts. LB and RB shift in manual mode. D-pad Right cycles events, Y recovers, X confirms, Right Stick recenters, and Start opens the guide. Standard SDL controller mappings determine the equivalent buttons on other layouts.

## Menus and replays

In the main menu, turn the wheel past 70% left or right to move one row, then centre it for the next move. Paddles and a wheel hat also step through rows. Press the accelerator to choose and the brake to go back. Release a pedal before using it after entering a menu. In the on-screen keyboard the wheel moves between keys and the paddles change rows. The same pedals confirm and dismiss event offers. In the workshop and map, steering selects a row or destination.

Open **Replays** in the main menu to save the recent drive, browse recordings, play them, or delete one. During playback the paddles seek five seconds, the accelerator pauses or resumes, and the brake returns to the replay manager. Keyboard equivalents are Left/Right, Space and Escape.
