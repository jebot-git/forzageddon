# Multiplayer for the Welsh rally region

Desktop, PC OpenXR and Quest clients join the same eight-driver dedicated server through XR64’s ENet transport. Free drive and the four Cardiff courses run in separate groups. The server owns membership, countdowns, accepted takedown awards and finishing order. Clients run vehicle dynamics and send their poses. [Operator and player instructions](../README.md#online-free-drive-and-cardiff-races)

## Implemented protocol

The server negotiates protocol 4 and a fingerprint of the region and vehicle catalogue, then assigns a room epoch and driver ID. Membership, public driver identities, appearance changes, leave and visibility use reliable messages. Clients send six quantized position and orientation values on channel 2. A moving car can publish at 20 Hz. A parked car refreshes periodically. The server sends nearby changed poses on a fixed 20 Hz clock and distant baselines at 4 Hz beyond 270 horizontal metres. Each receiver gets remote cars only. Hidden drivers stay in the room and receive membership and keepalives. Clients interpolate small movements, and stale poses expire after 750 ms.

Opening the workshop, pausing or entering a solo event hides the car while keeping its room slot. Losing the service clears remote cars and starts a reconnection attempt. A full room or incompatible build reports the reason in the menu. The dedicated service has one room and accepts compatible clients up to its eight-driver limit. Admission currently has no account or invitation check. [Session implementation](../src/online_session.cpp) · [Client integration](../src/online_drive.cpp) · [Protocol tests](../tests/online.cpp)

### Cardiff race verification

All four courses completed an eight-driver heat on the Linux dedicated server. Seven Linux clients and one native ARM64 client on a Quest Pro joined through the course browser. Each client saw seven other cars and eight classified finishers on every course. The test placed cars at successive gate approaches and drove them across using the normal game physics. The Quest client ran headless over LAN Wi-Fi.

A separate two-driver test checks grid spacing, countdown, scoring an AI rival while drifting, a human-to-human wreck, recovery penalties, shared standings and the return to free drive. The repeatable server smoke also exercises four simultaneous two-driver heats.

```sh
./build-server/forza_test_online --cardiff 127.0.0.1:29597
ctest --test-dir build -R '^forza_online_drive$' --output-on-failure
```

### Earlier free-drive measurements (protocol 3)

Protocol 3 was exercised over direct internet UDP on the Mecha Hack XR host. Eight synthetic drivers sent moving poses for 12 seconds per layout after joining. All 56 directed driver pairs received fresh positions. Aggregate traffic received by the eight clients was 30.84 kB/s (track), 19.49 kB/s (mixed), 6.46 kB/s (spread). Track used North Forest Circuit, mixed split the drivers four per circuit, and spread placed each driver beyond the 270 m visibility radius of every other driver. These are ENet bytes excluding IP/UDP headers. The spread test delivered 4.00 fresh poses per second per pair. In separate six-second production-client checks, a lone parked driver exchanged six keepalives in each direction and a workshop client received zero car snapshots.

Two Linux game clients joined the dedicated process through separate UDP forwarders that delayed traffic by 22–38 ms each way and dropped every 50th datagram. Both clients received the other driver's pose. The parked observer rendered the moving car on the road. A simulated OpenXR client also joined through its menu, drove, paused and left while a second client observed the membership and visibility changes. Testing on separate internet connections and on a physical Quest is pending. [Desktop capture](online-free-roam.jpg)

Eight headless Linux clients joined the staged dedicated binary over loopback. Each received the other seven distinct cars. A ninth client received “Session full” and successfully joined after a driver left.

The headless test covers capacity, protocol and content mismatch, pose ordering and expiry, leave, and reconnection after a server restart. The client build adds a test for gameplay visibility when switching between driving, tuning and solo races.

```sh
cmake --build build-server --target forza_test_online
ctest --test-dir build-server -R '^forza_online$' --output-on-failure
```

## What the game can reuse

Forzageddon already runs cars at 120 Hz on desktop and Quest. Its 267.2 km road graph, 256 m terrain chunks and 24 event sites ship locally. A room can identify a course, garage, vehicle and tuning setup by versioned IDs. Clients can render road geometry and radio music from their own install. Send a content fingerprint covering routes, collision data, setup tables and actor definitions during admission so every driver uses the same road. Keep radio playback, headset pose, cockpit and menus local. [Regional data](../data/region/README.md) · [Event catalogue](../README.md#explore-the-welsh-rally-region) · [Desktop loop](../src/main.cpp) · [Quest loop](../src/quest_runtime.cpp)

The main integration cost is simulation ownership. `Game` owns one car, one checkpoint cursor, one score, a local career and a global event mode. `Game::start` replaces the population, clears clocks and positions the car at its grid. A timed event removes public road users and an open event panel pauses `Game::step`. Calling that method once per guest would reset or advance other drivers’ worlds. Extract per-driver car/input, damage, score and progress from shared time, NPCs and collision resolution. The lap ghost already demonstrates rendering a second pose, but its recorded samples lack a live driver’s input history and reconciliation state. [Game state](../src/game.hpp) · [Event and population lifecycle](../src/game.cpp) · [Ghost drawing](../src/render.cpp)

## Proposed convoy and race lifecycle

Forza Horizon 5 offers convoy invitations in shared free roam, and its map events support joining with friends. Forzageddon can reproduce the useful interaction at an existing roadside sign. The convoy, race entrants and network authority should have distinct IDs so a social leader can leave or transfer leadership without invalidating a race result. [Forza’s convoy guide](https://support.forza.net/hc/en-us/articles/40597413296147-How-to-Enable-Cross-Play-with-Friends-on-Forza-Horizon-5) · [Forza’s map-event example](https://forza.net/news/forza-horizon-5-gamescom-2024)

| State | Driver experience and authoritative action |
| --- | --- |
| Join and roam | Join through the configured service, negotiate build and content, then receive a driver ID, simulation tick, current weather, nearby actor baselines and convoy roster. Give the joining car a clear road spawn. Convoy members can share a waypoint and separate across the map. |
| Challenge | At a signed event, any member proposes the site and rules to selected drivers. The dedicated server checks availability, sends invitations with an expiry, and accepts each response once. Declining, timing out and opening the workshop leave free roam running. |
| Grid and go | When at least two entrants are ready, freeze their setup, reserve distinct grid poses and publish a start tick in the future. Give the race its own instance, traffic policy and gate list. Nonparticipants stay in the shared roam world. A late joiner can spectate or wait. |
| Race | The authority checks ordered gate crossings, finish time, resets and penalties, and resolves contact once per pair. Start with one authored circuit and one rally. A later point-to-point challenge can use connected road links between agreed map positions, with its path and gates fixed by the server before invitations are accepted. |
| Results and return | Finalize once per `(room, race, driver)`, break time ties by the server’s crossing order or declare a tie, and send results reliably. Rejoin roam at a clear position near the finish. Keep casual online results separate from local career awards until persistence and eligibility are defined. |

## Topology and transport

Players connect outward to one dedicated UDP endpoint. They never need to open a port on their own router. The standalone server target runs without SDL, graphics drivers, a headset or assets. Operators can run one room per server process. A future matchmaking service can select among those rooms based on available slots, region and invitations.

At engine revision `7ee10a7`, `xr64::Engine::publish` sends reliable JSON objects and broadcasts to every peer on a host. `Engine::poll` returns strings and strips peer/channel metadata. The prototype uses `iron::coop::Transport` directly behind its game-session interface. Its channel 0 is reliable and ordered for admission, race transitions and confirmed results. Channel 1 carries unreliable sequenced snapshots and channel 2 carries unreliable sequenced controls. `Event::peer` identifies which connection sent an input, and `broadcastEncoded` can reuse a CBOR payload across peers sharing a view. The optional JSON-over-TCP `avp::net::Connection` is a separate ordered transport. [XR64 façade](https://github.com/jebot-git/xr-engine/blob/7ee10a709f22186f1e03d50e135a819974fd6a6b/src/xr64.cpp) · [ENet session implementation](https://github.com/jebot-git/xr-engine/blob/7ee10a709f22186f1e03d50e135a819974fd6a6b/src/net/session.cpp) · [TCP interface](https://github.com/jebot-git/xr-engine/blob/7ee10a709f22186f1e03d50e135a819974fd6a6b/include/net/network.hpp)

The ENet host allocates 128 peer slots. A playable room capacity needs its own load test. The wrapper bounds incoming messages at 8 KiB on a server and 1 MiB on a client. It skips new snapshots for peers with over 256 KiB queued. Keep routine unreliable updates below a conservative 1,200-byte application budget and split actor sets across ticks. An independent snapshot or periodically repeated baseline lets a guest recover after missing a datagram. [Engine transport limits](https://github.com/jebot-git/xr-engine/blob/7ee10a709f22186f1e03d50e135a819974fd6a6b/src/net/session.cpp) · [Snapshot codec](https://github.com/jebot-git/xr-engine/blob/7ee10a709f22186f1e03d50e135a819974fd6a6b/src/net/snapshot_packet.cpp)

## Design for authoritative racing

- **Driver inputs.** As an initial budget, collect controls at the local 120 Hz tick, send sequence-numbered batches at 30 Hz and snapshot relevant actors at 20 Hz. Include recent samples and counters for shifts or recovery, so one lost packet cannot erase an edge-triggered command. The authority binds each input to its admitted peer and validates control ranges, ordering, cooldowns and elapsed ticks. Predict only the local car and reconcile against the last processed input. Interpolate other cars between snapshots, starting with about 100 ms of history and measuring the added delay at close contact.
- **NPCs and crashes.** The current population includes 197 traffic patrols, and local activation uses a 224 m square half-extent around one car. Simulate the union of occupied areas, deduplicate actors by stable IDs and send each guest only relevant actors plus distant convoy markers. Give spawned actors a generation and send retirement so reused IDs cannot revive a previous wreck. Physical traffic, impacts, deaths, event score, damage, water recovery and gate progress belong to the authority. Send confirmed event IDs and seed cosmetic debris locally. Timed-race entrants can use the existing traffic-free course policy in their instance. [Traffic fleet](model-references.md#civilian-traffic) · [Actor activation and collisions](../src/mayhem.cpp)
- **Loss and return.** Stop extrapolating stale input after a short bounded interval, neutralize controls and ghost the absent car before removing it to prevent blocking a grid. Reserve the driver’s slot briefly. Rejoining requires a fresh authenticated session binding, the matching race epoch and a complete baseline. After the grace period mark an entrant DNF. Guest departures leave remaining cars running. Transfer the convoy leader role explicitly. A driver leaving has no effect on server ownership. A server restart should invalidate the old race epoch and preserve already committed results.
- **VR.** Keep UDP service and CBOR decode off the headset render deadline, with a bounded queue read by the simulation. Maintain head tracking during reconciliation and move the vehicle pose without snapping the physical head. A headset losing focus stops sending drive commands and continues through the same disconnect policy. Validate packet encoding, simulation tick time and memory on a real Quest when traffic and eight drivers converge.

## Earlier synthetic transport measurements

The measurements below used the pinned engine in a temporary build with upstream ENet **1.3.18** (`2662c0d`), system nlohmann JSON and Threads. Its `network` test passed ten consecutive runs. The test exercises a TCP listener, an ENet control exchange, snapshot encoding, a room-worker barrier and voice relay packet delivery. The build used the engine’s existing ENet integration. [Engine test source](https://github.com/jebot-git/xr-engine/blob/7ee10a709f22186f1e03d50e135a819974fd6a6b/tests/check_net.cpp) · [ENet release](https://github.com/lsalzman/enet/releases/tag/v1.3.18)

A second Linux probe bound a server and three clients to `127.0.0.1`. For 5 seconds it generated four player and eight NPC records per snapshot. Each quantized record contained an ID, three coordinates, yaw, two velocity components, pitch, roll and damage flags. It broadcast 100 CBOR snapshots on channel 1, sent 150 samples per guest on channel 2 and delivered start/finish to each guest on channel 0. One guest then disconnected gracefully and reconnected as a fresh transport peer. The optional Linux probe source and forwarding implementation are included with the project. The impaired run passed each guest through its own local UDP forwarder, delaying datagrams 22–38 ms each way and dropping every 50th datagram in each direction. [Probe source](../tools/multiplayer-evaluation/probe.cpp) · [Local impairment forwarder](../tools/multiplayer-evaluation/loopback_link.hpp)

| Measurement | Direct loopback | With simulated delay and loss |
| --- | ---: | ---: |
| Snapshots delivered across three clients | 300 / 300 | 294 / 300 |
| Inputs delivered at server | 450 / 450 | 441 / 450 |
| Reliable phase notices delivered | 6 / 6 | 6 / 6 |
| Snapshot tick order at each receiver | Increasing | Increasing |
| Server ENet bytes sent / received | 86,886 / 12,032 | 86,892 / 11,834 |
| Server datagrams sent / received | 357 / 489 | 360 / 497 |
| Server queue-pressure snapshot drops | 0 | 0 |
| Graceful disconnect and new connection | Passed | Passed |

Snapshots occupied 271–280 application bytes, averaging 277.33. The direct host sent **17.38 kB/s total**, or **5.79 kB/s per remote guest**, and received 2.41 kB/s total. At this sparse load, a four-remote-player dedicated room would send about **83 MB per fully occupied hour** if per-peer traffic scaled linearly. Budget egress as occupied client-hours × measured bytes per client-hour × provider rate. Budget simulation separately by active areas and contact density. ENet’s counters exclude IP/UDP and Wi-Fi overhead. Vehicle dynamics, voice, application-level resume, headset frame time, NAT behavior and crowded race grids still need separate tests.

An abrupt socket close behaved differently from leaving gracefully. Two local runs observed the server-side disconnect after 3.57 s and 5.62 s respectively. The transport configures a 3–8 s timeout range. Apply the stale-input brake before waiting for a transport disconnect event. [Timeout policy](https://github.com/jebot-git/xr-engine/blob/7ee10a709f22186f1e03d50e135a819974fd6a6b/src/net/session.cpp)

### Reproduce on Linux

Run these commands from the Forzageddon root with its pinned `engine` submodule available. Prerequisites are a C/C++20 toolchain, Git, CMake, Ninja, pthreads, pkg-config and the nlohmann JSON development package. CMake writes its products in a temporary directory. The clean and impaired runs both print the payload and transport counters. Scheduling, acknowledgement traffic and abrupt disconnect timings can vary between runs.

```sh
MP_BUILD=$(mktemp -d)
mkdir -p "$MP_BUILD/deps"
git clone --depth 1 --branch v1.3.18 https://github.com/lsalzman/enet.git "$MP_BUILD/deps/enet"
cmake -S engine -B "$MP_BUILD/xr" -GNinja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DBUILD_TESTING=ON -DXRENGINE_DEPS_DIR="$MP_BUILD/deps"
cmake --build "$MP_BUILD/xr" --target check_net -j3
ctest --test-dir "$MP_BUILD/xr" -R '^network$' --repeat until-fail:10 --output-on-failure
c++ -std=c++20 -O2 -pthread -Iengine/include/net -I"$MP_BUILD/deps/enet/include" \
  tools/multiplayer-evaluation/probe.cpp "$MP_BUILD/xr/libxrengine-net.a" \
  "$MP_BUILD/xr/deps/enet/libenet.a" -o "$MP_BUILD/probe"
"$MP_BUILD/probe" --abrupt
"$MP_BUILD/probe" --impaired
```

## Next milestones

1. **Internet playtest.** Run the dedicated process on a reachable internet host and connect a physical Quest and desktop from separate networks. Record pose age, user-visible delay, server throughput and stereo frame misses. Exercise headset suspension, endpoint loss, rejection, and reconnection.
2. **Ad-hoc races.** Let a driver propose a signed course to other room members. Introduce a server-owned invitation, start tick, checkpoint order and results record. Verify that two entrants can finish while a third driver stays in free roam or visits the workshop.
3. **Shared simulation and public operation.** Move vehicle contacts and race results to an authoritative simulation before publishing competitive scores. Add authenticated sessions, protected traffic, and room allocation before offering open matchmaking. Measure crowded-grid cost and sustainable player count using real driving sessions.
