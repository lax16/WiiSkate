# WiiSkate for Riivolution

A patch for the original Mario Kart Wii (PAL, RMCP01) that adds a skateboard as a new vehicle,
with the tricks, animations and scoring of Skate 3.

![WiiSkate demo](img/wiiskate.webp)

The patch contains no Skate 3 data. You make the animations (`clips.bin`) yourself, from your own
Skate 3 disc image. **Do not share that file.**

## Install

You need Mario Kart Wii (PAL) and an Xbox 360 disc image of Skate 3 (tested: the USA/Europe version).

1. Download this repository.
2. Make the animations; this takes about 15 seconds:
   - **Linux**: `prebuilt/wiiskate-recorder-linux "Skate 3.iso"` (first `chmod +x` it if needed; needs glibc 2.35 or newer)
   - **Windows** (not tested yet): drop the disc image onto `prebuilt/wiiskate-recorder.exe`

   The result is `prebuilt/sd/wiiskate/clips.bin`.
3. Copy the contents of `prebuilt/sd`:
   - **Dolphin**: into `Load/Riivolution` in Dolphin's user folder. Then right-click the game >
     *Start with Riivolution Patches* and enable *Skateboard*.
   - **Wii**: to the root of the SD card. Then enable *Skateboard* in Riivolution.

If the vehicle menu has no *Skateboard*, `clips.bin` is missing or from another version of the patch.

## Play

Pick the *Skateboard* in the vehicle menu, with a GameCube controller or a Classic Controller (Pro).
It is there in Grand Prix (every class), VS and battle, for 1 to 4 players, and replaces none of the
game's vehicles: alone it has the top row, in battle it is between the kart and the bike, and in
splitscreen it comes right after the first vehicle. It drives like the Standard Kart (S, M or L) of the
character. Time Trials and online races have no skateboard. The board also rides with other
controllers, but tricks need the second stick.
The pause screen's picture of the controller shows which stick does the tricks, and its *Trick List*
explains every trick with an animated picture of the stick movement (left and right turn the page, B goes back).

*Licence Settings* in the main menu (the Mii at the top right) has *WiiSkate Settings*. They are kept for each licence, in
a small file (`wiiskate.dat`) next to the game's save file:

| Setting | Default | |
|---|---|---|
| Bloom | off | the game's glow around bright things |
| Speedometer | off | the kart's speed during a race |
| Input Display | off | sticks and buttons during a race; on a normal kart the D-pad instead of the trick stick |
| Instant Menus | off | menu pages appear without sliding in and out |

Peach, Daisy and Rosalina wear their biker suits on the board, because their dresses have no legs
underneath. The suits come from the game's own files. On other karts they keep their dresses.

The table names the GameCube controller's sticks. On the Classic Controller the C-stick is the right
stick and the control stick the left one; grabs and drifts work with B as well as R, and ZL as well
as L, as in the game. For Christ Air either B or Y is the B button; X is X for Coffin. The grab animations also play when the
kart leaves a ramp; the game's own D-pad trick then shows the matching grab instead of the hidden kart
animation. A held grab keeps looping its animation until the trigger is released or the kart lands; it does
not change how long or how high the kart flies. Christ Air ends by itself just before the
landing, wherever the ground is, to be back on the board in time.

Tricks, grabs, manuals and the Coffin also work on the grid, before and during the countdown. The kart stays
where it is, jumps lower than in the race, and nobody spins out there.

| Move | Input |
|---|---|
| Ollie, kickflip, heelflip | C-stick down, then up / up-right / up-left |
| Other flips and shuvits | the same stick movements as in Skate 3 |
| Nollie versions | start with the C-stick up |
| Double kickflip, heelflip | keep the C-stick where the flick ended |
| 180 | hold the control stick fully left or right in the air |
| Grabs | in the air: hold R and move the C-stick (up: Melon, right: Method, left: Cross Bone, down: BS Tweak) |
| Double Grab | in the air: hold both triggers |
| Coffin | in the air or on the ground: hold both triggers and press A and X. Keep the triggers held to ride on lying on the board; let go to get up, or flick for a trick |
| Christ Air | in the air: hold R and B; in the other stance (after a 180) L and B |
| Manual, nose manual | hold the C-stick halfway down / up. You can start the hold in the air and land into a manual. Flick again for the next trick |
| Drift | R as usual; the rider grabs the board |

On the GameCube controller L and R count from 150/255 of the analog travel or with the digital click.
WiiSkate scales the GameCube C-stick to full travel at radius 80. The main stick,
the game's own inputs and Classic Controller calibration are unchanged.

During a grounded manual or nose manual the board accelerates automatically.
You can release A to keep your thumb on the right stick. Braking takes priority.
There are no tricks during a Bullet Bill.
A Coffin also drives by itself, and there the brake does nothing: get up first.

For lines, hold the stick halfway before you land: the board comes down on two wheels. Pull the stick
back and flick straight out of the manual; it goes on until the pop. A flick just before a landing is
done right after it.

The score counter adds up a whole line: tricks, manuals and Coffins without a break in between. It keeps
counting while you hold a manual and starts again after rolling for about a second.

## Build it yourself

Clone with the Skate engine, a submodule: `git clone --recurse-submodules <this repository>`

**The patch** needs Python 3, clang and ld.lld (LLVM with the PowerPC target; built with LLVM 19). It
needs neither game. The result goes to `prebuilt/sd`:

```sh
./build.sh
```

**The recorder** needs [Rust](https://rustup.rs) and a C compiler (built with Rust 1.100):

```sh
cd recorder
cargo run --release -- "/path/to/Skate 3.iso" ../prebuilt/sd/wiiskate/clips.bin
```

`recorder/build-release.sh` makes the two programs in `prebuilt/`.

| Folder | Contents |
|---|---|
| `patch/` | the patch: PowerPC C++, loaded into the game's memory |
| `recorder/` | reads the disc image, lets the Skate engine do every trick and records it |
| `skate-3-rust-engine/` | submodule: [the Skate 3 engine](https://github.com/SK8-ENGINE/skate-3-rust-engine), unmodified |
| `prebuilt/` | the compiled patch and recorder |

Comments that mention the "PC version" refer to the WiiSkate project, where this patch comes from.

## AI disclaimer

This project was made with heavy use of AI. Most of the code, the analysis of the game's code and this
documentation were written by Claude (Anthropic), directed and tested by a human. Expect mistakes and
use it at your own risk.

## Licence

GPL-3.0 (see `LICENSE`), like the Skate engine. This repository contains no code or data from
Nintendo or EA. Mario Kart Wii and Skate 3 belong to their owners.
