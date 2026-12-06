# DragonsEyeMinimap-SMF - changelog

Written as changes happen, not reconstructed afterwards (rule 61). Each version carries its
**version-ledger status**, so this file cannot quietly claim more than the ledger does:

* **working** - observed running in game
* **untested** - built and packaged, not yet confirmed
* **failed** - built but crashed or malfunctioned; the number was reclaimed
* **scratch** - a hypothesis-test build that never held a real number

<!-- VERSIONING-RULES -->
> **Versioning rules (CLAUDE.md rules 6 and 48 - identical for mods and documents):**
> * `X.Y.Z`. A change increments the THIRD number. At `.9` the MINOR rolls: `1.0.9 -> 1.1.0`;
>   `1.0.10` never exists.
> * The next number is **LAST WORKING + 1**. A failed, scratch or untested test build does NOT
>   consume its number - the next attempt at the same step REUSES it.
> * Numbers are never typed. ONE tool, role `version-gate` (`resolve.py run version-gate`), holds every version rule
>   and is a GATE that fails: `bump` issues the next number and writes every location, `record`
>   proves it working (evidence + the binary's hash), `gate` refuses packaging or finalizing
>   anything it did not issue. Documents go through `docs-pipeline.ps1 -Action bump` and the rules
>   through `rules-version.ps1 -Action bump`, both of which take their arithmetic from that same
>   tool. A number typed by hand is wrong until the tool agrees.

## 1.9.1 - 2026-12-05 - untested

### Fixed
- **A crash to desktop while the minimap updates its markers** (reported on Nexus, Skyrim SE 1.5.97, on 1.8.1 and again on 1.9.0 - every crash inside the minimap movie's CreateMarkers, called from the HUD's advance). The minimap rebuilt its whole marker layer every frame - removing every marker clip and attaching each one again from the symbol library, 60 to 144 times a second - where the game's own map builds its markers once and only moves them each frame. It now rebuilds only when the set of markers changes (how many there are, their icon types, undiscovered flags, the add-on item marker types, item markers switched on or off, or a new minimap movie); positions and visibility still update every frame. Walking past markers rebuilds a few times a second at most instead of every frame. If the movie cannot run CreateMarkers, the log says so once and the minimap keeps trying. The rebuild reason is logged at debug, and the DevBench markers probe reports markerBuilds and markerBuildSkips. 1.9.0's changes (the compass) did not touch this code: the call was the same in 1.8.1.

## 1.9.0 - 2026-11-06 - untested

1.8.2 (untested, never posted) is withdrawn; its two fixes are carried here, since this release adds a feature (minor).

### Added
- **A Nordic compass, rendered in Blender** (the owner, 2026-11-06: "a much higher quality graphic generated with Blender that looks like a real compass ... the quest compass arm is a separate compass arm"; "make it nordic looking"). While the map is hidden, its circle now holds a carved compass in four layers: the fixed body (stone rim with Elder Futhark runes, iron bezel with a lubber wedge at the top, slate face with bronze-inlaid ticks), a bronze knotwork rose with N/E/S/W in angular rune-cut letters that turns against the camera heading, a separate red-enamelled quest needle turned to the nearest displayed objective's bearing, and a fixed iron boss with a glass sheen. The scene is `tools/compass/compass_scene.py` (procedural; no outside art or fonts); `tools/compass/build_compass.py --render` re-renders it and writes `dist/Interface/DragonsEyeMinimap/compass.swf`.
- The art ships as a SWF of four named sprites (body, rose, needle, cap) with embedded lossless bitmaps, loaded into the HUD with loadMovie, not as DDS: Scaleform cannot load a loose DDS (past-mistakes library, LMU 1.3.3). If it has not arrived after 600 frames, the Simple ring is drawn for the session and the log says why.
- `uCompassStyle` in [Compass] (0 Nordic, the default; 1 Simple, the drawn ring) and a Compass style row on the settings page, in all eleven languages. Restore defaults resets it.
- The rim, runes and lubber wedge stay fixed; only the rose (against the camera heading) and the quest needle turn (the owner, 2026-11-06: "the compass rim or graphic stays stationary").
- **One arm: the red arm is the quest needle** (the owner, 2026-11-09: "keep the red compass arm and get rid of the golden one and just have the red one point at the compass quest marker"). A test build in between carried a red north arm plus a separate gilded quest arrow; the gilded arrow is gone and the red-enamelled spear turns to the nearest displayed objective's bearing. With no displayed objective, or with the quest pointer switched off (`bQuestPointer`, the existing setting - there is no separate arrow setting), the arm is hidden, as the quest needle always was; north is read from the gilt N on the rose. No INI key changed.
- **The red arm stays inside the braided gold cord** (the owner, 2026-11-09: "confine the red arm of the compass to within the band of gold that looks like braided gold ... doesn't leave the exterior bounds of the golden cord"). The arm's tip is at 0.37 of the art's half-width (was 0.748), so its whole length, soft shadow included, ends inside the cord's outer edge at its narrowest whichever way it points. `build_compass.py --check` measures it on the pixels (needle at 0, 45 and 90 degrees against the cord's narrowest outer edge, and the N's pixels under the needle at all 360 whole degrees) and fails the build if the arm reaches past the cord or covers the N.
- **The red arm is a pointed needle** (the owner, 2026-11-09, after the previews: "Make the compass's red arm pointy, not bulbous"). The shrunk leaf-shaped spear head is replaced by a slender needle: widest (0.036 each side) just past the pivot, slightly concave edges narrowing to a sharp point, red enamel on an iron edge, a thin counterweight tail. Measured: farthest pixel 101 px against the cord's 113.5 px at 0, 45 and 90 degrees; no N pixels covered at any angle.
- **The north letter is gilt and clear of the arm** (the owner, 2026-11-09: "I want to be able to see the north golden letter"). The N was cold steel - a dark grey shape on the slate (mean RGB about 54, 58, 63) - and the old 0.748-long arm covered every one of its pixels. It is now bright gilt, a little taller (0.125) and bolder than E, S and W, and sits outside the cord where the shortened arm never reaches.
- In Nordic style the distance readout sits on the stone rim at the bottom; with the map shown, the quest pointer is still the notched arrowhead on the map's edge. uDiscAlpha now also sets the stone body's opacity. The driving tool's HUD probe reports style, art state, rose and needle rotation.

### Fixed
- The quest pointer no longer flips to a quest you are not tracking (for example a follower framework's quest with an objective on your follower): by default it follows only the quests tracked in the journal, as the game's compass does. New switch Tracked quests only (bQuestPointerTrackedOnly) - off follows every running quest, as before. Reported by grueofdeath.
- Switching the quest pointer off while the compass ring is off now removes it at once; it used to stay on screen until the minimap was toggled.
- The compass ring turns with the camera, as the game's own compass does, not with the way the character faces
- The compass ring now hides in conversation along with the minimap, instead of appearing in its corner when the map hid.

## 1.8.1 - 2026-11-01 - working

### Fixed
- **Showing the minimap after loading with it hidden put it in the wrong place, part of it past the screen edge** (bug report on 1.7.6, reproduced on 1.8.0: top-right corner, art 104 wide at _x 528.75, _y -500.5, against 189 wide at _x 482.25, _y -466.4 when shown from the start). The position window after a load settled on what the artwork measures while hidden, about half its shown size, and showing the map did not work the position out again. Show() now asks Advance() to open that window again. The window also decided the artwork had stopped resizing after three quiet frames; at 125 fps that fits between two steps of the fade-in, and it closed with the art 138 wide. It now waits for 250 ms without movement, whatever the frame rate.

## 1.8.0 - 2026-11-01 - working

### Added
- **The minimap stops redrawing the world when nothing in the picture has changed.** Until now, every frame the map was
  allowed to redraw it rebuilt the fog overlay and ran the game's whole local-map pass (terrain and object culling, the
  draw, the fog pass, the post-process), even with the player standing still. `PreRender` now first asks whether the last
  picture still holds, after the existing settle and steadiness checks, which are not bypassed. It holds while all of
  these are unchanged: the player's position and any hold-to-pan offset (within about one pixel of the picture at the
  current zoom; height within 16 units), the camera turn (within 0.25 degrees, only when the map follows the camera), the
  zoom, the camera's frame and the area bounds, the map shape, Local Map Upgrade's shader shape and style, the fog
  setting, the worldspace, the interior cell, the render target's size, and a content counter. That counter moves on a
  cell attaching, detaching or finishing its load, a door or destructible object being activated, a destruction stage
  changing, ANY menu closing (`kLOCAL_MAP` is shared with the game's map menu), any settings change, and the player
  crossing a fog grid square. No pass for 500 ms (minimap hidden, HUD not drawn) also redraws, and no picture is kept
  longer than `iMaxPictureAgeMs` (default 1000), the safety net for a change nothing announces. Standing still now costs
  about one redraw a second; moving costs what it always did. The engine cull behind the 2026-09-04 crashes runs that
  much less often. Markers, the player arrow, the frame and the compass still update every frame, on the HUD thread.
- **`[Performance]` in the INI:** `bReusePicture` (default 1; 0 behaves as 1.7.6 did), `iMaxPictureAgeMs` (default 1000,
  100-10000), `bDiagnostics` (default 0).
- **Interiors draw once (`[Performance] bInteriorCache`, default 1).** After the cell settles, the geometry is drawn north
  up into a texture in graphics memory, one tile a frame through the existing pass and the engine's own camera update; a
  tile is what the camera frames at its closest zoom, so the closest zoom stays sharp. Each redraw then draws the part the
  live camera sees into `kLOCAL_MAP_SWAP` with one textured triangle (device state saved and restored), and the fog pass and
  ISLocalMap run as before, so edges, style, shape, the fade and fog stay live. No file, one interior kept, released on
  leaving. Drawn again (after 1.2 s, so a door has finished) on a fixture attaching, a door activated by anyone in that
  cell, a destructible the player activates, a destruction stage changing, a settings change, or a change in the cell's
  signature, and every 5 minutes as the safety net. The signature is read once a second: which statics and doors are disabled
  and which doors are open (no positions and no activators: test 831c saw false changes with walking), because no game event reports a script's Disable or Enable, or setopenstate
  (test 20d2). Not on what cannot change the map: doors AI activates in cells that are not loaded (test 96d8: about 3 per
  10 s anywhere, 47 full recaptures in a 5-minute walk), actors, projectiles or loose items. Replaced at a new resolution or camera frame. Above 128 MB after doubling the tile size, or
  when the current zoom would stretch stored pixels by more than 1.25, it draws live as outdoors. A menu closing recomposes;
  it does not capture again.
- **The fog overlay is rebuilt only when it can have changed (`[Performance] bFogOnChange`, default 1).** It cannot be
  updated in place: the engine's AttachFogOfWarOverlay allocates a new shape and buffers per cell on each call. It is now
  built when the content counter moves (another fog square, cell events, menus, settings) and at the latest once a second.
- **Measurement.** QueryPerformanceCounter timers around the fog rebuild, the off-screen render and the marker block.
  Every 10 s one line goes to the log with average and maximum ms per section, redrawn/reused/held counts, why it redrew
  and what moved the content counter: at debug level, or info with `bDiagnostics=1`. With `bDiagnostics=1`, D3D11
  timestamp queries also bracket the off-screen render; they are read with `D3D11_ASYNC_GETDATA_DONOTFLUSH` from a ring of
  six query sets, so nothing ever waits on the GPU, and a redraw with no free set simply goes unmeasured.
- **`dem.control` ops:** `perf` (the same numbers as JSON, since the last reset and for the last 10 s window),
  `perf:reset`, `perf:reuse:on|off`, `perf:cache:on|off`, `perf:fog:on|off` and `perf:diag:on|off` (runtime only, never
  written to the INI). `perf` also gives doorsElsewhere, composed, fogRebuilt and fogKept counts, compose, cacheRender, gpuCompose and cellSignature timers,
  and the cache's state, tile grid and megabytes.

## 1.7.6 - 2026-10-25 - untested

### Fixed
- **Holding an arrow (or dragging fast) on Offset X / Offset Y / Scale no longer crashes the game** (AMF regression
  2026-10-25: crash after six held steps at SkyrimSE+0EE7FA7 inside the artwork's getBounds; earlier the same evening
  SkyrimSE+0FFE143 inside the HUD's own advance). The settings page queued a full re-apply of the minimap for every
  change through SKSE's AddTask. On 1.5.97 that queue runs as its own job beside the UI job, so the re-apply's
  Scaleform calls (rescale and move the clip, measure the artwork, re-run the local map's InitMap) ran on one thread
  while the HUD movie advanced on another; the faster the changes came, the sooner the two collided. The page now only
  raises a request; the minimap applies it inside the HUD movie's own advance, at most once every 120 ms and always with
  the values current at that moment, so a held key, a drag or typed digits end in one apply of the final value. The
  apply can no longer re-enter itself, and the other settings-page actions that touch Scaleform (Show minimap, Shape,
  live zoom) and the DevBench show/hide/hudvis/markers commands are queued as UI tasks, which run on the HUD's thread.

## 1.7.5 - 2026-10-23 - untested

### Fixed
- **Holding an arrow on a selected slider keeps the focus frame on that slider** (test d844). The hold already repeated one unit at a time, but from about 0.2 s in the blue focus frame jumped to the 'Set to current' button beside Default zoom / Zoomed in: ImGui repeats a navigation move on its own faster schedule than a key repeat (0.198 s / 0.040 s against 0.275 s / 0.050 s), and the navigation move was cancelled only on the frames the nudge fired. It is now cancelled on every frame an arrow key is held while a slider is selected.
- **Typing a Scale above the in-game limit no longer crashes the game** (test d844, 2/2). Ctrl+click Scale, type 1.25 where the page says 'Largest allowed: 0.95': the page clamped the value to the limit every frame while ImGui's open text field kept copying the typed '1' back over it, so the slider reported a change on every frame and the minimap was re-applied about 90 times a second (each apply rescales the clip and re-runs the local map's InitMap) until Skyrim died inside Scaleform 1-2.5 s later. Every slider is now drawn with ImGuiSliderFlags_AlwaysClamp, so a typed number is clamped to the slider's range inside ImGui and the field settles at once; the display section queues an apply only when the corner, offsets or capped scale really change; and an fScale read from the INI is kept inside 0.1-3.0 (the quarter-screen cap is applied on top, as before).
- Two false warnings at every start are gone: "the clip does not own an All property" was checked at the first
  HUD draw, about 2 s before the minimap assigns those flags, and "could not reach YouAreHereMarker" fired before
  the movie's first CreateMarkers builds that marker (combined run 2026-10-23, with this mod's movie and Norden UI's
  alike). The flag report now runs right after the flags are assigned, and the marker warning only once markers
  have been created.
- **A missing or wrong Address Library now gets the Address Library guard's message, not CommonLibSSE-NG's bare box.**
  Hooks.h built the HUD menu's vtable and three Local Map addresses (LocalMapMenu Ctor and RefreshMarkers,
  LocalMapCullingProcess::RenderOffScreen) as static REL::Relocations. The C runtime constructs those while the DLL
  loads - before SKSEPluginLoad - and constructing one opens the Address Library, so the guard never got to run. They
  are now resolved inside hooks::Install() (gate row no-address-resolved-at-static-init; the Infinity UI 2.1.3 fix).
