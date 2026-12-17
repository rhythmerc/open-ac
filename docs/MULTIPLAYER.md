# Multiplayer

Players driving together: free roam (with its traffic) and races. It is open-ac's own, players of open-ac with each
other, not Assetto Corsa's servers. This is the design, technical side first (the UX next); built so far: the links and
the session clock (milestone 0) and the lobby service's part (milestone 2's `game`).

## Decisions

The user's, 2026-12-15:

- **Its own ecosystem**, apart from AC's online (AssettoServer and the game's own servers).
- **Peer to peer**: no server of ours carries the driving; the players' machines do, the host's at the middle
  (below), and the service only introduces them.
- **Lobbies by code** through the lobby service Xelee already runs (below), as its own game there. Private lobbies
  first: public lobbies and the browser later.
- **Free roam and races**; hotlapping is not a multiplayer mode. Later (pinned): a race started from a free roam
  session, everyone placed on the grid of one of the track's layouts.
- **Everyone has the same conditions**: the host's weather and lighting. **Traffic is the same for everyone.**
- **A car a player doesn't have** is drawn as a stand-in, with a warning.
- **A relay** for players who can't reach each other directly, in the first version.
- **The host leaving ends the session**, for now.
- **AI cars in races** from the start.

## The model: each player's own car is theirs