- **The log no longer grows by a line every frame at the debug level.** "Advance: title from worldspace" was written
  on every frame outdoors - 92,389 identical lines (6.5 MB) in a 30-minute session at uLogLevel=0 (Njordlinger log
  audit, 2026-10-24) - and "player has no parentCell" the same way. Where the title comes from is now logged only when
  it changes (location, worldspace or none, its text, its cleared state), one state for all three, as the location
  line already was. Interiors too: the first build still wrote "title from interior cell" every frame indoors (test
  280b: 243 -> 5057 lines in 60 s in the Bannered Mare, outdoors flat at 5); that path now goes through the same
  on-change log.
  No change to what the hooks do.

### Added
- **Render diagnostics for the black ground under Community Shaders' Upscaling** (tests f6ac, 67ea, c5f9: with CS
  Upscaling loaded the minimap's ground is dark whatever its method or frame generation; with the feature unloaded it
  draws). The minimap pass now logs, once per change, what it inherits - the game's dynamic-resolution ratios and the
  sizes / formats of kLOCAL_MAP_SWAP, kLOCAL_MAP and kMAIN. DevBench `dem.control op=dump` saves kLOCAL_MAP_SWAP after
  the geometry pass (before the ISLocalMap composite) and kLOCAL_MAP after it, colour and alpha, as BMPs under
  SKSE\Plugins\DragonsEyeMinimap\diag\ with their mean luminance and alpha (`op=dumpresult`) - so a run shows whether the
  ground goes dark in the geometry or in the composite, from the targets themselves. Nothing changes for players; SE/AE
  only for now (the 1.7 line answers "not on this line").