Each machine is the authority for its own car: it runs that car's physics and sends the car's state to the others.
The host leads what has to be agreed (the settings, who is in, the conditions, a race's start). This is how the racing
games online do it, Assetto Corsa included. Two others were weighed and left:

- **Rollback** (Xelee's netcode, docs/netcode-plan.md there): on a late input every machine runs the frames since again.
  The cars' physics runs 500 times a second (`CarSim::kStep`, `src/openac/sim/car_sim.h`): 100 ms of rollback is 50
  steps of every car again, on every correction, and the Quest's CPU has no room for that.
- **Lockstep, or the same seed run everywhere**: needs every machine to compute bit for bit the same. The Quest (ARM)
  and PCs (x86) don't: compilers fuse operations differently and the maths libraries differ. One traffic car changing
  lanes on one machine and not on another (its choice turns on a 0.2 m/s² threshold, docs/TRAFFIC.md) and the cars
  around it differ from then on, within minutes.

## The shape: the host at the middle

Every guest talks to the host, and the host passes each car's state on to the others (a star), rather than every pair of
players linked (a mesh):

- **Links**: a guest has one, to the host, and joining has already tested it. A mesh of 8 has 28 links, each punched
  through two home routers, and any pair that fails needs a way around anyway (the host, or the relay).
- **The cost: a hop between two guests.** A guest's car reaches another guest through the host, its link's time and the
  other's added. The host's own car is one hop from everyone. Contact between two guests' cars is what that hurts.
- **The host's upload**: it sends every car to every other machine. A car's state is about 70 bytes, 30 times a second;
  with the packets' headers about 3.5 KB/s. 8 players: 49 streams, about 170 KB/s (1.4 Mbit/s) up from the host;
  each guest sends 3.5 KB/s and receives about 25 KB/s. Cars far from a player need far fewer states (5 a second past
  300 m), which cuts that a lot in free roam.
- **The host's Wi-Fi** carries everyone: a headset's jitter is every player's. A PC on a cable is the better host
  where there is one; a Quest host works.
- **The host is the referee anyway**: it already leads the agreements, runs a race's AI cars and counts the standings.

**Later, if contact between guests needs it**: direct links between two guests whose cars are near each other (within
about 200 m), tried when they come close; their states then go direct as well as through the host. Only a few pairs are
ever that close, so few links to punch. (Xelee does the reverse, a mesh with the host as the way around: in a fighting
game every player is always near every other.)

## How many players

- **Not drawing or simulating the cars**: the Quest already races 24 AI cars with their physics at 36 fps (docs/RACE.md,
  4.5 to 6 ms of physics a frame). Another player's car costs less than an AI car: its physics runs on its own machine.
- **The host's upload and its link**: above. 8 players are 1.4 Mbit/s from it at full rate, 12 are 3.4 Mbit/s (less
  with far cars thinned).

So **8 players** at first; 12 to 16 later, measured, with far cars thinned. Past that, a dedicated host: a headless
open-ac would make one (`--drive-check` already drives without a window).

## Lobbies and getting connected

**The lobby service** (rhythmerc/lobby-service, taken out of Xelee's `tools/xeleenet` 2026-12-15): one static Go
binary, live as XeleeNet. open-ac is a game there (`?game=open-ac` on every call; its lobbies never show in Xelee's, and
a code joins only a lobby of its own game). What it gives open-ac as it stands:

- No accounts: an Ed25519 key made at install is the player's identity, signed in by signing the service's nonce. A
  display name (it doesn't have to be unique) and the key's 8-character tag tell players apart.
- A lobby's code: six characters without 0/O or 1/I, shown as `K7M-Q2D`. A private lobby is reachable only by its code.
- The host's heartbeat (every 10 s) keeps the lobby open and brings the joins; a joiner's answer has every member's
  addresses. The host doesn't poll for joins: the service tells it at once when its lobby changes (a join, a request to
  join, a leave) with `"XNRL" 254` at its place at the relay, and it beats then. A lost word is made up by the next
  beat; a forged one costs a heartbeat. (A service without the relay: the host beats every 2 s while waiting.) "Ask before joining", kicks and bans.
- STUN on the service: each machine learns its public address.
- open-ac's lobbies hold 2 to 8 players. Its settings' summary (for the browser, later) is its own: `seats`, `mode`
  (`free_roam` or `race`) and up to 14 more fields (the track, layout, laps, traffic and so on).

**The relay** (✔ 2026-12-15; the service's `relay.go`, open-ac's `net/relay.h`): a guest behind carrier-grade NAT or a
phone's hotspot often can't reach the host directly, so the service passes datagrams on, on its STUN socket (no other
port). Each seat gets a ticket with its lobby (16 random bytes, never shown to the others); `"XNRL" ticket to payload`
goes to seat `to` of the same lobby as `"XNRL" from payload`. A ticket reaches only its own lobby, ends with its seat,
and is held to 512 KB/s. The relay can't read or forge what passes: the datagrams carry the links' MAC, keyed by the
code.

- In open-ac the relay looks like ordinary addresses, so the engine knows nothing of it: a forwarder (`Relay`) gives
  each seat a loopback port of its own, and the node links to that as to any address. The host's forwarder runs from
  the start, so a guest who comes through it needs nothing more; a guest adds the relay's address for the host once
  the host has gone 3 s unanswered (`Node::add_candidates`), and links through whichever answers first.
- `--relay` (a guest's): through it only, to try it. Tried on one machine through a local service: linked, driving,
  the touch felt both sides, 79 KB relayed in 20 s for two cars (a guest sends 3.5 KB/s and receives about 25 KB/s
  with 8 players: the relay costs the service little). A test does the same with `OPENAC_TEST_LOBBY_URL`.
- Live on xn.xelee.net since 2026-12-15: a guest through it only (`--relay`) drove with a host on the same machine, an
  87 ms round trip by way of the service.

Kademlia, or another DHT, instead of the service: it still needs nodes to start from, it doesn't get through routers
(the machines still need STUN and a place to swap addresses at the same moment), Quests behind routers that come and go
are poor members of one, and finding a code takes seconds. Kept in mind as a fallback (BitTorrent's DHT as a place to
meet, the code's hash its key, with public STUN), not for now.

**open-ac's client** (`src/openac/net/lobby.h`, `identity.h`; ✔ 2026-12-15): the install's key in `identity.key` among
the player's own files (Monocypher's Ed25519, checked against RFC 8032; a malformed file is refused, never replaced:
that would change who the player is). Signed in, the session asks the service's STUN for its public address through
its own socket (`net::Node::ask_public_address`), and gives that and its LAN addresses as its candidates.

- The host opens a private lobby (its seats the session's players, mode `free_roam`) and prints its code. The code
  becomes the links' secret (`Node::set_secret`), so only those who were given it can link. Each heartbeat (2 s while
  waiting) brings the members; the host punches towards each new one's candidates while that guest links to the host's.
  Driving, a thread beats every 10 s as `playing` with the guests linked as its roster (the service refuses joins
  meanwhile: joining a drive under way is to come). Closing the session closes the lobby, or leaves it.
- A guest joins by code (`--join K7M-Q2D`; dashes and case don't matter) and links to the host at its candidates.
- `build: proto` is `net::kProtocol`, `rev` "open-ac": two builds whose wire differs don't share a lobby.
- Tried: a host and a guest on one machine through a service run locally and through the live one (its STUN gave the
  public address); a third joiner told "The lobby is full", a wrong code "No lobby with that code". A test runs the
  same with `OPENAC_TEST_LOBBY_URL` set (skipped without). Not yet: two networks, which is where the relay comes in.

**The launcher's lobby** (✔ 2026-12-16, under the screens to come; `net/lobby_stage.h`): the host opens the lobby in
the launcher (the Quest's 2D activity, the PC's launcher), the others join it by code there and see who's in, and the
host starts it; then each player's drive takes the lobby over. The lobby lives on the service, so it outlives the
launcher's process, and the drives make the links as ever.

- `LobbyStage`: the lobby opened or joined (the launcher has no node to be reached at: its addresses are a stand-in
  until the drive's), its calls on a thread of its own, at once at the service's word through its place at the relay
  (a join, a leave, the start) and every 10 s besides. The host's heartbeat counts everyone in the lobby as its roster.
  `start()` makes the lobby `playing`, and every member's launcher is told within a round trip (0.05 s locally).
  `hand_over()` stops its calls and its place at the relay without closing or leaving.
- The host's drive takes the lobby over (`SessionOptions::lobby_id`): its first heartbeat gives its addresses and gets
  its relay ticket; the members it was started with stay in its roster until they link (3 minutes at most). A race's
  host waits for exactly those; free roam's drives at once, the others coming as they will.
- A guest's drive joins its seat again (the same seat and ticket, its new addresses: the host is told). One that starts
  linking before the host's drive has taken over learns the host's new addresses at the service's word, and every 3 s
  while unanswered.
- The launcher's screens (✔ 2026-12-16, [LAUNCHER.md](LAUNCHER.md) "Online"): Host, Join and the Lobby screen; the
  host's settings sent as they change (`LobbyStage::set_settings`: POST `/v1/lobbies/{id}/settings`, a guest's stage
  looking every 3 s); the drives started with `--host --lobby-id <id> <code>` and `--join <code>`.
- On the command line besides: `--lobby-wait` beside `--host` (`--start-with <n>`: started once n are in,
  itself counted) or `--join <code>` (`lobby_wait_cli.h`). Tried with three processes through a local service: the host
  started with two in, the third joined after the start and went straight into the drive; the lobby test also has a
  guest's drive linking before the host's took over, for free roam and a race.

**For development**: `--host --no-lobby` and `--connect <address>` on a home network, no service.

## The transport (in the engine)

UDP, getting through routers, reliable channels beside the unreliable one, a MAC on every packet, the shared clock:
none of it is open-ac's, so it is in revisited-engine: `net::Node` (`engine/revisited-engine/src/net/node.h`, its wire
format in the header). One socket, any number of links; each has a reliable ordered channel (numbered, acknowledged,
sent again after 1.5 round trips) and an unreliable one; HMAC-SHA-256 cut to 8 bytes on every datagram, keyed by the
lobby's secret and both sides' nonces (Xelee's way, with the SHA-256 the engine has instead of BLAKE2b); punching from
the addresses the service hands out; another protocol refused; its own thread, so a frame's work never waits on the
network. open-ac's datagrams begin `OACN`.

✔ **Checked** (milestone 0): the engine's tests on loopback, each node on a simulated clock of its own: every reliable
message in order through 25% loss with reordering; garbage and a wrong secret open nothing. Between processes,
`open-ac --net-check host` and `--net-check connect <address>` (`src/app/net_check_cli.h`): a host and two guests, 20 ms
each way simulated with 4 ms of jitter, the cars' states 30 a second arriving 21 to 26 ms old by the shared clock (the
one-way time), every reliable message in order, 3.2 KB/s each way a link.

## The session clock

Each machine estimates the host's clock from pings (NTP's way: every 100 ms for the first 8, then every second; of the
last 32, the one with the least round trip, the most symmetric, kept). It is stepped when it first locks, then slewed at
5 ms a second, never going back. Everything timed hangs from it: the time of day, the clouds' drift, the gusts,
lightning, a race's lights, the laps' times, how old each car's state is.

✔ In the engine's tests: within 0.5 ms of the host's on a steady 60 ms round trip; within 2.5 ms over 20 s with up to
10 ms of jitter each way and 5% lost. Like any clock set this way it can't see a link slower one way than the other:
half the difference is its error (one way 25 ms and the other 1 ms: 12 ms off).

## The players' cars

Each machine sends its car's state to the host 30 times a second, unreliably (a lost one is replaced by the next), and
the host passes it on to the other guests (`src/openac/net/car_state.h`, 103 bytes):

| | bytes |
|---|---|
| the session time it was taken at (ms, a double) | 8 |
| position (metres, floats: a millimetre 10 km out) | 12 |
| orientation (its quaternion in 16-bit steps) | 8 |
| velocity (1 cm/s steps) and angular velocity (0.001 rad/s) | 12 |
| the driver's inputs: steering, throttle, brake, clutch, handbrake | 6 |
| gear, rpm, boost | 4 |
| lamps, horn, the wheels' contact | 1 |
| each wheel: its spin, suspension travel, steering, load, slip ratio and angle, surface (sound, smoke, the wheels drawn) | 13 × 4 |
| and the message's type and player, the datagram's header, acknowledgements and MAC | 2 + 28 |

About 4 KB/s a car each way (UDP's and IP's own 28 bytes a datagram on top); at 8 players the host sends 7 cars to
each of 7 guests, 200 KB/s (1.6 Mbit/s).

The others draw it where it is **now** (`net::RemoteCar`): the newest state moved on by its age on the session clock
with its velocities (for half a second at most: a car not heard from longer stands), and when a new state comes, the
difference from where it was drawn blended out (a time constant of 50 ms, gone in about 150 ms; over 5 m, taken at
once). Measured in the tests: straight at 50 m/s, under a millimetre off; turning at 0.5 rad/s, 30 Hz states 30 ms
late, at most 5.5 cm off. If contact needs better, a light model of the car moved by its inputs.

**Contact** (`net::touch_remote`): each physics step, the others' cars near ours are set where they are predicted then,
and each touch is solved as two cars' always are (`src/openac/sim/contact.h`), but only ours keeps what that did. What
the touch did to theirs is kept on top of its prediction until a state its own machine took after it comes (else it
would stand like a wall against ours for the touch's few steps); that machine felt the same touch from its side and
answers it. Measured: ours at 5 m/s into a car standing, ours keeps 2.1 m/s and theirs goes on at 2.7 m/s here until
its machine's word comes. Two self-driving cars on one machine, one into the other at about 100 km/h less: the touch
felt on both sides, at 4.0 and 3.2 m/s (each from its own prediction of the other). Light contact is wanted in races
(rubbing, taps); side by side under latency is where this model is weakest, so it is the first thing to try in the
headset. A lobby setting: collisions on, off for the first lap, or off (the others' cars as ghosts).

**Trying it**: `open-ac --track <track> --car <car> --host [--players n]` opens a lobby through the service and prints
its code, waits for the others, then starts the drive; `--join <code>` joins it (`--name`: ours, as the others see it;
`--lobby-url` or `OPENAC_LOBBY_URL` another service). Without the service: `--host --no-lobby [--port n]`, and
`--connect <address>[:port]`. `--relay` (a guest's): through the lobby service's relay only. Each guest starts
at the grid place of its number (`AC_START_1`, ...). A guest on another track or layout is refused, a guest who leaves
is hidden, and when the host leaves the guests drive on alone. The links are printed each 2 s: each car's newest state's
age, the round trip, the loss. In a picture run (`--shot`) a multiplayer drive goes by the clock, not by frames.

## Joining a drive under way

Free roam is a place friends drop into and out of, so a player can join a session already driving, and leave it, at any
time (milestone 3). ✔ 2026-12-15 for free roam (what's below, but for the record and the traffic, which come with
milestones 4 and 5, and a free place checked against the others' cars): a host and a guest through a local lobby
service, a third joining 12 s into the drive, each seeing the other two, the joiners in pit boxes 1 and 2. A race's host
still waits for its grid (`SessionOptions::open` false), and the service refuses a join while a lobby is `playing`
("That lobby is already driving"); a free-roam host keeps its lobby `open`.

- **The lobby stays open** while driving: the service seats an open-ac joiner in a playing lobby (a game's setting:
  Xelee's still waits for its character select). The service tells the host at once when someone joins (above), so a joiner
  is punched towards within a round trip; one the host can't reach comes through the relay as at the start. A
  player who leaves frees their seat, and `--players` becomes the most at once, not the number to wait for.
- **The host starts driving at once** (free roam): no wait for the seats to fill. A race still waits for its grid.
- **Joining**: the joiner links and sends its car as at the start. The host gives it the next free number, sends it the
  roster and the session's record (the conditions, milestone 4; the traffic near it, milestone 5), and tells every other
  player who joined. Each machine reads the new car's model on a loading thread, as the track's far parts are, and
  draws it once read: the frames never wait for it. A car it lacks is a stand-in, with the warning.
- **Where the joiner starts**: the host's kind of place, its own number further on (the host in pit box 2: player 1 in
  box 3; the host on the grid: player 1 in pit box 1, off the line the others drive; past the track's last, around
  again). Then, once every player's state has come and while the joiner stands where it began, another player's car
  within 3.5 m of it (overlapping it: pit boxes can be 4.6 m apart) moves it to the first of the track's places no one is near (pit boxes, grid spots, hot lap starts),
  else back along where it faces, 8 m at a time (a track without places, or players in the same box). Free roam has no
  grid to keep.
- **The other player's car** is looked for beside our own car's folder, by the engine's file access (on the Quest that
  folder is the player's document tree, `content://`), so a car got from Steam in the lobby is theirs, not a stand-in.
- **In a race** the joiner watches (the race's cars, the standings) and drives in the next one; between races it is in
  free roam with the others. A race from free roam (pinned) is where those meet.
- **Numbers**: a player who left keeps their number until the session ends, so a state still on its way is never
  taken for a newcomer's; the numbers go up to 255.

## Conditions

The host owns one record of the conditions:

- the lighting preset (Vanilla or Enhanced) and the weather;
- the time of day, the date, the time's speed;
- the clouds and the wind (speed, heading);
- the rain (intensity, wetness, water), the storm;
- what touches the cars' physics: wet grip, the wind.

What only looks different stays each player's own: drops on the glass, splashes, spray, the lights' detail, the CSP
configs, the picture's settings. A Quest at lower detail sees the same weather with less of it drawn.

Most of the weather follows from the session clock, so little is sent:

- **The gusts** already depend on time and place alone (docs/PHYSICS.md "Wind"): the same for everyone once the clock
  is.
- **The clouds' drift** is the wind times the time. A change of wind by the host is an event at a session time, so
  every machine has the same drift without its being sent.
- **Lightning** comes from the storm's seed and the session time: the same bolt for everyone at the same moment, its
  thunder delayed by each player's own distance.
- **What builds up**, the wetness and the water on the road, is sent every 10 s as well, to keep everyone together.
- **Late joiners** get the whole record when they join.

Built ✔ 2026-12-16 (`net/conditions_wire.h`): the host's record (the Enhanced weather's rain, cover, fog, wind and storm;
the time of day at a session time and the clock's pace; the road's wetness and water; the traffic's density) sent when
the host changes it, to each player who joins, and every 10 s; each guest sets its own from it (the time of day only
when more than half a minute off, the road's water when 0.05 off). A guest's Weather and Traffic tabs are then read only
(docs/PAUSE.md "Online"). Not sent: the Vanilla | Enhanced choice and the game's weather by name, which the guests'
drives start with from the lobby; the gusts, the clouds' drift and lightning follow from the clock as above.

## Traffic

Seed plus sync pulses would come to the pulses carrying everything, for the reason above. Two facts decide instead:

1. **Traffic that reacts to a player has to run on that player's machine.** A car braking behind you needs where you
   are, not where you were 50 ms ago. So each traffic car is **owned by the nearest player** and moves to another when
   they are clearly nearer (by a margin, so it doesn't flip back and forth). The owner runs it (`src/openac/traffic`)
   among the other players' cars as it sees them.
2. **A traffic car is cheap to send along its lane**: its lane, how far along it, its speed, how far into a change of
   lanes, its lamps: about 10 bytes. Its kind, skin and driver come from the session's seed and the car's number, so
   nothing to send. Along a lane at a steady speed it is easy to predict: twice a second, and once on each event (a
   change of lanes begins, it brakes), is enough. 100 cars: about 2 KB/s, passed on by the host only to the players
   within 1.5 km of them.

Today the traffic fills a bubble around the player (one car each 120 m of lane within 1 km, docs/TRAFFIC.md "Around the
player"). With several players each machine fills its own player's bubble, counting the cars the others own; where
two bubbles meet, the cars spawned by both are told apart by their numbers. A car someone hits turns loose (docs/TRAFFIC.md
"Hitting them") and is the hitter's from then on, sent like a player's car.

**Built** (✔ 2026-12-16; `traffic::Traffic` with owners, `net/traffic_wire.h`, the drive's `tell_traffic` and
`hear_traffic_message`):

- Each car has an owner (`Car::owner`, -1 ours). Ours drive as ever; another's are carried on along their way at their
  speed as told, the told jump blended out over a quarter of a second (5 m or more taken at once), and dropped when not
  told of for 3 s. Ours keep their distance from theirs and change lanes round them as round any car, and keep behind
  the other players' cars as behind ours.
- Ids: each player's from its number times 2^24, so no two machines give one.
- Each machine fills its own player's bubble, counting every car within 1 km of its player (everyone's), and puts none on
  within 400 m of another player. The first 1.5 s of a drive it puts none on, while the others' come.
- Given: one of ours another player is nearer to by 100 m or a fifth of our distance (whichever is more) is theirs: sent
  with its driver (`kGive`, reliable), carried on here as theirs. Gone: ours taken away only past 1 km from every player
  (`kGone`). A player leaving: their cars ours, each a driver of its own (`Traffic::adopt`); the host leaving, everyone's.
- Sent: our cars twice a second, and those with news (onto another lane, a lane change begun, braking, hazards, a
  signal) within a tenth of a second (`kCars`, unreliable: the session time, then per car its lane point, how far past
  it, speed, lamps, a lane change's offset and progress: 15 bytes, 23 changing lanes). The receiver carries each on by
  its age on the session clock.
- Touched: another's car bumped is bumped here and its owner told (`kBump`); one hit hard is the hitter's wreck
  (`kLoose`): taken out of every machine's traffic (and not put back by what was told before), its slot showing it on as
  the hitter sends it, as a player's car (`kWreck`, 15 times a second, `RemoteCar`), touched by our car as a player's is;
  gone when the hitter clears it (`kWreckGone`) or isn't heard from for 3 s.
- The host's lanes: on each join it sends its lanes' signature (their points, to 10 cm) and density (`kSetup`); a guest
  with other lanes, or a host without traffic, and the guest's traffic is its own, nothing told.
- The looks: a car's kind and skin from its number (the same skins on every machine, picked by the track's name), when
  a slot of that kind is free.
- Through the session: the game's messages (`Session::send_message`, protocol 2), a guest's passed on by the host to
  every other guest (not yet only to those within 1.5 km).
- The launcher gives the guests the host's density and chosen traffic cars (`tcars`, when their ids fit 64 characters).
- Tested: two machines' traffic through the wire (test_traffic.cpp `traffic_together`: 61 cars each, the other's within
  1.2 m of their owner's; meeting, 14 given, none put on nearer than 400 m to a player); the game messages through the
  host (`net_session_players_and_states`); a host and a guest on one machine at Shutoko Revival Project, 55 cars the
  host's and 12 the guest's on both. Not yet tried: a wreck between two machines, and Quests.

## Races

- **The grid**: the host gives out the places (`src/openac/launcher/grid.h`), players first, then the AI cars.
- **The start**: the host announces the lights at a session time, a few seconds ahead; every machine runs them to that
  time.
- **Laps**: each machine counts its own car's (it is that car's authority) and sends each line crossing, stamped with
  the session time. The host's referee (`src/openac/race`) puts the standings together, waves the flag and sends the
  results.
- **AI cars**: the host runs them (`sim::Field`) and sends them as players' cars. Their drivers today see one player
  (`Field`'s `player`): they need to see every player's car, as predicted on the host.
- **A guest who drops** is out of the race (not finished), and it goes on without them. The host dropping ends the
  session (as above).

✔ **Built** (2026-12-16, `net/race_wire.h`): the players take the grid's first places by their numbers (`AC_START_<id>`,
the host's 0), the host's AI cars the places behind them. The host names its AI cars to the others as soon as it drives
(their car, skin and name: `kRaceAi`), so that the guests read them while the grid fills, and sends their states 20
times a second as players' cars are sent (`kRaceCars`: a guest shows each as another player's car, touched as one;
its id `Drive::kAiId` + its number). Every car stands on its brakes until the host, once each player's car is heard
(2 s more, or after a minute without some), says the race: its laps, the lights' seed and the session time they count
from, 3 s ahead (`kRaceStart`); each machine then makes its referee (`race::Race`: ours, the players by their numbers,
the AI cars) and steps it by the session clock, so that the lights go out at the same moment everywhere. Each counts
every car's laps from where it sees it (a car not yet seen is counted from where it is first seen), and each car's
owner says when it crossed its last line (`kRaceFinish`: a player its own, the host its AI cars'), which every referee
takes in place of its own count (`Race::told_finish`, the winner with it). The AI's drivers see the other players' cars
as they see the host's (`sim::Field::see_also`, as predicted on the host); they don't feel them (a guest's car is
pushed off an AI car on the guest's machine, the AI car not off it). Every drive goes on past the flag until
every other player still racing is in, or 90 s after the winner (the results then everyone's own, and the host's end,
which ends the others' drives, cuts no one short). A race isn't begun again
(Back to the start is gone from the menu), and its results go on to the lobby.

## Content

- **The track must be the same**: the files that touch the driving compared by hash when joining (the collision
  meshes, `surfaces.ini`, the layout's files). A player without the track, or with another version of it, can't join.
- **The cars don't have to be**: only a car's owner runs its physics, the others only draw it. A car a player doesn't
  have is drawn as a stand-in (the nearest in size of the player's own cars), with a warning in the lobby: "PIXEL's
  Mazda MX-5 (a mod) isn't installed: shown as a stand-in." Mods are other people's work: open-ac never sends them
  between players. So far (milestone 1): a car is looked for by its folder's name beside our own car's folder, its skin
  if we have it, else our own car stands in for it, the warning in the log.

## Trust

Each machine is its own car's authority, so a player could cheat. The first version is private lobbies among friends;
the key identifies a player, and the host can kick and ban them. Anything stronger waits for public lobbies.

## Milestones

| | | |
|---|---|---|
| 0 | The transport and the session clock in the engine, tested between two processes | ✔ 2026-12-15 (`net::Node`, `--net-check`) |
| 1 | Two cars in free roam on a home network (`--host`, `--connect`): states, prediction, contact | ✔ 2026-12-15: two PCs on a home network, LA Canyons, "worked perfect" (the user); the headset to try |
| 2 | Lobbies by code through the lobby service, the relay in it; the launcher's host and join | the service's `game`, lobbies by code (6099d9c), the relay (195fe59, live on xn.xelee.net) ✔ 2026-12-15; the launcher's lobby handed to the drives ✔ 2026-12-16 (`--lobby-wait`); its screens ✔ 2026-12-16; Ready, Wait for ready, each player's status, back to the lobby, Join drive ✔ 2026-12-16 (installing a missing track to come) |
| 3 | Joining a drive under way, free roam first: the lobby open while driving, the car read without a hitch, a free place to start | free roam ✔ 2026-12-15: the host drives at once, joins and leaves while it does, the joiners in pit boxes |
| 4 | The host's conditions: the record, the session clock's weather, late joiners | ✔ 2026-12-16 ("Conditions": the record and late joiners; the headset to try) |
| 5 | Traffic: nearest player owns it, sent along the lanes | ✔ 2026-12-16 (what's above; wrecks and headsets to try) |
| 6 | Races: the grid, the lights, laps and results, AI cars on the host; a joiner watches until the next | ✔ 2026-12-16 ("Races": built; a joiner waits in the lobby, "Race on", rather than watching; the headset to try) |
| 7 | Up to 8 players on Quests and PCs, measured in the headset | |

## Open

- How good contact feels between players on real links, through the host: whether the light car model or direct links
  between near guests are needed.
- The headset: a free-roam host no longer waits for anyone (it drives at once), and a guest waits at most 30 s for the
  host while its drive is read; the code is in the log only until the lobby's UI.
- The others' cars against traffic (each machine's traffic is its own until milestone 5).
- Where the AI's drivers see the other players' cars: on the host, from its predictions.
- What the lobby UX looks like in the headset (next, after the technical side).
- Public lobbies and the browser; a race from free roam (pinned).