### Changed
- **Sliders move one shown digit per nudge** (rule 68, the package gate's sliders-are-precise). The settings page's six
  sliders (Offset X / Y, Scale, Default zoom, Zoomed in, Live zoom) are drawn through precise::SliderFloat
  (include/PreciseSlider.h, the same header as Compass Navigation Overhaul), and the arrow-key nudge now steps one unit
  of the digit the format shows instead of a fixed step: the zoom sliders ("%.3f") move 0.001 per press, not 0.01;
  Offset (1 px) and Scale (0.01) are unchanged. A frame where the slider already moved itself adds no second nudge.
  Holding an arrow key now repeats (test 36ae): the first press used to move the value AND the menu's keyboard focus
  to the "Set to current" button beside it, so the hold stopped after one step. The slider that takes the arrow now
  cancels that focus move.

## 1.7.4 - 2026-10-10 - untested

### Fixed
- **Item markers from Local Map Item Markers (weapons, armour, containers, quest items) now draw on the minimap.** The 2026-10-18 test found none. Cause, read from the running game: the minimap's own `Map.Display.CreateMarkers` (in `Minimap.swf`, and in the restyled copy Norden UI ships) turns each icon number an add-on contributes through `Map.MapMarker.ExtraIconTypes`, which held only Local Map Upgrade's six actor symbols, so icon types 6 to 9 attached no symbol at all (the data was there: `ExtraMarkerData` held the entries every frame). Local Map Upgrade's own marker extension, which fixes this list on the real map, is not in the minimap's movie. The plugin now completes that list to ten symbols (the shared `NeutralMarker`) before it asks the movie to create the markers, and colours the four item types afterwards with the same four tints the real map uses (orange weapon, blue armour, gold container, green quest item). Done at run time and only when the movie has the class (rule 30), not in the SWF, because the SWF that wins is often another mod's. Measured cost with 60 item markers: about 100 microseconds per marker build, 20 builds a second, so about 2 milliseconds a second; nothing runs when the minimap is hidden (the whole update already sits behind its visibility test).
- **Ships at log level info** (`uLogLevel=2`, compiled default and INI), as every mod of ours does; the shipped INI said 0 (trace), and the compiled default was trace although its comment said info ("Restore defaults" would have switched a player to trace). Set `uLogLevel` to 0 or 1 for more detail.
- DevBench tool `dem.control` gains `op=markers` (what the marker layer holds, and the time the colouring has taken) and `op=itemmarkers:on|off` (a test switch, always on in play).
- The DLL's own file properties (LegalCopyright in the version resource) now say GPL-3.0-or-later, matching the repo's LICENSE since the 2026-09-16 relicense; builds since then still said MIT License there. No behaviour change.

## 1.7.3 - 2026-09-23 - untested

### Fixed
- **A rare crash during map load** (reported by AuroraSake on Nexus, 2026-09-23: `DEM::Minimap::Advance()`, called
  through the HUD's AdvanceMovie hook). Every frame, Advance updated the local-map camera and rebuilt the map markers -
  the camera reads the game's loaded-area bound, and the marker rebuild walks the markers of the loaded cells - even
  while a loading screen was up or cells were still attaching. The world redraw has been held through loads since
  1.6.x; the camera and marker update now wait for the same conditions (no loading screen, and every loaded cell
  attached with its 3D), keeping last frame's markers until the world is whole. `UpdateCamera` also checks every
  engine pointer it reads (player, local-map camera and its default state, the loaded-area bound) and skips the frame
  when one is absent, logging it once.
- **The Address Library guard runs before `SKSE::Init`.** CommonLibSSE-NG's Init opens the Address Library itself, so
  the guard 1.7.2 added after it never ran when the file was missing (package gate rule
  `address-library-guard-runs-before-skse-init`).
- **The shipped `DragonsEyeMinimap.ini` is the repo's again.** 1.7.1 and 1.7.2 shipped the 1.7.0 INI, still carrying
  the `sTheme` line of the theme system 1.7.1 removed.
- The Time Widget switch file (`DragonsEyeMinimap-TimeWidget.ini`) moved from the repo's `dist\` to `optional\`: no
  release ever shipped it - its presence is what turns the widget on - and keeping it in `dist\` would have
  installed it for everyone.

### Added
- **A Skyrim 1.7 build (1.7.99 and later).** The 1.7 line (CommonLibSSE-NG 7.2) now compiles: each of this repo's own
  engine headers that 7.2 also declares forwards to 7.2's, a view over 7.2's LocalMapMenu keeps the member names this
  code uses with every offset asserted, and the engine functions and vtable slots it needs were checked against the
  game's own 1.7.104 code (`tools/check-17.json`, 36 ID pairs). 1.7.99 added two virtual functions to the menu input
  handler, so the 1.7 build loads inert on an older game and says which download fits. The SE/AE build is unchanged.

## 1.7.2 - 2026-09-17 - untested

### Fixed
- **The compass widget now carries the HUD's own hide-in-menu flags** (the owner, 2026-09-17: *"make sure the compass widget has the proper hud hide in menu flags"*). The vanilla HUD hides and shows its parts through HUDMovieBaseInstance.ShowElements: every element in HudElements is made visible only when it owns the current mode (All, InventoryMode, WorldMapMode, TweenMode, DialogueMode, BarterMode, BookMode, StealthMode, Swimming, HorseMode ...). The compass ring, quest pointer and distance readout were drawn on the HUD root outside that list, gated only by whether the game was paused - hidden in the console where the vanilla compass stays, and not hidden by anything the HUD hides for. The clip now registers itself in HudElements and owns exactly the modes the vanilla compass owns (All, Favor, DialogueMode, StealthMode, Swimming, HorseMode, WarHorseMode), so it hides and shows with the compass in every menu, in dialogue, while sneaking, swimming or riding. The pause gate is gone.
- **The Address Library guard** every mod of ours on CommonLibSSE-NG carries since today (see Wheeler - Refined 1.2.9): before any address is resolved the log names the game version detected, the exact Address Library file needed, the folder looked in and whether it is there; a missing file shows a message with those facts and the plugin loads inert.
- The driving tool gained `op=hudvis`: the HUD's mode stack, the element count, whether the compass clip is registered, its `_visible` and the vanilla compass holder's - read on the game thread.

## 1.7.1 - 2026-09-17 - untested

### Removed
- **The frame theme system** (the owner, 2026-09-17: *"i want to get rid of the theme system and make it work with norden"*). The Frame theme dropdown, the `sTheme` setting, the `DragonsEyeMinimapThemes` folder with its five SWFs, the runtime holder clip that 1.7.0 loaded a theme into, and the theme strings in all eleven languages are gone. The minimap's look now comes from whatever `Minimap.swf` and `MinimapArt.swf` win in the load order: DEM's own base files by default, or a UI overhaul's restyled copies of them - Norden UI ships exactly that in its Dragon's Eye Minimap option - placed above this mod. One source of the look instead of two layers styling the same clip, and nothing of ours to keep in step with every DEM and Norden update.
- Nothing else changes: the settings page loses one dropdown, the INI loses one key (an old `sTheme=` line is ignored), and the base artwork this mod ships is unchanged.

## 1.7.0 - 2026-09-16 - untested

### Fixed
- a theme never drew its frame, and selecting "Built-in frame" afterwards left the minimap with no frame at all until the game was restarted (the owner, 2026-09-16: "after you select it you can't reselect the built-in frame"). Both came from the same mistake: the theme was loaded with `loadMovie` into `BackgroundArtSquare`/`BackgroundArtCircle`, and those are placed instances of symbols IMPORTED from MinimapArt.swf through `ImportAssets2`. `loadMovie` on such an instance destroys the imported artwork and never populates it, so the clip measured as empty forever and there was nothing left to restore.
- a theme now loads into a SIBLING holder clip created with `createEmptyMovieClip` - the same pattern the compass ring already uses on the HUD root - with the art clip's `_x`, `_y`, `_xscale` and `_yscale` copied onto it, because those clips are positioned by a matrix in Minimap.swf and a holder left at identity would draw the frame in the wrong place. The built-in art is then HIDDEN rather than destroyed, and only after the holder is confirmed created, so a failed create leaves the original frame in place instead of nothing.
- clearing a theme removes the holder, unhides both art clips and re-arms the measure window. That is a real restore; before this it only stopped loading a new theme.
- the measurement follows the holder while one is live, so it never sizes the map to the hidden built-in clip.
- an exhausted re-apply window now says so. 1.6.9's early return on a failed measurement skipped the never-settled warning, so 300 consecutive failures logged nothing but the raw error - the defect was diagnosed from the error COUNT rather than from the warning written for exactly this case.
- the measurement error is rate-limited (first, then every 120th, then a line saying how many attempts it took). Unthrottled it wrote ~416 lines per theme switch, which buried everything else in the log.

### Evidence the old mechanism could not work
- two theme files, one with a space in the name and one without, each failed all 300 measurement attempts identically - which killed the filename hypothesis and pointed at the mechanism instead. Built-in art measured fine in the same session ("Display settled ... after 7 re-applies"), so the failure was specific to clips that had been loadMovie-d.

## 1.6.9 - 2026-09-16 - working

### Fixed
- no frame theme could ever render correctly. Found the same night the first themes shipped, from the owner's log: every theme load emitted `[error] Could not measure the minimap artwork`, then `settled after 1 pass(es)`, then `Display settled ... after 1 re-applies` - out of a re-apply window of 300 frames. Two defects compounded, and either alone was enough to break it.
- FIRST: a failed measurement reported success. `loadMovie` is asynchronous, so the art clip is necessarily empty when the first measurement runs - the normal case, and the whole reason the re-apply window exists. `ApplyDisplaySettingsOnce` logged the failure and returned `true` with the out-deltas untouched at zero, and the convergence loop reads zero movement as "the position settled". A measurement that failed was therefore indistinguishable from one that landed perfectly. It now returns false, and `ApplyDisplaySettings` returns false with it, so `Advance()` can tell the two apart.
- SECOND: arming the window did not clear the run of quiet frames already counted. `displayStableFrames` kept whatever value it reached while the previous artwork sat still, so a display that had long since settled - which is any display by the time a player opens the settings page to pick a theme - reached `kRequiredStableFrames` on the very first tick after the load and closed the window immediately. Both arm sites now reset it: the theme load, and `InitLocalMap` on the startup path, which had the same latent flaw.
- A failed measurement in `Advance()` now resets the stable-frame run and keeps the window open, rather than counting as a quiet frame.

### Scope
- this is not specific to the themes added in 1.6.8. It has been true of every theme since the system shipped in 1.6.3, and the reason it was never noticed is that the folder shipped empty until 1.6.8 - there was nothing to select. "Frameless" appeared to work only because it draws nothing, so failing to measure it had no visible consequence.

## 1.6.8 - 2026-09-16 - working

### Added
- two themes that actually show Norden UI's frame: "Norden UI" (square) and "Norden UI Round". The owner asked for this directly - "just take the map art from norden and use it for our theme" - after 1.6.7's bundled theme turned out to draw no frame at all.
- each is Norden UI's own `!assets/MinimapArt.swf` with exactly ONE tag added: a root-level `PlaceObject2` placing sprite 355 (`LocalMapBackgroundSquared`) or 357 (`LocalMapBackgroundRound`) at depth 1. No artwork is altered - 12,405 tags in, 12,406 out, with 273 shapes and 287 exports unchanged. Built through FFDec's XML round-trip, which was first proven lossless on the unmodified file so the toolchain could be trusted with the edit.

### Changed
- 1.6.7's bundled theme is renamed "Frameless" and kept deliberately. It renders the map and markers with no border, which is not what it was shipped to do but is what the owner wanted to keep once he saw it ("I actually kind of like the look of it").

### Why the 1.6.7 theme showed no frame
- `MinimapArt.swf` is not frame art. It is the shared asset library - markers, vision cone, and the frame exported as `LocalMapBackgroundSquared`/`LocalMapBackgroundRound`, which `Minimap.swf` pulls in by name with `ImportAssets2` (visible as tags 2 and 3 of that file). Symbols exported for import are never placed on their own root, the theme system loads a theme with `loadMovie`, and `loadMovie` draws only what the root draws. A properly parsed tag list confirms it: 1047 root tags, 374 sprites, 287 exports, and zero root-level `PlaceObject` of any kind.

## 1.6.7 - 2026-09-15 - working

### Added
- a bundled theme, "Frameless" (shipped as "Norden UI" and renamed the same day - see the correction below). The theme system shipped in 1.6.3 with no themes in the folder, so the dropdown had nothing in it but "Built-in frame" unless the player went and found a theme themselves. This is the minimap frame from Norden UI by Nithog (Nexus 166086), included under that mod's stated asset-use permission - "You are allowed to use the assets in this file without permission as long as you credit me" - with the attribution and the full terms in THIRD_PARTY_NOTICES.md. It is included because Norden UI users previously had to let Norden overwrite this mod's Minimap.swf to get its frame, which silently cost them the HUD-mode visibility sync that Norden's older copy of that file does not implement; carrying the art as a theme means this mod's own Minimap.swf stays in place and the frame still changes.
- CORRECTION, same day, after testing in game: the bundled file is Norden UI's `!assets/MinimapArt.swf`, and that is NOT frame artwork - it is the shared asset library (markers, vision cone) whose frame art is exported as `LocalMapBackgroundSquared`/`LocalMapBackgroundRound` for `Minimap.swf` to pull in with `ImportAssets2`. Symbols exported for import are never placed on the file's own root, and the theme system uses `loadMovie`, which draws only the root - so as a theme it shows markers and no border. The owner liked that frameless result and asked to keep it, so it ships renamed to "Frameless" rather than being withdrawn. A theme that actually looks like Norden UI needs a SWF that places those symbols on its own root, which this release does not contain.
- THIRD_PARTY_NOTICES.md, which the repository did not have. It records the Norden UI permission, the date it was read, and the evidence that the bundled frame is not a repackage of this mod's own artwork (of 270 and 273 exported shapes, 2 were byte-identical).

## 1.6.6 - 2026-09-15 - working

### Fixed
- the map drew mangled, scaled or skewed in interiors (AuroraSake on Nexus, 2026-09-15: 'it just don't work for most interiors ... for the most of times it just show a mangled/scaled/skewed map'). minFrustumHalfHeight is the floor on how far the local-map camera may zoom in, and nothing ever set it - only the width was scaled from it - so whatever the engine last left there stood, about 1125 units. An exterior is larger than that so it never bites; an interior usually is not: his log shows Redwater Den spanning ~193 units framed by minFrustumHalf 1125x1125, a room in a view ten times its width. The floor is now clamped DOWN to the loaded area whenever the area is smaller, which cannot affect exteriors. It also explains why opening the map menu fixed it until the next world change - that menu builds its own camera with its own bounds.

### Added
- a one-shot diagnostic on the world-steady gate that holds the map redraw. The same report describes the map mostly not drawing at all in interiors, and his log shows that gate failing inside an interior on 'a shadow scene child is not a valid object yet'. Every other branch of the check is interior-aware; the shadow-scene shape is not. Rather than change the gate on a source reading, the mod now logs the scene's child count and the failing index the first time it happens, so a single interior visit shows whether that gate can ever pass there.

## 1.6.5 - 2026-09-07 - working

### Added
- The settings page is shown in the game's language: eleven translation files (Interface\Translations\DragonsEyeMinimap_<language>.txt) - Japanese, Korean, Chinese, Russian, German, French, Spanish, Italian, Polish, Czech and English - and the page follows the Apocrypha Menu Framework's Language setting (1.6.5 or newer; English on older versions). Theme and frame names are folder names and stay as they are. The framework is looked up by its sort-first name first. dem.control gained op=strings (active language, source and loaded count).

## 1.6.4 - 2026-09-04 - working

> Observed on Apostasy Test Build (SE 1.5.97) 2026-09-04 23:53: "Loading DragonsEyeMinimap
> 1.6.4.0", HUD patches loaded, the minimap drew in Whiterun after a `coc` from the main menu, no
> crash log. The AE 1.6.1130+ fix below is by construction (the reference is gone); it has not
> been run on an AE game at the time of writing. **Run on SME (AE 1.6.1170, SKSE 2.2.6) 2026-09-05
> 00:2x:** loaded, HUD patches applied, local map allocated, registered in Apocrypha Menu Framework
> next to Local Map Upgrade, `coc whiterun` from the main menu, zero crash logs - the first AE
> 1.6.1130+ run of this mod that gets past start-up. (The AE-instance crashes that had blocked
> this were the 1.7-format ContentCatalog.txt, not Engine Fixes.)

### Fixed
- AE 1.6.1130 / 1.6.1170 / 1.6.1179 COULD NOT START THE GAME WITH THIS MOD INSTALLED. The
  minimap object carried a reference to the engine's `localMapMargin` float through Address
  Library ID 189820, and that ID does not exist in any database from 1.6.1130 on - so on those
  games CommonLib stopped the game at startup with "Failed to find the id within the address
  library: 189820". The value was never read anywhere in the mod; the reference is gone. SE
  1.5.97 was never affected (its ID 234438 exists).
- THE WORLD PICTURE IS NO LONGER DRAWN OFF A HALF-BUILT SCENE. Two identical crashes on
  2026-09-04 (`RenderOffScreen -> CullJobDescriptor::Cull`, 1.5-3 s after a console `coc` from
  the main menu) came from culling a scene-graph child that did not exist yet: the settle timer
  had expired while cells were still streaming in. The redraw is now also gated on the world
  itself - the current interior or every loaded exterior grid cell attached with its 3D built,
  the sky cell attached, and the shadow-scene children the off-screen render walks being real
  pointers. Anything short of that keeps the last picture and restarts the settle window from
  the moment the world became whole; the off-screen render also refuses to hand the culler a
  portal-shared node that is not a real pointer. Logged once per transition ("World not steady:
  <reason>" / "steady again").

## 1.6.3 - 2026-09-02 - working

> Observed running on the full Apostasy list (SE 1.5.97) on 2026-09-02: the map drew in Solitude,
> Riverwood and Falkreath, the markers sat correctly on it, the redraw gate held on loads and only
> on loads, and the author confirmed in play that the fast-motion lag is gone - **with ENB frame
> generation still enabled**, which rules the interpolation layer out as the cause and puts
> both defects squarely on this mod. **The theme
> replacement path below was NOT exercised** - no theme SWF was installed, so the mod ran on its
> built-in frame throughout.


### Added
- WHEN THE WORLD PICTURE IS REDRAWN is now under the player's control, in a new `[Rendering]`
  section. The picture inside the frame is the world, drawn through the game's own local-map
  path, and drawing it walks the engine's live scene graph - so the mod now decides when that is
  allowed to happen instead of doing it on every single frame no matter what the game is doing.
- `bSkipWhileWorldSettles` (ON by default) holds the redraw off while the world is not steady:
  during a loading screen, and for `iSettleMs` (default 1500) after a LOAD - a worldspace change,
  a move between an interior and an exterior, or the player being moved further in one frame than
  anything can travel. The map keeps showing the last picture it drew for that fraction of a
  second, which is what the vanilla local map does anyway.
- Deliberately NOT the player's parent cell. The first cut of this used it, and in an exterior
  that pointer changes every time the player crosses a cell boundary at a run - so the picture
  froze for a second and a half every few seconds of running while the markers kept moving.
  Caught in play immediately: "there definitely seems to be some kind of lag going on with the map
  when fast motion happens though it's not every time" (2026-09-02). Verified after the fix: six
  cell-boundary crossings produced no hold at all, and a `coc` to another worldspace produced
  exactly one.
- `iRedrawIntervalMs` (default 0, meaning every frame) sets a minimum gap between redraws. Raise
  it to have the engine's scene graph walked far less often - at 250 that is four times a second
  instead of sixty, and the picture steps rather than glides. The frame, the markers, the compass
  ring and the player arrow keep updating every frame either way.

### Fixed
- MARKERS NO LONGER LAG THE MAP WHEN THE PLAYER TURNS QUICKLY. Reported 2026-09-02: "if you walk
  around in circles quickly the markers on the map seem to detach from the map rotation and then
  they resync and start turning at the same time again."
- The cause was an ordering one, not a rotation one. The engine places the markers from the
  local-map camera, and the mod placed them in `AdvanceMovie` while the camera was only updated
  later in the same frame, in `PreDisplay` - so every marker was positioned with the PREVIOUS
  frame's camera while the picture underneath it was drawn with the current one. A fixed
  one-frame lag is invisible at walking pace and obvious when spinning on the spot, and it
  vanishes the moment the turn stops, which is exactly what was described.
- The camera update now happens in `AdvanceMovie`, immediately before the markers are placed;
  `PreDisplay` only draws. Nothing about panning, zoom or the rotation maths changed.

### Why
- A user reported trees rendering deformed straight after `coc` / `cow` (2026-09-02). The
  off-screen render is the one thing this mod does to the game's own scene graph, and to do it
  it briefly unhides the object-LOD root, turns node fade off and clears terrain render passes -
  state that belongs to the frame the player is looking at. Doing that on the frames when the
  engine is streaming a cell in is the worst possible moment, and it was happening on every
  frame with no guard at all. The deformation has NOT been reproduced here (see
  `2. Mod Types/bug reports/.../2026-09-02 - trees deformed after coc-cow/findings.md`), so this
  ships as a safeguard on a plausible mechanism, not as a confirmed fix.
- There is no way to draw a live local map without that path - it is the same code the vanilla
  local map runs - so the honest remedy is to not run it at the moments it can do harm, and to
  let anyone who suspects it turn the rate right down.

### Changed
- THEME SYSTEM REWORKED: a theme now REPLACES the minimap's frame artwork instead of recolouring
  it. The project owner's correction, 2026-09-02: "it's not supposed to change the color of the
  frame it's supposed to be used for introducing new frames to replace the current one." The 1.6.0
  system gave each theme a uFrameColor and applied it as an AS2 Color.setTransform MULTIPLY, so a
  theme could only ever be a recolour of the one frame - four colours of the same shape rather
  than four frames.
- A theme is now a SWF that draws the frame, loaded into the art clip with loadMovie. Themes live
  in Data/Interface/DragonsEyeMinimapThemes, because that is where Scaleform's file opener
  resolves loadMovie paths - the old SKSE/Plugins/DragonsEyeMinimap/themes location is not
  reachable from ActionScript.
- A theme file and a frame-reskin mod are now the same artifact delivered two ways: drop the SWF
  in the themes folder to switch it in game, or overwrite MinimapArt.swf to change the built-in
  frame outright. EXISTING RESKINS ARE UNAFFECTED and keep working exactly as before - they
  replace the default art, which is what "Built-in frame" shows.
- loadMovie is asynchronous, so selecting a theme re-runs the artwork measurement that positions
  and scales the map, using the existing pendingReapplyFrames mechanism.

### Removed
- uFrameTint:Display and the tint code path, along with the four colour-only themes that shipped
  in 1.6.0 (Vanilla White, Untarnished Ivory, Ebony Gold, Njord Ice). They cannot be converted:
  they carried a colour, and a theme is now artwork. An INI still naming one of them falls back
  to the built-in frame and says so in the log.

### Note for theme authors
- The SWF's ROOT TIMELINE must draw the frame. A SWF that only exports symbols to a library will
  load and show nothing. Authored size and registration decide how the map is positioned and
  scaled, since the mod measures the loaded artwork. Documented in the shipped themes folder.

## 1.6.2 - 2026-09-02 - working

### Added
- SHOW LOCATION NAME toggle (`bShowLocationName:Display`, on by default), with a checkbox on the
  settings page. A compatibility switch for non-English games, requested 2026-09-02: the title
  under the map is drawn with the game's own interface font, so a localisation whose glyphs that
  font does not carry, or whose location names are longer than the space allows, can show missing
  characters or text running past the frame. The mod cannot change another language's font, so it
  lets those players switch the title off and keep the map. Turning it off blanks the title rather
  than skipping the update, because the same call is what clears the PREVIOUS location - skipping
  it would freeze whatever text was last on screen.

### Changed
- The map now OPENS at the zoomed-in preset. It never applied a zoom at startup at all: SetMapZoom
  was only ever called from the toggle key, so the map opened at whatever the game's camera
  happened to be at and the first key press jumped it. The toggle state is marked accordingly, so
  the next press goes to the other preset instead of appearing to do nothing. No new setting -
  fZoomZoomedIn was already the configurable value.
- New default zoom presets: 0 and 1, the two extremes, replacing 0.25 and 0.75.

### Internal
- `dist/DragonsEyeMinimap.ini` is now the version-controlled source of truth for the shipped INI.
  It had only ever been carried forward from the previous package, with nothing tying it to the
  compiled defaults - a fragile way to satisfy rule 16. All 27 registered settings verified present.

## 1.6.1 - 2026-09-02 - working

### Fixed
- TWEEN MENU FLICKER. Tapping Tab made the tween menu open and close again one frame later, a
  steady 13.8ms cycle, and the minimap appeared to flicker because it was faithfully following a
  menu that was itself opening and closing. `Minimap::InputHandler::CanProcess` returned true for
  EVERY input event whenever no menu was open, which put this handler into MenuControls' dispatch
  for keys the mod has no interest in, Tab among them. It now claims only the hide key, the zoom
  key, the configured gamepad button, and mouse/thumbstick input while hold-to-pan is active.
  Every keybind is unchanged.
- `CanProcess` no longer calls `MenuControls::RemoveHandler(this)`. That ran from inside a
  callback MenuControls invokes while walking its own handler list, mutating the container
  mid-iteration. Returning false is all that is needed to decline input.

### How it was found
Five earlier attempts failed because each assumed a VISIBILITY bug - HUD mode flags, forced
_visible in the SWF's ActionScript, making menu mode authoritative, an entire rebuild from HUD
element to standalone menu, and removing the mid-dispatch RemoveHandler. It was input throughout.
A bisect against real keypresses settled it:

    handler not registered at all        no flicker   gaps 366-812ms
    registered, CanProcess always false  no flicker   gaps 463-2028ms
    registered, CanProcess broadly true  FLICKER      gaps 13.8ms

So presence in the handler list is harmless; claiming events the mod does not own is not.

### Scope
This release is v1.6.0 plus ONE changed file, `source/Controls.cpp`. The standalone-menu rebuild
explored during the same session is NOT included: it caused off-axis rendering and lost the
compass, and it was never needed for this bug. It is preserved on a git stash and in
`_dem-standalone-rebuild-backup-20260902`, with its plan in `4. plans/dem-standalone-menu/`.

## 1.6.0 - 2026-09-01 - working

### Added
- MINIMAP THEMES (author, 2026-09-01: a theme folder for the mod and a dropdown to select
  from installed themes - themes recolour the MINIMAP frame, not the compass): a Theme
  dropdown in the settings page's Display section, fed from
  Data/SKSE/Plugins/DragonsEyeMinimap/themes/*.ini (drop a file in, never overwrite; new
  files picked up on the next game start). A theme carries uFrameColor, applied to the
  frame art as an AS2 Color.setTransform MULTIPLY so the art's shading survives,
  change-detected per frame and re-applied across shape switches. The selection (sTheme)
  and the tint (uFrameTint) persist under [Display]. Ships four themes: Vanilla White
  (untinted), Untarnished Ivory, Ebony Gold, Njord Ice.

## 1.5.9 - 2026-09-01 - working

### Added
- COMPASS SETTINGS on the settings page (author request, 2026-08-31: players must be able to
  switch the compass off entirely): a Compass section with live toggles for the ring, the
  quest pointer and metric units, saved to the INI with the rest.

### Fixed
- HOLD-TO-PAN NEVER PANNED (author pad report, 2026-09-01) - mouse and controller both:
  Advance() marks a camera update every frame, and the update path zeroed the camera
  translation "to recenter after a cell change" before consuming it - wiping the pan offsets
  the input handlers had just written. The recenter now skips while hold-to-pan is active,
  which also recenters on release, vanilla-style.
- ALL KEYBINDS AND CONTROLLER BINDS DEAD (author playtest, 2026-08-31: "the hide and zoom are
  not working anymore", "none of the controller binds actually work"): RE::MenuEventHandler's
  `registered` field is engine-managed and carries NO initializer, so a freshly constructed
  input handler held uninitialized memory there. When the garbage read as true, the
  registration guard skipped MenuControls::AddHandler forever and every key and controller
  input was stillborn - a heisenbug that flipped with the 1.5.8 binary layout (1.5.7 in the
  field happened to read false). The constructor now starts it false explicitly. Verified by
  key-splice gate: hide toggles on every tap, also after menus; zoom cycles presets.

### Changed
- Controller hold-to-pan default button is now LEFT BUMPER (0x0100), replacing R3: holding a
  shoulder button while steering the right stick is natural; clicking-and-holding the stick
  you are steering is not (the author, 2026-09-01).
- COMPASS RESTYLED to match the original separate-widget design (design decision, 2026-08-31:
  the built-in compass must look like the old add-on's screenshots). The old widget drew in
  SCREEN pixels while the built-in ring draws in stage pixels (~2.5x on a 3200-wide screen),
  so every element was rendering ~2.5x too fat. Defaults converted to stage units: ring 0.8
  (was 2), gap 2.4 (was 6), pointer 8 (was 20), labels 8 (was 18), ticks 3.2/1.6 (was 8/4),
  cardinal letters riding the ring (offset 4.8, was 14), backing disc at ring radius +
  thickness (was + 2x). The distance readout uses the old widget's bearing-aware clearing
  formula, and the above/below mark is its small triangle glyph beside the number instead of
  a text caret.
- Circles drawn with 64 lineTo segments (ring strip 48) so the ring reads smooth at
  screenshot scale, matching the old widget's 96-segment ImGui circles.

## 1.5.8 - 2026-08-31 - working

### Added
- COMPASS BUILT IN (design decision, 2026-08-30: "the compass feature should be built in to DEM
  not AMF"): a compass ring with cardinal letters and a dark backing disc in the minimap's corner
  while the map is hidden, and the vanilla-style notched quest pointer riding the ring (or the
  visible map's inscribed circle) with a distance readout (CNO conventions, feet by default) and
  an above/below mark past +-840 units. Drawn at RUNTIME into an own clip on the HUD root via the
  ActionScript drawing API (Local Map Upgrade's border technique) - no framework HUD API, no SWF
  recompile. INI-only settings ([Compass], every piece toggleable); the settings-page section
  follows. Ported from the parked DragonsEyePointers reference.
- CONTROLLER: the same tap/hold scheme on iPanHoldGamepadButton (default R3, 0x0080; 0 disables) - tap toggles hide/show, holding hands the RIGHT stick to the map for panning (the author: 'the panning feature should be keyed to the right stick on controller'); the left stick keeps moving the player; looking returns to the camera on release.
- HOLD-TO-PAN restored on the hide key (the author: "hold to pan and press to hide using the same button"): a tap (shorter than fHoldToPanSecs, default 0.25 s) still toggles hide/show on release; holding the key hands the mouse to the map - move pans, wheel zooms at the game's own local-map speeds - and returns looking/wheel-zoom to the camera on release or when a menu opens. Mirrors the original mod's control scheme from its source (heldDownSecs + ControlMap::ToggleControls), on this port's existing K key.
- DEM_GetMinimapStageRect C export: the minimap artwork's rect in stage pixels, stage size, anchored corner and shown state, published after every positioning pass - for the Dragon's Eye Pointers add-on (quest pointer + compass ring widget that follows the map's corner).

### Changed
- Controller hide/pan button is OFF by default and behind a settings-page switch ('Controller: tap to hide, hold to pan'), with the XInput button mask editable beside it (the author: gamepad buttons are used for other things and PC players remap via Steam Input). bGamepadHideButton / iPanHoldGamepadButton in the INI.
- The MAIN mod zip now ships the .pdb debug symbols beside the DLL (packaging decision,
  2026-08-31), so users' Crash Logger resolves this mod's stack frames out of the box. The
  separate Debug Symbols upload is retired - the main download is all users need.

### Fixed
- DEM_GetMinimapStageRect kept the last rect measured while the map was SHOWN - while hidden the artwork measures about half size (103 vs 189 stage px), which had shrunk the pointer add-on's disc to half the map. A never-shown session still publishes the hidden measurement.
- The settings menu now registers with Apocrypha Menu Framework (AMF), the parallel framework
  these mods ship with. It previously resolved the framework only by the stock name
  "SKSEMenuFramework", which AMF is deliberately NOT named; the VFS alias under that name is
  refused at load and unloaded by SKSE, so `GetModuleHandleW` returned null and the plugin
  logged "SKSE Menu Framework does not export AddSectionItem". The vendored consumer header now
  prefers AMF's real module (ApocryphaMenuFramework), falling back to stock SMF, so both
  registration and the in-menu drawing calls reach the one live framework instance.
- COMPASS INVISIBLE: the INI reader parsed integers in base 10 only, so hex colour values like
  `uRingColor=0xE0E0E0` silently read as 0 - every compass element drew BLACK on the black
  backing disc and the whole feature looked like an empty plate. Numeric INI values now parse
  with base auto-detection (`0x` hex and decimal both work).
- COMPASS DRAWING: the AS2 `curveTo` call never renders in the HUD movie on this stack, so the
  disc and ring are now drawn as 32-segment `lineTo` circles and the ring/ticks as filled quad
  segments (moveTo/lineTo/beginFill only). Labels use the device-font fallback
  (`embedFonts=false`) because runtime-created text fields carry no authored font embed.

## 1.5.7 - 2026-08-27 - working

### Fixed
- Settings reload returned compiled defaults instead of the saved values. Save() wrote the INI with plain file I/O, but Reload() read it back through INISettingCollection, which uses the Win32 profile APIs that PrivateProfileRedirector caches - so a reload was served the values from game start. Verified end to end: the file on disk held uAnchor=0 and fOffsetXTopLeft=148 while the reload applied anchor 1 / offset (0,0) / scale 0.5.

### Changed
- The plugin's INI is never handed to the Win32 profile API at all. Init and Reload no longer call INISettingCollection::ReadFromFile on it, so PrivateProfileRedirector never caches the file and cannot flush a stale copy over it on game-save or exit. Behaviour is now identical whether or not the Redirector is installed.
### Known
- Every screenshot in the project up to 2026-08-27 was taken with the Frame Reskin ENABLED (modlist line 2), so the published banners show an optional add-on's appearance rather than what the main mod ships. Before building a banner from any capture, check modlist.txt for an enabled reskin - the two looks are close enough to pass unnoticed side by side.
- The Frame Reskin Preview add-on is NOT a palette shift: 52,378 bytes differ from the default art, the body is 718 bytes SHORTER, and the frame colour records are unchanged at #FFFFFF/#969696. Most likely it REMOVES the corner ornaments rather than recolouring - which fits its own description's 'no ornament' but makes its 'off-white hairline' claim doubtful. Unconfirmed; the vanilla capture run settles it.
- The DEFAULT frame art has corner ornaments that protrude beyond the map edge (the author, observed in game). They are geometry inside BackgroundArtSquared, not a named symbol, so they cannot be found by searching the SWF symbol table. Any frame-detection crop that finds the bright rectangle will CLIP them, because the rectangle is the stroke, not the artwork bounds - this silently broke the banner plate extractor for vanilla captures.
- The FRAME art lives in Minimap.swf (BackgroundArtSquared, BackgroundArtCircle, LocalMapBackgroundSquared, LocalMapBackgroundRound, backgroundArtMask, SetShape, SHAPE_ROUND, SHAPE_SQUARED). MinimapArt.swf is MARKER art (WoodMillMarker, TownMarker, hIconClip) despite the name suggesting otherwise. Anything touching the frame must go to Minimap.swf.
- The 1.5.6 package shipped a DLL built 2026-08-26 22:18, before the fixes committed at 03:04 the next morning - so the readable-path and reserved-key fixes were absent from the binary despite the version claiming them. 1.5.7 is built from current source; build, package and installed DLL all hash to 62E5E56B50DD1993.

---

<!-- reconstructed-history -->
> **Everything below was rebuilt from `version-ledger.json` on 2026-08-27**, not written
> at the time of the change. It carries only what the ledger recorded, so it is thinner
> than a real entry and may omit changes the ledger never captured. Everything ABOVE this
> line was written as the change was made.

## 1.5.6 - 2026-08-27 - working

### Changed
- 2026-08-27 05:23-05:28 Apostasy SE 1.5.97: loaded as 1.5.6.0, Infinity UI registered, SURVIVED kDataLoaded (the point 1.5.7-1.5.10 died at), stage 1280x720, display settled at _x 482.25 _y -466.4 after 9 re-applies, visibility settled after 1 re-assertion + 60 stable frames. Settings page verified live: anchor 1->0, scale 0.5->0.67, offset (0,0)->(148,0), saved to INI, reloaded and re-applied. No crash, no error, no warning.

## 1.5.4 - 2026-08-27 - working

### Changed
- 22:21 run: loaded, keybind fixes tested in game

## 1.5.1 - 2026-08-27 - working

### Changed
- published on Nexus as MAIN; in use by reporters

