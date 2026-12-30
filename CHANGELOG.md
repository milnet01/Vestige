# Vestige Engine Changelog

All notable engine-level changes are documented here. Per-tool changelogs
live alongside each tool (`tools/audit/CHANGELOG.md`,
`tools/formula_workbench/CHANGELOG.md`).

The engine version tracks phase milestones, not SEMVER. Pre-1.0 commits
may change any interface without notice.

A version with a tag but no section here is described in the next higher
version that has one.

<details>
<summary><strong>Table of Contents</strong> (versions)</summary>

- [[Unreleased]](#unreleased)
- [[0.1.80] - 2026-12-30](#0180---2026-12-30)
- [[0.1.79] - 2026-12-29](#0179---2026-12-29)
- [[0.1.78] - 2026-12-28](#0178---2026-12-28)
- [[0.1.77] - 2026-12-27](#0177---2026-12-27)
- [[0.1.76] - 2026-10-12](#0176---2026-10-12)
- [[0.1.75] - 2026-09-29](#0175---2026-09-29)
- [[0.1.70] - 2026-08-19](#0170---2026-08-19)
- [[0.1.5] - 2026-04-18](#015---2026-04-18)
- [[0.1.4] - 2026-04-17](#014---2026-04-17)
- [[0.1.3] - 2026-04-15](#013---2026-04-15)
- [[0.1.2] - 2026-04-13](#012---2026-04-13)
- [[0.1.1] - 2026-04-13](#011---2026-04-13)
- [[0.1.0] - 2026-04-13](#010---2026-04-13)

</details>

## [Unreleased]

### 2026-12-30 Fixed — a crash on Windows with walking characters

- **Fixed**: on Windows, Vestige could crash when a character that walks by Motion
  Matching was deleted: on leaving Play, on opening another scene or on closing
  Vestige. Versions 0.1.77 to 0.1.80 have this fault (3D_E-1860).

### 2026-12-30 Added — characters with a personality

- **Added**: a character can be given a personality in the editor (Add Component,
  "Mind"): timid, proud, kind, curious or unmoved. Scenes keep it. Characters do
  not show it yet; that comes next (part of 3D_E-1843).

### 2026-12-30 Added — a setup program for Windows

- **Added**: Vestige for Windows now also comes as a setup program:
  `vestige-<version>-windows-x86_64-setup.exe`. It needs no administrator rights,
  adds Vestige to the Start menu, can open `.scene` files with a double-click, and
  speaks eight languages (part of 3D_E-S0803).
- **Added**: uninstalling Vestige, or installing a new version over it, keeps the
  scenes, prefabs and other files you made or changed. If a setup fails or you
  cancel it, the version you had is still there (part of 3D_E-S0803).
- **Fixed**: the Windows downloads now bring Microsoft's C++ runtime, so the
  "missing vcruntime140.dll" error is gone (part of 3D_E-S0803).
- **Added**: Vestige for Windows also comes as an `.msi`, for those who prefer
  Windows Installer packages. It installs for you only, needs no administrator
  rights, and keeps your files when you upgrade, repair or uninstall. It is in
  English. It does not update itself: Vestige tells you of a new version and opens
  the download page (part of 3D_E-S0803).

### 2026-12-30 Added — a scene remembers its colour look

- **Added**: a scene remembers its loaded colour look, also when you turned it off.
  The `.cube` file has to be in the assets folder; Vestige tells you when it is
  not. When the file is missing you get a message and normal colours, and the
  scene keeps the name (3D_E-1838).
- **Changed**: scenes saved by this version do not open in Vestige 0.1.80 or older.
  Older scenes open here as before. Keep a copy of a scene you still want to open
  in an older version (3D_E-1838).
- **Changed**: the Color Grading tick turns the same look on again; it used to go on
  to the next one. A look you change while playing goes back when you stop
  (3D_E-1838).

### 2026-12-30 Fixed — shadows, pictures, fields and the Formula Workbench

- **Fixed**: when a face or body changes shape, its shadow changes too (3D_E-1837).
- **Fixed**: a broken sky, ground, grass or height picture no longer ends the
  program. Vestige names the file at fault and goes on (3D_E-1828).
- **Fixed**: the Audio panel shows which echo probes are baked (3D_E-1832).
- **Fixed**: 2D pictures keep one drawing order when only some of a layer sort by
  height. Those that do not sort now lie behind those that do, so a mixed scene
  can look different from before (3D_E-1833).
- **Fixed**: cloth and light fields accept larger typed numbers (3D_E-1835).
- **Fixed**: the Formula Workbench no longer calls a stuck fit "converged"; it says
  which number has no visible effect (3D_E-1849).
- **Fixed**: opening a formula library keeps the inputs you chose for the plot and
  the weighted fit (3D_E-1850).

### 2026-12-30 Added — characters that walk to places

- **Added**: characters can walk to places over the navmesh, the map of where one
  can walk. They step round each other and round the player, and one that is held
  up in a doorway or a crowd squeezes past. The figures of the market street
  (`--street-demo`) do so now (part of 3D_E-1843).
- **Added**: a Nav Agent component in the editor's Add Component list, with the
  places a character goes to, its speed and how long it rests. Scenes keep it
  (part of 3D_E-1843).
- **Changed**: a navmesh bake leaves out characters that have a Nav Agent or a
  Motion Matching component, with what they wear (part of 3D_E-1843).

### 2026-12-30 Fixed — the 2D starter games

- **Fixed**: the side-scroller starter's camera stops at the ends of the level, so
  the emptiness past them no longer shows. On a window wider than the level, the
  level sits in the middle. Scenes you already made play as before (3D_E-1852).
- **Fixed**: the shoot-'em-up starter's ship flies to both sides of the picture on
  any screen shape, and its stars reach across very wide screens. Before, it kept
  to the middle 56 % of a 16:9 screen. Scenes you already made play as before
  (3D_E-1852).

### 2026-12-30 Fixed — a Windows update that fails

- **Fixed**: if a Windows update fails while another program has some of Vestige's
  files open, a message says where those files are. Vestige puts them back at the
  next start, also files you had changed (part of 3D_E-S0803).
- **Fixed**: if the old version cannot be put back at all, a message says where it
  is and what to do (part of 3D_E-S0803).
- **Changed**: an update stops, and says why, when a folder named like Vestige's old
  version is not known to be Vestige's (part of 3D_E-S0803).
- **Fixed**: after a Windows update, Vestige only cleans up folders it can prove are
  its own (part of 3D_E-S0803).

## [0.1.80] - 2026-12-30

**Theme:** Updating on Windows works again, figures keep their size, and light looks right

### 2026-12-29 Added — a street with walking figures

- **`--street-demo[=COUNT]` opens a market street with up to 200 walking figures, 20 if you give no number.** They are stand-ins, a creature with a tail, until there are models of people. (part of 3D_E-1843)

- **`--profile-log` also shows the processor time of the shadow pass.** (part of 3D_E-1843)

### 2026-12-29 Changed — the side-scroller's jump

- **Changed**: in new side-scroller scenes a full jump takes about 1.7 seconds
  instead of 2.4, and is as high as before, so it carries less far sideways.
  Scenes you made before play as they did.

### 2026-12-29 Changed — check your figures, lights and cameras

- **Changed**: check scenes you made with 0.1.79 or earlier:
  - Some figures were drawn far too large while a clip played. If you scaled one
    down by hand, set it back to its normal size (3D_E-1482).
  - A saved figure whose skinned parts, such as hair, hang in different places
    in its file must be placed again (3D_E-1426).
  - Sun shafts have a new, natural strength. If you turned them down because
    they were too strong, turn them up again (3D_E-1641).
  - A light's Range shows a smaller number, and so does its outline. Its
    brightness is the same (3D_E-1649).
  - Play looks through the scene's active camera, no longer through the editor's
    view (3D_E-1579).
- **Changed**: baking light takes longer. The probes stand at most 2 metres
  apart, up to 16 along each side (part of 3D_E-1654).

### 2026-12-29 Fixed — updating from inside Vestige

- **Fixed**: updating on Windows from inside Vestige works. In 0.1.76 to 0.1.79
  Vestige closed and did not come back, still on the old version. Windows users
  of those versions download the new version by hand once (3D_E-1549).
- **Fixed**: after an update on Windows, Vestige starts again with the options
  and folder you started it with. If the new version cannot start with those
  options, it starts without them (3D_E-1549).
- **Fixed**: updates on Windows work when a folder name holds `[` or `]`
  (3D_E-1549).
- **Fixed**: the Update Failed window says so when an earlier update is already
  installed (3D_E-1549).
- **Fixed**: Cancel works at once while an update's signature is downloading
  (3D_E-1551).
- **Fixed**: opening a second Vestige no longer deletes an update the first one
  is installing (3D_E-1552).
- **Fixed**: after an update on Windows, Vestige keeps every file it cannot tell
  apart from yours, and leaves a folder beside it alone unless that folder holds
  Vestige itself (3D_E-1854).

### 2026-12-29 Fixed — figures and faces

- **Fixed**: a figure whose file turns or scales its skeleton keeps its size and
  stance with a clip, without one, as a ragdoll and after a cut. Its hands, head
  and feet reach the right place, and it stands right when it is paused
  (3D_E-1482).
- **Fixed**: animation-driven movement no longer jumps while one animation fades
  into another, and a foot or hand held in place no longer drifts (3D_E-1479,
  3D_E-1430).
- **Fixed**: every mesh of a model has its own face shapes, so a head and its
  teeth move separately. A model without a skeleton plays its face shapes too,
  and the Model Viewer shows them (3D_E-1426, 3D_E-1480).
- **Fixed**: a clip that plays once can play backward: it begins at its end and
  stops at its start (3D_E-1483).
- **Fixed**: mirrored movement works for more character files, fingers and toes
  included. The log names a joint that cannot be mirrored (3D_E-1487).
- **Fixed**: a hidden or mirrored joint no longer bends limbs the wrong way
  (3D_E-1481).
- **Fixed**: a looping tween fires each event once per loop. A lip-sync file
  with a typing mistake is reported with its line (3D_E-1484, 3D_E-1489).
- **Fixed**: a glTF model without a material is drawn; it was invisible
  (3D_E-1480).

### 2026-12-29 Fixed — light and fog

- **Fixed**: sun shafts no longer turn the picture white, and a scene without a
  sun has no sunlit haze (3D_E-1640, 3D_E-1641).
- **Fixed**: smoke and fire fade along the right outlines while the camera
  moves (3D_E-1613).
- **Fixed**: the two shadow lamps nearest the camera cast the shadows, and
  walking past a row of lamps no longer redraws every lamp's shadow
  (3D_E-1631).
- **Fixed**: baked light lands where it was captured, is the same wherever the
  camera stands, and does not carry over into the next scene or the next bake
  (3D_E-1631, 3D_E-1651, 3D_E-1652).
- **Fixed**: water reflections no longer shift the fog. Cloth and see-through
  objects take the light of the place they stand in, and very finely divided
  models show their surface detail (3D_E-1608, 3D_E-1610, 3D_E-1648).
- **Added**: the editor loads a colour look from a `.cube` file: Render > Load
  Color Grade. It is not remembered after a restart (3D_E-1609).
- **Added**: an EXR sky can be previewed and set as the scene's sky; one that is
  too large is refused with a message (3D_E-1655, 3D_E-1656).

### 2026-12-29 Fixed — land, plants and tiles

- **Changed**: rocks, debris and pebbles you painted before become visible in the
  scene; until now they were saved but not drawn. The Surface Alignment slider
  tilts new ones to the slope. Far ones use simpler models and shrink out of
  sight (3D_E-1554).
- **Added**: hills cast sun shadows (3D_E-1630).
- **Added**: the Tilemap panel paints and erases tiles in the viewport, with undo
  (3D_E-1361).
- **Fixed**: using a brush or a building tool over the selected object's handles
  no longer moves that object (3D_E-1361).
- **Fixed**: the ground you see is the ground you walk on, and a terrain that is
  not square ends cleanly at its edges (3D_E-1556).
- **Fixed**: distant grass thins out to nothing instead of ending in a hard edge,
  and thin blades no longer flicker (3D_E-1633).
- **Added**: each plant type has its own wind strength and speed, saved with the
  scene (3D_E-1558).
- **Fixed**: painting twice on one spot adds new plants instead of stacking
  copies, and clearing along a long path is quicker (3D_E-1557, 3D_E-1559).
- **Fixed**: applying a biome paints all its plants, rocks and trees, and one undo
  takes the stroke back. A brush with no plants cannot be saved as a biome
  (part of 3D_E-1445).
- **Added**: `--demo-flythrough` works in any scene with terrain (3D_E-1554).

### 2026-12-29 Fixed — window, cameras and controls

- **Fixed**: the window comes back at the size and place you left it, also after
  fullscreen, and ticking VSync leaves it alone. `--window-size` no longer
  changes the saved size (3D_E-1560).
- **Changed**: a window size typed by hand into `settings.json` is ignored while
  a saved `window.json` exists. The Settings window still changes it
  (3D_E-1560).
- **Added**: a scene remembers its active camera, and starter templates start at
  theirs. An orthographic camera shows the whole scene (3D_E-1579).
- **Fixed**: starting Play or closing the pause menu no longer turns the view,
  and after Play the editor's view moves again (3D_E-1525, 3D_E-1579).
- **Added**: gamepad sticks and triggers can be rebound, and vertical look can be
  inverted for the gamepad alone. Each key binding has its own Reset
  (3D_E-1561).
- **Added**: a game's menus work with a gamepad: D-pad, A and B. Start opens and
  closes the pause menu (3D_E-1628).
- **Fixed**: hotkeys work from a mouse or gamepad button. Ctrl+G groups without
  hiding the grid (3D_E-1562, 3D_E-1571).
- **Fixed**: F11 and the menu's screenshot save the picture you see
  (3D_E-1638).
- **Fixed**: a wrong value in an old settings file loses only that setting, and
  the welcome wizard stays closed once dismissed (3D_E-1563).
- **Fixed**: when the window cannot open, the message says why. A rare crash on
  exit while the log was being written is gone (3D_E-1528, 3D_E-1565).
- **Fixed**: an unattended run exits with an error when its scene does not load
  (3D_E-1524).

### 2026-12-29 Changed — formulas and the Formula Workbench 1.21.0

- **Added**: the Workbench opens your own formula library, from "Open
  Library..." or with `--library`. It asks first when that would lose unsaved
  work (3D_E-1706).
- **Fixed**: the Workbench fits data with very small or very large values, and
  "Converged" now means the best values were found (3D_E-1701).
- **Fixed**: changing the data clears the old fit, and a fit, its check and its
  curve belong to the data shown (3D_E-1708).
- **Changed**: the lens blur formula gives the true thin-lens size. Its
  coefficient is now `fNumber`; rename `aperture` in a preset or library of your
  own (3D_E-1702).
- **Fixed**: the fast versions of the spring, wave and bloom formulas give the
  same quantity as the full ones (3D_E-1703).
- **Fixed**: a lookup table with a broken range is refused, and an input that is
  not a number gives the table's first value (3D_E-1704).

The Workbench's own changelog has the rest.

## [0.1.79] - 2026-12-29

**Theme:** Sturdier file loading, better 2D games, and a calmer picture

### 2026-12-28 Changed — check your 2D scenes and your sensors

- **Changed**: check 2D scenes you made with 0.1.78 or earlier. The Console
  names the objects to look at when you open one (3D_E-1583, 3D_E-1782,
  3D_E-1779, 3D_E-1784):
  - A collider grows and shrinks with its object. One you sized by hand to fit
    a scaled object is now too big.
  - Collision categories and masks work.
  - A 2D game can have pits: nothing lies under your floors any more. A level
    without end walls lets the player fall out.
  - A tilemap draws in its own layer and order, so a sprite in a lower layer is
    behind it.
  - An edge chain is solid from both sides, so nobody can jump up through one.
- **Changed**: a sensor sets off On Trigger Enter and On Trigger Exit, no longer
  the On Collision nodes. Saved scripts that start with On Trigger Enter begin
  to act; the log warns about one that only has On Collision nodes. Each object
  gives one Enter and one Exit, however many of its parts touch (3D_E-1546).
- **Changed**: Apply Force pushes for exactly one frame, and a push repeated
  every frame is equally strong at any frame rate. Use Apply Impulse for a
  single kick (3D_E-1499).
- **Fixed**: hiding or switching off a 2D group hides its sprites and tiles, and
  stops the cameras, players and scrolling maps in it. What is switched off can
  no longer be bumped into (3D_E-1582, 3D_E-1779).
- **Fixed**: the editor shows a 2D camera's view from where the camera is, and
  the move handles sit on the 2D object you picked (3D_E-1780, 3D_E-1581).
- **Fixed**: after you open another scene, the old landscape no longer stays
  there solid and unseen (3D_E-1779).

### 2026-12-28 Fixed — physics, cloth and scripts

- **Fixed**: thin boxes, down to 2 mm, are solid; under 10 cm thick they had no
  collider. A crate that may not bounce no longer hops on a moving lift, and an
  enormous push no longer makes a character disappear (3D_E-1491, 3D_E-1496,
  3D_E-1827).
- **Fixed**: crowded scenes have room for more contacts, and the log says when a
  limit is passed (3D_E-1498).
- **Fixed**: light cloth no longer freezes in mid-air while it falls, and equal
  cloths come to rest at the same frame. A cloth preset keeps the direction of
  the wind (3D_E-1501, 3D_E-1502, 3D_E-1503).
- **Added**: a script node that gives an object's place in the world, Get World
  Position (3D_E-1548).
- **Fixed**: a script stops when its object is destroyed, and a script that
  keeps setting off its own events is stopped and named in the log (3D_E-1788,
  3D_E-1544, 3D_E-1545).
- **Fixed**: setting a light's colour in a script no longer makes it brighter,
  and a coloured light keeps its colour when it is switched off and on. A light
  that was black from the start reaches full white (3D_E-1541, 3D_E-1547).
- **Fixed**: On Weather Changed fires. In the script templates each pickup adds
  1 to the score, other scripts can read the checkpoint, and sounds play where
  they happen (3D_E-1362, 3D_E-1542, 3D_E-1548).
- **Fixed**: a script file with damaged numbers is refused or repaired with a
  message, instead of loading wrongly or never opening again (3D_E-1543).

### 2026-12-28 Fixed — opening models

- **Security**: a damaged or hostile model or picture file no longer closes
  Vestige or fills the memory. It is refused, and the log says why. Files beside
  a model may be up to 2 GB together (3D_E-1601).
- **Changed**: a model that stores no normals is shaded flat, as its format
  asks. Its boxes no longer look rounded, so it can look different from before
  (3D_E-1604).
- **Fixed**: textures and data files with spaces or other special characters in
  their names load, and a model with an empty or unknown built-in picture opens
  with a plain texture in its place (3D_E-1599, 3D_E-1757).
- **Fixed**: models with compactly stored texture coordinates no longer show
  scrambled textures, black-and-white pictures show grey instead of red, and
  zero normals no longer spoil the picture (3D_E-1602, 3D_E-1646, 3D_E-1653).
- **Fixed**: parts of a character with too many bones are no longer pulled to
  its middle. The log says when a second skeleton or an animation of something
  that is not a joint is not used (part of 3D_E-1369, 3D_E-1603).
- **Fixed**: things no longer catch on the seams of a flat floor whose model has
  no normals (3D_E-1604).
- **Fixed**: OBJ files with lines continued by a backslash load correctly
  (3D_E-1606).

### 2026-12-28 Fixed — saving, and the editor's text size

- **Fixed, lost work**: an object or component you switched off stays off after
  you save and reopen. Scenes with very many models keep them all, and the fog's
  sun glow is saved (3D_E-1370, part of 3D_E-1432, 3D_E-1767).
- **Fixed, lost work**: saving a scene no longer removes the landscape files of
  a copy or a neighbouring scene. When a drive cannot confirm a save, the work
  from just before it is kept (3D_E-1533, 3D_E-1536).
- **Fixed**: the editor no longer offers to recover an auto-save that is older
  than the scene, and the box says which of the two is older (3D_E-1536).
- **Fixed**: a copied group, such as a door hinged to its frame, has its links
  between the copies. A missing landscape height file, a wrong fog number and a
  patch of plants listed twice are reported when a scene opens (3D_E-1431,
  3D_E-1444, 3D_E-1534, 3D_E-1749).
- **Added**: the UI scale setting also enlarges the editor: text, spacing,
  scrollbars, gizmo handles and scripts, at once. Until you choose one, the
  editor uses your screen's own scale. The setting is called *Automatic*
  (3D_E-1814).
- **Fixed**: changes to character limb targets, animation states, the active
  camera, a sprite's image and tilemap layers can be undone, and count as
  unsaved work (3D_E-1766).
- **Fixed**: a value you are typing for one object stays with it when you click
  another. A number you type stays inside its field's limits, and saving a biome
  under a name in use asks first (3D_E-1429, 3D_E-1748, 3D_E-1773).
- **Fixed**: Escape closes an open list first, then the box around it. New from
  Template and the first-run wizard appear in fullscreen too, and a minimised
  window loses neither your typing nor a message on screen (3D_E-1572,
  3D_E-1819, part of 3D_E-1821).

### 2026-12-29 Fixed — editor handles

- **Fixed**: after an object is deleted during a drag, or the tool is changed
  during one, the next object's handles work (3D_E-1780).

### 2026-12-29 Fixed — trees, smoke and shadows

- **Fixed**: planted trees stay in their place when the same tree is also placed
  as an ordinary object (3D_E-1635).
- **Fixed**: smoke and other see-through particles are drawn from far to near, so
  layers no longer jump when a particle ends (3D_E-1507).
- **Fixed**: copies of a mirrored object are lit from the right side, and an
  object flattened to nothing, or a model without surface directions, no longer
  turns black (3D_E-1643, 3D_E-1646).
- **Fixed**: a thin two-sided sheet casts a shadow whichever side faces the
  light, and ticking *Double Sided* updates a lamp's shadow at once
  (3D_E-1612).
- **Fixed**: SMAA smooths edges the same way on any background, and gaps in
  distant ground are hidden on all four sides (3D_E-1607, 3D_E-1634).
- **Fixed**: calls that other graphics cards could answer with wrong particles,
  cloth, leaf edges or depth (3D_E-1505, 3D_E-1632, 3D_E-1642).

### 2026-12-28 Fixed — captions, notifications and menus

- **Fixed**: captions and notifications that do not fit on the screen wait for
  room instead of running off it. A caption comes back only while there is time
  to read it (3D_E-1441, 3D_E-1442).
- **Fixed**: the dark plate behind a caption covers whole letters, also the
  tails of g and y. Hebrew text of several lines lines up on the right
  (3D_E-1615, part of 3D_E-1747).
- **Fixed**: high contrast changes an open menu and any notification at once
  (3D_E-1442, 3D_E-1622).
- **Fixed**: changing the text size or the language by keyboard keeps your place
  in the menu, and closing Settings brings you back to the button that opened it
  (3D_E-1621).
- **Fixed**: a font with only ready-made bitmaps is refused, instead of being
  read past its end. A caption of more than 1000 letters is cut, with a warning
  (3D_E-1618, 3D_E-1620).
- **For game makers**: a change of contrast rebuilds the open screen, as a change
  of language or scale does. Put elements of your own back in
  `UISystem::onScreenRebuilt`. Debug builds log a missing translation once
  (3D_E-1619, 3D_E-1622).

### 2026-12-28 Fixed — sound and the world

- **Fixed**: a stereo sound placed in the world fades with distance. Voices you
  cannot hear no longer keep the music quiet, and music that plays once can be
  played again (3D_E-1510, 3D_E-1511, 3D_E-1520).
- **Fixed**: music mood, silence and waiting music accents no longer carry over
  into the next scene or Play session (3D_E-1521).
- **Fixed**: with automatic device switching, sound comes back when you plug
  your only headset in again, and looking for it does not hold up the picture
  (3D_E-1514).
- **Fixed**: baked room echoes work for scenes in any folder. Where one is
  missing the echo zones play, and one baked echo no longer silences the others
  (3D_E-1471, 3D_E-1518).
- **Fixed**: preloading compressed sounds keeps to its memory limit, and a
  mistake in the audio mix file drops that one rule (3D_E-1470, 3D_E-1508,
  3D_E-1509).
- **Fixed**: baking a walkable area with an unusable setting, or with an object
  very far away, says why it cannot, instead of crashing or filling the memory.
  A small site inside a 2 km backdrop bakes. The old scene's area is gone after
  New or Open (3D_E-1531, 3D_E-1532).
- **Fixed**: grass keeps out of clearings and no longer vanishes early at the
  edge of the picture; shadows no longer fade for a few frames between two
  distance bands (3D_E-1376, 3D_E-1379).
- **Fixed**: the log says when a scene has more lamps than Vestige can light,
  and how many were left out. When the table for sky lighting cannot be made,
  the next sky you load tries again (3D_E-1375, 3D_E-1378).

### 2026-12-28 Changed — audit tool 3.0.0

- **Changed**: the audit web page prints an address with a one-time key at each
  start, and answers only the browser tab that opened it (3D_E-1681).
- **Fixed**: audit reports never quote a line that holds a password or key. An
  audit that crashes, cannot start or skips a check always says so and exits
  with 3. Its own changelog, `tools/audit/CHANGELOG.md`, lists the rest
  (3D_E-1687, 3D_E-1688, 3D_E-1660).

### 2026-12-28 Fixed — a calmer picture

- **Fixed**: with temporal anti-aliasing, the default, trees, grass, land, water
  and particles get the same edge smoothing as everything else. Trees shimmer
  about six times less while the camera turns, and edges in fog no longer
  flicker when it stands still. Some tree edges still flicker a little, and
  fast movement looks slightly softer (3D_E-1801).
- **Fixed**: after a scene load, a teleport or a change of anti-aliasing mode,
  nothing of the old picture shows through (3D_E-1801).
- **Fixed**: a frame log states the size the frames were drawn at, with the
  window's size beside it. Vestige warns when the window did not get the size
  asked for with `--window-size` (3D_E-1802).

### 2026-12-28 Changed — steps, room echo and headphones

- **Fixed**: rooms with a baked echo are no longer much too loud, and each rings
  for as long as its own size and materials make it. Bake them again to get the
  right length; an old bake plays at a normal level (3D_E-1789).
- **Fixed**: walking into another room with a baked echo no longer makes the
  picture hitch. A room whose echo takes long to load plays a standard one until
  it is ready (3D_E-1789, part of 3D_E-1794).
- **Fixed**: footsteps and knocks echo in rooms that have an echo, and no longer
  end with a click or carry a rumble (3D_E-1790, 3D_E-1792).
- **Fixed**: in a collapse the loudest hit is heard, your own footsteps are
  never lost, and a hard landing is clearly louder than a step. Strikes no
  longer cut off speech, music or loops (3D_E-1790).
- **Fixed**: a step or a dropped box on a floor near height 0 makes one sound,
  that of the floor, and hits it with its full force (3D_E-1791).
- **Fixed**: O brings the sound back after the computer's sound system
  restarted, and says what it did. Its notice also shows in the menus
  (3D_E-1793).
- **Fixed**: every download includes the licence of the OpenAL Soft sound
  library (part of 3D_E-1794).
- Workaround: OpenAL Soft is built with one changed file, so that it prepares a
  room's echo four to five times faster. `external/openal_fast_ir.cmake` makes
  the change and stops the build when a new version no longer fits it
  (part of 3D_E-1794).

### 2026-12-28 Changed — menus, captions and 2D games

- **Added**: the menus work by keyboard alone. Tab skips buttons that cannot be
  used, and an open list takes the arrow keys, Enter and Escape. Long lists
  scroll; the last three languages could not be reached before (3D_E-1804).
- **Fixed**: "PAUSED", the frame rate, and prompts and labels in the world stand
  on a dark plate, so they can be read over a bright picture (3D_E-1804).
- **Fixed**: captions wait while a menu is open instead of covering its buttons
  (3D_E-1803).
- **Fixed**: in 2D games a short jump is as high on a slow computer as on a fast
  one. New side-scroller scenes have a wall at each end; scenes you saved from
  that template have none (3D_E-1805).
- **Changed**: the ground, terrain, plain meshes and fixed objects all grip the
  same, so things slide less. Fixed objects no longer make things bounce unless
  you set it. Saved scenes keep their own values (3D_E-1806).

### 2026-12-28 Fixed — the editor's gizmo, walls, keys and discarded work

- **Added**: work you gave up with Don't Save can be opened again with *File →
  Open Last Discarded Work*, until you save it there or discard other work. If
  it cannot be kept, for example on a full disk, the editor asks before it goes
  on (3D_E-1795).
- **Fixed**: moving, turning or scaling with the gizmo ends exactly where you
  let go, also outside the viewport or when the window loses the focus
  (3D_E-1796, 3D_E-1799).
- **Changed**: walls on slopes and in dips have their full height at both ends
  and no gap underneath (3D_E-1798).
- **Fixed**: Ctrl+Q quits from Play mode too, and still asks about unsaved work.
  Escape first turns off the tool in your hand, and ends typing before it closes
  a box (3D_E-1797, 3D_E-1795).
- **Fixed**: the Import box says why a model cannot be imported, and stays open
  (3D_E-1800).
- **Changed**: a number you type in the editor is applied when you press Enter
  or leave the field, not at every key (3D_E-1242).

### 2026-12-28 Fixed — opening and saving files

- **Fixed, lost work**: a scene or prefab with a wrong value keeps the rest of
  its object. The value gets a default, a warning names it, and the editor says
  how many were replaced (3D_E-1089).
- **Fixed**: two copies of Vestige that save the same file no longer spoil each
  other's save, saving never deletes your own `.tmp` files, and files with very
  long names can be saved. On Windows a save waits briefly for a file that
  another program holds (3D_E-1291).
- **Fixed**: an OBJ model with faces that name a missing point loads without
  those faces, instead of stretching them to the middle (3D_E-1291).
- **Fixed**: a material preset folder that cannot be read no longer ends the
  program (3D_E-1141).
- **Fixed**: slider joint limits above 180 survive saving, and numbers in the
  inspector stop at what a scene file can hold (3D_E-1089).

### 2026-12-28 Fixed — profiler, pictures and updates

- **Fixed**: `--visual-test`, `--stills` and `--demo-capture` end with exit code
  1 when a picture could not be saved, and a screenshot the disk had no room for
  is not reported as saved (3D_E-1284, 3D_E-1335).
- **Fixed**: graphics memory figures describe the card Vestige draws on, also
  with two cards or an Intel card on Linux (3D_E-1154, 3D_E-1284).
- **Fixed**: `--profile-log` goes on after a failed write and says at the end how
  many rows are missing (3D_E-1284).
- **Fixed**: a power cut during an AppImage update cannot leave a broken file,
  and an update uses less memory while it downloads (3D_E-1298, 3D_E-1346).

### 2026-12-28 Changed — Formula Workbench 1.20.0 and libraries

- **Fixed, lost work**: the Workbench asks before Quit, or closing its window,
  loses work. A preset keeps the data you loaded (3D_E-1134, part of 3D_E-1299).
- **Fixed**: the window stays live while a file dialog is open, and Fit does far
  less work (3D_E-1198, part of 3D_E-1299).
- **Added**: `--run-reference-cases` checks that no formula has drifted. Its own
  changelog, `tools/formula_workbench/CHANGELOG.md`, lists the rest
  (3D_E-1132, 3D_E-1133, 3D_E-1215, 3D_E-1300, 3D_E-1301).
- **Changed**: Jolt Physics is 5.7.0, Dear ImGui 1.93.1, ImPlot 1.1, tinygltf
  3.0.0, dr_wav 0.14.6 and dr_flac 0.13.4. The editor's arrows are slimmer, and
  damaged sound files are checked more strictly (3D_E-1240, 3D_E-1241,
  3D_E-1242, 3D_E-1243, 3D_E-1244).

## [0.1.78] - 2026-12-28

**Theme:** Fewer ways to lose work, menus that fit any window, and rooms with their echo

### 2026-12-28 Fixed — lost work in the editor

- **Fixed, lost work**: in the Unsaved Changes box, a click on Cancel could
  close the editor and throw away everything since the last save, the automatic
  copy included. The buttons no longer lie over each other. When you move
  through the box with the keys, it starts on Cancel, as does the box that asks
  before a file is replaced. Version 0.1.77 has this fault (3D_E-1795).
- **Fixed**: buttons in the editor's other dialogs are as wide as their text,
  and move to the next line when the window is narrow (3D_E-1795).

### 2026-12-28 Fixed — models, animations and stairs

- **Fixed**: animations that blend several face or body shapes play on models
  with a skeleton, and so do animations stored as whole numbers to save space.
  They were left out before (3D_E-1126).
- **Fixed**: spiral stairs can be seen from outside, above and below, and their
  sides are lit correctly (3D_E-1090, 3D_E-1127).
- **Fixed**: a path made with zero points per segment no longer reads memory it
  does not own (3D_E-1145).
- **Added**: a model that uses texture settings Vestige ignores loads with one
  warning that names them (part of 3D_E-1291).
- **Changed**: models with blend shapes use less memory (part of 3D_E-1292).

### 2026-12-28 Fixed — menu texts and Hebrew

- **Fixed**: Hebrew lines with punctuation, brackets, numbers or Latin words
  read in the right order (3D_E-1614).
- **Fixed**: about sixty menu texts in eight languages had a wrong or unclear
  meaning. The corrections come from an AI reading; native speakers still have
  to check them (part of 3D_E-1747).
- **Fixed**: the key shown in a key-binding row is centred and stays inside its
  box in every language (part of 3D_E-1747).

### 2026-12-28 Fixed — script files and the script engine

Visual scripts can be made in the editor, but they do not run in play mode yet
(3D_E-S0042).

- **Fixed**: a script file from a newer Vestige, over the size limits or
  damaged in its structure is refused with a message. A text that is cut to its
  limit is reported (3D_E-1294).
- **Fixed**: adding a node to an older script no longer makes the file fail to
  open again (3D_E-1294).
- **Fixed**: in the script engine, a script that runs away stops at once with
  one message, and Flip Flop takes its other branch when its own chain comes
  back to it (3D_E-1294, 3D_E-1318).

### 2026-12-28 Fixed — formula files

- **Fixed**: a formula file with a misspelt quality level, or a coefficient
  named like one of its inputs, is refused with a warning. It was misread
  before (3D_E-1280).
- **Fixed**: exporting a shader stops with an error when a formula uses a name
  it does not declare, or when two formulas make the same function name
  (3D_E-1280).
- **Fixed**: presets also change the faster, approximate versions of wet
  surfaces, light falloff and exposure (3D_E-1332).

### 2026-12-28 Fixed — guides, releases and developer tools

- **Changed**: the README says what each release brings, which graphics cards
  Vestige was tried on, and all of the editor's keys. The Linux package list
  names libcurl, which the build needs.
- **Fixed**: the contributor, testing and design documents match version 0.1.77
  (3D_E-1268, 3D_E-1348, 3D_E-1349).
- **Fixed**: building an older release again no longer marks it as the latest
  one, and two runs for the same release wait for each other (3D_E-1099,
  3D_E-1263).
- **Fixed**: the cursor bridge finds files on Windows however their path is
  written, passes its port on when its window closes, and says when it does not
  know whether something worked (3D_E-1131, 3D_E-1267).
- **Fixed**: the developer checks no longer pass files they did not read
  (3D_E-1296).

### 2026-12-28 Fixed — scripts and formulas

- **Added**: Set, Get and Has Variable and Wait For Condition have a Scope
  input, so scripts can share a variable across an entity, a scene or the whole
  application. Existing graphs work as before. Variables with the scope "saved"
  are not kept between runs yet, and the compiler warns about them
  (3D_E-1083).
- **Fixed**: the On Destroy script node fires when its entity, or a parent of
  it, is destroyed, and when the scene is unloaded (3D_E-1084).
- **Fixed**: a script that keeps starting waits that never end can no longer
  use ever more memory. Timeline and Move To last an hour at most, as Delay
  already did (3D_E-1135).
- **Changed**: `mod` in a formula gives the same answer in the Workbench, in
  exported C++ and in exported shaders, also for negative numbers and a zero
  divisor. The first two gave another answer for negative numbers before
  (3D_E-1117).
- **Fixed**: a formula that negates a negative constant exports code that
  compiles (3D_E-1118).

### 2026-12-28 Fixed — tests that miss faults, and two tool leftovers

- **Fixed**: importing a CSV without the columns a formula needs names the
  missing column instead of crashing the Formula Workbench, and a missing value
  is no longer treated as zero (3D_E-1119).
- **Fixed**: the audit tool's Config and History tabs can be used before the
  first audit (3D_E-1785).
- **Changed**: tests now notice when saving a script, a gamepad stick setting
  or an autosave loses something, and when a size or name limit on an opened
  file is gone (3D_E-1715, 3D_E-1731, 3D_E-1732).
- **Fixed**: tests that run at the same time no longer share temporary files,
  which could stop a push at random (3D_E-1721).

### 2026-12-28 Fixed — audit tool settings and the Formula Workbench

- **Fixed**: the audit tool's Config page saves the settings you change and
  leaves the rest of the file, comments included, as it was. It shows an error
  for a file it cannot open, keeps a settings path you typed, and asks before
  Init Config replaces a file (3D_E-1677).
- **Fixed**: fitting or validating with too few data points in the Formula
  Workbench says why instead of closing the program, and Undo no longer brings
  back values from a different formula (3D_E-1705).
- **Fixed**: an unusual column name in a data file no longer crashes the
  Workbench's export or empties the fit history, and a damaged history file is
  left as it is. Exporting before a fit saves the values you typed
  (3D_E-1707, 3D_E-1094).

### 2026-12-28 Fixed — 2D games, the ground grid and script lookups

- **Fixed**: sprites and tiles show their pictures, the right way up and also
  when flipped, and the 2D templates open with simple shapes instead of an
  empty screen (3D_E-1575, 3D_E-1645). The Sprite panel now takes atlas files
  only from the asset folders.
- **Fixed**: moving a 2D object in the editor moves its physics body too, and
  changed 2D physics settings take effect at once (3D_E-1576, 3D_E-1763).
- **Fixed**: a 2D player can no longer jump again at the top of a jump, and
  slides down walls (3D_E-1577).
- **Added**: in the shoot-'em-up template the movement keys fly the ship and
  the star field scrolls (3D_E-1580).
- **Fixed**: the editor's ground grid no longer goes missing, and a sprite no
  longer cuts holes in the ones behind it (3D_E-1645).
- **Fixed**: a script that looks for an object and does not find it does
  nothing. Before, "Destroy Entity" could delete the script's own object
  (3D_E-1540).

### 2026-12-28 Fixed — shadows, smearing and bumpy walls

- **Fixed**: shadows cover the whole area they are meant to, and an object or
  grass between the sun and the view keeps its shadow (3D_E-1629).
- **Fixed**: height maps raise their bright parts, so bricks stand out from the
  mortar instead of sinking behind it (3D_E-1644).
- **Fixed**: terrain, grass, water and particles no longer disturb the motion
  and lighting data of the objects behind them, which could smear
  (3D_E-1636).
- **Fixed**: a still view no longer reports movement to the anti-aliasing, and
  the sky follows the camera when it turns (3D_E-1637).

### 2026-12-28 Fixed — menus, key bindings and the model preview

- **Fixed**: menu buttons no longer overlap at large interface scales. A click
  on Settings could quit the game before (3D_E-1623).
- **Fixed**: the main, pause and settings menus fit the window at any size, and
  a click lands on the button drawn there. Text keeps its size in a smaller
  window for as long as there is room, and buttons that do not fit scroll
  (3D_E-1624).
- **Fixed**: header, sidebar and footer text in Settings grows with the
  interface scale (3D_E-1623).
- **Fixed**: clicking a key binding in the editor's Settings opens the capture
  dialog, so it can be changed (3D_E-1591).
- **Fixed**: numbers typed into water, particle, fog octave and terrain brush
  fields stop at the field's limits. A large wave count could hang the editor
  before (3D_E-1585).
- **Fixed, lost settings**: water reflection mode, the refraction switch and
  each texture's filter are saved with the scene (3D_E-1586).
- **Fixed**: the model preview puts each part in its place, plays animation
  clips, hides surfaces behind others and zooms to suit the model's size. The
  material preview shows the near side of its ball (3D_E-1592).
- **Changed**: a model's overall size now counts where its parts are placed
  (3D_E-1592).

### 2026-12-28 Fixed — painting and placing in the editor

- **Fixed**: painted plants, scattered objects and trees land under the cursor
  and stand on the ground on hills. Walls, rooms, roofs, stairs and paths are
  placed on the terrain too (3D_E-1555).
- **Fixed**: dragging a slider or clicking a panel no longer paints or builds in
  the scene behind it. A brush stroke pauses while the mouse is outside the
  viewport (3D_E-1567).
- **Fixed**: painting or placing no longer changes what is selected
  (3D_E-1567).
- **Fixed**: the door and window tool picks the wall you click, on the first
  click (3D_E-1666).
- **Fixed**: the ruler measures between the points you click on objects
  (3D_E-1666).
- **Fixed**: turning on one tool or brush turns the others off (3D_E-1666).
- **Changed**: a wall between two points on a slope stands at the lower one, so
  no gap shows beneath it (3D_E-1555).

### 2026-12-28 Fixed — undo in the editor, pausing, arches

- **Fixed**: moving objects keep their speed through the pause menu. They
  stopped dead before (3D_E-1761).
- **Fixed, lost work**: generating or loading terrain, blending a water bank
  and creating a density map can be undone, and mark the scene as unsaved
  (3D_E-1596).
- **Fixed, lost work**: fog changes mark the scene as unsaved, and each one can
  be undone (3D_E-1671).
- **Fixed, lost work**: adding a component marks the scene as unsaved and can
  be undone (3D_E-1584).
- **Fixed**: moving or scaling a tilted object no longer turns it (3D_E-1566).
- **Fixed**: Paste Transform, Align, Distribute and Duplicate work on imported
  models, and a pasted transform can be undone (3D_E-1569).
- **Changed**: a fixed object with its own collider no longer has a plain box
  around it as well, so objects and the physics walking mode (P) pass through
  an arch. The default walking mode still stops at the box. Check large walls
  whose collider was left at its small starting size (3D_E-1762).
- **Changed**: the editor forgets the oldest undo steps when terrain and
  density steps together hold more than 256 MB (3D_E-1596).

### 2026-12-27 Fixed — colliders follow their objects

- **Fixed**: deleting a physics object in the editor no longer leaves an
  invisible wall. Its joints go with it, and undo brings both back
  (3D_E-1454).
- **Fixed**: when you move a wall or another fixed object, the thing you bump
  into moves with it (3D_E-1423).
- **Fixed**: changes to an object's shape, weight, motion type, grip, bounce or
  joint in the Inspector take effect at once. A shape that cannot work is
  reported once, not every frame (3D_E-1424).
- **Changed**: fixed objects now use the grip and bounce set in the Inspector.
  Vestige ignored them before, so things may slide less or bounce more in
  scenes you already have (3D_E-1424).
- **Changed**: an object that is switched off no longer blocks anything
  (3D_E-1454).
- **Fixed**: things resting on something that disappears fall instead of
  hanging in the air (3D_E-1453).
- **Fixed**: the hull and mesh collision shapes work. They take their shape
  from the object's own model, and saving keeps them (3D_E-1455).

### 2026-12-27 Fixed — echo, footsteps, captions, switching headphones

- **Captions now appear when the computer has no working sound device**, also
  for sounds that start by themselves (3D_E-1467).
- **New**: when your headphones or speakers change or are unplugged, Vestige
  asks whether to move the sound to the current ones. The editor asks in a
  window; in play mode, press O. You can change that key in the settings. The
  automatic setting failed before; it now moves the sound without asking
  (3D_E-1465).
- **Fixed**: rooms have their echo. A reverb zone with no recording plays its
  preset, and zones with a recording or a baked echo are heard too; all of
  them were silent before (3D_E-1464).
- **Fixed**: you hear your own footsteps and landings in the default walking
  mode, which G turns on (3D_E-1468).
- **Fixed**: a sound fully behind a wall stays muffled and keeps its direction
  (3D_E-1466).
- **Fixed**: a sound placed on a solid object is no longer muffled by that
  object (3D_E-1469).
- **Fixed**: baking room echo from the command line puts walls and listening
  points where the editor does (3D_E-1463).

### 2026-12-27 Fixed — safe mode flicker, damaged files, names in any alphabet, updates

- **Photosensitive safe mode now slows torch, candle and campfire light
  fully.** Parts of it could still flicker faster than the safe limit
  (3D_E-1504).
- **Fixed, lost work**: on Windows, scenes with accented or Hebrew names save
  properly and keep their terrain. This needs Windows 10 version 1903 or later
  (3D_E-1473).
- **Fixed**: a prefab with an absurdly large number is refused instead of
  closing the editor. Prefabs, material presets and the recent files list
  still save when a name holds damaged characters (3D_E-1535).
- **Fixed**: a damaged terrain file no longer puts invalid numbers into the
  landscape. Bad spots become flat ground or grass, with a warning
  (3D_E-1443).
- **Fixed**: a model with a damaged picture loads with a plain texture in its
  place. A model's pictures can take at most 4 GB of memory once unpacked;
  any past that get the plain texture (3D_E-1600).
- **Fixed**: if the disk fills up during an update, Vestige says so and keeps
  the old version. Formula, preset and lookup table saves report a full disk
  too (3D_E-1550).
- **Fixed**: if a Windows update fails while another program, such as a virus
  scanner, holds a file open, the old version still comes back and starts.
  This protects updates started from the next version onward; an update
  started from 0.1.77 still uses the older method (3D_E-1752).

## [0.1.77] - 2026-12-27

**Theme:** Your work is safe, and characters come alive

### 2026-12-27 Fixed — the update button works on Windows

- **On Windows with 0.1.76, update by hand this once**: download the Windows
  zip from the release page and unzip it into a new folder. Then copy any files
  you added under `assets` in the old folder to the same place in the new one.
- **Fixed**: updating from inside Vestige works on Windows (3D_E-1755). In
  0.1.76 the update closed Vestige and started the same version again. No files
  were changed. Checked on a real Windows 10 computer.
- **README**: F10 turns automatic exposure on or off and F12 opens the
  performance panel. The key table named other actions.

### 2026-12-25 Fixed — Windows updates keep your files

- **Fixed, lost work**: files you added to the Vestige folder on Windows, such
  as prefabs, textures and models, are copied into the new version. The old
  folder is deleted only when every one has been copied (3D_E-1537). A file the
  new version also ships goes to `your-files-from-1` in the Vestige folder.
- **Fixed**: a new Windows version that fails in its first 20 seconds is
  replaced by the old one again, which used to be deleted too soon
  (3D_E-1538, 3D_E-1088).
- **Fixed**: deleting the old version no longer holds up the editor's first
  start after an update (3D_E-1197).

### 2026-12-25 Fixed — lost scripts, 2D objects and Audio panel edits; sounds in the pause menu

- **Fixed, lost work**: a failed save no longer empties a script file, and a
  full disk is reported. Long text is cut between letters, not inside one
  (3D_E-1539).
- **Fixed, lost work**: cameras, pressure plates, sprites, tilemaps and 2D
  physics, camera and character settings are saved with the scene, and
  Play then Stop keeps them (3D_E-1574). A sprite whose atlas file is missing
  keeps the file's name. An atlas outside the project folder is not read when
  a scene opens.
- **Fixed, lost work**: changes made in the Audio panel can be undone and
  count as unsaved (3D_E-1458).
- **Pause menu**: music plays on. Every other sound stops and carries on from
  the same place when the game resumes (3D_E-1746).

### 2026-12-25 Fixed — lost work, damaged scenes, pause and menus (review 2026-12-03, batch 13)

- **Fixed, lost work**: a crash-recovery offer stays until it is answered
  (3D_E-1456). After a recovery the auto-save stays until the scene is saved
  or auto-saved again (3D_E-1529). A recovery that could not read everything
  copies the whole auto-save to an `autosave.failed` folder first, and the
  dialog names the folder (3D_E-1478). Save As asks before it replaces another
  scene (3D_E-1530). A failed update after "Don't Save" leaves the scene
  marked as unsaved (3D_E-1460). Two editors that save biomes keep each
  other's.
- **Fixed, damaged files**: bad plant, density or terrain values in a scene
  are left out and reported, and no longer close the program (3D_E-1097,
  3D_E-1098, 3D_E-1143). A damaged prefab or material preset is refused
  (3D_E-1457). A negative particle size loads safely (3D_E-1459). Missing
  models and textures are counted in the load message (3D_E-1472).
- **Auto-save writes in the background** (3D_E-1187). The copy it works from
  is still made at once, which can be felt in a very large scene
  (3D_E-1446).
- **Fixed, scenes**: a scene knows its file after Save As, New and recovery
  (3D_E-1461). A scene opened from the command line keeps its own terrain and
  music (3D_E-1475). Leaving Play in the default meadow keeps its pond, rocks
  and logs (3D_E-1462). The ground height at and past the map edge is the edge
  height (3D_E-1116).
- **Fixed, pause and keys**: the pause menu stops the world (3D_E-1476).
  Typing in a text field no longer triggers view keys (3D_E-1477).
- **Menus and captions**: text in captions, notifications and settings pages
  wraps and fits at large sizes. Closing Settings drops edits that were not
  applied. The narrator's caption style is a setting.
- **Fixed, tweens**: a looping tween calls its loop and event callbacks once
  for every cycle, also when one long frame spans several (GitHub issue #29).
- **Fixed, grass**: neighbouring clumps no longer share a look by accident.
- **Shaders**: exported formulas give the right power of a negative number on
  every graphics card (3D_E-1447).

### 2026-12-24 Added and fixed — tweens, background navmesh baking, and cleaner sound and 2D physics (review 2026-12-03, batch 12)

- **Objects can move by themselves.** A Tween section in the Inspector
  moves, turns or resizes an object while the scene plays: once, in a loop,
  or back and forth. It has undo and is saved. The script nodes
  TweenPosition, TweenRotation, TweenScale and StopTweens exist, but scripts
  do not run in the engine yet (3D_E-1256).
- **The navmesh bakes in the background**, with its progress and a Cancel
  button. The navmesh in use stays until the new one is ready, and when a
  bake fails (3D_E-1256).
- **Fixed, animation**: a new clip no longer leaves limbs or face shapes as
  the last clip had them (3D_E-1101); a looping state moves on after one
  pass (3D_E-1448); the fade out of a clip that has ended is smooth
  (3D_E-1449); look-at IK turns the face to the target on any rig
  (3D_E-1450); two-bone IK reaches targets outside the limb's plane
  (3D_E-1360).
- **Fixed, 2D physics**: a deleted 2D object no longer leaves its body
  behind, and undo brings it back (3D_E-1085). 2D contacts name their
  objects (3D_E-1295).
- **Fixed, sound**: a sound that waits for a voice shows its caption once
  (3D_E-1192, 3D_E-1394); the echo files of reverb zones load ahead of time
  (3D_E-1196).
- **Fixed, scene**: an object made and destroyed in the same frame goes
  away (3D_E-1123); copies of switched-off emitters, pressure plates, sound
  sources and navigation agents stay off (3D_E-1142); a camera component faces the way its object does
  (3D_E-1293).
- **Changed**: at most four impact sounds start in one frame, the loudest
  first (3D_E-1193). Contacts with a sensor report no speed, so they no
  longer sound, break objects or knock characters over. A sound that starts
  behind a wall is muffled at once.
- **Known limit**: large particle emitters still run on the CPU
  (3D_E-1213).

### 2026-12-23 Added — characters that walk by themselves, and footsteps from animation (review 2026-12-03, batch 11)

- **Characters walk with matched animation.** A Motion Matching component
  on an animated character walks it along a saved route in Play mode, or
  where code calls `walk()`. It picks the moments of the model's own clips
  that fit the movement best, follows the ground, and works together with
  Ragdoll and IK. The Inspector section has undo (3D_E-1248, 3D_E-1411,
  3D_E-1412, 3D_E-1413, 3D_E-1420, 3D_E-1421).
- **Footsteps sound when a foot lands.** Named moments in a `.glb`
  animation (`extras.bonedry.events`) are published as events; those whose
  name starts with `footstep` play a step that suits the ground.
- **Known limits**: a character does not steer round walls or stop at a
  ledge, and slides a little when it stops, as there is no clip for
  stopping.
- The material demo (`--material-demo --play`) has a character that walks a
  loop with audible steps.
- **Changed**: the root bone keeps its rest rotation when root motion is
  taken out of a clip. An animation channel with an unusable number is left
  out when a `.glb` loads, with a warning; the rest of the clip plays.

### 2026-12-23 Added — ragdolls, dismemberment, and animated characters that survive saving (review 2026-12-03, batch 11)

- **Characters fall when hit.** A Ragdoll component on an animated
  character lets it fall under a hard enough hit, lie still and get up
  again. Only what strikes the character counts, not what it walks into
  (3D_E-1251). The limits are fitted to the character's own skeleton, so
  knees and elbows bend one way, also on mirrored rigs; a skeleton that is
  not a humanoid gets general limits (3D_E-1415).
- **Characters can lose limbs.** A Dismemberable component wears down
  under hits and lets a limb go as a falling object, with cut faces closed
  (3D_E-1254). The stump stays with the body (3D_E-1417).
- Script nodes GoLimp, GetUp and SeverLimb exist, but scripts do not run
  in the engine yet (3D_E-S0042).
- The material demo (`--material-demo --play`) has a character that is
  knocked over and one that loses an arm.
- **Animated characters survive saving, and Play then Stop**: a Skeleton
  Animator keeps its model, clip, time and settings, has an Inspector
  section with undo, and images inside a `.glb` are kept (3D_E-1425).
- **Links between entities survive saving**: a joint's other body and an
  IK target. A scene saved before this warns, and the target must be
  picked once more.
- **A model or image file that is missing is no longer dropped on save**;
  the object shows again once the file is back.
- **Changed**: animation holds still in Edit mode, with IK shown on the
  held pose. Moving bodies no longer pass through thin objects at speed,
  except debris.
- **Fixed**: baking global illumination in Edit mode no longer starts the
  scene's animation.

### 2026-12-23 Added — grabbing, freezing, breakable objects, faces and lip sync (review 2026-12-03, batch 11)

- **Pick up, carry and throw objects, and freeze them in time**, in Play
  mode: R grabs or drops, T throws, X freezes (gamepad buttons too, all
  rebindable). Add an Interactable or Freezable component in the editor;
  on-screen prompts name the key and are translated (3D_E-1252,
  3D_E-1253).
- **Objects can break.** A Breakable component shatters an object into
  solid pieces when it is hit hard enough; the pieces carry on its motion
  and weigh what it did. A script node for it exists, but scripts do not
  run in the engine yet (3D_E-1255, 3D_E-S0042).
- **Faces move.** Facial Animation gives a model with blend shapes
  expressions, blinking and a gaze; Lip Sync moves its mouth from a
  Rhubarb track or the loudness of its sound (3D_E-1249, 3D_E-1250).
- **Slow motion also slows drag** (3D_E-1418), and sound can reach the
  lip-sync analyzer safely from another thread (3D_E-1414).
- The material demo (`--material-demo --play`) has things to grab, freeze
  and break, and a talking head.
- **Models keep more when loaded and saved**: up to 64 blend shapes (was
  8) with their names and sparse data; a model's meshes now survive
  saving the scene and Play then Stop.
- **Fixed**: heavy objects no longer count their own weight as a hit;
  mirrored moving objects no longer flip when Play starts; a moving
  object too thin for a physics body still blocks other things.

### 2026-12-14 Fixed — physics review findings (review 2026-12-03, batch 9)

- **Footsteps, impact sounds and sound blocking know what a prop or the
  ground is made of**: before, every fixed object counted as "Default".
  Blocking props have a new Surface Material setting in the inspector
  (saved with the scene, undoable); meadow rocks are Stone, logs, stumps
  and tree trunks Wood, and the ground takes the material most of it is
  painted with, updated when you paint (3D_E-1081, C-033).
- **Blocking props thinner than 10 cm now stop the walker**; they were
  skipped (3D_E-1120, C-072).
- **Large cloths (1024 points or more) now simulate on the graphics
  card**: they always fell back to the CPU before. If the card's cloth
  shaders fail to load, the cloth runs on the CPU instead of freezing
  (3D_E-1080, C-032).
- **A cloth on the graphics card no longer makes each step wait for the
  card**: its rest check and its wind turbulence stay on the card. A
  step with the card busy took 12-13 ms and now takes 0.3-0.5 ms
  (3D_E-1229, U-P18-4). Drawing such a cloth still copies its shape
  back each frame (3D_E-1405).
- **Objects the game moves (kinematic bodies) now push and carry loose
  objects** they touch, and end each frame where they were sent at any
  frame rate; before, they jumped to each new place (3D_E-1281, C-251).
- **Fabric presets set the cloth's grip on surfaces**, and changing a
  GPU cloth's bend stiffness while it runs now takes effect (3D_E-1281,
  3D_E-1282, C-249, C-484).
- **The physics debug view draws the right box** around a turned body or
  an off-centre shape, and shows bodies at rest (3D_E-1282, C-488).
- **A large cloth pinned along one edge sets up far faster**: a 128x128
  cloth took 9.9 s, now 0.22 s (3D_E-1281, C-294).
- **Bad physics settings are refused or reported** instead of freezing
  or corrupting the simulation: a zero or invalid time step, an invalid
  frame time, invalid cloth stiffness or wind, an empty ray direction, a
  full body list, and too-small shapes (3D_E-1281, 3D_E-1282).
- **A slider joint now keeps its two objects on their track.** It was
  anchored at the world's centre, so a pair tilted and slid about 7 cm
  off the track in the test scene; it now holds within 0.02 mm
  (3D_E-1311, T-148; measured 2026-12-15).
- **The physics tests the review flagged now fail when the code they
  guard breaks**; before, each could pass with its feature broken
  (3D_E-1311, 3D_E-1312).

### 2026-12-12 Fixed — audio review findings (review 2026-12-03, batch 8)

- **Scene music no longer loops a fraction of a second or plays from
  where an old sound was**: a music layer clears the looping, position,
  falloff and volume left on its sound channel by the last sound that
  used it (3D_E-1069).
- **Scene music starts once a sound channel frees** when every channel
  was busy as it began. Before, it stayed silent for the whole scene
  while still decoding audio. It now fades in as a prompt start would
  (3D_E-1103).
- **Music stopped and started again is heard again**: switching the
  editor between edit and play could leave a resumed music layer silent
  (3D_E-1257, C-206).
- **A sound that cannot start is not retried every frame**: a missing
  or broken clip, or a full set of sound channels, is tried again after
  a wait that grows to about a second, and a broken file is not read
  again until the scene changes (3D_E-1102).
- **Reverb settings reach the audio library only when they change**
  (3D_E-1199).
- **Unplugging the audio device is noticed**: in Auto mode the engine
  moves to the default device; otherwise audio stops cleanly and can be
  brought back when a device returns (3D_E-1257, C-201).
- **The engine runs without sound if it cannot get any sound channels**
  at start-up, instead of failing on every sound (3D_E-1257, C-202).
- **An earlier audio error no longer makes the next good sound fail to
  load** (3D_E-1257, C-203).
- **Baked reverb for a scene loads ahead of the listener**, one impulse
  response per frame, instead of on the frame the listener walks into a
  new room (3D_E-1257, C-287).
- **The first play of a sound no longer stalls the frame**: a scene's
  sound and ambience clips are decoded and measured for loudness in the
  background when it loads, so a first play only hands the audio to the
  sound library. A long ambience loop stalled its first frame for about
  175 ms before, measured in a Release build (3D_E-1170).
- **Background work never runs inside a frame's wait**: long jobs such
  as decoding a sound run below every frame job, and at most half the
  worker threads take them at once (3D_E-1170).
- **A music chunk the sound library refuses is skipped once and retried
  later**, instead of the player decoding and dropping audio every
  frame, and an earlier unrelated audio error no longer skips a chunk
  (3D_E-1257, C-203).

- **A wrongly typed value in the sound bank file no longer stops the
  engine from starting**: the file is rejected with a warning and the
  sounds already loaded stay as they were; nothing is half-applied
  (3D_E-1095).
- **Footsteps and impacts vary a little on every strike, and hard
  impacts sound brighter**: each strike varies every mode's loudness and
  ring time by up to 5% and shifts weight toward higher modes as the hit
  gets harder, as the audio design called for (3D_E-1257, C-207).
- **An unknown surface type plays the default surface sound**, not the
  glass sound (3D_E-1258, C-406).

- **Baking room acoustics no longer freezes the editor**: the Bake
  Acoustics button now bakes in the background, with a progress bar
  (3D_E-1257, C-286).
- **An unchanged scene is not baked again, and the editor says when a bake
  is out of date**: the bake is compared with the scene's geometry, probes
  and bake settings (3D_E-1257, C-200). Bakes made before this change are
  baked again once.
- **A crash or failed write during a bake keeps the previous bake whole**:
  sound files are written under new names, and the bake only goes live when
  its index is renamed into place (3D_E-1258, C-398).
- **The command-line acoustic bake now sees the scene's static physics
  objects**: before, it ran before they were built and baked an empty room
  (3D_E-1257).

- **When every sound channel is busy, the faintest sound makes way**:
  distance, walls, muting and level of detail now count when choosing
  which playing sound to stop, and age only breaks near-ties (3D_E-1257).
- **A far sound simplified to 2D for speed keeps its distance fade**;
  it played louder before (3D_E-1257).
- **Muffled and muted sounds no longer flicker to full volume for a
  moment each frame** (3D_E-1257).
- **A sound stops when its entity loses its audio component**, instead
  of playing on with no way to change its volume (3D_E-1257).
- **Surround (7.1) and ambisonic files get a correct loudness level**
  (3D_E-1257, C-204), and **surround OGG files play from the right
  speakers** (3D_E-1258).
- **A cut-short or empty sound file no longer plays silence**: the
  missing tail is dropped, and a file with no sound is refused
  (3D_E-1258, C-401).
- **Doppler pitch follows OpenAL's own limits** (3D_E-1258, C-403).
- **The editor's mixer monitor no longer shifts its whole history every
  block**: about 8x cheaper per frame (3D_E-1258, C-613).

- **Audio tests now catch what they are named for**: about twenty audio
  tests that passed whatever the code did were strengthened, each shown
  to fail when the behaviour it guards is broken; tests that pinned
  nothing were removed, and test files no longer collide or leak when
  two runs overlap or a test fails (3D_E-1303).

- **A scene with a misspelt sound fall-off setting now warns and uses the
  default**, and the scene file, the inspector and the audio code share
  one list of fall-off names, so they can no longer drift apart
  (3D_E-1323).

### 2026-12-11 Fixed — renderer and shader review findings, part 1 (review 2026-12-03, batch 7)

- **Tree leaves no longer glow from behind after the sun has set**, as
  grass and foliage already did (3D_E-1285).
- **The colour-blindness preview uses the published Machado 2009 model**
  instead of a widely copied approximation that was credited to another
  paper (3D_E-1285).
- **On-screen and 3D text no longer change how later drawing blends**:
  every text path now puts back all four blend factors, and 3D text put
  back none before (3D_E-1285).
- **A particle texture that fails to load is tried once**, not again on
  every frame with a new log warning (3D_E-1285).
- **The lighting lookup table for reflections is built once** instead of
  again for each sky (3D_E-1285).
- **A texture or flower image the graphics card has no memory for now
  fails cleanly** and keeps the old image, instead of drawing black while
  the log says it loaded (3D_E-1285).
- **A file-permission error in a tree folder skips that tree detail
  level** instead of stopping the meadow from loading (3D_E-1285).
- **GPU particle depth collision compares depths correctly**; nothing
  switches it on yet (3D_E-1285, 3D_E-1004).
- **Cloth bending follows its stiffness setting**: it uses exact angle
  gradients (Bridson 2003), so the same setting no longer means a
  different stiffness on smaller or larger triangles. The default and the
  Tabernacle veil and curtains were retuned so cloth drapes as before
  (3D_E-1285).
- **A surface exactly at a point or spot light is lit** instead of going
  black (3D_E-1286).
- **Tilting the editor's sky-image preview turns the view over the top**
  instead of smearing the top or bottom edge into a band (3D_E-1286).
- **Scenes with no shadow-casting point light skip preparing point-shadow
  draws** each frame: 0.02 ms per frame on the meadow (3D_E-1286).
- **Shadows no longer flicker or drop out near the edge between two shadow
  distance bands** while the far bands are updating only every few frames
  (3D_E-1287).
- **If rebuilding the sky lighting fails, the previous sky lighting stays
  on**, instead of going off until restart (3D_E-1287).
- **A font that fails to reload keeps its previous line spacing**, instead
  of spacing text for a size it never loaded (3D_E-1287).
- **Volumetric fog limits its noise detail setting to 1–5 on the graphics
  card too**, as the reference version already did, so an extreme value no
  longer makes the two disagree (3D_E-1287).
- **Distant tree canopies cast shadows as dense as they look on screen**
  (3D_E-1287).
- **Grass no longer grows a slightly denser line along every meadow patch
  edge.** The meadow's blade layout is different throughout, with about 1%
  fewer blades (3D_E-1288).
- **Taking a screenshot, and drawing grass, no longer leave graphics
  settings changed** for the drawing that follows (3D_E-1288).
- **An empty mesh no longer causes a graphics error**, and no longer keeps
  the size of the mesh it replaced (3D_E-1288).
- **A six-image sky with a non-square or oversized image fails to load
  cleanly**, instead of reporting success with a blank sky (3D_E-1288).
- **Water and sky-lighting builds leave graphics settings as they found
  them** for the drawing that follows (3D_E-1289).
- **Resizing the window rebuilds the screen buffers once a frame instead
  of twice** (3D_E-1289).
- **Loading a new sky is about 6 ms faster**: the sharpest reflection level
  takes one sample instead of 1,024, with the same result (3D_E-1289).
- **The anti-aliasing mode not in use no longer reserves graphics memory**:
  about 17 MB saved in the default TAA mode, about 66 MB in SMAA mode, and
  TAA's motion buffer drops an unused depth buffer, about 8 MB more at
  1080p (3D_E-1289).
- **A six-image sky whose first image changes size while it loads is
  refused**, and the sky already shown is kept (3D_E-1290).
- **A sky lighting map or light probe whose blur pass cannot draw is
  dropped**, like the other capture passes, instead of being kept with
  an empty reflection map; the blur pass now has its own depth buffer
  (3D_E-1337).
- **The optimised Release build compiles again**: GCC's -O3 bounds check
  failed on the point-shadow change signature (45df569).

### 2026-12-10 Changed — instanced draws stop rewriting one buffer spot, and point-light shadows skip work (review 2026-12-03, batch 6)

- **Instanced draws each take their own part of the instance buffer**
  instead of rewriting its start while the draw before may still be
  reading it, which can make AMD's driver stop and wait (3D_E-1157).
- **Particle emitters do the same**: each emitter's particles go into
  their own part of the particle buffers (3D_E-1208).
- **Point-light shadows send each batch's positions once** rather than
  once for each of the six cube faces (3D_E-1211), and **draw a batch only
  into the faces that can see it** (3D_E-1210). **A face whose light and
  casters have not changed since its last drawing is not drawn again**, and
  its batches' positions are not sent again (3D_E-1209).
- **The tree and vegetation renderers log their buffer reuse at exit**
  (uploads, wraps back to the start, growths), so a run shows whether the
  buffers are sized for a whole frame (3D_E-1222). On the meadow flythrough
  (2026-12-10) they wrapped about once every 33 frames.
- **Auto-exposure never makes the processor wait for the graphics card.**
  It reads back the scene's brightness only once the graphics card has
  finished copying it, and until then keeps the exposure it has
  (3D_E-1218). Auto-exposure is off by default; F10 turns it on.
- **An HDRI sky is converted to a cubemap on the graphics card**, both when
  a scene loads and in the editor's HDRI viewer (3D_E-1190). The processor
  loop it replaces took about 116 ms for the Tabernacle's 2048x1024 sky
  (a rough single-core timing on a busy machine, 2026-12-10). The loop
  stays as the fallback when the shader cannot load or the graphics card
  reports an error, and a test holds the two to the same picture on
  llvmpipe and the RX 6600. The sky cubemap now stores four channels
  instead of three, a third more memory (about 3 MB for a 512-pixel sky).
- **The texels looking straight up at an HDRI sky's zenith no longer blend
  in the image's second row** (3D_E-1190). The new test found this in the
  processor loop.

### 2026-12-08 Changed — less per-frame processor work and a pipelined probe bake (review 2026-12-03, batch 6)

- **Vegetation no longer recounts every plant each frame.** Each 16 m
  patch keeps its height range up to date as plants are added or removed,
  and the vegetation renderer takes a patch's centre from its grid cell
  (3D_E-1153, 3D_E-1155).
- **Motion data for anti-aliasing (TAA) reuses its per-object records**
  instead of freeing and re-creating one per object every frame
  (3D_E-1207).
- **The light-probe bake keeps up to four probes in flight** instead of
  waiting on the graphics card after each one; a test shows the baked
  lighting is identical. Its log line now gives the bake time (3D_E-1156).

### 2026-12-08 Changed — faster grass and ambient occlusion (review 2026-12-03, batch 6)

- **Frames take about 15% less graphics time** in the meadow benchmark on
  the RX 6600 (8.86 to about 7.56 ms, measured 2026-12-08), with no visible
  change to the picture.
- **Grass works out each blade's clump once, when the meadow is built**,
  instead of for every vertex in every frame. The meadow takes about half
  a second longer to load as a result; spreading that work across cores is
  3D_E-1371.
- **Ambient occlusion takes 32 samples per pixel instead of 64.**
- **The shadow depth-range pass combines results within each group first.**
  No speed change was measurable on the meadow.

### 2026-12-08 Changed — physics waits for Play, and Play no longer changes your level (3D_E-1367)

- **Nothing falls or rolls while you edit.** Physics runs only in Play. A
  crate you move in Edit mode stays where you put it, and Play starts it
  from rest there.
- **Leaving Play puts the scene back** as it was when Play started:
  objects that moved, broke, were removed or were added during Play return
  to how you left them. Undo and the selection still work afterwards.
  Terrain, plants and grass are not touched. Quitting from Play returns to
  Edit first, so saving from the quit dialog saves your level, not the
  played one. Copying the meadow scene on entering Play took 5.3 ms.

### 2026-12-08 Changed — the editor is silent in Edit mode (3D_E-1366)

- **No scene sound plays while you edit**: sound sources, ambient sound,
  music, footsteps and impact sounds wait for Play, and the time of day
  holds still. Leaving Play stops scene sounds; the next Play starts them
  again, and music resumes the layers that were playing. The Audio panel's
  preview still plays in Edit mode, and a game run without the editor
  sounds as before.

### 2026-12-07 Changed — faster shadows and water reflections (review 2026-12-03, batch 6)

- **Frames take about 5% less graphics time** in the meadow benchmark on
  the RX 6600 (measured 2026-12-07), with no visible change to the picture.
- **Shadow maps use about 220 MB less video memory**: the bounce-light
  colour they stored for a parked GI feature is made only when that
  feature is on.
- **Grass and trees are prepared once per frame for shadows** and drawn
  only into the shadow cascades they can reach.
- **Water reflections and refraction draw the terrain more cheaply.**

### 2026-12-07 Fixed — renderer bugs (review 2026-12-03, batch 6)

- **Dynamic GI is lit correctly with SMAA on.** The SMAA and god-ray passes
  no longer overwrite the buffer the bounce light reads.
- **Cut-out models cast cut-out shadows.** Fences and leaf cards no longer
  cast solid rectangles from the sun or from point lights.
- **A missing or broken light-probe shader no longer crashes the engine**;
  the probe is skipped and the log says why.
- **Models with zero normals or mirrored UVs no longer show black
  speckles.**
- **A water wavelength of 0 in a scene file no longer makes the water
  vanish.**
- **Screenshots save when the Screenshots folder is missing**, and on
  Windows go to the user's Pictures folder.

### 2026-12-07 Fixed — editor small findings (review 2026-12-03, batch 5)

- **Right View (Numpad 3) shows the scene from the right**, and view
  presets after a lot of orbiting take the short way round instead of
  spinning.
- **Grouping a parent with its own child keeps the child under it**, and
  Ctrl+G with fewer than two entities left does nothing instead of adding
  an empty undo step.
- **Quitting after Don't Save no longer offers that work back as crash
  recovery**, and two editors running at once each keep their own
  autosave.
- **A bad entry in the recent-files list, or an unreadable prefabs
  folder, no longer stops the editor.**
- **Saving a prefab never silently replaces another one**: a taken name
  becomes "name (2)", Windows device names such as CON are renamed, and a
  failed save says so.
- **An unknown particle preset creates nothing and logs a warning**
  instead of a torch.
- **The Hierarchy shows entity state in text** ([off], [hidden], [light],
  [emissive], [mesh]), its visibility and lock buttons have tooltips, and
  the History panel marks the current step with ">" and redo steps in
  text.
- **Typed values are clamped**: foliage density, tilemap size, room and
  roof sizes, and cutout width (a too-wide door no longer removes the
  whole wall silently).
- **Undo steps that change nothing are no longer recorded** for particle
  and water edits.
- **Settings and HDRI failures are shown in the panel**: a failed
  settings save, and a failed "Set as Scene Environment".
- **The settings rebind dialog no longer captures the key that opened
  it.**
- **Each OBJ import gets its own material**, each script keeps its own
  node layout, and terrain Quick Save and Load use the project folder.
- **Thumbnails no longer show the wrong image** after browsing many files.
- **Release-note sub-bullets indent correctly** in the update dialog, and
  a failed relaunch after an installed update says it is installed.
- **Gradient colours outside 0–1 draw correctly**, and deleting a curve
  point or gradient stop mid-drag no longer moves its neighbour.
- **The terrain brush ring follows the slope**, and the room tool shows
  an outline preview.
- **The node layout file is written safely** (a crash mid-save keeps the
  old layout).
- **Less repeated work every frame**: the window title, Hierarchy search,
  History, validation, audio and sprite lists, HDRI and model previews,
  the localisation panel, the material preview, terrain stroke release,
  and the anti-aliasing log line while dragging a settings slider.
- **Closing the HDRI viewer frees its video memory.**

### 2026-12-07 Fixed — editor undo, scene loading and tool safety (review 2026-12-03, batch 4)

- **Undo after dragging an imported model part with the gizmo puts it
  back where it was**, instead of at its parent's origin.
- **More edits can be undone**: creating an empty entity, importing a
  model, Clear All Foliage, terrain Flatten and Reset Splatmap, density
  Fill and Clear, and the Mesh Renderer, Camera, Audio Source, Pressure
  Plate and texture-filter fields in the inspector. Dragging one point of
  a particle curve or gradient is one undo step.
- **Grouping keeps each child where it was**, including imported parts,
  and undoing a group puts the children back in their old order.
- **A scene with a wrong-typed value loads** (that value falls back),
  and a scene name that is not valid text still saves.
- **A scene whose terrain settings cannot be read no longer keeps the
  previous scene's terrain.**
- **A failed auto-save recovery keeps the file** as `<name>.failed.scene`
  instead of deleting it.
- **Opening a recent file, or a first-run template, asks about unsaved
  changes first**, and a new scene drops the previous scene's foliage.
- **Typing a window width or height applies when you leave the field**,
  not at every keystroke.
- **Out-of-range values typed into the cutout, path and stair tools are
  held in range**, so the shape always builds and saves.
- **Entering play mode closes the wall, room, cutout, roof, stair and
  path tools.**
- **A model dragged from the Model Viewer onto the viewport is placed in
  the scene.**
- **The editor does less work while idle**: the Console and Assets
  windows do nothing while hidden, the Console builds only the rows in
  view, the asset folder tree and material preset list are no longer read
  from disk every frame, the script editor finds connection ends through
  a map, a scene file is parsed once on load, and a sculpt stroke
  rebuilds the terrain's search tree once.

### 2026-12-07 Fixed — settings, input and start-up survive bad data; core comments and spec match the code (review 2026-12-03, batch 3)

- **A settings file with one wrong-typed value loads the rest**; that
  value keeps its default. A settings file from a newer build, or one that
  cannot be read, is kept beside it (`settings.json.v<N>` or
  `.corrupt`) instead of being overwritten by the next save.
- **Restore All Defaults keeps accessibility, update and first-run
  choices.**
- **A rebinding file with a wrong-typed field no longer stops the
  engine**; that binding falls back to its default.
- **Keys no longer stay held after switching windows** (Alt-Tab).
- **Two copies started in the same second write separate log files.**
- **Window position and size are saved in the engine's config folder on
  every platform**, including Windows, and an off-range saved position is
  ignored.
- **Batch runs (`--visual-test`, `--stills`, `--bake-acoustics`, the
  demo fly-through) never open the asset-folder picker.**
- **F7's help line lists FXAA**, which the key already cycled to.
- **The Tabernacle veil collides with the two pillars nearest it.**
- **A job that throws is logged and marked failed** instead of ending the
  program; a throwing event listener no longer leaves the event bus stuck.
- **Settings > Accessibility says the flash and shake caps have no
  effect yet** (3D_E-S0645, 3D_E-S0651).
- **The previous install and stale update downloads are deleted on a
  worker thread**, not during a frame.

### 2026-12-06 Fixed — 2D scenes draw and play, Ultra is above High, and two rendering features have editor controls (3D_E-1053, 3D_E-1061, 3D_E-1062)

- **2D sprites and tilemaps draw, and the 2D player moves** with the
  Move left, Move right and jump bindings (A, D and Space by default) and
  the 2D camera following, in play mode.
  2D objects are saved with a scene since 2026-12-25 (3D_E-1574).
- **Ultra renders at 1.25× resolution**; every other setting matches
  High. It is meant for cards faster than the RX 6600. The render-scale
  slider now reaches 1.5.
- **Materials have Subsurface Strength, Color and Thickness controls**,
  and **Tools > Bake Global Illumination** sizes the probe grid to the
  scene and bakes it. GPU compute particles and multi-draw rendering stay
  engine-only (3D_E-1062).
- **The README calls visual scripting an editor shell**, with authoring
  and runtime planned under 3D_E-S0042.

### 2026-12-06 Added — Add Component, and IK, state machines, rigid bodies and joints are live (3D_E-1054, 3D_E-1055)

- **The Inspector has an Add Component list** of every component type the
  selected object does not have yet.
- **Rigid bodies, joints, IK and animation state machines can be added,
  are saved in the scene, and run when the scene runs.** Joints name the
  other body by its entity ID; IK offers two-bone and look-at modes; state
  machines move on by exit time only, since conditions have no editor yet.
- **Their values from a scene file are checked**: a bad number falls back
  to its default, shapes keep a positive size, joint axes are unit length,
  and a state machine keeps at most 256 states and 1024 transitions.

### 2026-12-06 Fixed — music ducks under speech, and the fade curve and Doppler change what you hear (3D_E-1056, 3D_E-1057)

- **A default `assets/audio/mix_graph.json` ships**: music drops under
  voice. No captions ship, because no shipped sound carries speech; a
  project adds captions with its own `assets/captions.json`.
- **Each audio source's distance-fade curve is used**, and the Audio
  panel's global curve still reaches plain sounds.
- **Moving sound sources and a moving camera change pitch (Doppler).**
  Velocity comes from frame-to-frame motion; a jump over 25 m counts as a
  teleport, and speed is capped at 100 m/s.
- **The README says occlusion and reverb apply to placed audio sources.**
  Other sound kinds join them under 3D_E-1058.

### 2026-12-06 Fixed — settings, notifications, accessibility and fog do what they promise (3D_E-1051, 3D_E-1052, 3D_E-1059, 3D_E-1060, 3D_E-1063)

- **The welcome wizard stays dismissed** after the update question is
  answered; both answers now save through one copy of the settings.
- **Players can choose the language** from a Language row on the Display
  page of the in-game Settings.
- **Notifications show**: saving settings and taking a screenshot each
  show a toast. The UI Layout panel edits the game's live canvas and theme.
- **Accessibility settings have effects**: reduced motion freezes fog
  drift and calms the wind sway; captions sit on an 85% dark plate (opaque
  in high contrast); a "Safe visual preset" button applies the safe
  defaults. The README no longer lists interaction prompts, which nothing
  places yet.
- **Fog is saved with the scene.** The scene format is now version 4,
  with a `fog` block; an older engine refuses a version-4 file. The Fog
  panel is under Render > Fog and UI Layout under Tools > UI Layout.

### 2026-12-06 Fixed — the public source has the meadow trees, and a new scene starts empty (3D_E-1045, 3D_E-1064, 3D_E-1065, 3D_E-1067)

- **A build from the public source places the meadow trees.** The birch
  model now ships (LOLIPOP, CC-BY 4.0, credited in `ASSET_LICENSES.md`),
  and a missing tree species now drops only that species, not every tree.
- **A new empty scene or template no longer draws the meadow's terrain,
  grass and trees**, and the wizard's demo scene rebuilds them. A scene
  opened with `--scene` no longer gets the meadow pond and props, and a
  scene made from a template no longer saves over the file opened before.
- **Formula Workbench opens with its windows side by side and offers
  its 1.17.0 fitting options in the window** (see its own changelog).

### 2026-12-06 Fixed — quit, start, install and open a scene work as promised (3D_E-1046, 3D_E-1047, 3D_E-1048, 3D_E-1049, 3D_E-1050, 3D_E-1066)

- **Quit to Desktop, the main-menu Quit and Esc on the main menu close
  the game**; before, the menu vanished and the game kept running.
- **New Walkthrough and Continue start the walkthrough** instead of
  leaving a frozen meadow.
- **Pause-menu Save, Save As and Load are greyed out** until saving
  exists, and Save no longer shows an F5 hint (F5 toggles bloom).
- **An installed copy finds its assets and its sound library.**
  `cmake --install` now puts the assets in `share/vestige`, the OpenAL
  library in `lib`, and the icon and a scene file type in `share`, and
  installs no third-party headers or static libraries.
- **Opening a `.scene` file from the desktop loads it in the editor**:
  one plain path on the command line is taken as the scene.
- **The main menu no longer names a chapter** that the public build lacks.

### 2026-12-06 Security — files the engine and the Workbench create are private and cleaned up (3D_E-1264, 3D_E-1292, 3D_E-1298, 3D_E-1299)

- **Log files are readable by their owner only**, on Linux, and only
  the newest 20 are kept.
- **Settings and update files are written without following a planted
  link**, and the fallback settings folder is no longer shared `/tmp`.
- **Leftovers from a failed update are removed at the next start.**
- **The Formula Workbench's temporary data files are private and deleted
  when the job ends**, and it no longer runs scripts found in the folder
  it was started from.

### 2026-12-06 Security — physics, particles, water and scripts refuse unusable input (3D_E-1281, 3D_E-1283, 3D_E-1292, 3D_E-1293, 3D_E-1294, 3D_E-1299)

- **A mesh whose indices point past its vertices is refused** by the BVH
  and the cloth mesh collider.
- **Cloth keeps at most as many colliders as the GPU path holds**; the
  spatial hash and the terrain height field leave out non-finite values.
- **Particle emitter and water settings from a scene file are made
  usable**: rates and sizes are clamped, each min/max pair is put in order,
  and numbers too large for a float are ignored.
- **Script strings, the pin-name table and the Formula Workbench's
  reference sweeps have limits**, and an OBJ file whose size cannot be
  read is refused.

### 2026-12-06 Fixed — objects release what they hold, in the right order (3D_E-1266, 3D_E-1274, 3D_E-1277, 3D_E-1278, 3D_E-1283, 3D_E-1291, 3D_E-1292, 3D_E-1294)

- **GL buffers and vertex arrays in debug drawing, the brush preview and
  GPU cloth are freed by their owners**, through new `GlBuffer` and
  `GlVertexArray` wrappers (`engine/renderer/gl_object.h`).
- **Shutting the physics world down releases grabbed objects and
  ragdolls first**, instead of leaving them pointing at a closed world.
- **Removing a script unregisters it before freeing it**; a motion
  database can no longer be copied; a ragdoll with a looping joint chain
  no longer hangs on creation.
- **Materials loaded with a scene are no longer kept in the named
  material store**, so replacing the scene frees them.

### 2026-12-06 Security — files are size-checked before they are read, and bad audio and animation timing is refused (3D_E-1256, 3D_E-1257, 3D_E-1259, 3D_E-1266, 3D_E-1270, 3D_E-1286, 3D_E-1290, 3D_E-1295, 3D_E-1299)

- **The window-state, sprite-atlas, mix-graph and acoustics-index files
  are refused past a size cap**, and the acoustics index past 4096 probes.
  The Formula Workbench refuses a CSV over 32 MB or 100,000 rows.
- **A sky image over 8192×4096 pixels is refused**, before and after
  decoding, and the old sky is kept until the new one is built.
- **A font whose atlas would exceed the GPU's texture limit fails to
  load** instead of producing a broken atlas.
- **Music and the mix monitor refuse sample rates outside 8–192 kHz**, and
  an animation clip with a non-finite or near-zero length gets zero length.
- **The node editor's saved layout and the Workbench's fit history are
  read safely** when the file changes or has the wrong shape.

### 2026-12-06 Security — file paths from scenes and data files stay inside the asset folder (3D_E-1264, 3D_E-1277, 3D_E-1291, 3D_E-1294, 3D_E-1295)

- **The engine no longer trusts the folder it was started from.** Only the
  asset folder and the folders its links point to are open to it, and a
  link to a whole disk, the home folder or a folder above the assets is
  not followed.
- **Mesh and audio paths in a scene file are checked** like other asset
  paths; an unsafe one is dropped with a warning.
- **Lip-sync tracks open only `.json` files under a set root**, script
  graphs only `.vscript` files under the asset folder, and an acoustics
  index names only plain file names.

### 2026-12-06 Security — the log keeps outside text on one line and leaves out folder names (3D_E-1259, 3D_E-1266, 3D_E-1278, 3D_E-1289, 3D_E-1290, 3D_E-1294, 3D_E-1297)

- **Control characters in a log message are shown as escapes**, such as
  `\n`, so text from a file cannot start a fake log line or send codes
  to the terminal.
- **Audio, lip-sync, script-graph, frame-capture, window-state and
  start-up log lines name only the file**, not the folder it is in.
- **GL errors that the renderer clears after IBL generation and probe
  captures are logged** as warnings instead of being dropped.

### 2026-12-06 Security — numbers in data files are range-checked before use (3D_E-1257, 3D_E-1266, 3D_E-1274, 3D_E-1275, 3D_E-1278, 3D_E-1280, 3D_E-1291, 3D_E-1294, 3D_E-1297, 3D_E-1301)

- **A number too large for its field, or not finite, no longer reaches
  the engine.** Settings, sound banks, ducking, curves, gradients, spline
  waypoints, lip-sync tracks, formulas, presets, script values, captions
  and the Formula Workbench's fit history now fall back to the default or
  refuse the entry. A settings number out of range now gives the default
  instead of being clamped.

### 2026-12-06 Security — release, CI and helper tools check what they fetch (3D_E-1263, 3D_E-1267, 3D_E-1296, 3D_E-1301)

- **The release build no longer builds the test programs**, and the
  release-signing step installs its Python packages only when their
  SHA-256 hashes match a pinned list (`tools/sign_release_requirements.txt`).
- **The secret-scan workflow checks the gitleaks download's SHA-256**
  before unpacking it.
- **The Cursor bridge no longer sends its secret over the socket.** Each
  request and each reply proves it holds the secret instead, so a program
  that takes the bridge port cannot read the secret or feed the model
  replies. The extension and the MCP server must be updated together.
- **The tree-fetching scripts refuse non-https links and paths that leave
  the output folder**, refuse an oversize download archive before
  unpacking it, and keep the Sketchfab token off redirects to other hosts.
  `make_ambient_loop.sh` passes numbers to awk as data, not code.
- **`llm_rank.py --help` and the Formula Workbench README say what it
  uploads.**

### 2026-12-05 Security — FreeType, tinyexr and curl are at their latest releases (3D_E-1041, 3D_E-1042, 3D_E-1043)

- **FreeType 2.15.0, tinyexr 3.4.0 and (Windows) curl 8.23.0.** FreeType
  2.15.0 and curl 8.23.0 close published advisories against the old pins.
- **The Windows libcurl is still HTTPS-only.** curl 8.23.0 dropped the
  `HTTP_ONLY` switch, so each other protocol is now switched off by name.
- **An EXR file with several parts, or deep data, is refused before its
  header is read.** tinyexr's multi-part header parser has an advisory that
  3.4.0 does not fix; the engine never calls it.

### 2026-12-05 Security — the release build checks what it downloads (3D_E-1024, 3D_E-1040)

- **The release workflow checks the SHA-256 of linuxdeploy and appimagetool
  before it runs them**, so a replaced download cannot end up in a signed
  AppImage.
- **The version string reaches the release scripts as an environment
  variable**, not pasted into the script text.

### 2026-12-05 Security — images are refused by size before they are decoded (3D_E-1034, 3D_E-1035)

- **An image wider or taller than 16384 pixels is refused before it is
  decoded**, by stb_image itself and by an EXR header read; it used to be
  decoded in full first.

### 2026-12-05 Security — JSON loads are bounded in depth, script graphs in bytes (3D_E-1036, 3D_E-1039)

- **A JSON file nested more than 512 levels deep is refused when loaded.**
  One under the size cap could still crash the engine on start-up.
- **A script graph file over 16 MB is refused before it is parsed.**

### 2026-12-05 Security — a glTF model cannot fan out, overrun its bones or its budget (3D_E-1025, 3D_E-1029, 3D_E-1037)

- **A glTF model is refused past 8 million vertices or 24 million
  indices in all.** Primitives sharing one large buffer could otherwise
  multiply it without limit.
- **A glTF node listed by itself, twice, or by a second parent keeps only
  its first parent**, as glTF requires; such a file made loading take
  exponential time. **A bone index past the model's skin is dropped with
  its weight**, so the skinning shaders never read past the bone buffer.

### 2026-12-05 Security — counts in a scene file are clamped (3D_E-1027, 3D_E-1028, 3D_E-1030, 3D_E-1033)

- **Sizes read from a scene file are clamped**: a density map to 8192
  texels a side, a particle pool to 1..100 000, a water surface to 0..4
  waves. Each could make the engine allocate without limit or read past
  an array.
- **A scene's terrain heightmap and splatmap must be plain file names in
  the scene's own folder.** A scene could name any file on the machine.

### 2026-12-05 Security — audio files are bounded before they are decoded (3D_E-1026, 3D_E-1032)

- **A sound bank's grain rate is held to 100 000 a second, and a grain
  burst to one onset per output sample.** An infinite rate in a bank file
  made the synthesiser loop for ever.
- **An audio file may hold at most 30 minutes of 48 kHz stereo, counted
  across all its channels.** An 8-channel file could decode to 1.4 GB.
  The decoded-sound cache also frees old sounds once it holds 512 MB.

### 2026-12-05 Security — the Cursor bridge serves only the MCP server (3D_E-1031, 3D_E-1038)

- **Each bridge request must carry the secret the extension writes to
  `~/.config/vestige-cursor-bridge/token`.** A web page could otherwise
  smuggle a command inside an HTTP request to the bridge's port.
- **A connection that does not speak the protocol, or sends more than
  64 KiB without a newline, is closed.** Rebuild both halves
  (`npm run compile` in `extension/` and `mcp_server/`) together.

### 2026-11-29 Fixed — three Formula Workbench formulas say what they compute (3D_E-0999)

- **`inverse_square_falloff` is now `polynomial_distance_falloff`.** It
  computes 1 / (constant + linear·d + quadratic·d²), not inverse-square.
  A preset or shader export that names the old formula needs the new name.
- **`spot_cone_falloff` matches the shader when the inner and outer cones
  are equal.** It now divides by at least 0.001, as `scene.frag.glsl`
  does, so it gives a hard edge instead of 0 inside the cone.
- The shared GLSL prelude's comment no longer cites a file that does not
  exist. Every export's library hash changes once.

### 2026-11-29 Fixed — exported shader files' fingerprint now covers the maths (3D_E-0997)

- **The `library hash:` line of a Formula Workbench shader export changes
  when any formula's maths changes.** It used to cover only names,
  descriptions, inputs and coefficients, so two different libraries could
  carry the same fingerprint. Every export's hash changes once.

### 2026-11-29 Added — the frame log says which quality preset ran (3D_E-0821)

The run file's header now carries frameledger's `tier` field: the quality
preset's name, such as `high`. frameledger compare refuses to match two runs
whose tier differs, so a Low run is no longer read against an Ultra one.
A named preset always sets the same options, but Custom does not, so a
Custom run's tier also lists its graphics options. Tests:
`FrameLedgerHeader.WritesTheTierOnlyWhenKnown` and `FrameLedgerTier.*` in
`test_frame_ledger_log`.

### 2026-11-28 Fixed — a failed frame-log write no longer leaves half a row (3D_E-0992)

When a write to the frame log came up short, as on a full disk, the file
could end partway through a row. frameledger then refused the whole file
as broken, when it should read it as an unfinished run. The log now cuts
the file back to the last row written in full. Test:
`FrameLedgerLogOpen.AShortWriteEndsTheFileOnAWholeRow` in
`test_frame_ledger_log` (POSIX only; skipped on Windows).

### 2026-11-28 Fixed — the frame log's GPU figures are the rendering card's (3D_E-1019)

On Linux the frame log's `gpu_busy_pct` and `gpu_clock_mhz` came from the
first card with a busy file, which on a two-card machine may not be the
one the engine draws on. The engine now reads every card before the window
opens and, once frames start, keeps the card its own GPU clients
(`/proc/self/fdinfo`, `drm-pdev`) spent the most time on. No match, no GPU
fields. Windows is unchanged. Test: `MachineLoadCard.*` in
`test_machine_load`.

### 2026-11-25 Fixed — Far meadow ground no longer glints like wet stone (3D_E-0816)

Mipmaps average the ground's bump normals, so distant ground was lit as if
polished. The terrain shader now widens roughness by the bumpiness the
mipmap hides, and the hand-set roughness lift added under 3D_E-0808 is
removed. Low quality takes the bumps' spread from each layer's smallest mip.
Test: `test_terrain_normal_variance`.

### 2026-11-24 Fixed — mirrored objects show their outside (3D_E-1001)

- **A mirrored object shows its outside and casts its own shadow** (3D_E-1001)
  An object flipped like a mirror image by a negative scale showed its
  inside: a one-sided surface
  vanished from the side it faces and appeared from behind, and cast no
  shadow where its twin would. Mirrored objects are now batched apart
  from the rest and drawn with the other triangle winding as the front,
  in the scene, cloth, shadow, picking and selection-outline passes.

### 2026-11-24 Fixed — Cursor bridge focuses the tab it finds (3D_E-0874)

- **Cursor bridge: focusing or opening a file uses the tab it already
  has** (3D_E-0874)
  With the file open only in another editor group, `ide_focus` and
  `ide_open_file` opened a second tab in the active group. They now
  show the file in the group that holds it. The README no longer calls
  the port configurable; it names the two constants to change.

### 2026-11-23 Fixed — shadow caster count, normals on sheared objects (3D_E-0874)

- **The shadow-caster count per cascade is right on every frame** (3D_E-0874)
  The far two shadow cascades redraw only every few frames, but the
  count shown in the performance panel and the F11 report divided by
  all four. It read low on most frames; it now divides by the cascades
  drawn that frame.

- **A sheared object is lit correctly** (3D_E-0874)
  An object can be sheared when it is rotated under a parent scaled
  unevenly. Where its three axes stayed the same length, the engine
  treated it as evenly scaled and tilted its surface normals, so light
  fell on it at the wrong angle.

### 2026-11-23 Changed — frameledger v0.9.0 (3D_E-1000)

- **The vendored frameledger is now v0.9.0** (3D_E-1000)
  `external/frameledger/` moved from v0.7.0 (v0.8.0 was skipped): the
  header and `frameledger.pyz`, both from the release zip. The checks
  Vestige runs with it behave as before. New in the tool: a promise
  that a run file it reads today is read the same by every later
  release, and `compare` warns when a run's own frame times scatter.

### 2026-11-23 Fixed — Anti-aliasing and bloom remove bad pixel values on every graphics driver (3D_E-0874)

- **A NaN pixel can no longer stick in the anti-aliasing history or spread through bloom**
  Both passes relied on max() or clamp() to drop NaN, which GLSL does
  not promise; they now replace it explicitly. No visible change on the
  drivers tested (RX 6600 and llvmpipe), where the old guards held.

### 2026-11-23 Fixed — A --scene path the engine may not read keeps the demo scene (3D_E-1002)

A --scene file in a folder the engine may not open used to end start-up
with exit 1. The engine now logs "--scene path cannot be read" and runs
the built-in demo, as it already did for a missing file.

- **Proven by the process test ProcessLockedScenePathKeepsTheDemo, red before the fix.**

- **ProcessFatalErrorReachesTheLogFile now triggers through a hidden test-only flag, --test-fail-after-window, which --help does not list.**

### 2026-11-22 Fixed — a start-up error is written to the log file (3D_E-0874)

- **An error that stops the engine after its window opens now reaches the log file**
  Before, it was shown on the console only: the log file had closed
  before the error was written.

- **Dialogue lowers the music even before a scene is loaded**
  With no scene, a dialogue line or stinger did not trigger the
  Voice → Music duck route, so the music stayed at full volume.

- **Contact shadows fade with the true distance to what casts them**
  Each hit was graded one step closer than it was, so contact shadows
  were a little too dark, and the march ran one step past its length.

### 2026-11-21 Fixed — Formula Workbench shader export for other projects, build under CMake 4.5 (3D_E-0979, 3D_E-0995)

- **The formula list the Workbench saves can now be turned into shader code** (3D_E-0995)
  `formula_workbench --dump-library` left the formulas' maths out of the
  file, so `--export-glsl` could not load it, though the Workbench README
  tells other projects to do exactly that. The file now holds each
  formula whole.

- **Exported shader formulas can carry a project's own name prefix** (3D_E-0979)
  `--export-glsl --prefix xr_` puts `xr_` in front of every exported
  name, so two projects' copies of the formulas fit in one shader. A
  mistyped option is now refused instead of ignored.

- **Workaround: OpenAL Soft is built with CMake's `import std` module information hidden**
  CMake 4.5 builds the compiler's standard-library module for OpenAL
  Soft 1.25.2, which never uses it, and with GCC 16 that build fails on
  OpenAL's own warning settings. Lift it when OpenAL or CMake stops
  building that unused module under -Werror=undef.

### 2026-11-20 Fixed — Menu text follows the interface size (3D_E-0994)

- **The interface size setting now grows the words in menus, not only the boxes** (3D_E-0994)
  At 1.25x, 1.5x and 2x the buttons, dropdowns and sliders grew but
  their text stayed small. The text on buttons, dropdowns and their
  lists, checkboxes, sliders, key-binding rows and Settings row labels
  now grows with the setting. A text too wide for its box is drawn a
  little smaller so it still fits. Not yet covered: menu headings,
  small captions and the Settings category list (3D_E-0996).

### 2026-11-20 Fixed — Settings at large interface sizes, grabbing and freezing objects, tree texture prep, motion library (3D_E-0874)

- **Settings rows no longer overlap at 1.5x and 2x interface size, and long pages scroll** (3D_E-0874)
  Rows on the Settings pages kept their height while the controls grew,
  so they overlapped. Rows now grow with the interface size. A page with
  more rows than fit scrolls: with the mouse wheel, or by moving the
  highlight with the keyboard or controller. A bar at the right shows
  where you are. Changing the interface size while a menu is open now
  redraws that menu at the new size.

- **Grabbing: a deleted object is no longer read, and an early grab is cleaned up** (3D_E-0874)
  The grab system remembered the object being looked at and read it on
  the next frame, even if the scene had deleted it. It also left a hidden
  helper body behind when a grab happened before its first update.

- **A fully frozen object stays frozen when something bumps it** (3D_E-0874)
  A bump woke a frozen object and it moved for the rest of the freeze.

- **Tree texture preparation no longer shrinks other props' textures** (3D_E-0874)
  tools/asset_prep/split_tree_packs.py shrank every texture under the
  shared game-ready folder, including the rocks and plants another script
  writes there. It now shrinks only the tree folders it wrote.

- **Motion library: a clip's last frames no longer look ahead into its mirrored copy** (3D_E-0874)
  Experimental motion matching only; no shipped feature uses it yet.

### 2026-11-20 Fixed — deleted object's looping sound, music ducking, lip-sync speed (3D_E-0993, 3D_E-0874)

- **Deleting an object stops its looping sound** (3D_E-0993)
  An object set to play a looping sound automatically kept playing after
  the object was deleted, until the scene closed. The sound now stops when
  the object leaves the scene.

- **Music ducks before the mixer has published its settings** (3D_E-0874)
  Streaming music ignored the ducking gain (the dip under dialogue) when
  no mixer settings had been published yet. It now applies it.

- **Lip-sync mouth speed no longer depends on frame rate** (3D_E-0874)
  The mouth moved toward each shape by a fixed share per frame, so it
  moved half as fast at 30 FPS as at 60. The share is now per unit of
  time; at 60 FPS it is unchanged.

### 2026-11-20 Fixed — sound memory between scenes, cloth size limit, wind, path clearing, Workbench cancel, audit tool memory (3D_E-0874)

- **Closing a scene stops its sounds and frees them** (3D_E-0874)
  Sounds loaded for a scene stayed in memory after the scene closed, and
  its automatically played sounds were never stopped. Unloading a scene
  now stops those sounds and frees every sound nothing is playing. A
  sound that is still playing is kept until it stops.

- **Cloth is limited to 256 by 256 points on the GPU too, and reports
  its real size** (3D_E-0874)
  Only the CPU cloth had the limit, and it still reported the size that
  was asked for. Both now cut a larger request to 256 a side and report
  the grid they built.

- **Wind varies smoothly from place to place** (3D_E-0874)
  The wind's place-to-place variation was random at every point, so two
  spots a centimetre apart could differ by almost the full wind speed.
  It now changes gradually over the turbulence scale.

- **Clearing plants along a path leaves no gaps on a long stretch**
  (3D_E-0874)
  A path with many close waypoints and one long stretch was cleared in
  widely spaced circles along the long part. Clearing now steps by
  distance along the path, for the density map and for placed foliage.

- **Scripting shutdown removes its event handlers** (3D_E-0874)
  Shutting the scripting system down left its handlers registered, each
  pointing at the system that was going away.

- **Formula Workbench: Cancel works on a helper that closed its output**
  (3D_E-0874)
  A helper script that closed its output and kept running could not be
  cancelled; the run ended only when the script did.

- **Formula Workbench: a PySR failure with code 2 names both causes**
  (3D_E-0874)
  The panel said only "PySR not installed", but the script also exits
  with that code when it refuses its arguments.

- **Audit tool: a command's output no longer fills memory** (3D_E-0874)
  Output was held whole in memory and cut afterwards. It now goes to
  temporary files and only its start and end are read back. Loading the
  tool with no config file no longer changes its built-in defaults.

### 2026-11-20 Removed — unused uphill damping setting (3D_E-0874)

- **`terrainDampingUp` is gone from the first-person controller**
  (3D_E-0874)
  The setting had no effect: the camera already follows rising ground
  at once. Walking feels the same.

### 2026-11-20 Fixed — Workbench helper messages, audit web UI, Cursor bridge, asset scripts (3D_E-0874)

- **Formula Workbench: a helper killed from outside is not "cancelled by
  user"** (3D_E-0874)
  A helper script that the system killed, for example when memory ran
  out, was reported as if Cancel had been pressed. Only a real cancel
  says so now; anything else reads "terminated by signal N".

- **Formula Workbench: the Suggestions panel names the real reason a run
  failed** (3D_E-0874)
  Every failure blamed a missing API key. A dataset with fewer than
  three points, or a failed request, now gets its own message.

- **Audit tool web UI: a run no longer sticks with no browser tab
  open** (3D_E-0874)
  The run stopped for ever once its log filled the event queue and
  nothing was reading it. Log lines are now dropped when the queue is
  full, and the final result always gets through.

- **Audit tool web UI: "Save Config" keeps the file it replaces**
  (3D_E-0874)
  The button rebuilds the config and overwrote hand edits. The replaced
  text is now kept beside it with `.bak` added to the name.

- **Audit tool web UI: the report viewer reads reports only**
  (3D_E-0874)
  `/api/report?path=` served any file under the project. It now serves
  `.md` files only.

- **Cursor bridge: three smaller fixes** (3D_E-0874)
  A command named after a built-in object member, such as `toString`,
  crashed the request and is now answered "unknown command". The status
  command says when the port is held by another window instead of
  always saying "listening". A dropped connection is reported at once
  instead of after the five-second timeout.

- **Asset scripts stop early at a real folder where their link
  belongs** (3D_E-0874)
  The three tree scripts failed with a raw error after downloading.
  They now stop before any work, name the folder, and never delete it.

### 2026-11-19 Changed — frameledger v0.7.0 (3D_E-0991)

- **The vendored frameledger is now v0.7.0** (3D_E-0991)
  `external/frameledger/` moved from v0.5.0: the header and
  `frameledger.pyz`, both from the release zip. The checks Vestige runs
  with it behave as before. New in the tool: `report FILE --html PAGE`
  draws a run as a picture.

### 2026-11-19 Fixed — checkboxes, interaction prompt, formula export, empty animation tracks, model tangents, terrain loading, reused sounds, Workbench fit statistics (3D_E-0874)

- **A checkbox shows when it has keyboard focus** (3D_E-0874)
  Only buttons drew a focus ring, so a checkbox reached with Tab looked
  no different. It now draws the same ring around its box.

- **A checkbox's tick and click area grow with the UI scale** (3D_E-0874)
  At a larger UI scale the box grew but the tick stayed small in one
  corner, and most of the box did not respond to a click.

- **A fading interaction prompt turns see-through instead of dark**
  (3D_E-0874)
  The prompt faded by darkening its colour, so over a bright scene it
  showed as grey lettering. `TextRenderer::renderText2D` takes an
  opacity, and the prompt uses it.

- **Formula export refuses a broken formula** (3D_E-0874)
  The C++ and GLSL generators wrote `0.0` in place of a node with a
  missing child, and the C++ one wrote an undefined variable as a bare
  name. Both now throw, as the evaluator does.

- **The lookup-table loader checks the file's value type and flags**
  (3D_E-0874)
  It read every file as 32-bit floats whatever the header said. A value
  type or flag it does not know is now refused.

- **An animation track with no keyframes no longer shrinks its bone**
  (3D_E-0874)
  A scale track with no keyframes read as zero and collapsed the joint
  to a point. Such a track now leaves the joint at its bind pose. Only a
  hand-built clip could reach this; the glTF loader drops empty tracks.

- **A model with tangents but no normals is lit correctly** (3D_E-0874)
  The glTF loader worked out each bitangent before it had generated the
  missing normals, so all of them were zero and normal maps on such a
  model shaded wrongly. It now works them out afterwards.

- **A terrain file that fails part-way leaves the terrain as it was**
  (3D_E-0874)
  A heightmap or splatmap read that stopped early left the terrain half
  new and half old. The file is now read in full before any of it
  replaces the terrain. Loading briefly holds two copies of the map.

- **Formula Workbench: "Copy as GLSL" pastes into a shader and compiles**
  (3D_E-0874)
  A formula with a division copied a call to `safeDiv` without its
  definition. The copied text now includes the safe-math helpers.

- **A reused sound slot no longer keeps the last sound's pitch**
  (3D_E-0874)
  A sound could start at the pitch, muffling and reverb of whichever
  sound used its slot before. A slot is now reset when it is handed out.

- **Audit tool: `--ci` still writes the `--html` and `--sarif` reports**
  (3D_E-0874)
  With `--ci` the tool exited before writing either file.

- **Formula Workbench: a fit clamped to bounds shows its real quality**
  (3D_E-0874)
  When a coefficient was pulled back inside its bounds after a fit, R²
  and RMSE still described the unclamped fit. They are now worked out
  again for the clamped values, and the status line says the fit was
  clamped.

- **Formula Workbench: no leftover AIC, BIC or adjusted R²** (3D_E-0874)
  A fit with too few points, or an exact fit, showed these three numbers
  from the fit before it and saved them to the fit history. The panel
  now shows "n/a" with the reason.

- **Audit tool: three smaller fixes** (3D_E-0874)
  `--propose-fixes-show` no longer prints an older run's proposals. A
  TypeScript project is detected as TypeScript, not JavaScript. A
  project stored below a folder named `build` has its CMake dependencies
  found.

- **Cursor bridge: "close other tabs" needs its keep list** (3D_E-0874)
  A request that left the list out closed every file tab. It is now
  refused.

### 2026-11-17 Fixed — animation crossfades (3D_E-0874)

- **Faces blend into the next animation instead of jumping** (3D_E-0874)
  During a crossfade the bones blended, but morph-target weights (facial
  shapes) snapped to the new clip on the first frame. They now blend
  with the bones.

- **The outgoing animation keeps its speed and looping while it fades
  out** (3D_E-0874)
  A state-machine transition applied the new state's speed and loop
  setting to the old clip too, so it sped up, slowed down or froze on
  its last frame during the fade.

### 2026-11-17 Fixed — Inspector, templates and viewer panels (3D_E-0874)

- **A changed image shows its new look in the asset browser** (3D_E-0874)
  An image edited on disk kept its old thumbnail, and materials kept
  the old image, until restart. The browser now reloads it within two
  seconds, and materials using it update too. A file caught half-saved
  keeps the old image.

- **The HDRI viewer's exposure slider brightens the cube preview**
  (3D_E-0874)
  The slider only changed the flat preview before.

- **Each water surface's Inspector shows its own preset** (3D_E-0874)
  The preset menu was shared by every water entity, so all of them
  showed the last preset picked on any one. It now shows the preset
  the surface's settings match, and "Custom" after a manual edit.

- **Clear Matrix Override can be undone** (3D_E-0874)
  Undo brings back the matrix imported with the model.

- **New from Template sets the sky each template asks for** (3D_E-0874)
  The 2.5D Side-Scroller, Isometric, Top-Down and 2D templates kept
  the previous scene's sky. They now start without one.

- **The HDRI cubemap preview no longer flips at straight up or down**
  (3D_E-0874)
  Dragging the view to the top or bottom turned it upside down. The
  view now stops one degree short, as the other cameras do.

- **The texture viewer forgets the last folder's PBR sets** (3D_E-0874)
  Opening a texture with no path kept listing the PBR texture sets
  found beside the previous one.

### 2026-11-17 Fixed — terrain, history and script editor panels (3D_E-0874)

- **The terrain brush stops painting when you go back to Sculpt** (3D_E-0874)
  Visiting the Terrain panel's Paint tab left the brush painting on the
  Sculpt tab, with no sculpt mode shown as chosen. The Sculpt tab now
  gives the brush back the sculpt mode it had before.

- **You can scroll the History panel** (3D_E-0874)
  The list jumped back to the current step every frame. It now scrolls
  there only when the current step changes, after an undo, redo or edit.

- **Ctrl+N, Ctrl+O and Ctrl+S work in the script editor** (3D_E-0874)
  While the script editor has focus, these keys act on the script, as
  its File menu says. Before, Ctrl+S in the script editor saved the
  scene. Elsewhere they still act on the scene. Holding a shortcut down
  no longer repeats it.

- **A new, empty script opens again after saving** (3D_E-0874)
  Before, the script editor refused to reopen it.

- **A failed Save As in the script editor keeps the old file** (3D_E-0874)
  Before, a Save As that failed left the editor pointing at the file it
  never wrote, so the next Save failed too.

- **The script editor no longer floods the log** (3D_E-0874)
  A connection it cannot draw is reported once, not on every frame.

- **The first-run wizard points to the right menu item** (3D_E-0874)
  It now says to reopen it from Help → First-Run Wizard. Before, it named
  a "Show Welcome" item that does not exist. Its "stops auto-opening
  after the next skip" note no longer shows when you reopen it by hand.

- **Zone lists on the Audio panel no longer mix up rows** (3D_E-0874)
  An entity that is both a reverb zone and an ambient zone shared one
  ImGui ID across the two lists, so clicking one row could act on the
  other.

- **Mute and Solo on the Audio panel's Sources tab now change what you
  hear** (3D_E-0874)
  Before, the checkboxes only changed the panel, and every source kept
  playing. The audio system now holds the switches and applies them to
  each auto-played sound source's volume every frame. A deleted entity's
  switches are dropped, so a soloed entity you delete cannot leave the
  scene silent.

### 2026-11-17 Fixed — occlusion ray limit, Formula Workbench ranking (3D_E-0874)

- **The audio occlusion ray limit is set in one place** (3D_E-0874)
  The settings check and the editor's "Occlusion detail" slider now
  follow the engine's limit. Before, each held its own copy of 16, so
  changing the limit would have left them behind.

- **The Formula Workbench benchmark ranks a perfect fit first** (3D_E-0874)
  A formula that fits the data exactly used to rank below weaker fits.
  A fit with too few data points to score now ranks after the scored
  fits. Neither shows a made-up score: their AIC, BIC and ΔAIC cells
  read "—".

### 2026-11-15 Fixed — water reflection targets and long engraved text (3D_E-0874)

- **A water reflection target that fails to build is freed, not drawn into** (3D_E-0874)
  The engine then skips the reflection and refraction passes, and the
  water falls back to the sky cubemap. Before, it rendered into the
  broken target every frame.

- **Engraved (height-map) text stops at 1024 letters** (3D_E-0874)
  Past 8192 letters it overflowed the text buffer and drew nothing.

### 2026-11-15 Fixed — frame log pipelining, shadow-share switches (3D_E-0978, 3D_E-0658)

- **The frame log's header says pipelined true** (3D_E-0978)
  The engine's CPU work for one frame overlaps the GPU work for the
  last, so frameledger's report can now say which side bounds a frame:
  99.9% GPU-bound on the meadow flythrough.

- **--isolate-feature accepts tree-shadow and foliage-shadow** (3D_E-0658)
  Each turns one vegetation shadow caster off, as grass-shadow already
  did, to measure its share of the shadow pass.

### 2026-11-13 Changed — the 60 FPS rule now also judges every single frame (3D_E-0795)

- **No frame of the meadow flythrough takes longer than 16.667 ms**
  Measured on the RX 6600 on 2026-11-13, Release build, headless at 1920x1080, on a quiet desktop: five runs at 4961504 each pass `frameledger floor --fps 60`, with every one-second window holding 60 FPS and no frame over the budget. The build from that morning (0070a79) and the new one, flown in turn three times each, also showed none; the old build's longest frame was 15.3–16.2 ms and the new one's 12.5–13.5 ms.
- **`CLAUDE.md`'s Performance section names the new check.** It asks for `--frame-log` and `frameledger floor --fps 60`, which fails on a single slow frame as well as a slow second, and for a quiet desktop first. `tools/fps_floor.py` stays for the once-a-second `--profile-log` file.
- **A sixth run was set aside, not counted.** Its slow frames ran from second 17 to the end with the engine's own work per frame unchanged, and the idle graphics card read 44–77% busy straight after it: the desktop, not the engine.

### 2026-11-13 Fixed — texture filter mode, refused sizes and oversize height maps (3D_E-0874)

- **A texture keeps its filter mode when it is loaded again**
  Before, every load put the filtering back to trilinear while the texture still reported the mode chosen earlier, and a mode chosen before the first load was thrown away.

- **A texture file refused for being too large no longer reports that size**
  Width and height now read 0 on a texture that holds nothing.

- **An oversize height map is refused before its normal map is sized**
  Before, the buffer size was worked out first, in a number type too small for a map past the limit.

### 2026-11-13 Fixed — drawing grass no longer makes the graphics driver wait (3D_E-0976)

- **Each kind of grass writes its positions to its own part of the foliage buffer**
  Before, every kind in every pass wrote at the start of one buffer, and now and then the Mesa driver (radeonsi, 26.2.6) stopped to wait for the graphics card before letting the write through. This was the wait left over after the tree fix (3D_E-0975). Found and checked with gdb on the meadow flythrough on 2026-11-13: runs without the fix stopped there between 3 and 13 times each, and two runs with it did not stop there at all. The picture is unchanged. No frame-time gain is claimed: the desktop was not quiet, so none was measured.

### 2026-11-13 Fixed — drawing trees no longer makes the graphics driver wait (3D_E-0975, 3D_E-0973)

- **Each group of trees writes its positions to its own part of the shared buffer**
  Before, every group in every pass wrote at the start of one buffer that the previous draw was often still reading, and the Mesa driver (radeonsi, 26.2.6) stopped to wait for the graphics card each time. Measured on the RX 6600 on 2026-11-13, Release build, old and new builds flown in turn over the meadow, three runs each: the middle frame time fell from 10.78–11.04 ms to 9.23–9.28 ms, and the engine's own work per frame from about 10.6 ms to 1.9 ms. The picture is unchanged. How many frames still exceed 16.667 ms is not yet measured: the desktop was not quiet during the comparison (3D_E-0795 stays open).
- **The indirect draw buffer keeps spare room**, as the instance buffer has since 3D_E-0795. Before, one more draw command recreated its three buffers. The meadow never grows them, so no frame time is claimed.

### 2026-11-13 Fixed — the meadow flythrough no longer stutters at fixed points (3D_E-0795)

- **A scene's first two frames draw every object, so the graphics driver finishes building its shaders while loading**
  Before, the Mesa driver built a new version of a shader the first time a single, unbatched object came into view. On the meadow flythrough that cost one frame of about 22 ms, 8 seconds in, in every run. Measured on the RX 6600 with the old and new builds flown in turn: the old build stuttered there in three flights of three, the new one in none.

- **The instance buffer keeps spare room**
  Before, it was thrown away and recreated each time one more object of a kind came into view, which cost a slow frame three times later in the same flythrough. It now starts with room for 256 instances and at least doubles.

### 2026-11-13 Added — a frame log lists the asset files the run read (3D_E-0972)

- **`--frame-log` fills the header's `inputs` field: one entry per asset folder (`models`, `textures`, `shaders` and so on), with a SHA-256 over the files the run read from it and their total size.** `frameledger compare` uses it to refuse two runs whose content differs. Only files the run actually read count. Files outside the asset folder, such as settings, are not listed.
- **The `--override "inputs=..."` workaround is gone** from the `PerfGate` ctest entries and the README recipe. It was added and removed between releases.
- **A baseline recorded before this change lists no inputs, so compare refuses it against a new run.** Record a new baseline.

### 2026-11-13 Changed — frameledger compare replaces tools/perf_gate.py (3D_E-0970)

- **The slowdown check is now `frameledger compare --baseline`, run from the vendored `external/frameledger/frameledger.pyz` (v0.5.0, Python 3.10 or newer). `tools/perf_gate.py` and `tests/fixtures/perf_gate/` are deleted.** A baseline is a text file listing three or more frame logs taken with `--frame-log`; the README's Tooling section has the recipe. No baseline is committed.
- **The ctest entries `PerfGateSelftest`, `PerfGatePassesUnchangedRuns` and `PerfGateCatchesRegression` run the analyser over small run files in `tests/fixtures/perf_compare/`.** The last two pin the exit code: 0 for unchanged runs, 1 for slower ones.
- **`docs/standards/versioning-overrides.md` now names `tools/fps_floor.py` as the parser of the `--profile-log` CSV.** It reads columns by heading, so a column's heading is the contract and the column order is not.

### 2026-11-13 Changed — the vendored frameledger header is 0.5.0 (3D_E-0970)

- **`external/frameledger/frameledger.h` comes from frameledger's v0.5.0 release**
  The only change to the header is `FLED_VERSION`, a string naming the release it shipped in. The frame log Vestige writes is unchanged.

### 2026-11-13 Fixed — frame-rate check, formula export, mirroring and fracture bugs (3D_E-0874)

- **The frame-rate floor check says when a log row cannot be read**
  Before, a row cut off mid-write ended in a Python error with the same exit code as a run that was too slow. It now names the line and exits 2.

- **The generated formula header includes `<limits>`**
  It uses that header for infinite and not-a-number values, and compiled only where another include brought it in.

- **Left/right bone pairing no longer trips on a name like `Arm_Lower_L`**
  Before, the pair was silently skipped, so a mirrored animation left those bones unmirrored.

- **Two breakable meshes that differ only in depth no longer break along the same pattern**

- **A formula description ending in a backslash no longer breaks the generated code**
  Before, the backslash joined the next line to the comment and swallowed the function's first line.

- **A formula named with a leading underscore generates a legal function name**
  Before, `_1foo` became `1foo`, which does not compile.

- **The localisation audit reports where a missing key is first used**
  Before, it named the last place while saying "first use".

- **A formula as deep as the loader allows survives the node editor**
  Before, the node graph took one level fewer than the loader, so the deepest value of such a formula was dropped.

- **Numbers in generated C++ and GLSL read back exactly**
  Before, a coefficient could be written with too few digits, so exported code computed with a slightly different number than the fit. Numbers that were already exact are written as before.

- **The Workbench's Suggestions panel shows `x0**2` inside a code span**
  Before, the `**` was taken for a bold marker and the formula read `x02`.

- **A Workbench command-line flag given without its value is reported**
  Before, `--self-benchmark`, `--output`, `--symbolic-regression` or `--suggest-formulas` as the last word was ignored and the window opened. It now prints an error and exits 2.

- **The shader check's clean message counts only shaders on the standard version**
  Before, it also counted a shader whose other version was marked exempt.

- **Generated C++ writes `sign` once**
  Before, each `sign` wrote its argument twice, so a formula with nested `sign` calls doubled in size at each level. It now uses `glm::sign`, which gives the same values.

- **A lookup table uses the value you pass for a coefficient**
  Before, `LutGenerator::generate` replaced a value passed under a coefficient's name with the formula's default, without saying so.

- **The localisation check counts each `tr()` call once, and `c_str()` no longer excuses a line**
  Before, a `tr("ui.x")` call was counted twice in the clean message, and a hardcoded label on a line that also called `c_str()` or `str()` was not checked.

- **A "framebuffer incomplete" error names the real GL status**
  Before, seven such messages wrote `0x` followed by a decimal number, such as `0x36061`, which matches nothing in the GL headers. They now write the hexadecimal value, such as `0x8CDD`.

- **The audit tool reports a failed link, follows renames, and names the right CMake file**
  Before, a build that failed only at the link step produced no finding. A renamed file was filed under a name made of both paths. A self-referential `set()` in a sub-directory was reported against the top-level `CMakeLists.txt` at the wrong line. A `base_ref` starting with `-` could reach `git diff` as an option; it is now refused.

- **A script's pure nodes stop at the node limit**
  Before, only the depth limit applied, and a short chain of nodes feeding two inputs each could run for a very long time.

### 2026-11-12 Changed — the 60 FPS rule is measured at 1920x1080, and the meadow passes it (3D_E-0704)

- **The measuring recipe in `CLAUDE.md` names `--window-size=1920x1080`**
  Two meadow flythroughs at that size on 2026-11-12 passed `tools/fps_floor.py`: the slowest second read 80.6 FPS in one and 66.9 FPS in the other. The 52 to 56 FPS reported on 2026-09-26 did not reproduce.

### 2026-11-12 Added — choose the window size for one run (3D_E-0704)

- **`--window-size=1920x1080` opens the window at that size for this run**
  The saved display settings are left alone. It exists so a speed test can run at a known size, including on the hidden display used for measurements, which until now was always 1280x720.

### 2026-11-12 Fixed — the 60 FPS check no longer fails a good run because the scene loaded slowly (3D_E-0704)

- **`tools/fps_floor.py` counts a sample only when all the time it covers is after warm-up**
  Before, a first sample that held the scene loading (one frame in 2.3 seconds) could land just past the warm-up and fail a run that held 88 FPS throughout.

### 2026-11-12 Added — speed tests on Windows say when another program was busy (3D_E-0971)

- **On Windows `--frame-log` now records how busy the processor and the graphics card were**
  It writes the figures at the start and end of the run, plus the highest share other programs used during it, as Linux already did. The graphics card's clock speed is left out on Windows, which has no general way to read it. Checked on a real Windows PC with two runs overlapping: each one's log showed the other.

### 2026-11-12 Fixed — the graphics-memory figure works on Windows (3D_E-0820)

- **The performance panel and the frame log show the engine's own graphics memory on Windows**
  Before, Windows had no reading and the panel said "unavailable". Checked on a real Windows PC: the engine read 815 MB where Windows' own counter for the program read 816 MB.

### 2026-11-12 Fixed — cloth stays on its tethers on both solvers (3D_E-0875)

- **A curtain pushed by an object no longer stretches past its tether on the CPU cloth solver**
  Before, the CPU solver applied tethers before collisions and the GPU solver after, so the two could end in different places. Both now finish each step on the tether. The Tabernacle entrance curtains and veil were checked in pictures and hang as before.

### 2026-11-12 Fixed — 2D physics, script warnings, menus, model colours and ground planes (3D_E-0874)

- **2D objects start where you placed them, and move when physics moves them**
  Before, every 2D physics body was created at the scene's origin, unrotated, and a falling body never moved the object you see.

- **A Publish Event script node that is not wired to anything now gets the "unreachable" warning**
  Before, the editor counted it as a starting point and stayed silent.

- **Closing the engine clears an open pop-up menu along with the screen behind it**
  Before, the pop-up's buttons were kept, and keyboard focus still pointed at a removed button.

- **Models whose vertex colours are stored as 16-bit numbers show their colours**
  Before, such a glTF model loaded plain white.

- **Built-in ground planes of different sizes are separate meshes**
  Before, a 0.5 plane and a 0.9 plane shared one mesh, so the second came out the first one's size.

### 2026-11-12 Fixed — stopping the engine from the terminal shuts it down properly (3D_E-0969)

- **Ctrl-C, a terminate signal and Windows' Ctrl-Break now close the engine the normal way**
  Before, they ended it on the spot, and a frame log from that run was left incomplete. Pressing Ctrl-C a second time still ends a stuck engine at once.

### 2026-11-12 Added — the frame log says how busy the machine was (3D_E-0968)

- **A timing run records whether another program was using the CPU or the graphics card**
  `--frame-log` now writes the machine's load, the graphics card's busy share and its clock speed, at the start and end of the run, plus the highest share other programs used during it. The frameledger tool uses these to flag a run that cannot be trusted. Linux only for now.

### 2026-11-12 Fixed — wind, foliage, animation, script and loader bugs (3D_E-0874)

- **Turning gusts off gives steady, straight wind again**
  Before, the wind kept whatever sideways skew the last gust had left.

- **The erase brush now clears plants, rocks and trees on slopes**
  Before, anything higher or lower than the brush centre could survive.

- **Undoing a rock or tree stroke removes only what that stroke placed**
  Before, a neighbour within a centimetre went with it.

- **Painted density masks line up with where the brush painted**
  Before, they read half a cell off towards the map's origin.

- **A script Timeline or Move To with an invalid duration finishes at once**
  Before, the script waited forever.

- **A wrong-typed value in a captions file or acoustics index no longer stops loading**
  That entry is skipped and the rest load.

- **A stepped morph animation ends on its last pose**
  Before, it stopped on the pose before it.

- **A tween that starts more tweens when it completes no longer corrupts memory**

- **A lip-sync track that fails to reload keeps the track already loaded**

- **A high silence threshold no longer holds a lip-synced jaw open on silence**

- **A tween event placed at the very start now fires**
  Before, it was skipped on the first pass and only fired when a looping tween came round again.

- **A tween callback can cancel tweens safely**
  Before, cancelling from inside a callback corrupted the list being updated.

- **An animation state that names a missing clip is no longer entered**
  Before, the old clip kept playing at the new state's speed.

- **Replacing the sprite clip that is playing shows the new clip's frame**
  An empty replacement now stops playback.

- **A two-line newest subtitle no longer overlaps the caption above it**

- **Sampling a spline with zero samples per segment no longer crashes**
  It returns the control points.

- **A lookup table that fails to load keeps the table already loaded**

- **A 2D circle collider is round**
  Before, it was a thin rectangle.

- **Teleporting a 2D body keeps it in its plane**

- **An edge-chain collider on a moving 2D body is skipped with a warning**
  Before, it was handed to the physics library, which cannot use it.

### 2026-11-11 Fixed — model, material preset, path and editor bugs (3D_E-0874)

- **A path or stream with a vertical section no longer breaks its mesh**
  The section's vertices came out as invalid numbers.

- **Clicking a material slider without moving it no longer adds an Undo step**
  Before, the next Undo seemed to do nothing.

- **A model file with no normals no longer draws black or breaks lighting**
  Faces in an OBJ file that gave no normals now get them worked out from their shape.

- **A material preset name can no longer save or load outside the materials folder**
  A name such as `../x` was used as a path. Saving is also crash-safe now.

- **The script editor opens the file you pick in its Open dialog**
  Before, Open refused every file the dialog returned.

### 2026-11-10 Fixed — editor, model, sound and settings bugs (3D_E-0874)

- **Pressing Delete while typing in the hierarchy search box no longer deletes the selected object**

- **A model file with a bad triangle index is refused instead of drawn**
  The bad index made the graphics card read past the model's data.

- **New sounds keep loading after the sound cache fills while a sound is playing**
  The cache tried to free the playing sound, failed, and the next sound then failed to load.

- **The asset browser no longer crashes on a folder that vanishes or cannot be read**

- **Leaving the Settings screen by changing screens now undoes unsaved changes**
  Before, only closing Settings itself undid them.

### 2026-11-10 Fixed — every foliage brush stroke can be undone (3D_E-0874)

- **Changing the brush mode in the middle of a stroke no longer loses its undo**
  The foliage painted before the change could not be undone.

- **Turning the brush off in the middle of a stroke no longer leaves it open**
  The stroke had no undo entry until the brush was next used.

### 2026-11-10 Fixed — built walls, rooms, roofs, stairs and paths survive a save (3D_E-0967)

- **Geometry made with the building tools is still there after saving and reopening**
  It used to come back as empty, invisible objects. Each built mesh now saves the
  numbers it was built from, and loading rebuilds it.

- **A wall keeps every door and window cut into it**
  A second cut used to remove the first.

- **Only walls can be cut**
  Choosing any other object used to replace it with a plain wall.

- **A path that runs straight up no longer breaks its mesh**

- **Scene files are now format 3**
  Older versions of the engine refuse them rather than loading the walls empty.

### 2026-11-09 Fixed — cameras, glowing objects, pressure plates and five editor tools behave as shown (3D_E-0874)

- **A camera entity's field of view is used**
  The camera it drives kept the default 45 degrees.

- **A switched-off glowing object no longer lights its surroundings**
  It was hidden but still cast its glow.

- **The floor under a pressure plate no longer presses it**
  Only things that move press a plate now; floors, walls and trigger volumes do not.

- **The stair panel's step count matches the stairs it builds**
  It showed one step too few for most heights.

- **The colour-gradient editor keeps the stop you selected**
  Dragging a stop past another, or deleting an earlier one, moved the selection to a different stop.

- **The terrain brush is round on terrain with uneven texel spacing**
  It was stretched along one axis.

- **A terrain stroke keeps sculpting when the panel switches to painting mid-stroke**
  It started painting instead, and finishing the stroke could read past the end of its undo snapshot.

- **A density brush stroke can be undone, and marks the scene unsaved**

### 2026-11-08 Fixed — imported models and starter templates are found by id, swapped meshes are culled by their own size, and cloned particles keep their fades (3D_E-0874)

- **The scene finds an imported model's parts by id**
  They were missing from the id lookup the editor's selection uses.

- **Every entity a 2D starter template creates is found by id**
  Only the template's root was; the player, platforms and camera were missed.

- **A mesh renderer's bounds follow the mesh it draws**
  A swapped-in mesh kept the old mesh's box, so it could be culled while still on screen. Renderers given their mesh in the constructor were never culled at all.

- **A duplicated GPU particle emitter keeps its colour, size and speed fades**
  The copy's particles stayed constant until its settings were edited.

- **A navmesh build that Detour rejects no longer leaks its tile data**

### 2026-11-06 Fixed — walls, roofs, stairs and window holes face the right way, and navmesh baking and scene loading no longer misread memory (3D_E-0874)

- **Replacing a scene during an update no longer writes into freed memory**
  Spawns queued before the replacement are dropped with the old scene.

- **Baking a navmesh from scene meshes reads their real vertex positions**
  It stepped through the vertex data at 56 bytes instead of the real vertex size.

- **The wall tool builds each wall between the two clicks, standing on the clicked ground**

- **Gable roof slopes are lit as facing the sky**

- **Shed roof end walls, the inner faces of window and door holes, and stair treads and risers show from the side you see them**

- **The Full Audit's GitHub summary shows a passing build as Pass**

### 2026-11-06 Fixed — the engine finds its assets wherever it is started from, and saved scenes keep editor-picked textures (3D_E-0874)

Started from anywhere but the source folder (the taskbar, another
directory), the demo scenes lost their sky, ground textures, flowers,
props, ambient sound, sprites and translations: they were looked up in the
working directory instead of the asset folder. A texture picked in the
editor's asset browser, or one belonging to an imported glTF model, was
saved into the scene as a full path, which scene loading rejects, so it was
gone after reopening the scene. Now a relative asset path always means
"under the asset folder", scenes save textures that way, and scenes saved
with the old `assets/...` paths still load. Contract:
`docs/specs/3D_E-0874-asset-relative-paths.md`.

### 2026-11-06 Changed — CI keeps its caches after a failed job, and the local push check stays within its share of the machine (3D_E-0966)

The nightly audit's compiler cache was too small for a Debug build and
emptied itself every night; it is now sized like the other Debug jobs. A
failed CI build no longer makes the next run download every dependency
again. Locally, `scripts/local-ci.sh` can now actually run its two lanes
side by side when there is room, gives each lane half the job cap instead
of the whole of it, and caps clang-tidy's workers the same way.

### 2026-11-05 Fixed — CI's Windows job passes again, and the slow CI jobs build faster (3D_E-0877)

On GitHub's Windows machine, which has no OpenGL 4.5, one graphics test
called OpenGL after deciding to skip, and crashed. It now stops at the
skip. The local check missed this because Wine provides OpenGL; its
Windows test run now turns OpenGL off, as GitHub's machine has it. The
Windows job now compiles several files at once (`/MP`). The Debug and
audit jobs' compiler caches were too small to hold one Debug build; they
now have room, and every cache keeps only the newest build's files.

### 2026-11-05 Fixed — A minimised Vestige no longer keeps a processor core busy

With the window minimised, Vestige skipped drawing but kept looping as
fast as it could, holding one processor core at full load. It now waits
for input, checking ten times a second.

### 2026-11-05 Fixed — Walking speed, a stuck gamepad sprint, and bad trigger values

In walk mode, holding jump while moving forward slowed the walk to about
70% speed; it now stays at full speed. Unplugging a gamepad while
holding its sprint button left sprint on until the pad came back; it now
stops. A gamepad trigger reporting an invalid value could send an
invalid speed to the physics character; such a value now counts as no
input.

### 2026-11-05 Fixed — The mouse turns the view in first-person play

Each frame, the engine cleared the mouse movement it had just collected,
before the first-person camera read it, so in play mode moving the mouse
did not turn the view. The movement is now cleared after the camera has
used it. Checked in a window on 2026-12-27.

### 2026-11-05 Fixed — Additive GPU particles (sparks, fire) are drawn

GPU particle effects that glow (additive blending) looked in the wrong
places for their particles, so they drew nothing until the effect had
cycled through all its particle slots. They now draw every live
particle. Effects that blend normally were not affected.

### 2026-11-05 Fixed — GPU particle forces, colours and size curves read the right values

GPU particle effects read their settings (gravity, drag, orbit and
other forces, and the colour, size and speed over a particle's life)
from the wrong places in memory. Only the first value of the first
force came through intact, so most of an effect's settings did nothing
or did something else. They now read what the effect sets.

### 2026-11-05 Fixed — Looping music keeps playing, and a track's ending is not cut

A looping music track could stop for good after a brief hitch, once it
had played through once. A track that plays once had its last fraction
of a second cut off. Looping music now only stops when told to, and a
track that plays once finishes after its last sound has played.

### 2026-11-05 Fixed — A damaged window-state file no longer stops Vestige starting

Vestige remembers its window size and position in `window_state.json`.
If that file held a value of the wrong kind, such as text where a number
belongs, Vestige quit at start-up. It now ignores a damaged file and
opens at the default size. A window last placed on a monitor to the left
of or above the main one now reopens there; it used to jump back to the
default position.

### 2026-11-05 Fixed — Kinematic bodies turn with their object

An object's rotation is stored in degrees, but a kinematic physics body
(one moved by its object, like a door or platform) read it as radians.
Turning such an object by 90 degrees turned its collision shape by
about 1.6 degrees. It now takes the object's full rotation, including
its parent's. A moving physics object now also shows its rotation in
degrees in the inspector; it showed radians.

### 2026-11-05 Fixed — Acoustic baking can no longer run out of memory

`--bake-acoustics` built its list of reflections without a limit. The
list grows with the number of walls raised to the reflection order, so
a room with many walls at a high order could use up all memory. The
list now stops at 250,000 reflections, with a warning that names the
room's wall count and order. Normal rooms bake as before.

### 2026-11-05 Fixed — On Linux, the GPU memory figure is Vestige's own

The profiler's GPU memory figure (`gpu_mb` in `--profile-log` and
`--frame-log` files, and the performance panel's VRAM bar) was the whole
graphics card's use, so a browser tab looked like engine memory. On
Linux it is now this process's own VRAM. Where that can't be read, the
logs leave the row out instead of writing a misleading number. Windows
still has no reading. (3D_E-0820)

### 2026-11-05 Fixed — The profile log's time column starts at the first frame

In a `--profile-log` file, `time_s` counted from when logging opened, so
it included all of start-up. Measured 2026-11-05: a Debug build's first
row read 108.58 s. `tools/fps_floor.py` skips rows before 2 s as
warm-up, so a slow start-up meant it skipped nothing, and the first
frames' shader compiles counted against the 60 FPS floor. `time_s` now
counts from the first sampled frame. (3D_E-0822)

### 2026-11-05 Fixed — The profile log's GPU total covers the whole frame

In a `--profile-log` file, the `gpu,total` row was the sum of the timed
passes, so GPU work outside them never showed. It is now the whole
frame's GPU time, as the performance panel already showed it, and a new
`gpu,unattributed` row holds the part no pass covers. Water reflection
and refraction, the screen blit, the in-game and editor UI, and editor
picking now have their own GPU rows. The CPU work time now includes
input handling and editor tools. A `gpu,total` baseline recorded before
this change is not comparable with one recorded after it. (3D_E-0789)

### 2026-11-05 Fixed — Cloth friction now holds and slows cloth on surfaces

Cloth slid over floors, walls and colliders the same whatever its
friction was set to. Friction now works on both the CPU and GPU cloth
solvers. Cloth on a slope stays put when static friction is high
enough, and slides more slowly when kinetic friction is raised. The
default friction (static 0.4, kinetic 0.3) now acts on every cloth that
touches a surface. (3D_E-0875)

### 2026-11-05 Fixed — Transform reset buttons can be undone after a click on a field

In the inspector's Transform section, clicking a Position, Rotation or
Scale field without changing it left an undo step half-open. The next
X, Y or Z reset button then could not be undone, and a later drag could
undo to an old value. The section now records undo the way the other
inspector sections do. (3D_E-0872)

### 2026-11-05 Fixed — Saved scenes keep a material's subsurface settings

Subsurface strength, colour and thickness (light passing through wax,
skin or leaves) were lost when a scene was saved and reopened. Material
presets already kept them: the two kept separate copies of the material
save code, and the scene copy had fallen behind. Both now share one
(engine/utils/material_json.h). Scene files still load textures only
from inside the project. (3D_E-0871)

### 2026-11-04 Fixed — Terrain draws on Mesa without shadows or ground textures

On Linux's Mesa drivers the terrain failed to draw (GL_INVALID_OPERATION)
when the scene had no shadow map, or when no ground textures were
loaded: four of its texture slots were left pointing at the heightmap's
slot. Each now points at its own slot. The sun and shadow settings that
terrain, grass, foliage and trees share are now set in one place
(engine/renderer/directional_shadow_uniforms.h), so the four stay in
step. (3D_E-0870)

### 2026-11-04 Fixed — A sound no longer starts pitch-shifted after a moving one

The engine reuses a small pool of audio channels. A moving sound (a
passing cart, say) gives its channel a speed, which shifts the pitch.
Sounds started with `playSound` or `playSound2D` kept that speed when
they reused the channel, so a still sound could play too high or too
low. All five ways of starting a sound now share one start sequence,
which resets the channel. (3D_E-0869)

### 2026-11-04 Fixed — Gamepad buttons can be rebound, and the shared-key note stays visible

In the Settings window's key bindings, the Gamepad column took only a
key or mouse button, so a gamepad button could not be bound from a
gamepad. It now takes a gamepad button pressed after the dialog opens
(one already held does not count). The note saying a new binding is
shared with other actions vanished as the dialog closed; it now stays
under the bindings table, naming those actions, until the next rebind.
(3D_E-0867)

### 2026-11-04 Fixed — Revert in the Settings window undoes key rebinds

Revert discards every unsaved change, but a rebound key could stay
rebound: when the saved settings held no key list (meaning "use the
defaults"), there was nothing to put back. The editor now keeps a copy
of the key map as it was last applied and restores it on Revert.
(3D_E-0866)

### 2026-11-04 Fixed — Changing a setting no longer resets the window

Every change in the Settings window, a volume slider included, sent the
window size, fullscreen and vsync again, which can make the window
flicker or resize. They are now sent only when one of the four
changes. (3D_E-0865)

### 2026-11-04 Fixed — Long script loops finish and run what follows them

A script chain stopped after 1,000 nodes, so a loop of a few hundred
turns was cut off part way and the node wired to Completed never ran.
The chain limit is now 100,000, ten times the loops' own 10,000-turn
caps, so a loop running up to about nine nodes a turn reaches its own
cap first. (3D_E-0862)

### 2026-11-04 Fixed — Script While loops re-check their condition each time round

A While Loop whose condition came through a maths or compare node kept
its first answer for the whole run, so a loop counting up to a limit
never stopped on its own. A node that changes something (Set Variable,
for one) now makes the maths and compare nodes recalculate next time
they are read. (3D_E-0861)

### 2026-11-04 Fixed — Looping root motion keeps going forward at the loop point

When a looping clip with root motion reached its end and started
again, that frame's delta jumped the character back to the start, and
a turning clip turned back. The delta now carries on across the loop:
each wrap adds the clip's start-to-end travel and turn, scaled by the
clip's weight during a crossfade. (3D_E-0859)

### 2026-11-04 Fixed — Back-and-forth tweens fire every event they pass

A ping-pong tween that turned round inside one frame skipped the
events between where it was and the end it turned at. Each event
now fires once on every leg that passes it, and `onLoop` fires once
per turnaround, in order between the legs, including on the first
frame. (3D_E-0860)

### 2026-11-03 Fixed — Terrain edges no longer light as if the ground drops away

The terrain treated everything past its edge as height zero, so raised
terrain was shaded like a cliff along its border, and the smooth brush
pulled edge heights down. Reads past the edge now repeat the edge
height. (3D_E-0858)

### 2026-11-03 Fixed — Spot lights turn with their object

Rotating an object that carries a spot light, or its parent, now turns
the beam. The light's Direction field is now relative to the object; on
an unrotated object it means what it did before. (3D_E-0857)

### 2026-11-03 Added — Formula Workbench: roughness and F0 as inputs to the specular formulas, for DOOM_Ants

Four new templates whose exported GLSL takes roughness and reflectivity
as parameters instead of fixed numbers: `ggx_distribution_param`
(D), `smith_ggx_visibility` (V, height-correlated, includes the
1/(4 N·V N·L)), `fresnel_schlick_f0` (F) and `fresnel_schlick_metallic`
(F with a colour F0, for metals). The fixed-number versions stay.
(3D_E-0813)

### 2026-11-01 Fixed — README and CLAUDE.md agree on how to take a perf_gate baseline

- **The README told people to record perf_gate baselines with --visual-test, which times screenshot and report work inside its frames. It now says --demo-flythrough --no-vsync, as CLAUDE.md does, and why.** (3D_E-0792)

### 2026-11-01 Fixed — The profiler records real frame time in --demo-capture

- **While recording a demo video, the profiler and --profile-log recorded the fixed capture step instead of what each frame took. They now use the real frame time. In normal play the number is the same, except that a frame longer than 250 ms is no longer cut to 250 ms in the profiler. perf_gate baselines from normal runs keep their meaning.** (3D_E-0791)

### 2026-11-01 Fixed — Performance panel: GPU total covers the whole frame, CPU label ignores waits

- **The Performance panel's Total GPU now measures the whole frame and lists the time no timed pass covers (water re-renders, UI, ImGui, blit) as a named (unattributed) row. The CPU-bound or GPU-bound label now uses CPU work time up to the swap, so vsync and frame-cap waits no longer push it toward CPU bound. The --profile-log and perf_gate numbers (Total GPU as the sum of passes, CPU total through the frame cap) are unchanged, and so is the --frame-log format. Input handling is still outside the CPU window.** (3D_E-0789)

### 2026-11-01 Fixed — GPU timing sections that nest or overflow now say so

- **A GPU timing section begun inside another is now refused and logged once, and the outer section keeps its time. More than 16 sections in a frame are also logged once and counted. Before, both failed silently. No file format changes.** (3D_E-0790)

### 2026-11-01 Fixed — GPU timings no longer make the CPU wait for the GPU

- **The GPU timer now checks that a timing query has finished before reading it, and skips that sample if not. Before, a late GPU made the CPU stall inside the profiler. A skipped sample is left out of the --profile-log GPU rows and the --frame-log GPU rows; the file formats are unchanged. perf_gate numbers keep their meaning.** (3D_E-0788)

### 2026-11-01 Fixed — Memory tab no longer shows a CPU heap figure that was always zero

- **The Performance panel's Memory tab dropped its CPU Heap rows. Nothing in the engine reported heap use, so they always read zero. GPU VRAM is unchanged.** (3D_E-0787)

### 2026-11-01 Fixed — The recovery dialog no longer reads the autosave file every frame

- **The autosave recovery dialog reads the file's details once when it opens instead of on every frame.** (3D_E-0856)

### 2026-11-01 Fixed — Grouping no longer changes an object's rotation or size

- **Grouping objects that sit under a rotated or scaled parent now keeps their orientation and size as well as their position, and undo restores them exactly.** (3D_E-0855)

### 2026-11-01 Fixed — Opening a scene without terrain or foliage no longer shows the last scene's

- **Loading a scene file that has no environment or terrain data now clears the previous scene's foliage and terrain, as File New does.** (3D_E-0854)

### 2026-11-01 Fixed — Cancelling Open after Don't Save keeps the unsaved-work warning

- **Choosing Don't Save and then cancelling the Open browser no longer marks an edited scene as saved.** (3D_E-0853)

### 2026-11-01 Fixed — Autosave recovery brings back terrain, foliage and music

- **Autosave now saves the whole scene, so recovering after a crash restores terrain, foliage and music as well as objects; old terrain autosave files are cleaned up and Discard removes them.** (3D_E-0851)

### 2026-11-01 Security — Removing a camera component no longer leaves a dangling active camera

- **The scene now remembers which entity owns the active camera and looks the camera up when asked, so removing just the camera component gives no camera instead of a freed one.** (3D_E-0852)

### 2026-11-01 Fixed — Experimental animation and dismemberment edge cases

- **Starting an inertialization blend with a destination pose shorter than the source no longer reads past its end.** (3D_E-0830)

- **A dismemberment zone with zero max health no longer produces an infinite damage scale; its cut normal now starts at zero.** (3D_E-0830)

### 2026-11-01 Fixed — Settings load: loudness target clamped, first-run flag kept on a bad file

- **A hand-edited loudness target outside the 0 to -70 LUFS range is now clamped on load.** (3D_E-0823)

- **An upgrader whose settings.json was unreadable no longer sees the first-run wizard again; the old welcome flag is still honoured.** (3D_E-0823)

### 2026-11-01 Security — Saved formula graphs are checked on load

- **Loading a formula graph now rejects a connection that points at a missing node or port, and raises the port and connection counters above every loaded id.** (3D_E-0833)

### 2026-11-01 Fixed — Motion matching respects NO_ENTRY and the database sample rate

- **A search with no tag filter could land on frames marked NO_ENTRY. They are now skipped on every path.** (3D_E-0830)

- **The matcher assumed 30 frames per second; it now uses the rate the database was built with.** (3D_E-0830)

### 2026-11-01 Fixed — Grab highlight and grab now agree

- **Looking at an object highlighted it by distance only, and grabbing checked type only. Both now use one rule: a grab-type object within its grab distance.** (3D_E-0830)

### 2026-11-01 Fixed — Dynamic GI no longer reads a stale cache on low quality

- **On low quality the scene shader could still read the dynamic GI cache while the update pass was switched off. Both now share one rule.** (3D_E-0825)

### 2026-11-01 Fixed — The launch sweep finds the audit's trend snapshots

- **scripts/final_launch_sweep.sh looked for trend snapshots in docs/ while the audit writes them beside its report, so the default sweep always stopped with "found none".** (3D_E-0850)

### 2026-11-01 Fixed — File, New starts from an empty scene

- **File, New now stops the old scene's music and clears its terrain and foliage, so the next Save no longer writes them into the new scene.** (3D_E-0835)

### 2026-11-01 Fixed — The Sprite Atlas and Tilemap panels can be opened from the View menu

- **The Sprite Atlas and Tilemap panels were built but had no way to open them. The View menu now has an entry for each.** (3D_E-0835)

### 2026-11-01 Fixed — Settings, Welcome, the update dialog and the script editor show in fullscreen viewport

- **Opening Settings or Welcome from the menu, or an update in progress, no longer stays invisible while the viewport is fullscreen.** (3D_E-0835)

### 2026-11-01 Fixed — Undoing a gizmo drag returns to the true starting position

- **Undo after a gizmo drag now restores the exact starting transform, not the position after the first frame of the drag.** (3D_E-0835)

### 2026-11-01 Fixed — Subtitle line breaks no longer split a letter

- **A long subtitle word, or a cut-off last line, is no longer broken in the middle of a multi-byte letter such as Greek or Hebrew.** (3D_E-0843)

### 2026-11-01 Fixed — The material preview leaves the depth test as it found it

- **Drawing the material preview no longer leaves depth testing switched on for whatever draws next.** (3D_E-0835)

### 2026-11-01 Fixed — A script action that schedules another action no longer reads freed memory

- **A per-frame script callback that schedules a new latent action no longer touches a list that was just moved in memory.** (3D_E-0841)

### 2026-11-01 Fixed — Saving a scene in the editor keeps its music

- **Save and Save As no longer drop a scene's music settings** (3D_E-0835)
  The editor loaded the music block and then forgot it, so the next save removed it from the file.

### 2026-11-01 Fixed — Editor undo, dirty tracking and failed saves

- **Ctrl+G in the Hierarchy panel and Paste Transform can now be undone, and they mark the scene as changed.** (3D_E-0835)

- **The first-run wizard replacing the scene now clears the undo history, so Ctrl+Z cannot act on the old scene.** (3D_E-0835)

- **Ctrl+Z while typing in a text field no longer also undoes a scene change.** (3D_E-0835)

- **A failed Save no longer blocks later quit requests, and a failed Save As keeps the previous file path and scene name.** (3D_E-0835)

### 2026-11-01 Fixed — Null animation clip and large cloth grids

- **Adding a null clip to a skeleton animator is ignored instead of crashing later when a clip is played by name.** (3D_E-0831)

- **The cloth backend choice counts particles in 64 bits, so a very large grid no longer wraps to zero and picks the CPU.** (3D_E-0829)

### 2026-11-01 Fixed — Reparenting an entity spawned during an update

- **Reparenting an entity that was spawned during an update, and not yet attached, is now refused instead of crashing.** (3D_E-0839)

### 2026-11-01 Fixed — Duplicating an entity next to a very long numbered name

- **Duplicating an entity no longer throws when a sibling is named like Cube (99999999999).** (3D_E-0835)

### 2026-11-01 Security — Colour-grading LUT files and glTF skin attributes

- **A .cube LUT file with a bare TITLE or LUT_3D_SIZE line no longer throws, and an unquoted title no longer keeps a Windows line ending.** (3D_E-0844)

- **A glTF file whose JOINTS_0 or WEIGHTS_0 names a missing accessor no longer reads past the accessor list.** (3D_E-0844)

### 2026-11-01 Security — Sprite atlas with a wrongly typed field

- **A sprite atlas file with a wrongly typed field, such as a string where a number belongs, now fails to load cleanly instead of throwing.** (3D_E-0827)

### 2026-11-01 Fixed — Settings file with a wrongly typed value

- **A hand-edited settings file with a wrongly typed value, or a root that is not an object, no longer throws out of the load. The engine uses defaults and leaves the file in place.** (3D_E-0823)

### 2026-11-01 Fixed — First-run wizard applies the template you picked

- **The first-run wizard now applies the template you chose even when some templates are hidden for missing assets; before, it could apply a different one** (3D_E-0836)

### 2026-11-01 Fixed — Undo of a wall opening after the wall is deleted

- **Undoing or redoing a door or window cut no longer touches freed memory if the wall was deleted in between; it now does nothing** (3D_E-0838)

### 2026-11-01 Fixed — Audit web page finds its reports

- **The audit tool's web page now reads reports from the folder set in the audit config instead of docs/, where nothing is written any more** (3D_E-0846)

### 2026-11-01 Fixed — Non-looping ping-pong sprite clips stop

- **A sprite clip set to ping-pong without looping now stops when it is back on its first frame instead of playing forever** (3D_E-0831)

### 2026-11-01 Fixed — GPU cloth damping setting

- **Setting damping on the GPU cloth simulator now updates its reported configuration and clamps to 0 to 1 like the CPU version** (3D_E-0829)

### 2026-11-01 Fixed — Default HUD slots on screen

- **The notification stack and interaction-prompt slot of the default HUD now sit inside the screen instead of off the right and bottom edges** (3D_E-0843)

### 2026-11-01 Fixed — Formula node factory only offers usable functions

- **The formula node factory no longer lists tan, asin, acos, atan and log2, which the expression layer rejects and which would throw on conversion** (3D_E-0833)

### 2026-11-01 Fixed — Formula graph with a shared input

- **A formula graph where one node feeds two inputs (such as x + x) now converts to an expression instead of failing** (3D_E-0833)

### 2026-11-01 Fixed — Stale scene pointer after a frame

- **The renderer no longer keeps a pointer to the last frame's scene data outside TAA mode, so nothing can read it after the scene changes** (3D_E-0825)

### 2026-11-01 Fixed — Render targets follow window resize

- **The contact-shadow and previous-frame-normal buffers now resize with the window instead of staying at their startup size** (3D_E-0825)

### 2026-11-01 Fixed — Cubemap skybox loading

- **Cubemap faces that are grey or grey-plus-alpha no longer make the loader read past the image buffer, and a face whose size differs from the first is rejected** (3D_E-0825)

### 2026-11-01 Security — Hostile scene and model files are refused in more places

- **A scene file can no longer point a particle texture at any file on disk** (3D_E-0844)
  Particle texture paths now pass the check material textures use. That check now behaves the same on Linux and Windows, including drive prefixes and backslash paths.

- **A glTF model whose offsets or element count overflow is now refused** (3D_E-0844)
  Such a file used to pass the bounds check, then load a bogus mesh or crash the loader.

- **A scene file can no longer force a huge allocation through a colour gradient or a built-in shape** (3D_E-0838)
  Gradients stop at 65536 stops, matching animation curves. Built-in sphere, cone and cylinder keys accept 1 to 1024 segments; anything else gets the default shape.

### 2026-10-31 Fixed — The water inspector's reflection mode and refraction switch now work

- **Reflection mode and the refraction switch now change the water, per surface** (3D_E-0814). Water that does not need a scene re-render no longer pays for one. Cubemap reflects the sky only; its old description of a dynamic cubemap described something never built.

### 2026-10-31 Added — A per-frame timing log, so one slow frame can be seen

- **`--frame-log=PATH` writes every frame's timings in the format the shared frameledger tool reads** (3D_E-0786). `--profile-log` averages each second, which cannot show a single slow frame. The first run file meets the format under frameledger 0.1.0's `check`, with no rows dropped, and its `report` named a 410.386 ms frame.
- The GPU timer now also times each whole frame, so GPU work outside any named pass shows up.
- `frameledger.h` 0.1.0 is vendored in `external/frameledger/`; a new test compiles it as C++17 with warnings as errors.
- The build records its commit, build type and whether the tree had uncommitted changes. Only one small generated file rebuilds when those change.

### 2026-10-31 Fixed — The Windows test script copies the files newer tests read

- **`scripts/wintest.sh` now stages `engine/`, `external/smaa`, `CMakeLists.txt` and `VERSION`.** Five tests failed on the Windows box only because those files were missing. The run is now 3966 passed, 9 skipped, 0 failed on the GTX 1050.

### 2026-10-31 Changed — Grass thins out around logs, stumps, rocks and plants so they can be seen

- **Each ground prop in the meadow now has a clearing shaped to it, built once when the scene loads** (3D_E-0810)

### 2026-10-31 Changed — The local push check matches GitHub's tools and shares the machine

- **Workflow lint runs in the Ubuntu container with GitHub's shellcheck and pinned actionlint; a gitleaks version other than the workflow's pin makes the run partial**

- **The check uses half the CPU threads by default and runs at low priority** (3D_E-0815)

### 2026-10-31 Fixed — One sun scale: objects in the meadow are lit as strongly as the grass

Logs, rocks, plants and lily pads received about a third of the sun, which left them dark and blue-grey. Other scenes change very little.

- **Every surface shader now uses one sun scale, and the meadow sun was raised to suit** (3D_E-0808)

- **The fallen log shows brown bark instead of a near-black shape** (3D_E-0811)

- **Workaround: meadow ground roughness is lifted half way to fully rough, set by eye, because the ground glinted through the grass under the stronger sun; cause not yet found** (3D_E-0816)

### 2026-10-31 Changed — Pond water lilies are flat, notched pads with real flowers (3D_E-0804)

- The pond's lotus clusters stood up to 0.43 m high and looked like heaped lettuce with pink shards. New clusters lie flat on the water: round pads with a notch, veins, a curled rim and a visible edge, plus layered flowers and closed buds.
- `tools/asset_prep/make_water_lilies.py` builds them in headless Blender from fixed seeds. They are the project's own work, so the CC-BY attribution for the lotus packs is gone from `ASSET_LICENSES.md` and `THIRD_PARTY_NOTICES.md`, and the two scripts that prepared those packs are removed.

### 2026-10-27 Fixed — Code-review sweep: texture over-reads, tween loops, cubic morph weights

- Grey+alpha PNGs no longer over-read on upload (now expanded to RGBA);
  odd-width 1-channel raw uploads no longer shear.
- `atomic_write` reports open/write failures as `TempWriteFailed` and
  fsync failures as `FsyncFailed` (they were swapped).
- Looping tweens fire `onLoop` once per wrap (it fired every frame after
  the first) and fire the events actually crossed on a wrap.
- CUBICSPLINE morph-weight animations sample values, not in-tangents.
- Replacing the playing sprite clip with a shorter one no longer reads
  past its frames.
- Per-frame allocations removed from cloth self-collision queries
  (`SpatialHash`), the CPU profiler's frame buffer and the scripting
  OnUpdate "Tick" pin.

### 2026-10-26 Added — Birch trees are back in the meadow (3D_E-0812)

Birch was left out because its leaves rendered as bark. Its texture
sheet holds leaves in two corners and bark in the other two. The
upside-down glTF textures fixed in 3D_E-0803 put the leaves on the
bark. One birch variant now grows among the meadow's field trees.

### 2026-10-26 Fixed — Trees mirrored in the pond are no longer blocky (3D_E-0805)

The water's reflection image was always a quarter of the render size,
with no edge smoothing. Mirrored leaf edges became coarse stair-steps.
The water inspector's "Reflection Resolution" setting existed, but
nothing read it. The water pass now sizes the reflection from that
setting, and the meadow pond uses half resolution. The slider's label
read "0%" or "1%"; it now shows the fraction. Test:
`tests/test_water_reflection_size.cpp`.

### 2026-10-26 Fixed — glTF models sample their textures the right way up (3D_E-0803)

Every glTF model sampled its textures upside down. The engine flips each
image on load, so its texture origin is the bottom-left. glTF's is the
top-left, and the loader never converted. A model whose UVs sit in the
middle of its image looked right by luck. Three of the meadow's six moss
rocks use the top third of a shared atlas. They sampled its empty bottom
third instead and rendered as glossy blue-white foil. The loader now
stores `v` as `1 - v`. Test: `tests/test_gltf_texcoord_origin.cpp`.

### 2026-10-26 Fixed — The physics walker meets the scene as it is now (3D_E-0796)

The physics walker's collision boxes for props and tree trunks were
built once at start-up. After opening another scene, or adding, moving
or deleting a blocking prop in the editor, it still bumped into what was
gone and walked through what was new. The boxes are now rebuilt the
frame after such a change settles. A drag rebuilds once, when you let go.

### 2026-10-26 Fixed — The profile log's frame time is that second's own frames (3D_E-0786)

`--profile-log` wrote each second's frame time as an average of the
profiler's 300-frame rolling average, so a stutter was smoothed across
five seconds. It is now the mean of the frame times inside that second,
counted over the same frames as the FPS column. A second of 50 fast
frames and one half-second freeze reads 19.608 ms, not 31.126.

### 2026-10-26 Added — Save pictures from camera spots listed in a file (3D_E-0801)

`vestige --stills FILE` saves one picture for each camera spot in FILE,
then exits. Each line reads `name x y z yaw pitch`. Write the height as
`~1.7` to put the eye 1.7 m above the ground at that spot. Pictures go
to `Testing/visual_tests/run_<time>/`, each with a diagnostic report.
A bad file is refused at launch, with the line number of the problem.

### 2026-10-24 Fixed — The profile log's FPS shows a stutter (3D_E-0800)

`--profile-log` wrote each second's FPS as the average of every frame's
own FPS. One long frame among fast ones barely moved that average: a
second of 50 fast frames and one half-second freeze read 98.1 FPS when it
really ran 51 frames. The column is now frames divided by the seconds
they took, so `tools/fps_floor.py` sees that second fail.

### 2026-10-24 Fixed — The HDRI sky keeps the sun's brightness (3D_E-0772)

Loading an HDRI sky capped every pixel at 50. The meadow's sun peaks near
60,000, so it came out no brighter than the clouds around it. The sky you
see now keeps the full brightness. The lighting the sky gives the scene
is still capped at 50: the sun light already lights the scene, and would
otherwise count twice.

### 2026-10-24 Fixed — Settings sidebar highlights stay in their row at a larger interface scale (3D_E-0785)

At 1.5x or 2.0x interface scale, the hover highlight behind a Settings
category reached into the category below. The highlight now keeps its
row's height at every scale.

### 2026-10-24 Fixed — Tab moves down the Display settings, not up (3D_E-0784)

In Settings > Display, Tab went to the last option first and moved
upwards. It now starts at Quality preset and moves down, as on the other
settings pages.

### 2026-10-24 Fixed — Light edits can be undone (3D_E-0783)

Changing a light's direction, colour, brightness, range, cone or shadow
setting in the inspector left no History step, so Undo skipped it. Each
edit to a directional, point or spot light now records one step.

### 2026-10-24 Fixed — The physics walk follows ground you reshape in the editor (3D_E-0780)

After you sculpted, flattened or undid a terrain edit, the physics walk
still followed the old ground. Its collision surface was built once, at
start-up. It is now rebuilt once your edit settles: the frame after a
brush stroke ends, an undo or a panel change.

### 2026-10-24 Fixed — The physics walker no longer passes through the meadow's rocks, logs and trees (3D_E-0779)

With the physics walk on, the player walked through every rock, log and
tree trunk in the meadow. Its solid bodies were made at start-up, before
the meadow placed those objects. They are now made afterwards, and the
tree trunks are included, at the size the older walker already used.

### 2026-10-24 Fixed — Stretch, shear and bend changes reach a GPU cloth (3D_E-0778)

Changing a cloth's stretch, shear or bend compliance while it ran on the
graphics card did nothing; only the processor version took the new
value. The GPU now applies it on the next step, and clamps a negative
value to zero as the processor version does. A test checks that a value
set at run time drapes the same as one set when the cloth was built.

### 2026-10-24 Fixed — Resetting a GPU cloth keeps it on its hooks (3D_E-0777)

Reset Simulation on a cloth simulated on the graphics card dropped every
pin, so the cloth fell. The processor version kept them. Both now keep
each pin at its latest position and put the rest of the cloth back at
rest. A CPU/GPU parity test pins this.

### 2026-10-24 Fixed — A new lamp is bright enough to see, and lights have a Brightness slider (3D_E-0765)

A point light added from Create > Lights lit nothing visible in daylight.
It was created at brightness 1.0 against the meadow sun's 1.15, and the
inspector's colour picker could not go above 1.0. New point lights now
start at brightness 3. The point, spot and directional light inspectors
show Color and Brightness separately; Brightness goes up to 50. Advanced
Colors edits (ambient, specular) no longer revert on the next frame.
Grass and terrain still ignore point and spot lights (3D_E-0793).

### 2026-10-22 Fixed — The Script Editor canvas draws in full (3D_E-0761)

The Script Editor's node canvas showed its grid only in a strip at the
top-left, and templates could appear to load no nodes. The node-editor
library (imgui-node-editor) clipped the canvas to the wrong area; it is
now on v0.9.4, which fixes this upstream. The grid fills the canvas and
template nodes show.

### 2026-10-20 Fixed — Dragging the gizmo no longer loses the selection (3D_E-0764)

A quick drag that started on the move gizmo also ran a box selection,
which could select a picking value that belongs to no object. The
Inspector then showed "Selected entity not found" and Duplicate had
nothing to copy. The drag now stays a move, and picks keep only real
objects.

### 2026-10-20 Added — Player Settings: Audio, Controls and Accessibility pages (3D_E-0759)

The game's Settings screen now switches pages when a category is
clicked or chosen with the keyboard. Audio has the six volume sliders
and headphone 3D sound. Controls has mouse sensitivity, invert mouse
look and the two stick dead zones; changing keys comes later
(3D_E-0781). Accessibility has interface scale, contrast, motion,
subtitles, colour vision, photosensitive mode and the fog and lighting
switches. Gameplay is hidden until a game defines an option. The new
text is translated into every shipped language as a draft.

### 2026-10-20 Fixed — No more phantom "Change Material property" undo steps (3D_E-0766)

Editing a transform field, or typing in the Save dialog, no longer adds
material steps to History. Only an edit inside the material controls
does.

### 2026-10-20 Fixed — The physics walk (P) no longer falls through the meadow (3D_E-0757)

Jolt's only ground was a flat box at height 0, metres below the meadow,
so the physics walker sank through the terrain. The terrain now gets a
Jolt height-field collider matching its shape. Rocks and logs still have
no physics collider (3D_E-0779).

### 2026-10-20 Fixed — Launch options say what they do (3D_E-0769)

`--editor` now also undoes `--player`'s game menus. `--isolate-feature`
refuses an empty or unknown name, and `--help` lists all eight names
from the same list the parser checks. Naming a startup scene twice
(`--scene` or `--bake-acoustics`) is an error instead of the last one
silently winning.

### 2026-10-19 Added — Volumetric fog and God rays can be switched off in Settings (3D_E-0767)

Help > Settings > Accessibility has two new checkboxes after Fog
intensity: Volumetric fog and God rays. Before, only editing
settings.json could turn them off. The God rays hint says to untick
Volumetric fog at the High and Ultra presets, because the screen-space
light shafts run only while the volumetric pass is off.

### 2026-10-15 Fixed — Local CI's Windows tests no longer hang under Wine (3D_E-0768)

scripts/local-ci.sh gave its Windows test stage xvfb-run's default
screen, which is 8-bit and offers no RGB GL visual. Wine then hung while
GLFW started, before the first test ran, and the push never finished.
The screen is now 1280x1024 at 24-bit.

### 2026-10-13 Added — The meadow has sound: wind, birdsong and insects (3D_E-0036)

Three looping CC0 field recordings from Freesound now play across the
whole meadow as ambient zones: wind in the grass, birdsong and insects.
Birds fall silent at night; insects play by day and at dusk. The
birdsong is a song thrush: the first birdsong recording carried a steady
hiss. Sources and licences are in ASSET_LICENSES.md.

### 2026-10-12 Fixed — The pause menu no longer shows through Settings, and its captions are centred (3D_E-0760)

The Settings panel was slightly see-through, so the pause menu's title
and buttons showed faintly behind it; it is now opaque. The PAUSED and
INPUT SUSPENDED captions and the pause headline were placed for guessed
text widths and sat off to the left; they are now centred from the
measured text. Locked by SettingsModalPanelIsOpaque and
PauseMenuCaptionsCentreOnTheScreen.

### 2026-10-12 Fixed — The chosen language survives a restart; the Audio panel opens; the Fog panel's settings hint is true (3D_E-0756, 3D_E-0758, 3D_E-0762)

- **A player's chosen language now stays chosen after a restart.** (3D_E-0756)
  The saved language was applied at start-up and then reset to English
  when the language service started. It is now kept. Locked by
  LanguageSetBeforeInitializeSurvivesIt in tests/test_localization_service.cpp.

- **View > Audio opens the editor's Audio panel.** (3D_E-0758)
  The panel for the mixer, sound sources and ambient zones existed, but
  no menu could open it. It is now listed in the View menu under Fog.

- **The Fog panel no longer sends you to switches that are not in Settings.** (3D_E-0762)
  Its Volumetric tab said the volumetric and god-ray switches were in
  Settings > Accessibility. No menu sets them; the hint now names the
  settings.json section that does.

### 2026-10-12 Changed — Local CI runs its Debug and Release halves side by side when little needs rebuilding (3D_E-0718)

scripts/local-ci.sh now runs Debug + audit and Release + Windows as two
lanes at once when a dry run shows every build tree needs at most 40
steps and at least 12 GB of memory is free. Otherwise it keeps the old
order. Each lane's log prints whole, and a lane that stops early counts
as a failed stage. VESTIGE_CI_PARALLEL=0 forces the old order.

### 2026-10-12 Fixed — A release's GitHub page lists its changes (3D_E-0755)

A new release's page showed only GitHub's "Full Changelog" link and a
bare "vX.Y.Z" title. The publish step in release.yml now takes the notes
from the release tag's annotation, which holds the CHANGELOG section,
and names the release "X.Y.Z — Theme" from its Theme line. A tag with
no annotation or no Theme line now fails the publish, so the release
stays a private draft.

### 2026-10-12 Changed — Physics library updated to Jolt 5.6.0 (3D_E-0671)

The physics engine Vestige uses moved from version 5.3.0 to 5.6.0.
Upstream says it is faster and uses less memory. That is not yet
measured in Vestige.

- **Objects and the walking character may move slightly differently.** Jolt 5.6.0 changed how friction is worked out. It also stops the character speeding up when it slides along a low wall, and it fully respects the character's padding. No test covers sliding or tumbling objects, so the friction change is untested here.
- **Jolt's new compute backends are switched off.** The engine uses none of them. The graphics ones would add Vulkan and DirectX build requirements.

## [0.1.76] - 2026-10-12

**Theme:** Menus, sound and a meadow with trees

### 2026-10-12 Fixed — The downloaded meadow has its trees (3D_E-0754)

The Linux and Windows downloads showed the meadow with no trees, pond
plants, shrubs, rocks or logs: those models lived only on the
maintainer's machine, so release builds never got them.

- **The meadow's models now ship in `assets/models/nature/gameready/`.** Pine, fir and maple trees and lotus plants (CC-BY 4.0, credited in `ASSET_LICENSES.md` and `THIRD_PARTY_NOTICES.md`), and Poly Haven plants, rocks and logs (CC0). A run with no local model overrides loads all nine tree species.

### 2026-10-10 Fixed — A sleeping cloth follows its pins (3D_E-0753)

Once a cloth had settled and gone to sleep, moving, adding or removing
a pin moved only that pin; the rest of the cloth stayed frozen until a
gust woke it.

- **Any pin edit (pinParticle, unpinParticle, setPinPosition) now wakes the cloth, on both the processor and graphics-card cloth.** Locked by Cl10_PinEditWakesASleepingCloth in tests/test_cloth_cpu_gpu_parity.cpp.

### 2026-10-08 Added — GPU cloth settles like CPU cloth (Cl10)

The graphics-card cloth gained the three settle-down features the
processor cloth already had. Each matches the CPU cloth to well under
1 % in tests/test_cloth_cpu_gpu_parity.cpp.

- **Rest-pose blending**
  A cloth hanging from tethers drifts back toward its rest shape in
  calm air, inside cloth_velocity.comp.glsl.

- **Sleep**
  A settled cloth goes to sleep and skips all GPU work until the wind
  returns. The GPU sums the kinetic energy (new
  cloth_velocity_stats.comp.glsl); the CPU reads back one value and
  decides.

- **Adaptive damping**
  Opt-in, as on the CPU. Now on IClothSolverBackend with isSleeping().

### 2026-10-08 Fixed — Graphics-card cloth hangs and falls like the processor cloth (Cl10, 3D_E-0752)

The GPU cloth carried its velocity forward instead of working it out
from how far each point moved, so gravity the constraints should have
cancelled kept pulling it down: a draped cloth sagged about 0.67 m where
the CPU cloth sags 0.18 m, and released cloth dropped too fast.

- **New end-of-substep velocity pass (cloth_velocity.comp.glsl) recovers velocity as the CPU does; the two now agree within 0.5 % of the cloth's size.** (Cl10)

- **Pinning or unpinning GPU cloth on the SIMPLE or APPROXIMATE wind tier no longer snaps it back to an older shape.** (3D_E-0752)

### 2026-10-02 Added — Graphics settings for players (3D_E-0035)

The game's Settings screen now has graphics options: a quality preset
(Low, Medium, High, Ultra) plus render scale, anti-aliasing, ambient
occlusion, bloom, volumetric fog, four detail levels, vertical sync and
window mode. Changes show at once. Apply keeps them, and Revert or
closing Settings undoes them. A hand-tuned "Custom" setup now survives a
restart. Sliders and lists also respond to the Left and Right keys.
Older settings files upgrade by themselves.

### 2026-10-02 Fixed — Menu text sits where it belongs (3D_E-0748, 3D_E-0749)

Words on buttons, dropdowns, checkboxes, sliders and key-binding rows
are now centred in their boxes instead of hanging off the bottom, and
the small key hints (Esc, F5) are readable, including on the gold
button. When Settings opens over the pause menu, the pause menu's
words no longer show on top of it.

### 2026-10-02 Fixed — The game's menus show, and work with the mouse (3D_E-0746, 3D_E-0747)

The in-game menus and heads-up display were never drawn: the graphics
card skipped them as hidden back faces. They now appear. Menus also
answer the mouse now: buttons click, checkboxes tick, sliders drag and
dropdowns open and pick. The cursor shows while a menu is open, and
disabled buttons stay inert. A new `--player` launch option plays the
scene as a game would, with Esc opening the pause menu.

### 2026-10-02 Changed — Meadow sky has clouds, and the sun matches it (part of 3D_E-0034)

The meadow's clear, hazy sky photo is replaced with Poly Haven's
Kloofendal 48d Partly Cloudy (CC0). The sun now points where the sun
is in the photo, so shadows agree with the sky. Colour grading and
water tuning are still to come.

### 2026-10-02 Added — The interface comes in French, German, Spanish, Italian and Brazilian Portuguese (3D_E-0024)

The main, pause and settings menus, the on-screen prompts, the frame
counter, sliders and the framing of captions now follow the chosen
language, and changing the language updates the screen that is open.
Five languages are new and Greek, Hebrew and Latin are complete.
Accented letters (é, ü, ñ, ç, ã) and dashes now display instead of a
question mark. The translations were written by Claude and are listed
in docs/localization/review.md for a native speaker to check.

### 2026-10-02 Fixed — Switching menu screens no longer leaves the keyboard on a vanished button (3D_E-0745)

After moving through a menu with the keyboard and switching screens,
the next key press could act on a button that no longer existed. The
selection is now cleared whenever a screen is replaced.

### 2026-10-02 Fixed — Menus show the real version and no invented session details (3D_E-0744)

The main and pause menus showed a wrong version number (0.6.2) and
made-up details about a last visit, a save slot and times. They now
show the real version and leave those details out until there is a
save system to supply them.

### 2026-10-02 Added — 360-degree recordings stay in place as you look around (3D_E-S0099)

A 4-channel ambisonic recording, such as a forest or a cathedral
captured in all directions, plays as a soundfield fixed in the world:
turn your head and the sounds stay where they are, through headphones
or speakers.

### 2026-10-02 Fixed — Surround and 360-degree sound files play correctly instead of as noise (3D_E-0743)

Sound files with more than two channels were treated as stereo and
played as noise. 5.1 and 7.1 files now play as surround, 4-channel
files as 360-degree (ambisonic) sound, and a layout the engine cannot
play is refused with a message naming the ones it can.

### 2026-10-02 Added — Editor: place sound emitters and preview their sound (3D_E-S0022)

The Audio panel's Sources tab has an Add sound emitter button, which
puts a new sound source in the scene to position like any object, and
a Preview button on each source that plays its clip once so you can
hear it while editing. Stop preview ends it, and never cuts off a
different sound that has since taken over the same playback channel.

### 2026-10-02 Added — Scripts can play a spoken line, with its caption (3D_E-S0021)

A new Play Dialogue scripting node plays a voice clip as a spoken line:
heard the same wherever the listener stands, never cut off to make
room for other sounds, shown with its caption when one is written for
the clip, and with the music lowered while it plays. Moving a
character's mouth in time with the words is a separate, larger piece
of work, recorded as 3D_E-0741.

### 2026-10-02 Fixed — Music ducks under every voice line, not only under scene sound sources (3D_E-0742)

The music dips while someone speaks, but the engine only noticed
speech coming from sound sources placed in the scene. A line played by
a script, and any other sound started directly, left the music at full
volume. The engine now checks every sound that is playing.

### 2026-10-02 Added — Scripts can drive the adaptive music (3D_E-S0018)

The layered music could already blend from calm to combat, but nothing
in a game could tell it to. Two new visual-scripting nodes do: Set
Music Intensity moves the music between its calm and intense layers
(and can fade it toward silence), and Play Music Stinger plays a
short musical accent over it after an optional delay.

### 2026-10-02 Added — Ambient zones play background sound that fades with distance and time of day (3D_E-S0016)

A scene can now hold ambient zones: places with a looping background
sound, such as wind, a stream or night insects, and optional random
calls, such as a bird or a creak, scattered inside them. The sound
fades in as you walk closer, a stronger zone of higher priority can
drown out a weaker one, and each zone can be limited to dawn, day,
dusk or night. Zones are placed and edited in the editor's Audio
panel and saved with the scene. The panel also sets the time of day
and how fast it runs. Zones used to exist only as an editor draft
that was neither saved nor heard.

### 2026-10-02 Fixed — Music that briefly runs dry no longer falls silent for good (3D_E-0740)

If a music layer's stream ran dry for a moment, the engine's clean-up
could treat its playback channel as finished: it threw away the audio
queued on it and handed the channel to the next sound effect. The
music then stayed silent until the layer was restarted. The clean-up
now only reclaims channels the engine started itself, so the music
player keeps its channel and resumes.

### 2026-10-02 Fixed — A sound cut off to make room no longer takes over the sound that replaced it (3D_E-0739)

When too many sounds played at once, the engine stopped a quieter one
and gave its playback channel to the new sound. A scene's auto-play
sound that was cut off this way kept steering that channel, moving
the new sound to its own position and setting its volume. Each
playback now carries a ticket that never repeats, and a sound only
steers a channel whose ticket is still its own. A looping auto-play
sound that is cut off starts again when a channel frees up.

### 2026-10-02 Fixed — Auto-play sounds play once, and background sounds set to loop do loop (3D_E-0738)

A sound set to play automatically when a scene opens restarted every
time it finished, for as long as the scene was open. It now plays
once. Unticking and re-ticking Auto Play in the editor plays it
again. A non-positional sound set to loop played only once; it now
loops.

### 2026-10-02 Added — Formula Workbench: fit a cheap formula to a different, expensive one (3D_E-S0004)

The Workbench's reference tests could only check that a formula
recovers its own constants. A test may now name a second formula as
the curve to match, so a fast approximation can be fitted against
the exact formula it replaces and its error checked. A test that
names a formula the library lacks, or a variable nothing sets, now
reports a failure instead of stopping the run with an error.

### 2026-10-01 Fixed — The engine is told when a scene opens or is replaced (3D_E-0730)

Opening a scene, starting a new one, applying a template or loading the demo never told the engine's systems that the scene had changed. So 2D physics never gave anything a body in the running app, and nothing tidied up after the old scene. Every way of replacing a scene now sends a notice before the old contents go and another once the new ones are in place, and each system reacts to both. The old rule that switched systems off when a scene lacked certain objects is gone, so every system keeps running whatever the scene holds.

### 2026-09-30 Fixed — Indoor lighting in the Tabernacle is sampled where it should be, with the sun's shadows (3D_E-0735, 3D_E-0731)

The soft, bounced light in the Tabernacle scene is worked out from sample points spread through the courtyard and tent. Two faults made it wrong. Every sample point was really looking out from the camera, so the whole scene got one flat colour of bounced light. And the samples ignored the sun's shadows, so the inside of the tent was treated as if it stood in full sun. Each point now sees its own surroundings with shadows in place: the tent interior is darker and takes its warm colour from the lamp, and the courtyard looks as it did.

### 2026-09-30 Changed — Releases go out when they are ready (3D_E-0734)

Vestige no longer publishes a test version every Wednesday. A new version is released when there are fixes or features worth having, and it becomes the latest download as soon as every file for it has been built and signed.

### 2026-09-30 Fixed — The title bar shows the real version (3D_E-0733)

The window title and the first line of the log said "v0.5.0", a number the project never had. Both now show the version the build really is: the release number on a released build, and the project's base version on a build made from source.

### 2026-09-30 Changed — Reeds grow right up to the pond's edge (3D_E-0702)

The meadow grass used to stop in a circle a little way back from the pond, leaving a bare strip of mud wherever the shore curved inward. The grass now follows the real waterline, and the blades nearest the water grow about half as tall again and stand more upright, like reeds, easing back into ordinary meadow grass a little way up the bank. Nothing grows under the water.

### 2026-09-29 Fixed — The engine's building blocks run in the real app (3D_E-0721)

Every engine system (weather and wind, audio following the camera, reverb, music, footsteps, UI toasts and more) had waited for a scene notice that is never sent, so none of them updated outside the tests. They now run from start-up. Measured cost: 0.05 ms a frame.

### 2026-09-29 Added — The editor can update itself and tells you what changed (part of 3D_E-0729)

After the first-run wizard, the editor asks once whether to check for new versions when it starts. *Help → Check for Updates* works either way, and Settings has an Updates tab. When a newer stable release exists, a window lists every CHANGELOG entry added since your version. Choose *Later*, *Skip this version* or *Update now*. The Linux AppImage and the Windows zip update in place and restart; the Linux tarball opens the download page. Every download is signed in the release pipeline and checked before anything is installed, and unsaved scene changes are offered for saving first. Updates work from the first release built with this change; earlier builds need one manual download.

### 2026-09-29 Fixed — Project rules can now be checked (3D_E-0688)

The 60 FPS rule names its measurement and a checker, `tools/fps_floor.py`. Audits file a report under `docs/audits/`. Workarounds carry a searchable `Workaround:` marker. A new test lists every shader function copied between files and fails when a copy drifts. The material preview now uses the scene's minimum roughness, so a perfectly smooth material keeps its highlight in the preview.

### 2026-09-29 Fixed — One slider drag in the inspector is one undo step (3D_E-0722)

Dragging a particle, water, rigid-body, cloth or emissive-light slider recorded one undo step per frame, so undoing a drag walked it back a frame at a time. The drag is now recorded once, when it ends, restoring the value from before it started. The unused `EditorCommand::canMergeWith` / `mergeWith` are removed; a command that overrode them must drop those methods.

### 2026-09-29 Removed — Unused ISystem::reportMetrics hook (3D_E-0723)

Nothing called it and no system overrode it; the system registry already times each system's update. A game system that declared it with `override` must drop that method.

### 2026-09-29 Fixed — Linked asset folders load again; --no-vsync works (3D_E-0726, 3D_E-0727)

- **The meadow's trees and props load again when their model folders are linked in from an asset library outside the project.** (3D_E-0726)
  The asset-path safety check now treats a folder linked from inside the
  asset folder as part of it; `..` still cannot climb out.

- **`--no-vsync` now actually uncaps the frame rate; the saved settings no longer switch vsync back on at startup.** (3D_E-0727)

### 2026-09-29 Fixed — Camera, collision and underwater fixes (3D_E-0724; part of 3D_E-0725)

- **The fly-mode camera no longer passes through the ground** (part of 3D_E-0725)
  It stops 0.15 m above the terrain under it, low enough for a rat's-eye
  view or a dive into the pond. Trees now block the camera (a trunk-sized
  box per tree).

- **Per-object "Blocks Movement" switch in the inspector** (part of 3D_E-0725)
  Decide which objects the camera and player collide with. The meadow
  turns it off for lily pads, lotus, bushes and shore plants. Not yet
  saved in scene files (same as "Casts Shadow").

- **Underwater is now murky, matching the pond seen from above** (3D_E-0724)
  The final image is tinted through the water column with the same
  absorption and colour the water surface uses.

- **GPU tests no longer crash when run after the input-binding tests**
  test_input_bindings.cpp shut down GLFW, and with it the shared test
  graphics context; it now shuts down only what it started.

### 2026-09-29 Fixed — The physics collider overlay can be switched on (3D_E-0640)

The editor's View menu has a new Physics Colliders item. It draws a
wireframe box around every physics body and a line for each joint,
hidden behind scene geometry like the other editor overlays. The
overlay code existed but nothing could turn it on, and it drew its lines
a second time without scene depth; it now only queues them for the
editor's own overlay pass.

### 2026-09-28 Changed — Local CI builds on GitHub's own system (3D_E-0719)

The pre-push check now runs its Linux builds, tests and code audit
inside an Ubuntu 24.04 container with the same compiler and tool
versions as GitHub's runner, from exactly the files git would push.
Before, it used this machine's newer tools, and on 2026-09-28 two changes
passed locally but failed on GitHub. The container reproduces that
failure. The check also got faster (about 400 s warm, from about 580 s)
and now covers GitHub's newest-CMake build too.

### 2026-09-28 Fixed — Readable engine error messages on Windows (3D_E-0717)

On Windows builds, some engine error messages came out as garbage
characters. Jolt Physics exported a setting that makes the Microsoft
C++ library keep a pointer to an error message instead of a copy, and
that pointer outlived the text. Jolt is now built with exceptions on,
so the setting is gone, and a configure-time check stops it coming back.

### 2026-09-28 Security — Secret scan no longer ignores a whole test file (3D_E-0712)

`.gitleaks.toml` excused all of `tools/audit/tests/test_findings.py`,
so a real secret added there later would have passed. It now excuses
only the exact strings `tier4_complexity`, `tier4_cognitive_complexity`
and `tier4_duplication`, anchored so they cannot match a key.

### 2026-09-26 Added — Every shader is compiled by the reference GLSL compiler in CI (3D_E-0638)

Shader code had no automatic checking beyond its version line, and
several real shader bugs were found only by hand. The test suite now
compiles all shaders with glslangValidator and fails on any error.

- **tools/shader_lint.py --glslang**
  Compiles every shader, taking its stage from the file name. A shader that fails to compile, or whose stage cannot be read from its name, fails the check.

- **Required in CI**
  The Linux CI job installs glslang-tools and configures with VESTIGE_REQUIRE_GLSLANG=ON, as does scripts/local-ci.sh, so the check cannot silently disappear.

### 2026-09-26 Fixed — SMAA is now the real SMAA (3D_E-0631)

Selecting SMAA anti-aliasing used home-made lookup tables and home-made
passes, so it was not SMAA. The mode now uses the reference SMAA 1x
code at the HIGH preset, including diagonal search and corner rounding.

- **Reference lookup tables**
  AreaTex and SearchTex are the upstream bytes, vendored in external/smaa (MIT). The search table was generated before but never read; the blend pass now reads it.

- **Reference shader code**
  The three SMAA passes copy the upstream functions unchanged. tests/test_smaa.cpp fails if a copy drifts from external/smaa/SMAA.hlsl.

- **HDR input**
  Edge detection compresses the linear HDR scene to [0,1] and gamma-encodes it first, as the reference requires gamma-space input. The blend itself stays in linear HDR.

### 2026-09-26 Added — Stutter-free demo videos: `--demo-capture` writes every frame at a fixed 1/30 s step (part of 3D_E-0696)

The first website video was choppy: about 3.5 new images per second.
Vestige drew 52-62 fps, but demoreel's screen capture of a GPU-heavy
OpenGL app on its private display kept only a few frames a second
(reported to demoreel). `--demo-capture DIR` flies the same path, steps
time by exactly 1/30 s per frame, and saves each frame as a PNG, so the
video is smooth however fast the machine renders. `Timer` gained a
fixed-step mode for this, and `FrameDiagnostics::savePng` writes one
frame without the diagnostic report. The re-cut website video has 30 of
30 unique frames in every second of camera movement.

### 2026-09-26 Added — Formula Workbench: quadratic soft-knee bloom template for DOOM_Ants

New `bloom_knee_quadratic` template, the bloom extract weight DOOM_Ants
carries in two shaders, so they can be one Workbench export. Threshold and
knee are inputs, so the exported GLSL takes them as parameters and a
caller can switch presets at runtime. Checked: the export compiles for
Vulkan with glslangValidator, included twice.

### 2026-09-26 Added — Hands-free camera fly-through for demo videos (part of 3D_E-0696)

`--demo-flythrough` flies the meadow camera along a built-in smooth path
with no input, then quits, so a demo video can be recorded on a virtual
display. There is no script file yet: the path is built in code next to
the meadow's visual-test viewpoints. Building it exposed a SplinePath bug,
fixed below.

- **Added: `--demo-flythrough` CLI flag and `DemoFlythrough` (eye and look-at splines, eased start and stop, ground clearance).** (part of 3D_E-0696)

- **Fixed: SplinePath's first and last segments swung tens of metres off the curve**
  The end segments reuse the end point as their outer neighbour, so the
  centripetal formula divided by a near-zero guard and the float weights
  stopped cancelling: a straight 60 m path measured 281 m. A mirrored
  phantom end point is used instead. Affects every SplinePath user.

### 2026-09-25 Changed — Dependency updates: GLM 1.0.3, OpenAL Soft 1.25.2, enkiTS v1.12, GoogleTest v1.18.0; GLFW held at 3.4 (3D_E-0673)

Four of the five surveyed bumps land. OpenAL Soft 1.25.2 fixes an
STL-hardening assertion in the reverb effect the engine uses. GLFW 3.5.1
is held back. It now unloads libXext at shutdown, and LeakSanitizer then
reports the memory libXext still held as leaked, which fails the Debug
test gate even though every test passes. The hold, its evidence and its
re-test trigger are in DEPENDENCY_STANDARDS.md §4, the project's
Breaking-Version Registry. The enkiTS CMake policy workaround is removed,
since v1.12 declares CMake 3.16. GLM and enkiTS are added to the audit
tool's CVE watch list.

### 2026-09-25 Fixed — Selecting an object no longer raises a Dear ImGui error; ImGuizmo updated to 1.10 (3D_E-0674)

The editor's move gizmo came from an ImGuizmo commit that passed a
hard-coded `true` where Dear ImGui 1.92.8 expects draw flags. ImGui
rejected the call with "Did you swap 'thickness' and 'flags'?" and the
gizmo's plane handles did not draw. ImGuizmo is now pinned to its latest
release tag, 1.10, which uses the new call order. The ImPlot pin is
unchanged; its written reason was false and now says why it stays past
v1.0 (a commit adapting it to the same ImGui change).

### 2026-09-25 Fixed — The editor's ground grid no longer shows through terrain and grass (3D_E-0699)

Debug lines were drawn into the editor's output image, whose depth
buffer never holds the scene's depth, so the grid drew over everything
as a dark striped band. `DebugDraw::flush` now takes the resolved scene
depth, and the line shader hides what the scene is in front of. The
grid still shows on flat floors. Covered by
`tests/test_debug_draw_occlusion.cpp`.

### 2026-09-25 Fixed — Saved scenes record the real engine version (3D_E-0683)

Scene files stamped `engine_version` "0.5.0", a version Vestige has never
been. They now record the version of the build that saved them. Release
builds stamp their tag's version via `-DVESTIGE_VERSION_STAMP`, and other
builds stamp `project(VERSION)`. The root `VERSION` file had drifted to
0.1.60. It is synced to 0.1.70 and now bumped by the release recipe.
Scenes still load by `format_version`; the stamp is informational.

### 2026-09-25 Fixed — Formula Workbench GLSL export can be included more than once (3D_E-0693)

The prelude and each generated function now sit in their own `#ifndef`
guard, so a shader may include `formulas.glsl` twice or mix it with
single-formula files without redefinition errors. Requested by the
DOOM_Ants path tracer (DOOM-0407).

## [0.1.75] - 2026-09-29

### 2026-09-21 Security — tinyexr raised to v1.0.13, taking two upstream memory-safety fixes (3D_E-0669)

EXR loading was pinned below two fixes upstream had already published: a double-free in `FreeEXRImage` when chunk decoding fails, and a heap-buffer-overflow in B44/B44A pixel decoding with mixed channel types. EXR parsing is reachable whenever an asset comes from outside the repository, so this was a real exposure rather than hygiene.

v1.0.13 is the top of the 1.x line and a patch-level move within the same API. v3.x was deliberately not taken: it restructures the API and must not ride along with a security patch (3D_E-0670 owns that migration).

A cold review located copies of both versions and diffed them rather than inferring: `LoadEXR`, `TINYEXR_SUCCESS` and `FreeEXRErrorMessage` are byte-identical, and the malloc/free ownership contract is unchanged, so the caller's `free()` stays correct. The new spectral-EXR and compiler-FP16 surface is inert here because nothing defines a `TINYEXR_*` macro. Full local CI green across all seven jobs.

The review left the decode internals unaudited and found that no test loads an EXR at all — filed as 3D_E-0686.
<fields>["ok", "category", "line"]

### 2026-09-21 Fixed — Bloom stopped responding to brightness (3D_E-0638)

The third of the four shader defects from the GLSL cold read, and the one
that says the most about why the others survived.

- **Bright lights and dim ones glowed the same amount** (3D_E-0638)
  `bloom_downsample.frag.glsl` squashed its bright-pass contribution through `contrib / (contrib + 1.0)`, which saturates: any luminance more than about 1 above the threshold produced the same contribution, so a lamp and a blazing highlight bloomed identically and bloom stopped responding to brightness altogether. The line was undocumented and contradicted the function's own description, which mentions only the rescale. Replaced with a standard quadratic knee (Unity's Bloom; Jimenez, CoD:AW SIGGRAPH 2014): nothing blooms below `threshold - knee`, the response ramps quadratically across the `2 * knee` band so a light fades in rather than popping as it crosses, and above the band it is linear in `luma - threshold` so brighter things bloom brighter. Expect HDR highlights to bloom considerably more than before; that difference is the defect being removed.

- **Added: a bloom test that checks the formula is right, not just that two copies agree** (3D_E-0638)
  The defect had a parity test over it the whole time and the test passed. The reason is worth recording: the CPU side of that test is a deliberate mirror of the shader, so it binds the two implementations to each other and says nothing about whether the shared formula is correct -- it agreed with the saturating version perfectly. A parity test is not a correctness test. The new `SoftThresholdScalesWithBrightness` asserts a property instead: contribution must rise strictly across three decades of brightness, and the gaps must widen rather than flatten, which is the specific signature of the old saturation. It also pins that the knee starts before the threshold and meets the linear response exactly at the top of its band, so a mis-scaled knee cannot pass. Proved red against the restored old formula before being kept.

### 2026-09-21 Fixed — Two shader defects from the GLSL cold read (3D_E-0638)

Two of the four defects the shaders-glsl review lane left open. Both were
found by hand because nothing statically analyses GLSL; that gap is the
rest of the item and is still open.

- **Terrain was about PI times brighter than every other surface** (3D_E-0638)
  `terrain.frag.glsl` shaded diffuse as `albedo * NdotL * lightColor` -- no `1/PI` normalisation and no `kD` split -- while shading specular with full Cook-Torrance GGX. So the two halves did not share an energy budget, and the ground sat on a different scale from every surface lit by `scene.frag.glsl`, which applies both. A comment directly above claimed the textured path "matches every other surface exactly"; that was true of the specular and false of the diffuse. Now `(kD * albedo / PI) * NdotL * lightColor`, with `kD = 1 - F` since ground is dielectric -- the same form `scene.frag.glsl` and `material_preview.frag.glsl` already use. The flat-colour fallback keeps its legacy Blinn-Phong specular untouched and takes the `1/PI` with `kD` at 1, because that path was equally over-bright. Expect terrain to render noticeably darker; the old brightness was the defect, but a scene tuned around it may want its light intensity revisited.

- **Water on the weak-hardware tier tilted instead of rippling** (3D_E-0638)
  The SIMPLE tier perturbed the world Z normal with `texNormal.z` -- the blue channel of a tangent-space normal map, which is ~1.0 for a flat normal. So it added a near-constant tilt across the whole surface and discarded the green channel, which is the one that actually encodes slope in that direction. Now uses `texNormal.y`, matching the FULL branch directly above, which perturbs X and Z with two different components of its distortion vector. Only the SIMPLE tier was affected, so this was invisible on hardware that selects FULL.

### 2026-09-21 Fixed — Controls settings and key rebinding now reach the game (3D_E-0628)

Three defects in one surface, all of which made the Controls tab a set of
widgets that changed nothing. Two halves were missing rather than one: the
settings had no consumer, and the action map the rebind system writes into
held no movement verbs for anything to read.

- **Mouse sensitivity, invert-Y and gamepad deadzones now actually do something** (3D_E-0628)
  The sliders were serialised, clamped and driven by live widgets while reaching no code: the controller read `ControllerConfig::mouseSensitivity` and Settings wrote `ControlsSettings::mouseSensitivity`, two different fields nothing connected. New `ControlsApplySink` + `applyControls` in `core/settings_apply.h`, with `ControllerControlsApplySink` wrapping the live `FirstPersonController`, following the same shape as the seven existing apply-sinks. `Engine` wires it into `SettingsEditor::ApplyTargets`, so `forceLiveApply()` also pushes persisted values in at boot rather than only on an edit. Invert-Y is new to `ControllerConfig` and applies to mouse look and the gamepad right stick alike. The single `gamepadDeadzone` splits into left and right to match the two values Settings already persisted, and `applyDeadzone` now clamps its own deadzone so a value of 1.0 cannot divide by zero on the path that does not go through `Settings::validate`.

- **Rebinding a movement key now changes how the game moves** (3D_E-0628)
  `InputManager::isActionDown` had no production callers at all, and the controller polled `isKeyDown(GLFW_KEY_W)` and friends at 14 sites, so every rebind was inert and non-QWERTY layouts got the wrong physical keys. The engine's `InputActionMap` also held only four F-key demo actions, so there was nothing to poll through even in principle. `Engine::initialize` now registers seven Movement actions as scancodes, so the physical keys survive a layout switch, and the controller reads all of them through `isActionDown`. The ids are shared constants named by both sides, because a controller polling an id nobody registered gets a permanent false and the key just stops working with nothing logged. There is deliberately no raw-key fallback: the controller builds its own default map at construction, so an embedder without an `Engine` still gets working WASD through the binding layer rather than around it.

- **A rebind is no longer discarded the moment it is made** (3D_E-0628)
  The rebind modal wrote the binding into the live map and then called `SettingsEditor::mutate` with an empty mutator. That left `m_pending == m_applied`, so Apply stayed greyed out -- and because the editor pushes `applyInputBindings` on every mutation, the stale wire list overwrote the new binding on that very call, not merely on the next settings edit as previously recorded. The panel now extracts the whole map into the pending Settings, which makes the editor dirty and the push idempotent. The unbind path had the same bug plus an ordering error, mutating before editing the map, and now persists after.

- **Added: an input-poll audit gate, so this cannot regress quietly** (3D_E-0628)
  `tools/input_poll_audit.py`, wired into ctest as `InputPollAudit`. It automates the two greps the input spec's accessibility section specifies, which that section deliberately left unwired because one of them failed by design until this item landed. That grep went from 14 hits to 0. Four fixtures pin that the audit can bite: two violations it must catch, one near-miss filename proving the exemption prefix is exact rather than swallowing any similarly-named file, and one genuinely exempt module it must pass -- a check that flagged everything would look identical to a correct one from the green side.

### 2026-09-21 Fixed — Editor work that was silently lost, a tool that measured nothing, and GPU cloth that ignored mass (3D_E-0630, 3D_E-0632, 3D_E-0639)

Five fixes from a review backlog, four of them things that failed quietly —
the kind where the app looks like it worked and the work is gone.

- **Cutting a door or window can be undone, and no longer loses work silently** (3D_E-0632)
  The cutout tool changed the wall in place with no undo entry. Because the editor decides whether a scene has unsaved changes by looking at the undo history, a cut door also left the scene marked as saved — so quitting discarded it with no warning.

- **Painted foliage density masks are saved with the scene** (3D_E-0632)
  A painted mask was held by the editor panel rather than by the scene, so it was silently discarded on every save. It now belongs to the scene's foliage data and is written and restored with it.

- **Entity rows in the hierarchy can be dragged and right-clicked anywhere along the row** (3D_E-0632)
  Drag-to-reparent and the entity right-click menu were reachable only through the small lock icon at the right-hand end of a row, because those handlers attached to the last button drawn rather than to the row itself.

- **The Ruler / Measure tool now measures** (3D_E-0639)
  The menu item switched the tool on and reported its own state, and no click ever reached it. The distance read-out already existed; only the connection between the two was missing.

- **GPU cloth respects particle mass, and refuses the configurations the CPU refuses** (3D_E-0630)
  Cloth simulated on the GPU ignored the particle-mass setting entirely, so the same cloth behaved differently depending on which solver the engine picked — and it picks automatically by size. The GPU path also accepted grid sizes and values the CPU path rejects, including one large enough to overflow an internal size calculation and write outside its own buffers.

### 2026-09-03 Fixed — Clang-based analysis no longer trips over the GCC precompiled header (3D_E-0637)

The build precompiles its headers with GCC. Clang cannot read a GCC PCH, and the resulting diagnostic carries no source location, so nothing downstream could see it.

- **The audit analyses against a PCH-free copy of the compile database** (3D_E-0637)
  The two flags CMake emits for a precompiled header are dropped into a derived database under the build directory; a forced include of a real header is kept. This is the root-cause fix rather than suppressing the warning, and it helps any clang-based tool pointed at that directory.

- **An analyser that gave up now reports a finding instead of nothing** (3D_E-0637)
  The diagnostic has no file:line:col: prefix, so the parser never matched it and a run that analysed nothing looked exactly like a clean one. Both failure shapes are now detected and raised.

- **Correction to what the original report claimed** (3D_E-0637)
  Measured on LLVM 22.1.8, clang-tidy was not in fact reporting zero: it analysed normally and exited non-zero. It is clazy that emitted only the error and still exited clean. The defect was real; the tool it was attributed to was not.

### 2026-09-03 Fixed — GPU particles now initialise, and their transparency sort actually runs (3D_E-0629, 3D_E-0682)

The GPU particle path had not started up since its emit shader was written, which is why the three defects underneath it went unseen.

- **A GLSL reserved word stopped the whole subsystem initialising** (3D_E-0682)
  particle_emit.comp.glsl named a parameter `input`, reserved in GLSL 4.5. It is the first shader the system loads, so init returned false and no GPU emitter ever ran. The failure was a log line, not a crash, and no test reached the path.

- **The transparency sort was never dispatched** (3D_E-0629)
  The renderer held an empty block whose comment asserted the sort had already happened during update -- which it could not have, since the emitter update takes only a delta time and the sort needs a view matrix. The dispatch now runs in the renderer, before the draw reads the key buffer and before the iteration binds its textures.

- **The key buffer was narrower than the network it feeds** (3D_E-0629)
  The bitonic network dispatches over the next power of two, while the buffer was sized to the particle count, so the padding lanes read and wrote past the end. The buffer now spans the network width and the padding is seeded with the sentinel key.

- **The bitonic compare direction is taken from the stage, not the step** (3D_E-0629)
  The stage uniform was set by the CPU and never read; the direction was derived from the step instead, which flips it at the wrong granularity, so the network did not sort. With that defect restored in isolation, six of eight slots hold the wrong particle while the output is still a valid permutation -- which is why it survived review.

- **Sort keys are ordered so the sentinel means "draw last"** (3D_E-0629)
  The network sorts ascending and the dead/padding sentinel is the maximum key, so the live key is now the complement of the depth ordering. Live particles come out farthest-first and dead ones park behind them, which is what the indirect draw's aliveCount indexing requires.

- **The sort is covered by a GL test that runs the real shader** (3D_E-0629)
  tests/test_gpu_particle_sort.cpp dispatches the compute shader on a GL context and reads the keys back, asserting the draw order, the parked tail, the buffer width and that the result is a permutation. Verified on Mesa 26.2.1 / RX 6600.

### 2026-09-03 Fixed — Skinned meshes no longer snap to bind pose when a one-shot clip ends (3D_E-0634)

Two animation defects from the whole-tree review, both in the same lane.

- **hasBones() is no longer gated on playback** (3D_E-0634)
  A non-looping clip stops playing the moment it completes, but the bone matrices it left behind are still valid. Because the scene gates RenderItem::boneMatrices on hasBones(), the renderer stopped receiving them and drew the mesh at bind pose -- a visible pop at the end of every one-shot animation, including the Tabernacle veil draw. The held pose is now the clip's last frame.

- **A sprite frame duration is clamped at ingest** (3D_E-0634)
  A looping clip whose frames all carried a non-positive duration made tick() loop forever: every frame took the degenerate-frame branch, which advances without consuming elapsed time. addClip now clamps each frame to Aseprite's own one-millisecond minimum, so an asset-authoring slip can no longer hang the engine. The clamp is written to catch NaN as well as zero and negatives.

### 2026-09-02 Fixed — The fog GPU benchmark can reproduce its own verdict (3D_E-0626)

The three fog performance gates ran three warm-up frames and asserted the
median of eight, which sampled inside the GPU's start-up transient. The
same binary on the same box returned 549.8 to 1199.9 us for the god-ray
pass across five runs -- a 76% spread, against budgets policed to a few
per cent.

- **Warm-up is now bounded by time, not by frames** (3D_E-0626)
  Measured over 600-frame series: the RX 6600 settles about fifteen frames in, while the GTX 1050 ramps its clocks under sustained load for roughly half a second. A frame count that reaches steady clocks on one is wasteful on the other.

- **The gated statistic is the uncontended cost, not a median or a high percentile** (3D_E-0626)
  Even in steady state a fraction of frames run several times the median because the compositor preempts the GPU. Across five runs the spread is 1.9% on the minimum, 4.7% on a median and 67.7% on a p90, so a high percentile would gate on the interference rather than on the pass. Every gate now logs min, median and max.

- **One timing helper replaces three copies of the loop** (3D_E-0626)
  Under llvmpipe or in Debug, where every gate skips its assertion anyway, it keeps the short sample -- so CI time is unchanged. Measured spread after the change, six runs each: god rays 3.9% on the GTX 1050 and 2.3% on the RX 6600, volumetric 1.0% and 4.0%.

- **The god-ray pass does have headroom at Low and Medium after all** (3D_E-0625)
  Re-measured on the GTX 1050 at Medium: 1391.7 to 1447.0 us against the 1750 us budget, red on none and about 20% inside the ceiling, where the old harness read a 2% margin and went red on 2 runs of 6. The budget is unchanged and is still not to be raised.

### 2026-08-31 Fixed — Whole-tree code review remediation — 19 verified defects across renderer, physics, editor, loaders and shaders

A `review-code` sweep over the whole tree (18 subsystem lanes) verified 19
CRITICAL/HIGH defects against source and fixed them. Deferred MEDIUM/LOW/INFO
items are filed as 3D_E-0627..0638.

- **Engine start-up no longer aborts on a Window construction failure**
  `Window`'s constructor throws on GLFW init, monitor query or context creation failure, and nothing in `app/` caught it — a missing display terminated via `std::terminate` with no log line. `main()` now wraps the run in try/catch, logs a fatal and flushes the log file.

- **Asset path sandbox is now installed at start-up**
  `ResourceManager::setSandboxRoots`, `CubeLoader::setSandboxRoots` and `AudioEngine::setSandboxRoots` existed with zero callers, so every path check they gate was inert. `Engine::initialize` now canonicalises the asset roots and installs them on all three.

- **Depth attachment is no longer invalidated before the blit that reads it**
  `glInvalidateFramebuffer(GL_DEPTH_ATTACHMENT)` ran eleven lines ahead of the depth resolve, so the resolve read a buffer the driver had been told to discard. Moved after the blit.

- **Instanced shadow casters set u_hasBones**
  The uniform was set only on the non-instanced branch, so an instanced draw inherited whatever the previous draw left — skinned geometry could be sampled with stale bone matrices in the shadow pass.

- **Auto-exposure survives a NaN luminance sample**
  `std::max(avgLuminance, 0.001f)` returns its first argument when the comparison is false, so a NaN passed straight through and latched `m_exposure` permanently — the screen stayed black until restart. Now guarded with `std::isfinite`, with a warning.

- **Fourth texture upload path sets GL_UNPACK_ALIGNMENT**
  Three of the four upload paths bracketed the upload with the alignment reset; the fourth did not, and `generateNormalFromHeight` feeds it three-channel data — the exact diagonal-banding shape recorded against the terrain normal map.

- **Framebuffer resize no longer leaks the fourth colour attachment**
  `cleanup()` deleted attachments 0-2 and not `m_colorAttachment3` — about 16.6 MB per resize at 1080p.

- **glTF loader bounds-checks buffer views, joints and sampler outputs**
  A crafted or truncated `.gltf` could read past the end of its buffer: the byteOffset + byteLength test could overflow, and `skin.joints[i]` and `sampler.output` were dereferenced without checking the index against the accessor count.

- **Model node instantiation is depth-limited**
  A glTF node graph containing a cycle drove `instantiateNode` into unbounded recursion and a stack overflow. Capped at MAX_NODE_DEPTH = 128.

- **CDLOD terrain node selection compares against the child range**
  The selection test compared the camera distance against the node's own LOD range rather than its children's, so a node subdivided one level later than intended across the whole tree.

- **UI signal emission survives a slot that destroys its owner**
  A menu button whose slot deletes the UIElement owning the signal left `emit()` iterating a freed vector. The slot list is now copied before dispatch.

- **Paint tools no longer double their first stroke**
  `CommandHistory::execute()` calls `execute()` on push, and the foliage, scatter and tree paint commands had already applied their instances in the constructor — so every first stroke landed twice. All three now guard with an m_applied flag.

- **GPU cloth friction is no longer arithmetically inert**
  `applyFriction` derived its normal impulse from the velocity along the normal, and all three call sites zero that component before calling it — so the friction term was always zero. The impulse is now captured before the zeroing and passed in.

- **TAA history rejects a degenerate previous-frame normal**
  `normalize(nPrev)` on a zero vector yields NaN, which the history buffer then carries forever. Both normals are length-checked before the comparison.

- **Curve fitter no longer stalls on coefficients far from unity**
  The central-difference Jacobian used one absolute step for every coefficient, so a coefficient of large magnitude produced a step that vanished into its own floating-point ulp and a column of zeroes. The step now falls back to a relative one only where the absolute step genuinely underflows.

- **C++ codegen sanitises comment text from formula library JSON**
  `formula.description` and `formula.source` were spliced verbatim into `///` comments, so a library entry containing a newline or a comment terminator injected arbitrary C++ into the generated header. Uses the same sanitiser the GLSL backend already had.

- **Scene transforms are resolved before the probe and radiosity bakes**
  `scene->update(0.0f)` ran after the bakes, so both baked against un-propagated transforms — every child entity was lit at its parent-relative position.

- **Anti-aliasing hotkey cycles all five modes**
  The cycle was modulo 4 over a five-value enum, so one mode was unreachable from the keyboard.

- **Audit tool config no longer corrupts its own defaults**
  `_deep_merge` shallow-copied the base dict, so `_detect_tools` mutated the module-level DEFAULTS in place and every later call in the same process saw the previous project's tool set. This was also the suite's one failing test (`tools/audit`: 869 passed / 1 failed → 870 passed).

### 2026-08-31 Security — CI workflows hardened against template injection and over-broad tokens

A whole-tree static-analysis sweep ran `zizmor` over the four workflows for
the first time — CI runs `actionlint`, which does not audit workflow
security, so none of this had been looked at. It reported 27 findings; 23
are now fixed and the remaining 4 are recorded with their reasons.

- **Dispatch inputs no longer reach a shell as code (4 sites)**
  `release.yml` interpolated `${{ inputs.tag }}` and `${{ inputs.version }}` directly into two `run:` blocks. A `${{ }}` expansion is substituted before the shell parses the script, so a crafted `workflow_dispatch` input executed as shell in the release job. Both blocks now receive the values through `env:` and read `$INPUT_TAG` / `$INPUT_VERSION`, which the shell treats as data.

- **`contents: write` moved from workflow scope to the jobs that need it**
  `release.yml` and `release-cadence.yml` both granted it at workflow level, so every job inherited it — including any added later. Each workflow now defaults to `permissions: {}` and each job requests its own. `ci.yml` and `audit-full.yml` gained an explicit `contents: read`, having previously run on the implicit default.

- **Checkout credentials no longer persist in jobs that never push (9 of 10 steps)**
  `actions/checkout` leaves the token in `.git/config` by default, where anything the job later runs or uploads can read it. Nine steps across `ci.yml`, `audit-full.yml` and `release.yml` now set `persist-credentials: false`. The tenth, in `release-cadence.yml`, deliberately keeps it: that job pushes the cadence tags and branches with exactly those credentials, and the reason is now recorded at the step.

### 2026-08-21 Changed — God rays get a derived Low/Medium budget and a preset-aware gate (3D_E-0624)

The GPU benchmark for screen-space god rays previously asserted only on
High and Ultra — the two presets that never run the pass — and reported a
bare median on Low and Medium, which are the only tiers that do. It now
carries two budgets and picks between them.

The Low/Medium budget is derived from what a 60 FPS frame can afford
rather than fitted to any machine: 16.6 ms per frame at every tier, of
which the fog stack is allowed 2.0 ms (~12%), less the three always-on
analytic layers' 0.25 ms ceiling — 1.75 ms. Deriving it first is what
lets a measurement fail it.

It very nearly does. On a GTX 1050 at Medium the pass medians 1716 µs
against that 1750 µs budget, and exceeds it on two runs in six. Filed as
3D_E-0625 (the pass has no headroom on the tier it exists for) and
3D_E-0626 (the harness cannot reproduce its own verdict).

- **Two budgets, selected three ways on `VESTIGE_QUALITY_PRESET`** (3D_E-0624)
  Low/Medium assert the 1.75 ms tier row at that preset's own render scale; High/Ultra — and an unset or unrecognised value — assert the 1.2 ms RX 6600 reference row at full scale; Custom reports its median. `budgetsApplyToThisMachine` is untouched and keeps its hardware-class meaning, so the volumetric and GI gates are unmoved.

- **The gate times the resolution the tier actually renders, sources included** (3D_E-0624)
  The render scale is read back from the shipped `applyQualityPreset` rather than copied, so a preset-table change moves the benchmark with it. The gather's source textures scale too, not just the draw targets — this pass is texture-bandwidth-bound on what it samples, so a scaled gather against 1080p sources would carry a working set no tier draws.

- **Corrected: the always-on fog layers were under-counted by 0.05 ms** (3D_E-0624)
  The § 8 budget table had merged research § 7's distance and height rows and kept only the height row's ceiling. Split back into three rows totalling 0.25 ms.

- **Corrected: the Tier-1 preset design quoted a superseded god-ray figure** (3D_E-0624)
  Its § 4.1 still cited 0.3–0.6 ms while naming the fog design as owner — a 3× contradiction that would have produced a 600 µs constant. The copy is deleted rather than updated; that table now points at the owning row.

- **The god-ray benchmark now reports its median on every path** (3D_E-0624)
  A passing `EXPECT_LE` was silent, so a green run said nothing about how close it came. That silence is what hid the flap.

### 2026-08-21 Added — Screen-space god rays are benchmarked, and their published budget was wrong (3D_E-0616)

The god-ray pass had no benchmark of any kind — fog design § 5.8 said so
outright, on the grounds that the pass has no standalone subsystem class.
That left the one fog technique the Low and Medium presets actually run
with no performance gate at all. Writing the gate turned up a defect in
the budget it was meant to gate against.

- **`GodRayPassUnderBudget` times the shipped pair of draws** (3D_E-0616)
  Reconstructs the shipped half-res 64-tap gather plus the full-res additive combine from the same two fragment shaders and screen-quad vertex stage the renderer links, so a GLSL regression shows up as a budget failure. Times the all-sky worst case, where every tap pays both texture fetches. Proven non-vacuous: mutating `NUM_SAMPLES` to its 128-tap ceiling measures 1.21 ms against the 1.2 ms budget and goes red.

- **Fog design § 8's god-ray budget described a different shader than the one that shipped** (3D_E-0616)
  Research § 7 estimated 0.3-0.6 ms for "64-128 samples x ONE tap each" — the classic two-pass Mitchell shape, where a pre-pass builds the occlusion buffer. Design § 5.2 deliberately folds the light buffer into the gather instead, so every tap costs TWO samples. The row is corrected to 0.6-1.2 ms. Measured on the RX 6600 at 1080p: 0.69 ms all-sky, 0.48-0.55 ms with no sky in view, harness sync overhead 10.6 us.

- **Two sections described the god-ray gate in the form 3D_E-0617 removed** (3D_E-0616)
  Design § 5.6 and § 10 both gave the two-term `volumetricFogEnabled && isInitialized()` gate — the exact defect 3D_E-0617 fixed, where the fallback was suppressed on every tier below High. Both now name the shipped three-term predicates. § 5.6 also called the preset-to-quality mapping "future" when settings_apply.cpp ships it, and claimed safeDefaults() may leave god rays on when it sets them off.

- **The fog design listed four shipped slices as remaining work** (3D_E-0616)
  Slices 11.5, 11.8, 11.10 and 11.11 have all shipped, but § Scope, § 0, § 1 and § 3 still listed them as work to do. An implementer following § 3's stated order would have built a second screen-space god-ray pass — the double shafts § 5.6's gate exists to prevent. Found independently by two cold review lanes in both loops.

- **Weak hardware still has no god-ray gate, and the benchmark does not check gather resolution** (3D_E-0624)
  Recorded rather than papered over. Every budget in the file is an RX 6600 figure, so the gate asserts only on that hardware class — which is the opposite of the Low/Med presets that actually run god rays. And the test hard-codes the gather resolution as a copy of renderer.cpp's godRaysConfig, so a full-res regression would stay green. Both stated in design § 8 and in the test header; the weak-GPU reference point is filed as 3D_E-0624.

### 2026-08-21 Fixed — local-ci.sh now mirrors every CI job, and a pre-push hook runs it (3D_E-0622)

Two gaps sat between the local mirror and the pipeline it claims to
reproduce: one job had no local stage, and nothing made the mirror run
before a push at all.

The `cmake-compat` job was the uncovered one. Its deferral was
deliberate and recorded -- a second CMake install was judged more than
a pre-push gate warranted -- but that job guards this repo's declared
`cmake_minimum_required(VERSION 3.21)`, and FetchContent and policy
semantics have tightened here before (CMP0169). A configure that
succeeds on a host cmake 4.x is not evidence about 3.21.

There were also no git hooks in this repository at all, and none
configured globally, so running the mirror was a habit rather than a
gate -- and a habit is what fails on the push that needed it.

- **Mirror the cmake-compat job's 3.21.0 leg as local-ci stage 7**
  Downloads the pinned Kitware 3.21.0 binary into the gitignored .ci-tools/ on first use, sha256-verified before extraction, then runs that job's Configure+Build+Test verbatim with its own build dir and its own ctest. The job's other matrix leg, latest, needs no stage: stage 2 already builds that Release config with the host cmake, and preflight prints both versions so the assumption is visible rather than implied. Skips cleanly when the download is unavailable offline.

- **Add .githooks/pre-push, which runs the full mirror before anything reaches origin**
  Enable per clone with `git config core.hooksPath .githooks`. Documentation-only pushes skip it: no job in ci.yml builds, tests or lints prose, so a push touching only *.md, docs/, LICENSE, .gitignore or CODEOWNERS cannot change a CI outcome, and charging it a multi-config build is what teaches people to reach for --no-verify. A single unrecognised path arms the gate, so a new file type is gated by default rather than silently exempt. VESTIGE_SKIP_LOCAL_CI=1 is the greppable bypass; --no-verify remains the blunt one.

- **Give a PARTIAL local-ci mirror its own exit code (2)**
  A skipped stage or a missing clang-tidy was already reported as "NOT push-verified" in prose, but it exited 0, so a caller could not tell it from a verified green -- and the new hook is exactly such a caller. It now warns and allows on 2 rather than blocking, since a box that merely lacks msvc-wine should not be stuck. No script branched on this exit code, so nothing downstream changed.

- **Correct the local-ci.sh header, which listed five stages when six existed**
  actionlint had shipped as stage 6 without being added to the list, while ci.yml's workflow-lint job cites "local-ci.sh stage 6" by number. The header now lists all seven and states that the only remaining divergence from CI is the runner image -- local static-analysis tools are newer than ubuntu-24.04's, so a clean local audit stays a strong signal rather than a guarantee.

### 2026-08-19 Fixed — CI no longer depends on a package-install action that installs nothing (3D_E-0618, 3D_E-0619)

release.yml was moved off awalsh128/cache-apt-pkgs-action on 2026-07-22
because on ubuntu-24.04 its manifest parser errors, installs 0 packages,
and then caches the empty result. The other workflows still called it.
They passed only because they were riding an older healthy cache, and
would have gone red on the first eviction with a symptom that does not
name the cause -- GLFW configuring with no development libraries present,
surfacing as a missing wayland-scanner or a missing X11 and shifting
between runs.

- **Convert every remaining cache-apt-pkgs-action call site to a bounded, retrying apt install** (3D_E-0618)
  Four sites, not the three the roadmap bullet counted: ci.yml's Linux build, its Tier-1 audit job and its cmake-compat job, plus a fourth in audit-full.yml that the bullet missed. Each package set is byte-identical to the list it replaces, and no workflow in this repository uses the action any more.

  The first attempt simply copied release.yml's plain `apt-get`, and that hung: with the runner's Azure mirror unreachable, apt fell back and then produced no output for 26 minutes, because it applies no network timeout by default. The shipped fix is a composite action at `.github/actions/apt-install` -- explicit Acquire timeouts so a stalled mirror fails in bounded time instead of hanging, three retries with backoff so a transient failure passes, and a per-step ceiling as the outer bound. One implementation shared by all four call sites.

- **Send CI's package downloads to archive.ubuntu.com rather than the runner's Azure mirror** (3D_E-0621)
  Those timeouts catch a package server that goes silent. They cannot catch one that merely goes slow, because a steady trickle of bytes never trips an inactivity timeout -- an 11 MB download took five minutes and the job hit its ceiling instead. CI now drops the Azure mirror in favour of archive.ubuntu.com, which was fast on every run either side of the failure. Guarded, so it can never leave the mirror list empty. Verified on a green run: 351 package fetches from archive.ubuntu.com, none from Azure.

  What this does not do is survive a slow mirror -- it avoids the one that was slow. If archive.ubuntu.com ever degrades the same way, the per-step ceiling is the only remaining defence, and the run fails bounded rather than passing.

- **Correct release.yml's header comment, which denied the AppImage the same file builds** (3D_E-0619)
  The header listed only the tarball and the Windows zip, and proposed building an AppImage with linuxdeploy as future work -- which the workflow's own Build AppImage step has been doing. It now lists all four published artifacts and describes the step as it stands.

## [0.1.70] - 2026-08-19

> **Note on this section's size.** This is the accumulated engine changelog
> from 2026-04-18 to 2026-08-19. Tags v0.1.6 through v0.1.69-rc.1 were cut
> by the weekly release automation without their `[Unreleased]` content ever
> being promoted into a dated section, so entries below describe work that
> reached users across many of those tags rather than in this release alone.
> Rather than guess retroactively which entry belongs to which tag, the whole
> record is published here, dated honestly, and the practice is corrected
> from this release forward. The last release with its own dated section was
> [0.1.5].

### 2026-08-19 Fixed — Light shafts restored on the Low and Medium quality presets (3D_E-0617)

Below the High preset the engine rendered no light shafts of any kind.
`Renderer::endFrame` carried two copies of the condition "is the
volumetric froxel pass running this frame", and the copy guarding the
screen-space god rays was missing the quality-tier term. Low and Medium
switch the froxel pass off by design, so that copy reported a pass which
was not running, and the god rays suppressed themselves under the
anti-double-shaft rule — removing the cheap fallback exactly where it is
the only technique available.

- **God rays now gate on the same predicate as the volumetric pass** (3D_E-0617)
  Both conditions moved to pure predicates in engine/renderer/volumetric_fog.h -- isVolumetricFogPassActive and isGodRaysActive -- with the god-ray one calling the volumetric one rather than recomputing it. Both renderer call sites gate on those, so a second divergent copy is no longer expressible. Locked by 8 cases in tests/test_volumetric_fog.cpp, proven red before the fix and green after.

- **Corrected the premise of the Medium fog-budget item**
  3D_E-0616 (still planned, not shipped by this release) assumed Medium and High dispatch the same 160x90x64 grid. Tier-1 design 4.1's preset table drops the pass at Low and Medium alike, so Medium needs no volumetric budget and the tier skip 3D_E-0615 added is permanent. Its real budget is fog design 8's screen-space god-ray row, 0.3-0.6 ms, which nothing yet gates.

### 2026-08-19 Fixed — The fog speed limit now belongs to a quality level instead of applying to every PC (3D_E-0615)

The volumetric fog effect has a time budget — 2.0 ms per frame — that
protects the 60 FPS floor. The GTX 1050 test PC missed it by 8% (2163 µs),
the first machine ever to contradict it.

The design document already had the answer. Its budget table is written
*per quality preset*, and 2.0 ms is the **High** row, measured on the RX
6600 development PC. No fog budget is published for anything below High,
and the scalability design has the Low preset switch the effect off
entirely. The test was simply applying the High number to every machine.

So the benchmark now asks which quality level it is checking. It defaults
to High, so the development PC and CI behave exactly as before. Below
High it measures the fog cost, prints it, and does not fail — the same
approach already used when there is no real graphics card present. The
test PC declares itself as `medium`; run it with
`VESTIGE_WINTEST_QUALITY_PRESET=high` to hold it to the development-PC
numbers on purpose.

The whole Windows suite is now green on real hardware for the first time:
3717 passed, 5 skipped, 0 failed, on a GTX 1050.

The honest cost: that PC no longer checks fog speed at all. Setting a fair
limit for machines of its class needs a second weak graphics card to
measure, because a limit fitted to the only machine it polices proves
nothing. That is filed as 3D_E-0616 rather than guessed at here.

### 2026-08-19 Fixed — One test no longer kills the whole Windows test run (3D_E-0614)

The first real-hardware Windows run stopped at test ~470 of 3722. One test
creates a symbolic link — a shortcut-like file — to check that the glTF
loader refuses to follow one that points outside its sandbox. On the test
PC that call did not fail politely; it killed the whole program, so the
remaining ~3250 tests never ran and the run reported nothing rather than a
failure.

Creating a symbolic link on Windows needs a specific permission. The test
box has it over SSH but NOT in the logged-in desktop session — and the
desktop session is the only place a graphics window can open, so it is the
one the harness has to use. Proof: the same binary, same machine, same
path, passes over SSH and dies under the harness, and `mklink` in that
session answers "You do not have sufficient privilege".

The test already had a guard for exactly this case, but the guard waited
for an error to be *thrown*, and this refusal arrives as an abrupt process
kill that nothing can catch. It now uses the non-throwing form of the same
standard-library call, which hands the refusal back as a plain error value,
so the test skips with a readable reason instead.

The full unfiltered run now reaches the end: 3718 passed, 3 skipped, 1
failed. The skip is this test on the box that cannot make symlinks; on
Linux it still runs for real. The remaining failure is the volumetric fog
budget (3D_E-0615), which is unrelated.

### 2026-08-19 Added — The Windows tests can now run on a real Windows PC with a real graphics card (3D_E-0046)

`scripts/wintest.sh` stages the cross-built Windows binaries onto the
`wintest` box — a Windows 10 machine with a GTX 1050, reachable over ssh —
runs them there, and reports.

This is the first time any GL test has executed on Windows. `local-ci.sh
--windows` cross-builds with msvc-wine and runs the suite under Wine, where
there is no GL 4.5 context, so every GL test self-skips; the GitHub
windows-2022 runner does the same. Both were green while proving nothing
about the graphics code. The first real run: **3718 passed, 2 skipped, 1
failed**, against `4.5.0 NVIDIA 560.94 on NVIDIA GeForce GTX 1050/PCIe/SSE2`.

Three obstacles, and each one produces a run that *looks* clean, which is
why the script handles them rather than documenting them.

Windows OpenSSH runs its shell in session 0, which has no interactive
desktop. `glfwInit()` succeeds there and `glfwCreateWindow()` fails, so a
plain `ssh wintest vestige_tests.exe` skips every GL test and exits 0. The
harness launches the run through a scheduled task with `/IT`, which puts it
in the logged-on user's session — so a user must be logged in at the console,
and the script says so if nobody is.

Six test data directories are baked into the binary at configure time as
absolute paths under the build machine's source tree — shaders, fonts,
localization, audio fixtures, scene fixtures, reference cases. On another
machine none of those paths exist and about ninety tests fail on a missing
file rather than on behaviour. Rather than teach every consumer to relocate,
the harness mirrors the source tree at the matching Windows path: a repo at
`/mnt/Games/...` is staged to `C:\mnt\Games\...`, which resolves because
Windows reads a leading `/` as relative to the current drive. 38 MB is
staged; `models` (1.8 GB) and `textures` (581 MB) are excluded because no
test reads them.

And `set VAR=value && app` in cmd puts the trailing space into the value, so
the generated runner never uses that form.

Two findings came out of the first run and are filed rather than fixed here,
this being the harness and not any individual test.
`fs::create_symlink` hard-kills the test process on real Windows instead of
throwing — the guard around it catches `filesystem_error`, and this arrives
as a fail-fast no catch can see, so the rest of the suite silently never runs
(3D_E-0614; the run above excludes that one test). And the volumetric fog
dispatch measures 2163 µs against its 2000 µs budget on the GTX 1050 — the
first hardware to contradict a budget set on an RX 6600 (3D_E-0615).

### 2026-08-18 Added — The shadow pass now has its own GPU timer, and it turns out to be the most expensive pass in the frame (3D_E-0044)

`--profile-log` gains a `gpu,Shadow` row. Until now the shadow pass was the
only major pass with no timer of its own, so the only way to price a change
to it was `gpu,total`, where a sub-millisecond effect disappears into
run-to-run spread.

Measured on the meadow at 1920x1080 (RX 6600, Release, `--play --no-vsync`,
median of a ~25 s capture, three repeat runs): **Shadow is 4.49 ms of an
11.78 ms GPU frame — 38%, the largest single pass**, ahead of PostProcess
(2.89 ms) and Terrain (2.21 ms). Nothing had shown that before.

The obstacle was that the shadow pass runs *inside* `Renderer::renderScene`,
and `GpuTimer` is flat: `beginPass` stamps its start into slot `m_passCount`
and only `endPass` increments it. So a pass opened inside another overwrites
the outer one's name and start stamp, and the outer `endPass` then closes a
slot whose start was never written this frame — two corrupt rows, no error.
`renderScene` could not simply be wrapped from within.

Instead the existing `Scene` pass is split in two. `Engine` no longer wraps
`renderScene`; `renderScene` opens `Shadow` around its shadow block (caster
list, SDSM bounds, the directional cascade pass and the point-light cube
passes) and `Scene` around everything after it, as two flat siblings. The
two partition the function, so their sum is what the single `Scene` pass
reported before: 5.32 ms after against 5.23 ms before, with `gpu,total`
moving 11.757 → 11.777 ms (+0.17%, inside noise).

**`gpu,Scene` now means something narrower than it did** — 0.83 ms rather
than 5.23 ms — because shadow cost has moved out of it into `gpu,Shadow`. A
saved comparison against an older `gpu,Scene` figure is not comparing like
with like.

No perf-gate change was needed, and the roadmap bullet's claim that one was
is corrected in place. `tests/fixtures/perf_gate/baseline.json` is a
synthetic selftest fixture rather than a real baseline, and its `gpu,shadow`
entry is deliberately *non*-gated: `perf_gate.py` asserts exactly that, using
it as the witness that a non-gated regression cannot change the exit code.

### 2026-08-13 Added — GPU grass now casts shadows (3D_E-0042)

It was the only vegetation in the meadow that did not — trees, wildflowers
and lily pads all cast already.

Grass casts into shadow cascade 0 only, capped at that cascade's far split,
so the cast stops exactly where receivers stop sampling cascade 0 and no
second visible boundary is introduced. Chunks are culled against the light
frustum while the distance LOD still keys on the camera, so every blade that
casts is the blade the viewer sees.

The caster links the UNMODIFIED `grass.vert.glsl` against a new
`grass_shadow.frag.glsl` — same vertex stage, different fragment stage —
rather than duplicating the Bezier blade-generation maths into a second
vertex shader. There is exactly one blade generator, so a blade's shadow
cannot drift from its silhouette. Three text-parity tests pin that contract,
because a mismatch fails silently: the shadow program would fail to link at
runtime and the field would simply stop casting, with no build error and no
crash.

No alpha test in the caster: a GPU-grass blade is real opaque Bezier ribbon
geometry rather than a cut-out card, so there is nothing to discard and
early-Z survives the shadow pass. `--isolate-feature=grass-shadow` turns the
cast off for A/B bisection.

### 2026-07-31 Fixed — The weekly release train was cancelling its own promotion build every run

Every scheduled release run does two things: promote the RC that has been
baking into a full release, and cut a fresh RC from main. Both halves call
the same build workflow — and that workflow grouped its runs by a value
that was identical for both calls, with "cancel any earlier run in this
group" switched on. So the second half killed the first, every single time.

The symptom was quiet: the planning step always succeeded, so the version
tags were created correctly and only the run list showed `cancelled`. The
v0.1.64 release had been sitting unpublished since 22 July with a
half-uploaded set of files because its build was killed mid-upload.

The group is now keyed on the version being built, so the two halves no
longer collide. Verified by re-running the promotion build for v0.1.65:
both platform builds completed and the release published.

- **Affected the 2026-07-22, -07-29 and -07-31 runs**
  Under a reusable-workflow call, the ref the group was keyed on is the *caller's* branch (always `main`), not the tag being built — so promote and RC shared one group. All three trigger paths now contribute their own tag, including the manual-dispatch path, where two builds of different versions could also have cancelled each other.

### 2026-07-31 Fixed — Murky water now goes green rather than blue, and the meadow pond is murkier (3D_E-0041)

The first version of turbidity made water murky but blue-murky. The cause
was the absorption curve rather than the colours: it absorbed green light
harder than red, so no amount of re-tinting the deep colour could make it
read like pond water.

Real silt and algae leave a transmission window in the green, which is
exactly why ponds look green — so green is now the least-absorbed channel,
with blue absorbed hardest and red second. The meadow pond was also dialled
up from 0.35 to 0.55.

- **Green transmission is now pinned by a test** (3D_E-0041)
  Measured on the automated pond capture: the open-water colour moved from RGB(80,109,90) to RGB(66,117,79) — green's lead over blue went from +19 to +38, and over red from +29 to +51. A new test asserts green stays the least-absorbed channel so the ordering cannot quietly regress.

- **Note: the shallow-water colour has no effect while refraction is on**
  The water shader reads it only in the fallback path used when refraction is disabled. Tuning it on a normal refracting surface does nothing — the deep colour and turbidity are the two controls that matter. Worth knowing before reaching for the wrong slider.

- **Water still mirrors the sky, so the surface reads blue at glancing angles**
  That is the reflection, not the water body, and it is correct — a real pond does the same. Looking down into the water shows the green; looking across it at a low angle shows more sky.

### 2026-07-31 Added — Water can be murky — the meadow pond is now silty rather than crystal-clear (3D_E-0041)

Every water surface in the engine was necessarily transparent: the numbers
controlling how fast light dies as it passes through water were fixed in
the shader at clear-ocean values, where blue travels furthest — which is
why open sea reads blue and why the pond read like a swimming pool.

Water surfaces now have a **Turbidity** setting (0 = clear, 1 = thick pond
scum), with a slider in the inspector. It stands in for suspended silt and
dissolved organic matter, which absorb light broadly and hit blue hardest,
so raising it turns water green-brown and hides the bottom within a short
depth. The meadow pond is set to 0.35 — enough to lose the pond bed while
still mirroring the sky and trees.

Existing water is unaffected: the default is 0, which reproduces exactly
the old values.

- **Turbidity controls how *fast* water reaches its deep colour, not what that colour is** (3D_E-0041)
  Worth knowing before using the slider: the first attempt raised turbidity but left the pond's ocean-blue deep colour alone, which just made it reach a vivid blue sooner rather than looking murky. The deep and shallow colours were moved to silty green-brown alongside. The error was caught by diffing the automated pond capture — the average water colour had gone bluer, not browner — not by the compiler, which was perfectly happy.

### 2026-07-31 Changed — Distant shadows are rebuilt less often, and a shadow-alignment bug is fixed (3D_E-0029)

Shadows are drawn in four "cascades" — four shells around you, the near
one detailed, the far ones covering huge distances. The two far shells
were being redrawn far more often than anyone can see, so they now
refresh on a rotating four-frame schedule, never both in the same frame.

On the meadow benchmark that is 13.92 ms down to 12.66 ms per frame —
72.7 to 80.5 FPS.

- **Fixed: a throttled shadow cascade could be sampled through the wrong matrix** (3D_E-0029)
  Skipping a cascade's redraw is only safe if the maths describing where that shadow map sits is frozen alongside it. It was not — every cascade's matrix was recomputed each frame while the far one was redrawn only every other frame, so it was read through a description of a volume it no longer matched. That is the classic cause of shadows appearing to slide against the ground as you walk. `update()` now takes a mask and leaves a skipped cascade untouched, and a single rule decides both what is redrawn and what is recomputed so the two cannot disagree.

- **Known limitation: the temporal artifact is not yet verified**
  Whether a less-frequently-updated cascade produces visible shadow lag can only be judged with a moving camera, and the automated visual-test harness takes static captures. This has not been ruled out. The measured speed-up is also non-linear in a way that is repeatable but unexplained, so the figure warrants an independent re-check.

- **Not implemented: caching static-geometry shadow maps**
  The other half of the original item. With a continuously moving camera the cascade matrices change almost every frame, so a cache of unmoving casters would invalidate immediately — high complexity for little gain in this scene. Worth revisiting for scenes with a mostly-stationary camera.

### 2026-07-31 Changed — The scene is no longer drawn twice for water you cannot see (3D_E-0028)

Water reflects its surroundings by secretly drawing the whole world a
second time into a hidden image, and refraction does it a third time for
what is under the surface. Both were happening whenever a scene simply
*had* water in it — even with the pond behind you and not a pixel of it
on screen. Now they only run when some water is actually in view.

On the meadow benchmark, looking away from the pond, that is 13.92 ms
down to 12.32 ms per frame — 72.7 to 82.6 FPS, a 13.6% gain for free.
Nothing changes when you are looking at the water.

- **The cull is a per-pass decision, not a change to the scene** (3D_E-0028)
  The check lives in the render loop and decides only whether to *run* a pass; no geometry is removed from the scene data. That distinction matters for the planned ray-tracing work, where reflections must be able to see geometry behind the camera — a future ray-traced path still has every object available to it. Culling at scene-build time instead would have quietly broken that.

- **Verified by unit tests and an in-engine instrument, not by inspection**
  Five new tests cover the bounds and the cull decision (water in front / behind / beyond the far plane, and a malformed wave count). A `--visual-test` log line reports each frame's decision: 66 of 193 sampled frames culled the passes across the six meadow viewpoints, which rotate 360 degrees and so straddle the decision.

- **`--no-vsync` flag added for uncapped benchmarking**
  With vsync on, the profiler CSV reports the display's refresh rate instead of what a frame actually costs, which hides exactly this kind of win. Note a compositor can re-impose vsync on top of the flag; on Mesa, `vblank_mode=0` overrides it.

### 2026-07-31 Changed — Realistic lotus plants replace the cartoon lily pads on the pond (3D_E-0033, T6) — closes Meadow realism C

The pond's flat cartoon lily pads are gone, replaced by proper leafy
lotus clusters with pink blooms that reflect in the water and cast
shadows onto the pond bed. The blooms are deliberately occasional rather
than on every pad — a flower on every leaf reads as fake. This was the
last outstanding piece of the "realistic trees and plants" work, so that
whole item is now finished.

- **Two CC-BY lotus packs, fetched and decimated to a game budget** (3D_E-0033)
  New `tools/asset_prep/fetch_sketchfab_water_plants.py` (reuses the tree fetcher's machinery via an `out_root` parameter) and `split_water_plants.py` (Blender headless): 467 038 → 18 194 tris for the pads, 485 838 → 9 401 for the flowers, joined per pack, recentred base-at-origin, exported glTF-separate into `gameready/water/` with maps capped at 1024 px. Decimation is safe on these dense uniform surfaces in a way it is not on leaf-card trees — the detail lives in the baked maps, not the silhouette.

- **The Blender pass also converts a material extension the engine cannot read**
  Both packs list `KHR_materials_pbrSpecularGlossiness` in `extensionsRequired`; the loader does not implement it, so a raw drop-in would not have rendered correctly. The import/export round-trip emits standard metallic-roughness — verified `extensionsRequired` is absent from the exported glTFs.

- **Fixed: pond props could be placed on dry land**
  The scatter region is a square while the water is a disc, and it was sized off `POND_SIZE` — the sheet extent, which includes the dry edge pad — so its corners put plants on the bank. Now inscribed in `pondFill.floodRadius`. Pre-existing with the low-poly pads; conspicuous once the props became this visible.

- **Fixed: no visual-test viewpoint could see the pond**
  Every meadow viewpoint sits at eye level inside the ~1 m GPU grass, and the pond is a ~4.5 m depression, so the water never entered a capture — leaving this slice's own acceptance check unobservable. Added a raised, down-pitched `pond_surface` viewpoint, which is what verified the change.

- **Provenance recorded: the lotus packs are AI-generated, not photoscans**
  Noted in `ASSET_LICENSES.md` + `THIRD_PARTY_NOTICES.md` alongside the required CC-BY credit. No photoreal CC-licensed water lily was found; everything else downloadable is hand-painted or stylised. Follow-on 3D_E-0040 filed to grow vegetation procedurally instead.

### 2026-07-31 Added — Tree detail now scales with the graphics quality setting (3D_E-0033, T7)

Weaker graphics cards can now draw the detailed tree models only close to
you, swapping to cheaper stand-ins sooner — while the distant treeline
along the horizon stays exactly where it is on every setting. That last
part is deliberate: the far treeline is what hides the blurry edge of the
sky image, and it is almost free to draw, so cutting it would have made
the scene look worse for no real speed-up.

- **`TreeQuality` {Low, Medium, High} tier on the `RendererQualitySink` preset path** (3D_E-0033)
  Mirrors the shipped `GrassQuality` / `FoliageQuality` / `TerrainGroundQuality` tiers — same `QualityPreset` → sink route, free-standing enum so `settings_apply.h` forward-declares it, and the sink no-ops when the scene has no `TreeRenderer` (as it already does for grass). `TreeRenderer::setQuality` dials the three LOD switch distances; preset→tier unit test extended.

- **Tier shaping: pull the expensive boundaries in, keep the cheap far cull long**
  Low/Medium pull `lodDistance` + `billboardDistance` in hard but hold `maxDistance` out. The cost is the LOD0/mid meshes, not the far impostor, and that impostor treeline masks the 1K-HDRI horizon across a ~255 m meadow. Pulling `billboardDistance` in also shortens the tree shadow pass, which culls at `billboardDistance + fadeRange`. Every tier keeps `billboardDistance + fadeRange <= maxDistance`, so the far crossfade always completes before the cull.

- **Perf gate measured on an RX 6600 (Release, meadow at High, 1280x720)**
  Tree GPU pass 0.110 ms against a 2.0 ms budget; GPU total 11.513 ms of the 16.67 ms vsync budget (~31% headroom); 60.0 FPS across 26 sampled intervals with 69 trees placed. Under `--visual-test` the tree pass measures 0.206 ms.

- **CC-BY 4.0 attribution rows for the LOLIPOP tree packs**
  Added to `ASSET_LICENSES.md` + `THIRD_PARTY_NOTICES.md` (design §6.3). A forward record — the packs are git-ignored today, so the rows take effect when the trees ship via a release or the assets repo. Unlike every CC0 row beside them this attribution is a licence condition, not a courtesy.

### 2026-07-23 Added — Normal-mapped tree leaf cards and bark (3D_E-0033, T8)

The LOLIPOP tree packs' shipped normal maps now drive per-pixel canopy
lighting — they were loaded into each material but never bound in the tree
draw path — so leaves and bark catch light with surface relief instead of
reading as flat cards up close.

### 2026-07-23 Added — Meadow trees now cast ground shadows (3D_E-0033, T4)

The trees no longer float on the grass with no shadow beneath them — each one
now drops a real sun shadow onto the ground and the grass around its base,
grounding it in the scene. This reuses the same shadow machinery the grass and
foliage already use, so trees, grass, and everything else share one consistent
look. At the meadow's high midday sun the shadows sit tightly under each canopy
(short shadows are what you'd actually see at noon); they'll stretch out and
read more strongly at low sun angles once a time-of-day system lands.

- **Shadow-caster pass (`tree_shadow.{vert,frag}.glsl`).** A depth-only sibling
  of the tree mesh shader: it repeats the main pass's instanced transform + wind
  sway (so the shadow tracks the swaying canopy instead of detaching), alpha-
  tests the leaf cutouts so only leaf shapes cast, and writes RSM flux to match
  the directional shadow map's render target (world-space GI stays fed).
- **Wiring.** `TreeRenderer::renderShadow()` is driven by the renderer's shadow
  pass (`Renderer::setTreeShadowCaster`), which gathers the shared
  `FoliageManager` chunks once and feeds both the foliage and tree casters per
  cascade. Casters are bucketed into the same LOD tier the viewer sees, so the
  shadow matches the drawn mesh.
- **Scope cap (D4, project Rule 5).** Only the near (LOD0) and mid meshes cast;
  the far impostor/billboard tier receives light but does **not** cast — a
  distant flat card's cast is ill-defined and its contribution negligible. No
  iteration caps or hidden clamps.
- **Performance (RX 6600, Release).** Tree GPU pass 0.12–0.22 ms, 0 GL errors,
  full test suite green.

### 2026-07-23 Fixed — Tree canopy undersides no longer render near-black up close (3D_E-0033)

Standing under a tree and looking up, the leaves on the underside of the canopy
went almost black — the trees looked great from a distance but bad up close. The
tree shader was flipping each leaf's surface normal to face the camera, so a leaf
seen from below with the sun overhead was lit as if it faced away from the sun,
collapsing its brightness to just the weak ambient term. Real leaves are thin and
translucent, so a backlit canopy should read as dappled green, not black.

- **Two-sided leaf lighting.** Leaf cards (the alpha-cutout material) are now lit
  on whichever side faces the sun (`abs(N·L)` half-Lambert), so a backlit
  underside catches light instead of collapsing to ambient-only. Opaque bark
  keeps its one-sided signed half-Lambert so its shaded side stays properly dark.
- **Backlit translucency.** Added the same low-cost backlit glow the grass uses,
  so leaves with the sun behind them transmit a little light toward the viewer.
- Removes the fragile `gl_FrontFacing` normal flip entirely (winding/cull-order
  independent now). No behaviour change for bark or for distant trees.

### 2026-07-21 Changed — GPU grass is now the meadow grass; billboard grass retired (3D_E-0039, G5)

The GPU blade field graduated from "coexists with the old grass" to being THE
meadow grass. The billboard grass (~88 000 flat stamped cards) is gone; the
ground texture and the wildflowers stay. The field also gained a quality tier so
weaker machines can shorten it, and it was perf-checked on the target GPU.

- **Quality tier (`GrassQuality` Low/Medium/High).** Rides the same graphics
  `QualityPreset` → `RendererQualitySink` path as the terrain and foliage tiers;
  `GrassRenderer::setQuality` dials the LOD draw distance + blade-fraction
  aggressiveness (Low pulls the cull distance in to 90 m and thins harder; High
  is the full 170 m field). The no-pop fade width is held ≥ the chunk diagonal on
  every tier. Preset→tier mapping is unit-tested.
- **Billboard grass retired.** The meadow's foliage-type-0 stamp block was
  removed; the GPU field (built at meadow finalize) is the only grass now. Freed
  the Foliage render pass almost entirely (flowers only).
- **Profile poses.** Two fixed, reproducible visual-test viewpoints —
  `grass_dense` (near-level grazing) and `grass_lookdown` (downward, the base-
  density worst case) — for the Grass-pass perf read and the density inspection.
- **Performance (RX 6600, Release, High).** The full ~1.04 M-blade field costs
  **~1.2 ms** of GPU time (avg 1.16, max 1.28); total GPU frame ~8 ms, and the
  meadow holds a vsync-locked **60 FPS** with ~50% GPU headroom. Comfortably
  clears the 60-FPS-minimum bar.

### 2026-07-21 Added — GPU grass is now lit, shadowed, and wind-swayed (3D_E-0039, G4)

The GPU grass field went from a flat green gradient to real shading and motion.
Each blade now catches the sun with soft directional light and a backlit glow
when the sun sits behind it, darkens toward its base (inter-blade occlusion) and
brightens at the tip, and drifts a touch in colour per tussock so no two clumps
read identically — legibility carried by brightness and shape, not hue, so it
stays colour-blind safe. The grass receives the scene's real sun shadows (a tree
or wall now shades the grass beneath it), reusing the same cascaded-shadow path
as the billboard foliage so the two share one look. And it sways in the shared
wind (`EnvironmentForces`): the whole tussock leans together, each blade offsets
a little, and a faster gust ripples through — bending the blade from a fixed root
to a tip that moves most. A windless meadow (the default) stays perfectly still,
and the sway is gently capped so it never turns into a storm (accessibility
reduced-motion floor).

- **Shading (grass.frag.glsl).** Half-Lambert directional light on a
  vertical-biased blade normal + backlit translucency + height-based ambient
  occlusion + per-clump/per-blade tint, mirroring `foliage.frag.glsl`.
- **Shadow receive.** 4-sample rotated-Poisson PCF against the cascaded shadow
  map, bound in `GrassRenderer::render` exactly as `FoliageRenderer` does
  (including the Mesa 1×1 `sampler2DArray` fallback when shadows are off).
- **Wind (grass.vert.glsl).** The vertex shader bends the blade's Bézier control
  points in the wind direction; `engine.cpp` feeds it the camera-sampled shared
  wind speed/direction and elapsed time.
- **Workaround/scope cap (project Rule 5).** Grass **receives** shadows but does
  **not cast** them in v1 — a deliberate limit to keep the shadow pass cheap.
  Casting is deferred (candidate for a later slice). No iteration caps or hidden
  clamps beyond the documented gentle wind cap.

### 2026-07-21 Fixed — Meadow pond is now a still mirror in calm air (ripples only when windy)

The pond rippled constantly regardless of conditions, because its wave and
surface-distortion strengths were fixed and never looked at the wind. It now
reads the shared wind (`EnvironmentForces`) at the surface and fades both the
wave height and the reflection distortion from a flat mirror in calm air up to
full ripple only once it is genuinely windy. The meadow runs at zero base wind,
so its pond is a calm mirror by default; turning the wind up brings the ripples
back. Opt-in per surface (`WaterSurfaceConfig::windDrivenAmplitude`, default
off), so every other water surface keeps its existing look. New pure
`waterWindRippleScale` helper with unit tests pinning the calm→windy curve.

### 2026-07-21 Added — GPU procedural grass: a real GPU-generated blade field replaces the billboard grass (3D_E-0039, G1–G3)

The meadow grass is now grown on the graphics card instead of drawn as flat
picture-cards. Each blade is a curved ribbon built in the vertex shader from a
per-blade seed held in one shared buffer — on the order of a million blades
across the 256 m meadow — placed and clumped into tussocks on the CPU and gated
to grassy ground (off steep slopes, the dirt patch, and the pond). It looks
alive up close and stays smooth in the distance. Wind, shading/shadows, and
quality tiers land in G4–G5; the old billboard grass still coexists until G5
retires it.

- **Blade geometry + shader (G1).** `GrassRenderer` + a `GrassBlade` seed SSBO;
  `grass.{vert,frag}.glsl` generate a quadratic-Bézier blade ribbon in the vertex
  shader (no per-blade mesh is uploaded). A GL-free `grassBladeVertex` mirror is
  pinned by a CPU/GPU parity test.
- **CPU placement + PCG gating + clumping (G2, commit 86008d6).** Per-chunk
  jittered-grid scatter seated on terrain height, gated on grass-splat weight +
  slope + the pond exclusion disc, into one shared seed SSBO with per-chunk
  descriptors (base offset + count + clump-padded AABB). A `grassClump` function
  (CPU + GLSL twin, parity-tested) leans/heightens/bends each blade toward its
  Voronoi tussock so the field reads as clumps, not a uniform lawn.
- **Distance LOD + per-chunk frustum cull (G3, commit 355dfb9).** A per-chunk
  segment tier plus a per-blade continuous fade — evaluated identically on the
  CPU (submitted blade count) and in the vertex shader (each blade tapers to
  zero) so the two never disagree and nothing pops; survivors widen to hold
  apparent density. Off-screen chunks are skipped (reuses `utils/frustum.h`).
  New pure `environment/grass_lod.h` with 6 unit tests (tier steps, band-edge
  values, monotonicity, continuity, and the CPU/GPU seam).

### 2026-07-18 Added — Realistic grass: real blade texture + variation + quality tier (Meadow realism B, 3D_E-0038)

Phase B of the meadow-realism overhaul. The grass now uses a real photo-scanned
blade texture instead of the crude procedural card, reads as varied real grass,
and respects the graphics-quality setting so weaker GPUs stay at 60 FPS.

- **Real grass texture with procedural fallback (B1).** `FoliageRenderer` now
  honours `FoliageTypeConfig.texturePath` via `setTypeTexture(typeId, path)`: it
  loads the image, uploads into a temporary handle, and only frees the old
  texture once the replacement is known-good — so a missing/corrupt file or a GL
  upload failure falls back to the procedural blade rather than stranding the
  grass with no texture. An empty path means "no override" (silent keep). The GL
  upload is factored into a shared `uploadRGBA8` helper; the fallback decision is
  unit-tested without a GL context.
- **Real CC0 grass asset + variation (B2).** Committed
  `assets/textures/foliage/grass_blades.png` — a portrait grass-blade tuft
  cropped from the CC0 OpenGameArt "grass blades alpha card" and colour-graded to
  a fresh green that harmonises with the Phase-A ground. The meadow wires it
  through `setTypeTexture` with a git-ignored `assets/textures/foliage_local/`
  override (drop a photoreal texture in without touching code) and widens the
  per-instance height (scale 0.6–1.8) and colour variation. Look only — instance
  count is unchanged, so the 3D_E-0027 perf fixture is untouched.
- **Grass quality tier (B3).** A new `FoliageQuality { Low, Medium, High }` rides
  the existing `QualityPreset` (same path as A5's terrain tier — no new setting).
  It drives grass **draw distance** (High 100 m / Medium 70 m / Low 45 m) and
  **shadow casting** (Low off) — the highest-value meadow perf lever for holding
  60 FPS on weaker hardware. Default **High**; Ultra maps to High.

### 2026-07-18 Added — Terrain ground quality tiers (Meadow realism A5, 3D_E-0031)

Slice A5 — the final slice of the PBR ground-texture overhaul. Wires the ground
shader into the existing graphics-quality setting so weak GPUs can drop the
heavier ground features, and closes out the phase's assets + bookkeeping.

- **Quality tiers on the graphics `Setting`.** The terrain ground path now reads
  a `u_groundQuality` uniform (0 = Low, 1 = Medium, 2 = High) driven by the
  existing `QualityPreset` — no new setting, no `FormulaQualityManager` coupling
  (design §6). **High** keeps everything (detail normals, depth-aware height
  blend, distance-tiling break-up, triplanar textures on slopes); **Medium**
  drops the distance-tiling second albedo sample; **Low** samples albedo + AO
  only (skips the four detail-normal taps), uses a plain linear weight blend, and
  fades to flat colour on slopes (no triplanar taps) — roughly the pre-texturing
  cost. Default **High**; `Low`/`Medium` presets step it down for weaker
  hardware. Ultra maps to High (identical in wave 1).
- **Plumbing.** `applyQualityPreset` maps the preset onto a new
  `RendererQualitySink::setTerrainGroundQuality`, forwarded to
  `TerrainRenderer::setGroundQuality` — so the tier flows through the same
  boot + live-apply path as the AA/SSAO/bloom/heavy-post toggles. Pinned by the
  extended `SettingsApply.QualityPreset*` tests (Low→Low, Medium→Medium,
  High/Ultra→High, Custom→no-op).
- **Assets & licensing.** The four CC0 ambientCG ground layers (grass / rock /
  dirt / sand, 512², ≈4.5 MB) are committed under `assets/textures/terrain/`,
  with rows in `ASSET_LICENSES.md` and a courtesy credit in
  `THIRD_PARTY_NOTICES.md`. Higher-res variants drop in via the git-ignored
  `terrain_local/` override.
- Verified: full suite green (3850 tests); shader compiles + links GL-error-free;
  `--visual-test` meadow renders correctly at High and Low. Perf gate (terrain
  pass ≤ 3.0 ms / ≥ 60 FPS at High on the RX 6600) is a manual Performance-panel
  read per design §6 — the automated CSV path waits on 3D_E-0027 slice S6.

### 2026-07-18 Added — Terrain distance-tiling break-up (Meadow realism A4, 3D_E-0031)

Slice A4 of the PBR ground-texture overhaul — hides the tile repeat across the
far field so the ground doesn't read as an obviously repeating pattern into the
distance.

- **Distance-tiling.** The top-down ground albedo now fades to a ~4× coarser
  far-scaled sample (`FAR_TILING_SCALE = 0.25`) over view distance, via a
  `smoothstep` across `u_distanceTiling` (25→120 m). Only the albedo takes the
  extra taps (material/normal keep the near sample), and near pixels skip them
  entirely — so the cost lands only where the repeat would be visible. Sits atop
  the low-frequency `tilingDetail` macro-variation already applied in A2.
- **Parity test.** The blend factor is mirrored as a pure `distanceTilingBlend`
  in `terrain_material_blend.h` and pinned by `TerrainDistanceTilingTest`
  (0 at/below near, 1 at/above far, 0.5 at the midpoint, monotonic across the
  range).
- Verified GL-error-free; the meadow far field reads without obvious tiling.

### 2026-07-18 Added — Terrain detail normals + triplanar Whiteout (Meadow realism A3, 3D_E-0031)

Slice A3 of the PBR ground-texture overhaul. The textured terrain path now has
real surface relief instead of lighting off the flat macro normal only.

- **Detail normals.** Each ground layer's tangent-space normal map (grass /
  rock / dirt / sand — already loaded into `u_normalArray`) is sampled and
  height-blended by the same depth-aware weights as albedo, then applied onto
  the terrain's macro normal via Ben Golus's **Whiteout** blend using the
  top-down world-XZ tangent frame. The ground now catches light with fine grain
  (visible grass/dirt texture) rather than reading as a smooth painted surface.
- **Triplanar on slopes.** Steep pixels (the pond-bowl banks) now sample albedo,
  AO, roughness **and** normals across the three world-plane projections and
  blend them by the geometric-normal weights (Golus per-axis Whiteout normals),
  mixed against the top-down result by the existing steepness factor — so the
  dirt banks no longer stretch/smear where the terrain tilts.
- **Parity test.** The Whiteout blend is mirrored as a pure, GL-free
  `whiteoutBlendNormal` in `engine/environment/terrain_material_blend.h` and
  pinned by a **directional** unit test (`TerrainNormalBlendTest`): a +X detail
  tilt must raise the blended world normal's X, a −X tilt lower it, and the
  result stay unit-length — so a wrong-axis or flipped-sign blend fails, not
  merely "differs".
- Verified: terrain shader compiles + links GL-error-free; `--visual-test`
  meadow renders textured ground with detail relief and clean pond banks. The
  flat-colour fallback path (Tabernacle/demo) is unchanged.

### 2026-07-17 Added — Weak/gamer-hardware performance scalability: Tier 1 (render-scale + presets + FXAA/CAS)

The first wave of the weak/gamer/handheld performance program (strategy +
Tier-1 design docs cold-eyes-converged and signed off). The goal: let a
GPU-bound weak part hold 60 FPS by rendering fewer pixels and flipping the
right settings from one dial — **not** by pushing more onto the GPU.

- **Render-scale (3D_E-0032).** Play mode now renders the scene + post-process
  chain — and the water reflection FBO — at `renderScale × play-resolution`,
  then upscales to the window via the existing letterboxed blit. At 0.5× the
  GPU does **~24%** of the work (matches the 0.5² pixel-count prediction). The
  editor viewport stays at 1.0 for pixel-exact authoring. The value is read
  live from the settings each frame, so a preset/slider change takes effect
  immediately.
- **Quality presets (3D_E-0032).** The Low/Medium/High/Ultra dial is now wired.
  `applyQualityPreset` maps each tier onto renderScale + anti-alias mode +
  SSAO + bloom + a volumetric-fog/dynamic-GI **perf-gate**. The perf-gate is
  AND-ed with the accessibility gate (INV-A11Y) — a preset can lower cost but
  can **never** re-enable a pass that accessibility disabled. `Custom` applies
  nothing, so hand-tuned knobs stand; editing render-scale drops the tier to
  Custom so a later re-apply can't clobber it.
- **FXAA + CAS budget stack (3D_E-0032).** New `AntiAliasMode::FXAA` (Timothy
  Lottes' FXAA 3.11 at quality preset 39, the sharp-FXAA tuning) as the cheap
  tier's anti-aliasing — a single post-process pass on the composited LDR image,
  no multisample buffer, no history. The scene FBO's sample count now follows
  the AA mode: `None`/`FXAA` render **single-sample** (which also removes a
  latent bug where `None` secretly paid full 4× MSAA cost); only `MSAA 4x`
  allocates 4 samples. A CAS (AMD FidelityFX Contrast-Adaptive-Sharpening,
  sharpen-only) pass then follows FXAA to claw back the render-scale upscale
  softness and counter FXAA's mild blur.

### 2026-07-09 Added — Acoustic pre-bake: baked per-probe impulse responses (AX3)

AX2 made reverb audible from **hand-authored** zones and measured `.wav` IRs. AX3
generates those IRs **from the scene's own geometry**: an offline image-source
baker walks the static walls, simulates the echo at each acoustic probe, and writes
a `.wav` per probe. At runtime the nearest baked probe drives the convolution slot —
so a stone hall sounds like *that* hall, with zero ray-tracing during play.

Everything upstream of the slot is new; the slot itself is AX2's. Placement mirrors
reverb zones (an `AcousticProbeComponent` entity = a point + influence radius), and
the runtime prefers a baked probe over an authored zone when a bake exists.

- **Probe placement + serialization (B1).** Header-only `AcousticProbeComponent`
  (position from the entity transform + scalar `influenceRadius` + `bakedIrPath`),
  an `"AcousticProbe"` serializer entry, and a pure `nearestAcousticProbeIndex`
  shared by the placement, bake, and runtime paths (ties break low → deterministic).
- **Image-source bake core (B2).** Pure, device-free
  `bakeProbeIr(facets, probePos, roomVolumeM3, params)`: BFS image sources to order
  K for the early reflections (same-plane re-reflection pruned, direct path omitted),
  then a deterministic decaying-noise late tail whose envelope reaches −60 dB over
  the room's Sabine RT60. A `surfaceMaterialAbsorption()` α-table + `sabineRt60` /
  `estimateRt60` (Schroeder T30) round it out. Runs on MT2 workers — no engine state.
- **Bake driver + sidecar (B3).** `extractStaticTriangles` decodes world-space
  triangles from static Jolt bodies (main-thread, per Jolt's body-lock contract),
  `mergeTrianglesToFacets` folds coplanar same-material triangles into Sabine facets,
  and `bakeAndWrite` runs `bakeProbeIr` across probes via MT2 `parallelFor`, writing
  `probe_<id>.wav` (32-bit float) + `acoustics_index.json` into the scene's
  `<stem>_acoustics/` sidecar. A geometry fingerprint (FNV-1a) tags the bake for
  staleness detection.
- **Runtime baked-probe reverb (B4).** `ReverbSystem` loads the sidecar for the
  active scene (reload on scene switch or re-bake), and each frame drives the slot
  from the nearest probe's IR — snap-with-a-wet-dip swap + gain slew, same click-free
  path as the zone code — **in preference to** authored zones. Convolution-only; a
  parametric-only device or an unbaked scene falls back to zones unchanged. The
  system now also owns `AcousticProbeComponent`, so a baked-only scene (probes, no
  zones) still activates. `Scene` records its on-disk path so the runtime finds the
  sidecar.
- **Bake UI + CLI (B5).** The audio-panel Zones tab authors **real**
  `AcousticProbeComponent` entities (add / remove / select + influence radius) and a
  "Bake Acoustics" button runs the bake through `ReverbSystem::bakeAcoustics`,
  reporting probe / facet / volume counts and refreshing the runtime IRs in place.
  A `--bake-acoustics PATH` CLI flag does the same headlessly for asset pipelines.

Honest deviations (recorded per rule 8 / project rule 5):

- **`bakeProbeIr` takes an explicit `roomVolumeM3`.** A `ReflectingFacet` is
  {plane, area, material} with no vertices, so Sabine's volume `V` can't come from
  the facets — it is the extracted triangles' AABB volume, computed once at
  extraction (B3) and passed in. IR amplitudes are physical, **not** peak-normalised
  (the inter-reflection levels are meaningful; the AX2 wet cap governs loudness).
- **One Jolt decode path for every static shape**, instead of the design's
  stored-mesh-primary + Jolt-fallback. Box walls carry no stored mesh and Jolt's
  `GetTrianglesStart/Next` covers box / hull / mesh / sphere / capsule uniformly —
  simpler, and exactly the decode the design specifies.
- **`--bake-acoustics` reuses the normal windowed init, then exits** — the engine
  has no headless mode (init brings up a GL context), and building one is a separate
  feature. So the CLI needs a display or xvfb, like `--visual-test`. The bake itself
  touches no GL; it uses only physics + the job system.

CPU-only by design (branchy geometry + disk I/O; embarrassingly parallel across
probes on MT2 workers — no GPU win). Design of record:
`docs/phases/phase_10_audio_reverb_design.md` § 6 (joint AX2/AX3 doc, cold-eyes
converged in 5 loops). Shipped across slices B1–B5; new
`engine/audio/acoustic_probe_component.h` + `engine/audio/acoustic_bake.{h,cpp}` +
`engine/audio/acoustic_baker.{h,cpp}`; bake / loader / panel tests span
`test_acoustic_bake`, `test_acoustic_baker`, `test_acoustics_index_load`, and
acoustic-probe cases in `test_audio_panel` / `test_entity_serializer_registry`.

### 2026-07-04 Added — Convolution reverb with per-zone impulse responses (AX2)

Reverb was silent math: the 6-preset EFX table lived in `audio_reverb.h` but
nothing drove an OpenAL effect slot, so rooms never actually echoed. AX2 makes
reverb audible **and per-room** — a large hall, a cave, and the Tabernacle each
carry their own acoustic tail, drawn either from a measured/baked impulse-response
`.wav` (convolution) or from a blended parametric preset (fallback).

A new `ReverbSystem` (runs in `PostCamera`, registered before `AudioSystem`; owns
`ReverbZoneComponent` so it activates only when a scene actually has zones) picks
the room from the listener each frame and drives a single shared aux effect slot —
O(1) in the source count, since reverb is per-room, not per-source.

- **Aux slot + parametric backend (R1).** The engine's first
  `AL_AUXILIARY_SEND_FILTER` aux effect slot (mirrors the AX6 EFX filter proc-load
  block). Sources gained a per-source `reverbSend`; off by default until a zone
  exists.
- **IR loading + convolution backend (R2).** `AudioEngine::loadReverbIr` /
  `attachReverbIr` decode a `.wav` IR (reusing the AudioClip decoder + path-sandbox
  validator, skipping the clip LRU + loudness pass) and bind it to the slot. The
  backend is chosen **once at init**: native OpenAL convolution
  (`AL_SOFTX_convolution_effect`) when the driver exposes it, else parametric
  `AL_EFFECT_REVERB`. IR memory rides a pure, device-free `ReverbIrPool`
  (LRU + pin + byte-budget) so its eviction invariants are unit-testable headless.
- **Zones (R3).** New header-only `ReverbZoneComponent` (core radius / falloff band
  / preset / IR path / wet gain) with hand-written serialize/deserialize. Pure
  glm-free `selectReverbZone` picks the highest-weight zone plus its nearest
  neighbour — blends at doorways, fades at zone edges — and the slot's wet gain
  slews (~8/s) so tails fade in/out without clicks.
- **Settings + editor (R4).** `Settings → Audio` gains a reverb master toggle, an
  accessibility **wet-gain cap**, and a high-quality-convolution switch (all on the
  v4→v5 schema, additive tolerant keys, validated/clamped, via a sibling
  `AudioReverbApplySink`). The editor's audio-panel Zones tab graduated from a
  throwaway placeholder list to authoring **real** `ReverbZoneComponent` entities
  that save with the scene; a Debug read-out shows the live backend
  (Convolution / Parametric / Dry) and the current winning zone.

Honest deviations from the roadmap wording (recorded per rule 8 / project rule 5):

- **Native OpenAL convolution, not a self-built `pocketfft` FFT convolver.** A
  partitioned-FFT convolver would need OpenAL's mixed master PCM, which OpenAL Soft
  doesn't expose (the same "no master-bus PCM" wall AX9 hit) — i.e. a mixer rewrite.
  The native effect delivers per-zone measured-IR convolution today with a graceful
  parametric fallback where the driver lacks it, at a fraction of the surface area.
  No `pocketfft` dependency was added.
- **IR swap is snap-with-a-wet-dip, not a dual-slot crossfade.** On entering a new
  convolution zone the slot snaps to the new IR and the wet gain dips to zero for
  one frame, then slews back — glitch-free without a second slot. A dual-slot
  crossfade is the documented v2 refinement.

CPU-only (branchy zone selection + geometry; the DSP itself runs inside OpenAL).
Design of record: `docs/phases/phase_10_audio_reverb_design.md` (joint AX2/AX3 doc,
cold-eyes converged in 5 loops). Shipped across slices R1–R5; new
`engine/audio/reverb_ir_pool.{h,cpp}` + `engine/audio/reverb_zone_component.h` +
`engine/systems/reverb_system.{h,cpp}`; reverb unit tests span `test_reverb_ir_pool`,
`test_reverb_zone_select`, and reverb cases across the audio_reverb / settings /
audio_panel / entity_serializer suites. AX3 (acoustic pre-bake — baked IRs from
scene geometry) is the follow-on bundle.

### 2026-07-03 Added — Local CI mirrors the Windows/MSVC job (opt-in `--windows`)

`scripts/local-ci.sh --windows` now reproduces GitHub's `windows-build-test`
job **on the Linux dev box**: it cross-compiles the engine with the real MSVC
toolchain (`cl.exe` + Windows SDK) under Wine via
[msvc-wine](https://github.com/mstorsjo/msvc-wine), then runs the compiled
gtest suite under Wine. This catches MSVC-only breakage (`localtime_r`, `M_PI`,
non-noexcept-move-in-vector) before a push instead of ~15 minutes into CI. It
is **opt-in** — a separate cold cross-build with a different compiler (no
ccache sharing with the Linux stages), several minutes — so the everyday
`local-ci.sh` still runs only the Linux stages.

Two cross-compilation issues were fixed at root, not worked around (logged per
project rule 5):

- **Host `pkg-config` leaked Linux audio libs into the Windows build.** OpenAL's
  CMake found the host's PipeWire dev headers and enabled a Linux backend for a
  Windows target (`spa/utils/cleanup.h` → `unistd.h`, which MSVC can't open).
  Fixed by pointing `PKG_CONFIG_LIBDIR` at an empty dir for the cross build,
  reproducing a native Windows build's empty package registry.
- **The Wine cross-compile emulator mangled host-Python test exit codes.** The
  `LocalizationAudit*` / `ShaderLint*` ctest entries run host `python3`; under
  the emulator they exited 1 despite passing. They are excluded from the Wine
  run (`ctest -E 'LocalizationAudit|ShaderLint'`) — they already run natively
  in the Linux stages and don't exercise MSVC-compiled code.

### 2026-07-03 Added — Dependency Standards + Breaking-Version Registry

New `DEPENDENCY_STANDARDS.md` formalises the standing rule that every dependency
stays on its **latest stable release** (a security requirement, not only a
feature one). The rare deliberate non-latest pin is split on one question —
does a suitable released tag exist? — into **(A)** held below a breaking release
→ a **Breaking-Version Registry** row whose *re-test trigger* names the exact
breaking version (so the pin is re-tested and lifted once a fixed release ships,
never permanent rot), or **(B)** a branch-commit pin because no suitable tag
exists → `THIRD_PARTY_NOTICES.md`'s Branch-commit-pins section. `CLAUDE.md`
Rule 8 now routes to it. Reviewed via `/cold-eyes` to convergence (5 loops).

First (and so far only) registry entry: `awalsh128/cache-apt-pkgs-action` was
held at 1.6.1 because 1.6.2's new `empty_packages_behavior: error` default
reddened CI. It was **lifted the same day** — 1.6.3 shipped hours later, passed
the re-test (all apt-using CI jobs green), so the five pins moved to 1.6.3 and
the registry row was removed. The standard's re-test loop thus ran end-to-end on
its very first entry. (`actions/cache` was also bumped 5→6 via Dependabot #13.)

### 2026-07-01 Added — Geometric / ray-traced audio occlusion (AX1)

Sound now muffles behind walls **from the actual scene geometry**, closing the
"I added a wall but the sound still goes through it cleanly" gap that previously
required the level designer to hand-set `occlusionFraction`. Untagged geometry
occludes too (`Default` surface → `Concrete` acoustic wall), so a plain,
un-tagged level still blocks sound without extra authoring.

A new `AudioOcclusionSystem` (runs in `PostCamera`, registered before
`AudioSystem` so its output is read the same frame) drives every audible spatial
source each frame:

- **Volumetric multi-ray fraction.** N rays (default 8, max 16) are cast from
  the listener toward a Fibonacci-sphere point set around the source; the
  open-path fraction = blocked/N, so a source near a doorway edge muffles
  *gradually* instead of snapping. The nearest blocking body's `SurfaceMaterial`
  picks the transmission/low-pass preset. Reuses the existing
  `computeObstructionGain`/`computeObstructionLowPass` DSP verbatim.
- **MT2-parallel, budgeted, culled.** All rays cast across the MT2 job pool in
  one `parallelFor` (materials resolved on the main thread per Jolt's body-lock
  contract); a `512`-ray/frame budget with round-robin amortization bounds the
  worst case (never engages within the shipped settings ranges); sources are
  culled by spatial flag, pre-compose audibility, and a distance radius. In a
  synchronous job system the result is deterministic (bit-identical to the
  serial path). Per-source temporal smoothing releases culled sources instead
  of freezing them muffled.
- **Settings + editor.** `Settings → Audio` gains an occlusion toggle + detail
  (rays) + range sliders; `occlusionEnabled` / `occlusionRayCount` /
  `occlusionMaxDistance` / `occlusionSourceRadius` ride the existing schema
  (additive tolerant keys, validated/clamped) through a sibling
  `AudioOcclusionApplySink` / `AudioEngineOcclusionApplySink`.

Non-goals (honest boundaries): no edge-diffraction filter (`PhysicsWorld::rayCast`
returns no surface normal — the multi-ray fan approximates partial paths
perceptually, not a modeled diffraction delay); the in-viewport debug ray
visualisation is deferred (a self-contained follow-up). CPU-only (branchy Jolt
BVH traversal — GPU would need the collision geometry mirrored + a readback).
Design of record: `docs/phases/phase_10_audio_occlusion_design.md` (cold-eyes
converged in 5 loops). Shipped across slices S1–S5; new
`engine/audio/occlusion_material_map.h` + `engine/systems/audio_occlusion_system.{h,cpp}`;
34 new tests (material map + occlusion system + settings round-trip/clamp).

### 2026-07-01 Fixed — `local-ci.sh` no longer calls a `--quick` smoke run "safe to push"

The pre-push gate could report **"safe to push"** after a `--quick` run even
though that mode SKIPs the Tier-1 static audit (the cppcheck / clang-tidy stage
CI actually gates on) and the Release build. That is how three consecutive
pushes went out green locally and reddened CI on the *same* cppcheck
`containerOutOfBounds` finding — the audit simply never ran locally. The summary
now earns "Full CI mirror passed — safe to push" only after a full run with no
SKIPped stage and clang-tidy present; a `--quick` or partial run instead prints
"PARTIAL mirror — NOT push-verified", names the skipped stages, and points at the
full command. (It was never version drift: local cppcheck 2.21 flags the finding
identically to CI's 2.13.)

### 2026-07-01 Added — Procedural / material-aware audio (AX4)

Footsteps and collision impacts are now **synthesised per surface material**
instead of shipped as fixed clips — walk on stone and it rings like stone,
drop a metal crate and it clangs. The full bundle (design doc
`docs/phases/phase_10_procedural_audio_design.md`, cold-eyes clean), slices
S2–S10 (S1 — the Formula Workbench `audio` curve category — shipped earlier):

- **Surface-material tag** (`engine/physics/surface_material.h`): a dense,
  append-only `SurfaceMaterial` enum (Stone/Wood/Metal/Cloth/Sand/Water/Grass/
  Dirt/Glass, plus Default) packed with the owning entity id into the Jolt body
  user-data word, so a contact can recover both without a side map.
- **Collision-event bus** (`physics/collision_event.h` payloads +
  `physics/contact_event.h` Jolt listener): one `CollisionEvent` per contact
  onset (Enter) + one per removal (Exit), drained on the main thread and
  published on the synchronous EventBus. Threshold/suppression live in the
  audio subscriber so Enter/Exit stay balanced for scripting.
- **Synthesis core** (`engine/audio/procedural/`): modal synthesis for solid
  surfaces + PhISEM for aggregates (sand/gravel/grass/water), fed by the
  Workbench-fit `audio_curves.h` (loudness-gain / pitch-scale / event-rate,
  pinned by a parity test) and material sound banks
  (`assets/audio/synthesis/footstep_modal.json`). Exposed through one entry
  point: `AudioEngine::playSynth(material, approachSpeed, pos, envelopeScale)`.
- **Footstep emission** (`engine/systems/footstep_system.*`): distance-based,
  speed-scaled stride cadence + a landing edge (louder strike), material read
  from the ground body via Jolt `GetGroundBodyID` (no extra ray).
- **Impact emission** (`engine/systems/impact_audio_system.*`): subscribes to
  the collision bus; the harder of the two struck materials wins the timbre;
  sub-threshold and untagged↔untagged contacts stay silent by default.
- **Scripting unblock**: the `OnCollisionEnter` / `OnCollisionExit` visual-
  script nodes are wired to the same bus (Enter carries otherEntity + contact
  point + normal; Exit carries otherEntity only).
- **Settings + editor** (S9): two Audio-tab toggles — *Procedural footstep /
  impact sounds* (master mute, gated at `playSynth`) and *Sound untagged
  collisions* (debug, default off) — persisted (additive v4-schema keys) and
  live-applied through a new `ProceduralAudioApplySink`. Inspector gains a
  *Surface Material* dropdown on the Rigid Body component (undoable), and the
  Audio panel's Debug tab shows the procedural-audio state.
- **Layering cleanup** (S10): `CollisionEvent` / `PendingContact` /
  `kMinImpactSpeed` split into the Jolt-free `physics/collision_event.h` so
  audio + scripting subscribers no longer pull the Jolt backend into their TU.

Deferred by design: K-weighting for the aggregate curve, and full scene-JSON
persistence of the 3D `RigidBody` component (a pre-existing gap affecting all
its fields, not just the new material tag). Closes the runtime intent of
`[3D_E-0022]` (Formula Workbench audio category).

### 2026-06-29 Added — Side-chain ducking from any bus (AX13)

Fourth slice of the Phase 10 Audio quick-wins bundle. Proper mix automation:
music dips under dialogue, SFX can dip under music stingers — instead of one
hard-wired global dialogue duck.

- New `engine/audio/audio_ducking.{h,cpp}`: a `DuckingRouter` of N
  `(sourceBus → targetBus)` routes. While a *source* bus has audible activity
  this frame, its *target* bus dips (attack/release/floor reused from the existing
  duck). A bus hit by two routes dips by the product.
- Declared in `assets/audio/mix_graph.json` (`{"routes":[{"source","target",
  "attack"?,"release"?,"duckFactor"?}]}`). **`Ui` and `Master` are rejected as
  targets** (accessibility cues must never duck; ducking Master would attenuate
  everything), as are unknown bus names — each dropped with a warning.
- Back-compat: today's single global dialogue duck (the manual `.triggered` flag)
  is preserved **verbatim** as the no-config default; data-driven routes are
  purely additive on top (`effective = manualGlobal × routerBus`). Absent
  `mix_graph.json` ⟹ exactly the old behaviour (pinned by a slew-parity test).
- Streaming music (the prime "dip under dialogue" target) now respects the router
  on its own gain path.
- Per-frame cost: a handful of route advances + one bus-activity bitset folded
  into the existing source walk (one-frame latency on activity detection,
  imperceptible against the ~80 ms duck attack).
- 8 new tests (router identity / slew parity / product accumulation / parse +
  rejection rules); 3592 pass. No settings field — routes are config-driven.

### 2026-06-29 Added — Audio LOD ladder: cheaper distant / crowded sound (AX5)

Third slice of the Phase 10 Audio quick-wins bundle. Dense-source scenes
(markets, crowds, battle) hold 60 FPS by stopping distant / heavily-occluded
low-priority sources from paying for full spatialisation.

- New headless `engine/audio/audio_lod.{h,cpp}`: a pure per-source tier decision
  `{Full → CheapSpatial → Drop2D → Mute}` driven by distance (as a fraction of the
  source's `maxDistance`) with a hysteresis dead-band so a source hovering on a
  boundary doesn't flap.
- Occlusion folds into the same ladder: a near but heavily-occluded source is
  already near-silent (its occlusion *gain* is applied regardless of tier), so it
  can shed spatial detail too — via an effective `max(distance, occlusion)` ratio,
  no extra tuning knob.
- **`SoundPriority::Critical`** (dialogue, boss stingers, objective cues) never
  drops below CheapSpatial, so accessibility-critical audio keeps its 3D position.
  2D / UI sources never LOD.
- Tier effects applied in the compose stage: CheapSpatial skips the per-source
  EFX low-pass (the AX6 path), Drop2D collapses to head-relative 2D, Mute silences
  (the source is kept alive for cheap re-promotion).
- `Settings → Audio → Audio LOD` toggle (default **on**). Rides the **same v4
  schema** as AX6/AX8 — no further bump; old files default it on.
- Scope note (project Rule 5): the resolved Q2 *pool-pressure Mute-release*
  (freeing a pool slot from a muted source under 32-voice pressure) is **deferred**
  as a focused follow-up — it touches the voice-eviction layer. Mute keeps the
  source alive at gain 0 (the resolved default); correctness is unaffected (a muted
  source only holds a slot the way any quiet source did before AX5).
- 12 new tests (8 tier-decision + 4 compose-stage) + settings coverage; 3584 pass.

### 2026-06-29 Added — Air absorption: distant sounds lose their treble (AX6)

Second slice of the Phase 10 Audio quick-wins bundle. Distant outdoor sounds now
lose their high frequencies before they lose their loudness — a far-off horn is
*dull*, not just quiet — for a large perceived-realism gain in open scenes.

- New headless `engine/audio/audio_air_absorption.{h,cpp}`: the **exact
  ISO 9613-1** atmospheric absorption coefficient evaluated at a representative
  4 kHz high-frequency anchor and converted from dB/m to a linear HF gain over the
  listener↔source distance. The gain falls with distance and varies with
  temperature + humidity (drier air absorbs *more* HF at 4 kHz — the physically
  correct, if counter-intuitive, behaviour).
- **Introduces the per-source EFX low-pass path the engine never had.** Before
  AX6, occlusion only attenuated *gain* and `computeObstructionLowPass` was
  computed but never sent to OpenAL — there was no `AL_LOWPASS_GAINHF` call
  anywhere. AX6 adds an `ALC_EXT_EFX` probe + one reusable `AL_FILTER_LOWPASS`
  object on `AudioEngine`, rewritten and re-bound (`AL_DIRECT_FILTER`) per spatial
  source each frame, and finally **wires up the previously-dead occlusion
  low-pass**. Occlusion-HF and air-HF combine multiplicatively. Devices without
  EFX silently degrade to gain-only (today's behaviour).
- `Settings → Audio → Air absorption` toggle (default **on**; off restores
  gain-only attenuation for anyone who finds the rolloff muffling). Rides the
  **same v4 schema bump** as AX8 — no second bump; old files default it on.
- 2D / UI sources skip air absorption (distance is meaningless for them); the
  cost is one ISO curve eval + one multiply per spatial source per frame, with a
  single global weather snapshot taken once per frame.
- Workaround note (project Rule 5): none. The runtime curve is the exact standard
  formula, not a placeholder — a Workbench-fit cheap approximation is left as a
  future optimization (`TODO: revisit via Formula Workbench`).
- 12 new tests (7 ISO-curve + 4 compose-stage + 1 apply-forwarding); 3572 pass.

### 2026-06-29 Added — Surround output (5.1 / 7.1) speaker-layout selection (AX8)

First slice of the Phase 10 Audio quick-wins bundle. Players on 5.1/7.1 speaker
rigs can now pick a true multichannel layout instead of always taking the
driver's stereo downmix; headphone users keep HRTF unchanged.

- **`Settings → Audio → Speaker layout`** dropdown: Auto / Mono / Stereo / 5.1
  Surround / 7.1 Surround. The choice persists (settings schema **v3 → v4**, old
  files default to Auto = today's behaviour) and applies live.
- HRTF still wins on headphones: the layout dropdown greys out while HRTF is
  enabled (HRTF forces a stereo headphone mix). **Mono** is offered as a genuine
  accessibility option for single-sided-hearing users.
- Mechanism: a new headless `AudioOutputLayout` enum + `resolveOutputMode`
  mapping to OpenAL Soft's `ALC_SOFT_output_mode` extension, applied through the
  same single `alcResetDeviceSOFT` device-reset the HRTF setting already uses
  (one reset, both attributes). Devices without the extension silently keep the
  driver downmix. Zero per-frame cost — the reset only fires on a settings change.
- Corrects two stale notes in the original roadmap item: the modern selector is
  `ALC_SOFT_output_mode` (not `ALC_FORMAT_CHANNELS_SOFT`), and HRTF is its own
  attribute rather than a "layout".
- 6 new headless `AudioOutputMode.*` unit tests + settings round-trip / migration
  / apply-forwarding coverage; 3557 tests pass.

### 2026-06-26 Release — v0.1.61: first full cross-platform release (Windows + AppImage)

**v0.1.61 is the first Vestige *full* (non-pre-release) build to ship a Windows
download** — `vestige-0.1.61-windows-x86_64.zip` — alongside the Linux tarball and
a self-contained **AppImage** (`Vestige-0.1.61-x86_64.AppImage` + a `.zsync` for
AppImageUpdate auto-updates). Earlier releases were Linux-only because the first
0.1.61 RC was tagged before the Windows revival landed; promoting the corrected
release-branch HEAD produced a complete cross-platform release.

- **`release.yml` AppImage fix:** added `desktop-file-utils` to the Linux release
  job (apt-cache key bumped `release-linux-1` → `-2`). `appimagetool` invokes
  `desktop-file-validate` to validate the bundled `.desktop` file; without it the
  AppImage step exited 1 and aborted the Linux job *before* any artifact attached
  (caught on the first real Windows+AppImage release run). The Windows release job
  was unaffected.
- Promoted via the trunk + release-branch cadence: `release/0.1.61` fast-forwarded
  to the fix commit, tagged `v0.1.61`. The two partial pre-releases (rc.1 Linux-only,
  rc.2 Windows-only) were deleted; rc.3 (complete) retained as the tester pre-release.
- **Tester caveat:** the Windows zip is unsigned and links the dynamic MSVC runtime,
  so a bare Windows install may show a SmartScreen prompt or need the Microsoft
  Visual C++ redistributable. Documented in TESTING.md § First run on Windows.

### 2026-06-19 Phase 10 Rendering — R3 subsurface scattering (analytic wrap + thickness translucency)

**Slice R3 — cheap, forward-renderer subsurface scattering**, scoped to the Tabernacle's
backlit dyed-linen curtains. Two view-/light-dependent terms added to the PBR light
functions, both pure ALU — **no LUT, no extra pass, no new buffers/attachments/texture
units**: a colored **wrap** front-scatter that softens the terminator and tints the diffuse
falloff (NVIDIA GPU Gems 3 ch.16), and a **thickness-driven back-scatter** that glows when
the camera looks toward a backlit thin face (Barré-Brisebois & Bouchard, GDC 2011).

- **Material** gains three PBR fields: `m_subsurfaceStrength` ([0,1], clamped, default 0 ⇒
  feature off for every existing material), `m_subsurfaceColor` (vec3 tint, unclamped to match
  `setAlbedo`/`setEmissive`), `m_subsurfaceThickness` ([0,1], clamped, default 0.5; transmission
  ∝ (1 − thickness)). Serialized in `material_library.cpp` (scalars via `j.value`, color via the
  existing `readVec3` helper) — additive, no schema bump, old material JSON loads with defaults.
- **scene.frag.glsl**: two file-scope helpers `sssFrontScatter(rawNdotL, strength, color)` (takes
  the **raw signed** N·L so the wrap bleeds past the terminator) and `sssBackScatter(...)`, plus
  four file-scope `const` tuning constants (`SSS_MAX_WRAP/DISTORTION/POWER/SCALE`). Folded into all
  three `calc*PBR` functions: front-scatter into `baseLighting` before the clearcoat block (so it is
  clearcoat-attenuated + shadowed); back-scatter added to the return (not occluded by the front-face
  shadow). Gated by `if (u_subsurfaceStrength > 0.0)` ⇒ **byte-identical to pre-R3 at strength 0**.
- **CPU mirror** `engine/renderer/subsurface_math.h` (Rule 7) pins the GLSL via parity tests.
- **Renderer** uploads the three uniforms in `uploadMaterialUniforms` (un-prefixed, following the
  `u_clearcoat` PBR-add-on convention); the non-PBR else-branch resets strength to 0.
- **Workaround logged (Rule 5):** the perf benchmark in the design test contract (#8) is **deferred**
  — SSS has no isolated pass to time (it is a few gated ALU ops in the scene fragment shader), so a
  full-scene frame-time harness is disproportionate to a delta below GPU timing noise. The 60 FPS
  floor is gated structurally + by the existing fog/HUD benchmarks + a launch-time curtain spot-check
  (design §10.6/§10.8 #8).
- **Tests:** 14 new (11 GL-free in `test_subsurface.cpp` — material defaults/clamps/JSON round-trip +
  the front/back-scatter CPU mirror incl. the lit-side and shadow-side branches; 3 GL parity in
  `test_subsurface_parity.cpp` — CPU↔GLSL for both helpers incl. negative N·L, + the strength-0
  vanish guard). Full suite 3512/3512 (2 Release-only perf benches skipped in Debug).
- Design-of-record `docs/phases/phase_10_rendering_design.md` §10, cold-eyes converged after 4 loops
  (§11 R3 log). Curvature-LUT skin shading + per-texel thickness maps deferred to Phase 13 / MetaHuman.

### 2026-06-19 Tooling — `scripts/local-ci.sh` local CI mirror

Added a one-command local mirror of the GitHub Actions pipeline so a clean local
run means a green push, instead of relying on remembering to build + ctest by hand.

- **`scripts/local-ci.sh`** runs the four locally-reproducible CI jobs from
  `.github/workflows/ci.yml` in sequence: Debug build + ctest, Release build + ctest
  (the latter exercising the Release-only perf benchmarks that Debug skips), the
  Tier-1 static audit (`audit.py -t 1 --ci --no-color --no-tests`), and the gitleaks
  secret scan. Stages run independently and the run aggregates a PASS/FAIL/timing
  summary, so one invocation surfaces everything to fix. Exit code 0 ⇒ safe to push.
- `--quick` runs only the Debug build+test and gitleaks stages (fast pre-push smoke);
  `-j N` caps build/test parallelism. Reuses the dev `build/` dir for Debug (warm) and
  a gitignored `build-release/` for Release so it never clobbers the working tree.
- Configure flags match CI exactly (`-G Ninja -DCMAKE_BUILD_TYPE=… -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
  -DVESTIGE_FETCH_ASSETS=OFF`, ccache launchers, `CCACHE_SLOPPINESS=pch_defines,time_macros`).
  `xvfb-run` is used only if present (CI is headless; a local desktop session has a real display).
- **Intentional gap:** the `cmake-compat` job (CMake 3.21 + latest) is not mirrored —
  reproducing it needs a second CMake install, more than a pre-push gate warrants. CI
  still runs it remotely; the script's header documents this.

### 2026-06-19 Phase 10 Rendering — R2 animated motion vectors + previous-frame normal buffer + V_mask disocclusion

**Slice R2 — correct motion vectors for animated (skinned / morph) meshes, plus a
normal-divergence disocclusion term for TAA.** R1 deliberately gave skinned and morph
meshes only rigid-body motion (base-position for both terms), so a swinging arm or a
turning head smeared under TAA. R2 fixes that: the scene vertex shader now skins the
**previous** pose a second time, so the motion term is a true one-frame pose delta. A
new world-normal MRT attachment feeds a `V_mask = α(1 − n_cur·n_prev)` term in the
resolve that rejects history at disocclusion / in-place rotation edges that motion
vectors alone can't flag. Net: less smear on anything that animates.

- **SkeletonAnimator** retains a one-frame-lagged snapshot of the bone palette and
  morph weights (`m_prevBoneMatrices` / `m_prevMorphWeights`), captured at the top of
  `update()` above the early-return guard (capture-before-recompute). Paused/stopped and
  first-frame both seed prev = current ⇒ zero pose motion.
- **scene.vert.glsl**: current motion term = the skinned/morphed `gl_Position` (== R1
  base term for static meshes); previous term re-skins the previous pose (positions only)
  via a prev-bone SSBO at **binding 7** + `u_prevMorphWeights[]`. No new vertex attributes.
- **scene.frag.glsl**: writes the geometric world normal to a third MRT attachment
  (`GL_COLOR_ATTACHMENT2`); a degenerate normal collapses to the zero-length V_mask
  sentinel (safeNormalize) rather than a NaN.
- **Framebuffer** generalised to a third colour attachment (`thirdColorAttachment` +
  `clearThirdAttachment()`); a persistent `m_prevNormalFbo` holds last frame's normal,
  refreshed by an end-of-frame blit of attachment 2. Attachment-2 colour mask gated
  exactly like the R1 motion attachment (opaque-only).
- **taa_resolve.frag.glsl**: `V_mask` multiplies the feedback factor; disabled on the
  zero-length sentinel so cloth / terrain / sky / transparent keep R1 behaviour.
- **Routing fix (load-bearing):** skinned/morphed items are now excluded from instance
  grouping so each forms a single-instance batch routed through the skinning draw with
  `u_hasBones=true`. This also repairs a **latent R1-era bug** where ≥2 skinned meshes
  sharing a mesh+material would batch together and render at **bind pose** (the instanced
  path forces `u_hasBones=false`). Shared-mesh skinned crowds now animate visibly — a
  visual re-baseline of any such scene is expected.
- **Formula Workbench (Rule 6):** the disocclusion strength `u_disocclusionAlpha` ships
  as a conservative `α = 1.0` placeholder with a `TODO: revisit via Formula Workbench`;
  a launch-time grazing-angle / ghosting spot-check gates the α=1.0 ship-or-block decision.
- **Tests:** CPU-mirror parity (`motion_vector_math.h`: `morphAndSkinPosition`,
  `computeAnimatedMotionVectorUV`, `computeDisocclusionVMask`) + animator prev-pose lag,
  the routing guard, and the three-attachment Framebuffer infra — 10 new tests, full
  suite green. R1's base-position parity test is replaced (deliberate behaviour change).
  Design-of-record: `docs/phases/phase_10_rendering_design.md` §9.

### 2026-06-19 Phase 10 Rendering — R1 motion vectors via geometry-pass MRT (overlay dropped)

**Slice R1 core — emit motion vectors from the main scene pass; delete the
per-object overlay re-draw.** The TAA motion buffer used to be built by two passes:
a full-screen camera-motion pass, then a *second full re-rasterisation of every
opaque object* (`motion_vectors_object.{vert,frag}.glsl`) to overwrite motion where
geometry sat. R1 removes that redundant geometry pass: the main scene shader now
emits object motion directly into a second MRT attachment (the R1.0 Framebuffer
work), and the retained full-screen pass becomes a cheap *combine* that selects
object motion where the opaque pass wrote it (coverage flag), camera-reprojection
motion elsewhere (cloth / terrain / water / particles, and behind transparent), and
(0,0) on sky. **Net: one whole opaque-geometry pass removed per TAA frame.**

- **Scene shader** (`scene.vert/frag.glsl`): motion computed from the **raw base
  object-space position** (pre-skin/pre-morph) for both terms — so skinned/morph
  meshes keep byte-identical rigid-body motion, exactly as the overlay did (animated
  motion is R2). Written to MRT `location = 1` before any early return; `.b` carries
  the coverage flag, gated by `u_writeMotion`.
- **Three prev-model paths**, each sourcing the previous-frame matrix from the same
  `m_prevWorldMatrices` cache the overlay used: MDI via a new SSBO at **binding 4**
  (`IndirectBuffer`), legacy instancing via per-instance attributes **12–15** (a
  parallel instance VBO + `Mesh::setupPrevInstanceAttributes`), and the per-entity
  `drawMesh` path via a `u_prevModel` uniform.
- **Attachment-1 colour mask** enabled only around the opaque `renderItems` draws and
  disabled for cloth/skybox/transparent, so passes that don't emit valid motion (or
  use a different shader) leave the motion attachment at its cleared value — the
  combine resolves those to the camera fallback. Mask restored to default at the end
  of `renderScene()`.
- **Mesa constraint:** `scene.vert.glsl` declares binding 4 unconditionally, so a
  `m_dummyPrevModelSSBO` is bound at frame start (and restored after the MDI draw),
  mirroring the existing `m_dummyModelSSBO`.
- The `--isolate-feature=motion-overlay` diagnostic is **repurposed**: it now gates
  `u_writeMotion` (off → combine falls back to camera-only motion everywhere).
- Deleted `motion_vectors_object.{vert,frag}.glsl` and `m_motionVectorObjectShader`.
- Verified end-to-end on the RX 6600 (Mesa 26.1.2): scene + combine shaders compile
  and link with the MRT outputs, and 24 live TAA-mode visual-test captures render
  with zero GL errors. Full unit suite green (3480 tests). Design-of-record:
  `docs/phases/phase_10_rendering_design.md` §4.1–§4.5.

### 2026-06-19 Phase 10 Rendering — R1.0 Framebuffer MRT support (motion-vector foundation)

**Slice R1, commit 1 of N — `Framebuffer` second colour attachment.** Extends the
`Framebuffer` wrapper to optionally allocate a second colour attachment
(`GL_COLOR_ATTACHMENT1`) for multiple-render-target (MRT) output, the foundation
for emitting motion vectors directly from the geometry pass (and reused later by
R2's prev-normal buffer and R4's SSGI buffers). New `FramebufferConfig::secondColorAttachment`
flag (default off — all existing single-attachment FBOs are byte-for-byte unchanged),
a second `m_colorAttachment1` texture wired through `create()`/`cleanup()`/`resize()`/
move-ctor/move-assignment, `glNamedFramebufferDrawBuffers` enabling both draw buffers,
and `bindColorTexture(unit, attachmentIndex)` to sample attachment 1. Adds
`clearSecondAttachment()` — a per-attachment `glClearNamedFramebufferfv(…, GL_COLOR, 1, 0)`
that zeroes the motion attachment independent of the scene clear colour, because a
single `glClear` writes the global clear-colour into *every* draw buffer (a scene with
blue ≥ 0.5 would otherwise falsely flag every pixel as motion-covered). Covered by 5 new
tests in `tests/test_framebuffer.cpp` (FBO completeness, draw-buffer enumeration, the
clear-to-zero-under-non-zero-clear-colour guard, attachment-1 binding), all green on the
RX 6600. Design-of-record: `docs/phases/phase_10_rendering_design.md` §4.0.

### 2026-06-19 Phase 10 fog — slice 11.10 editor FogPanel (Fog bundle complete)

**Slice 11.10 — editor FogPanel.** A dockable ImGui panel (Window → Fog) that
exposes every per-scene fog knob on the active renderer, mirroring the AudioPanel
four-tab shape: **Distance** (`FogMode` + distance-fog colour/start/end/density),
**Height** (exponential height fog + the sun-inscatter lobe), **Volumetric**
(froxel medium scattering/extinction/anisotropy, density noise, god-ray gain +
edge margin, and the placeable mist / ground-fog volume list from slice 11.11),
and **Debug** (froxel grid dims, volume count vs `MAX_FOG_VOLUMES`, over-cap
indicator). New `FogPanel : public IPanel` in `engine/editor/panels/fog_panel.{h,cpp}`,
registered through the Ed5 `PanelRegistry` so it gets a Window-menu toggle for
free. The renderer stays the single source of truth — scalar params round-trip
through the existing getters/setters each frame; the fog-volume working set is
seeded from `renderer.fogVolumes()` once per open (so scene-loaded volumes aren't
clobbered) and pushed back on change.

This slice **resolves the `TODO 11.10` markers** left by slices 11.5/11.8/11.11:
the volumetric medium + density-noise constants and the god-ray edge margin —
previously inlined literals in the per-frame `FrameParams` build — are lifted
into two authored POD structs, `VolumetricFogParams` and `GodRayParams`
(`engine/renderer/volumetric_fog.h`), with renderer get/set accessors. The
struct **defaults reproduce the prior inlined literals byte-for-byte** (a parity
guard test pins them; full regression confirms the lift changed only indirection,
not GPU inputs). A new god-ray *intensity* gain multiplies the existing edge
visibility (default 1.0 = unchanged); `edgeMargin` replaces the
`GOD_RAYS_EDGE_MARGIN` constant.

**Scope decision (per CLAUDE.md Rule 5 — workarounds/deferrals logged).** The
god-ray radial-blur *sampling* constants (`NUM_SAMPLES`, `DENSITY`, `DECAY`,
`WEIGHT`, `EXPOSURE`) stay inlined in `god_rays.frag.glsl`, and the `F_turb` /
octave look-constants stay inlined in the `fogVolumeDensity` CPU/GLSL twin — the
former because exposing five per-tap uniforms has marginal authoring value at a
real shader cost, the latter because they **must** remain literals for the
bit-exact CPU↔GPU parity extractor (design §6.2). Both keep their existing
`TODO 11.10 / Formula Workbench` markers. With 11.10 done, the **Phase 10
Fog / Volumetric bundle is complete** (11.6 froxel core, 11.8 density noise,
11.11 mist volumes, 11.5 god rays, 11.10 panel; 11.7 phase-function dropped).

### 2026-06-18 Phase 10 fog — slice 11.5 screen-space god rays

**Slice 11.5 — screen-space god rays (crepuscular light shafts).** A cheap
radial-blur light-shaft pass (Kenny Mitchell, *GPU Gems 3* ch. 13) for when the
volumetric froxel path isn't producing god rays — the High-preset shafts come
free from per-froxel sun shadowing, so this is the fallback for when volumetric
fog is off. Two new shaders on the shared screen-quad vertex shader:
`god_rays.frag.glsl` does a half-resolution radial gather from each pixel toward
the sun's screen position, accumulating the HDR scene radiance only where the
pixel is sky (reverse-Z depth ≈ 0, point-sampled) so geometry occludes the
shafts; `god_rays_combine.frag.glsl` additively upsamples the result into the
pre-bloom HDR scene (so the shafts bloom and feed auto-exposure). Inserted in
the composite path *before* the bloom block, reading the live AA-resolved
`hdrSourceFbo`. New pure CPU helper `godRaysSunScreenInfo()` projects the
directional light (a point at infinity) to screen UV and computes an edge fade
so shafts don't pop as the sun crosses the frustum; the per-pixel gather is GPU.
Gated by a new `godRaysEnabled` accessibility flag **and** `!volumetricActive`
(avoids double shafts), skipped when there's no directional light or the sun is
behind the camera; the accessibility "safe" preset turns it off (shaft sweep is
motion). The flag is plumbed through all five settings sites (struct +
`operator==` + `safeDefaults()` + the `Settings` JSON mirror + the wire
transfer). New tests: `VolumetricFogGodRays` CPU suite (dead-ahead → centred /
full intensity, behind-camera / perpendicular → not visible, partial edge fade,
far-off-screen → 0, zero-margin hard cut) and `GodRaysShadersCompileAndLink` GPU
smoke. "God rays off" is structural (the gate skips the pass entirely). See
`docs/phases/phase_10_fog_design.md` §5.

### 2026-06-18 Phase 10 fog — slice 11.11 mist / ground-fog volumes

**Slice 11.11 — placeable mist / ground-fog volumes.** The volumetric inject
pass now accepts localized fog volumes (e.g. morning mist around the Bronze
Laver, dust near the altar). New `FogVolume` / `FogVolumeShape` data model +
`fogVolumeDensity()` CPU spec (`engine/renderer/volumetric_fog.{h,cpp}`): a box
or sphere with a soft `edgeSoftness` falloff (1 at the core, smoothly to 0 at
the extent; hard step when softness is 0) and optional animated turbulence that
reuses the slice-11.8 value-noise FBM (`animSpeed` scrolls it). Each volume adds
`density·falloff` extinction and `colour·density·falloff` scattering to the
froxels it overlaps. Volumes upload as a `std430` SSBO (binding 1) capped at
`MAX_FOG_VOLUMES = 32`; over-cap volumes are dropped with a throttled warning
(logged once when the count changes, not per frame — CLAUDE.md "no silent
caps"). The turbulence FBM is skipped wherever the falloff is already 0 (froxel
outside the volume), keeping the per-froxel loop cheap. Plumbed through
`VolumetricFogPass::FrameParams::volumes` and `Renderer::setFogVolumes()`; empty
by default (the Fog editor panel, slice 11.10, will author them). Reduce-motion
accessibility freezes each volume's turbulence scroll, matching the noise-drift
rule. New tests: `VolumetricFogVolume` CPU suite (core/outside/monotonic
falloff, hard-edge step, sphere radial symmetry, static-vs-animated, unit-
interval bound), `GlslFogVolumeDensityMatchesCpuReference` GPU parity (extracts
the GLSL falloff + noise chain, pins it to the CPU spec within `1e-4 +
1e-3·|cpu|`), plus full-dispatch `FogVolumeIncreasesExtinction` and
`OverCapVolumesAreDroppedNoCrash`. 60 FPS gate re-verified with a representative
heavy scene (12 localized volumes, 6 animated, real perspective projection) on
the RX 6600, inside the 2.0 ms fog-stack budget. See
`docs/phases/phase_10_fog_design.md` §6.

### 2026-06-18 Phase 10 fog — slice 11.8 density noise + slice 11.7 dropped

**Slice 11.8 — fog density noise.** The volumetric inject pass
(`assets/shaders/volumetric_inject.comp.glsl`) now modulates the uniform froxel
medium with a drifting 3-octave value-noise FBM, so fog reads as non-uniform
haze instead of a flat grey wash. New CPU spec `fogDensityNoise()` +
`FogNoiseParams` (`engine/renderer/volumetric_fog.{h,cpp}`), mirrored
bit-for-bit in the shader by an integer hash (never sin-hashing) so the CPU↔GPU
parity test is tight. Animated by a world-space domain scroll
(`windVelocity·time`) with no temporal-reprojection dependency; reduce-motion
accessibility freezes the drift. Enabled by default with provisional look
constants (frequency 0.03, strength 0.5, 3 octaves) until the Fog editor panel
(11.10) exposes per-scene controls; `noise.enabled=false` writes the uniform
medium byte-for-byte (equivalence preserved, pinned by the existing
default-params dispatch tests). New tests: `VolumetricFogNoise` CPU suite
(range / determinism / animation / strength-0 / octave clamp) and
`GlslDensityNoiseMatchesCpuReference` GPU parity (extracts the whole GLSL noise
chain and pins it to the CPU spec within `1e-4 + 1e-3·|cpu|`). 60 FPS gate
re-verified with noise on (full 160×90×64 dispatch, RX 6600, inside the 2.0 ms
fog-stack budget).

**Slice 11.7 (Workbench-fit Schlick phase) dropped** after pre-implementation
verification (Rule 13). Fitting Schlick to Henyey-Greenstein cannot meet a
useful accuracy bound over the needed anisotropy range (HG peaks ≈62 at
g=0.95, cosθ=1; best fit error ≈67 there, ≈0.03 abs / ≈9% even over the
realistic g≤0.6 range), there is no perf pressure to replace HG
(`pow(x,1.5)`=`x·√x` is cheap; the fog stack is far inside budget), and the fit
needs a cross-formula Workbench capability that does not ship. The scatter pass
keeps the exact analytic HG phase (its parity test is unchanged). Scope note
per project rule 5: the cross-formula-fit gap is logged to ROADMAP as **FW W9**.
See `docs/phases/phase_10_fog_design.md` §7.

### 2026-06-18 Phase 10 fog — slice 11.6 volumetric froxel pipeline (now user-visible)

The GPU half of slice 11.6: a `VolumetricFogPass` subsystem
(`engine/renderer/volumetric_fog_pass.{h,cpp}`) that owns two RGBA16F froxel
3D textures and drives the three compute passes —
`assets/shaders/volumetric_{inject,scatter,integrate}.comp.glsl` (inject the
participating medium → single-scatter sun inscattering → front-to-back
Beer-Lambert accumulation). This is the engine's first use of `image3D` /
`glBindImageTexture`.

Pinned per CLAUDE.md Rule 7 (CPU spec ↔ GPU runtime): added
`froxelSliceBoundaryViewDepth` and `henyeyGreensteinPhase` references to
`engine/renderer/volumetric_fog.{h,cpp}`. New headless GPU parity tests
(`tests/test_volumetric_fog_gpu.cpp`) read froxel texels back and check them
against the closed forms — Beer-Lambert transmittance, the energy-conserving
first-slab inscatter integral, and the GLSL phase function vs the CPU
reference — plus 8 new pure-math unit tests (slice-boundary depths; HG phase
normalisation, including a numerical sphere-integral-to-unity check).

**Part B1 — per-froxel sun shadowing + accessibility toggle (still internal).**
The scatter pass now samples the cascaded shadow map per froxel
(`sunVisibility()` in `volumetric_scatter.comp.glsl`), gated by
`u_csmCascadeCount` so count 0 stays byte-identical to the unshadowed path the
parity tests pin — this is the light-shaft / god-ray contribution (design §5).
The cascade selection + `proj*0.5+0.5` / `z-bias>occluder` compare mirror the
scene pass exactly so froxel shadows agree with surface shadows; `FrameParams`
carries the CSM cascade splits / light-space matrices / `invView`, and the
pass binds a 1×1 "lit" fallback depth array when no map is supplied (Mesa
declared-sampler completeness). A new headless GPU test
(`CsmShadowGatesSunInscatter`) drives a synthetic fully-lit vs fully-occluded
map and asserts the lit case reproduces the unshadowed closed form while the
occluded case integrates to zero. The accessibility `volumetricFogEnabled`
toggle now persists end-to-end (struct + wire + JSON + `safeDefaults()→false`),
and the stale "disables temporal reprojection" note on `reduceMotionFog` is
corrected (temporal is a Phase 13 upgrade). The toggle is forward-compat
scaffolding until its consumer — the composite per-pixel froxel sampling — and
the on-hardware 60 FPS budget land in **part B2**.

**Part B2 — composite wiring + on-by-default light haze (user-visible).** The
HDR composite (`screen_quad.frag.glsl`) now samples the integrated froxel
volume: when `volumetricFogEnabled` is set it reconstructs each opaque pixel's
view-space depth, maps it to the exponential froxel slice (`volumetricSliceCoord`,
pinned to `viewDepthToFroxelSlice()` by a new GPU parity test), and composites
`C_out = transmittance·C_scene + inscatter`, **replacing** the analytic
distance/height term (design §4.2 — no double-fog); when unset, the analytic
path is byte-identical (the volumetric branch wraps it in an `else`). `Renderer`
now owns the `VolumetricFogPass`, dispatches the three compute passes each frame
before the composite, and builds `FrameParams` from the camera + the cascaded
shadow map — so the per-froxel god-ray shadowing runs whenever a directional
light is present. `CascadedShadowMap` gained a raw `depthTextureArray()`
accessor so the scatter pass binds the shadow array itself. Volumetric fog ships
**on by default at a light-haze density** (~4× thinner than the neutral medium —
≈22 % extinction at 50 m, reads as atmosphere not thick fog) with a slight
forward anisotropy for soft sun-facing shafts; per-scene density tuning lands
with the Fog editor panel (slice 11.10). New tests: a Release-gated GPU
benchmark (`tests/test_fog_benchmark.cpp`) times the full 160×90×64 dispatch and
gates it under the 2.0 ms fog-stack budget on the RX 6600 (hard 60 FPS floor —
measured well within), plus the `volumetricSliceCoord` CPU↔GPU parity test.

### 2026-06-17 Formula Pipeline — path-tracer formula coverage (3D_E-0006..0012)

Eleven new scalar formula templates in `engine/formula/physics_templates.cpp`
(library 27 → 38 builtins): cosine-hemisphere / GGX-VNDF / MIS-power PDFs
(`sampling`), the SVGF denoiser-weight family + adaptive-sample-count
(`denoise`), Russian-roulette survival (`pathtrace`), and exact IEC sRGB
encode/decode (`color`). These are exported as GLSL for the external DOOM_Ants
Vulkan path tracer; tunable coefficients stay named so the consumer re-fits
them. The vector sample-direction routines stay hand-written (no coefficients
to fit; the scalar AST has no vec3 algebra). Design + 4 cold-eyes loops:
`docs/research/pathtracer_formula_coverage_design.md`.

Security: `FormulaDefinition::fromJson` now validates the formula name and
input names (`[A-Za-z_][A-Za-z0-9_]*`, the same AUDIT §H11 gate already on
`ExprNode`), structurally closing a GLSL-identifier-injection and
output-path-traversal vector that an untrusted `library.json` would otherwise
reach through the new `--export-glsl` verb; GLSL comment text is CR/LF
-sanitised at the emit site. Tooling changes live in the Formula Workbench
(`tools/formula_workbench/CHANGELOG.md`, v1.19.0): `--export-glsl`,
batch `--self-benchmark <dir>`, and always-on provenance comments.

### 2026-06-11 Localization L6 — coverage lint + missing-keys overlay + HUD benchmark

Sixth and final slice of the Phase 10 Localization bundle. Adds the tooling
that keeps the string-table honest and pins the text-pass performance budget.

- **`tools/localization_audit.py`** — a strict-by-default regex line-scan
  (reviewer decision 4). Fails the build on (1) a user-visible string literal
  at a known text sink (`renderText2D/3D`, `setText`, `.text =`, `UILabel` /
  `UIWorldLabel` ctor) not wrapped in `tr()`, and (2) a literal `tr("key")`
  absent from the reference `en.json`. Secondary-language coverage (he/el/la)
  is report-only — runtime English-fallback makes an untranslated secondary
  string a non-bug. `--lint` downgrades 1+2 to warnings; a trailing
  `// i18n-exempt` suppresses check 1. Wired as the `LocalizationAuditStrict`
  ctest gate. The one pre-existing hardcoded sink (`"CLEAR"` in the keybind
  row) was migrated to `tr("ui.keybind.clear")` so the strict gate passes
  tree-wide from day one.
- **Editor "missing keys" overlay** — `LocalizationDebugPanel` (Window →
  Localization Keys) lists keys present in `en.json` but missing from the
  active language: the translator worklist. Backed by
  `LocalizationService::missingKeys()` + `StringTable::keys()`. Dev-facing /
  English-only (editor i18n is out of scope).
- **HUD-pass benchmark** — `tests/test_text_renderer_perf.cpp` times the CPU
  text-shaping + quad-emit cost for a 20-label / 800-glyph workload (median of
  8 frames) against the ≤ 0.30 ms / frame budget (§ 1 / § 9). The GL flush
  (`endBatch2D`) sits outside the timed span — § 9 pins GPU cost as unchanged.
  The gate enforces only in optimised builds on real-GPU renderers; under a
  Debug build or a software rasteriser it runs the path and SKIPs the
  assertion (the wall-clock isn't comparable to the budget there).
- **Tests** (§ 8 tests 21-23): the audit catches a fixture hardcoded literal
  (and honours the exempt comment); the missing-keys list reports exactly the
  untranslated keys; the HUD benchmark stays within budget. Full suite green.

### 2026-06-11 Localization L5 — settings language picker + schema v2→v3

Fifth slice of the Phase 10 Localization bundle (follows L4's string table +
service). The active UI language is now a persisted setting with a live-apply
picker, so a user can switch language at runtime and have the choice survive a
restart.

- **`LocalizationSettings`** — a new top-level `Settings` group carrying one
  field, `language` (BCP-47 short tag, default `"en"`). Its own group rather
  than an accessibility field (reviewer decision 2): language is a primary
  choice, not an accommodation. `validate()` falls an unrecognised code back
  to `"en"` so a hand-edited file can't drive the service into a missing
  table.
- **Schema migration v2 → v3** (`settings_migration.{h,cpp}`) —
  `migrate_v2_to_v3` inserts the `localization` block (`language: "en"`) into
  pre-v3 files; `kCurrentSchemaVersion` bumped 2 → 3.
- **Live-apply path** — `LocalizationApplySink` + `LocalizationServiceApplySink`
  (`settings_apply.{h,cpp}`) route a language change through `SettingsEditor`
  into the registered `LocalizationService`, which hot-swaps the active table
  and publishes `LanguageChangedEvent`. The sink no-ops when the code is
  unchanged so unrelated edits (a volume drag) don't reload the table or
  re-fire the event. Wired in `engine.cpp`; `forceLiveApply()` at boot applies
  a persisted non-default language.
- **Picker UI** — a dedicated **Language** tab in the settings editor panel
  with a four-language dropdown (English / Hebrew / Greek / Latin) + a
  per-tab restore-default button.
- **Tests** (§ 8 tests 18-20): v2→v3 migration populates the language;
  `language` round-trips through save/reload; mutating the setting through the
  editor hot-swaps `tr()` output; plus a regression test pinning the
  no-op-when-unchanged sink contract. Full suite 3387 green.

### 2026-06-10 Localization L4 — string table + localization service

Fourth slice of the Phase 10 Localization bundle (follows L3's RTL reorder).
User-facing strings can now be authored as keys resolved at runtime through a
per-language table, instead of being hardcoded at the call site — the
foundation for the language picker (L5) and the CI string-coverage lint (L6).

- **`StringTable`** (`engine/localization/string_table.{h,cpp}`) — a flat
  key→value table loaded from one JSON file per language via the existing
  `JsonSizeCap` helper. `get(key)` returns the value on a hit and the key
  itself on a miss (a missing translation renders the key, never a blank);
  `contains()` / `size()` round out the surface. A failed load (missing /
  oversized / malformed) leaves the previously-loaded table intact. In Debug
  builds (`VESTIGE_LOCALIZATION_WARN_MISSING`) a miss is logged once per key
  per session for QA; Release keeps the lookup branch-free.
- **`LocalizationService`** (`engine/localization/localization_service.{h,cpp}`)
  — an `ISystem` holding the active + reference (English) tables.
  `setLanguage(code)` loads `<dir>/<code>.json`, swaps the active table, and
  publishes a `LanguageChangedEvent` on the engine event bus so panels can
  re-fetch their strings; a failed load keeps the current language and
  publishes nothing. `tr(key)` resolves in the locked order active → English →
  key. A free `Vestige::tr(key)` forwards to the registered service via the
  SystemRegistry (returns the key when none is registered, so unit tests /
  editor preview stay safe). Registered first among the domain systems.
- **`LanguageChangedEvent`** — one new event type on the existing bus (no new
  bus introduced).
- **Seed string tables** (`assets/localization/{en,he,el,la}.json`) — English
  is the authoritative reference; Hebrew/Greek/Latin carry initial menu
  strings (Hebrew is partial on purpose, exercising the English fallback).
  Secondary-language translations are seed-quality.
- **Proof of integration** — the main-menu buttons (`engine/ui/menu_prefabs.cpp`)
  now resolve their labels through `tr()` (`ui.menu.*` keys), the first
  call-site migration. Editor (ImGui) chrome stays English-only per design § 6.
- Tests (`tests/test_string_table.cpp`, `tests/test_localization_service.cpp`):
  lookup hit / miss-returns-key / failed-load-keeps-prior; English fallback,
  event-published-once, failed-switch-keeps-language-and-is-silent (§ 8 tests
  13–17). The `MenuPrefabsTest` fixture now registers an English service so the
  intent-wiring lookups resolve real labels. Full suite green.
- **CI fix (L2 regression).** `FontGLTest.MruCacheSkipsStackWalk` — added in L2
  as the first GL test to actually draw text — leaked 112 bytes of llvmpipe
  JIT shader-state under CI's headless software rasterizer (LeakSanitizer,
  Debug job only). Wrapped the draw in `ScopedLeakCheckDisable`, the project's
  documented mechanism for third-party process-lifetime allocations (see
  `engine/CMakeLists.txt` § "Debug sanitizers"). The leak cannot reproduce on a
  local hardware GL driver, which is why L2/L3 CI went red while local runs
  were green.

### 2026-06-10 Localization L3 — right-to-left (Hebrew) text reordering

Third slice of the Phase 10 Localization bundle. Hebrew text now displays
right-to-left instead of in logical (memory) order, which rendered backwards.

- **`engine/utils/rtl.{h,cpp}`** — a lightweight logical→visual reorder.
  `toVisualOrder(codepoints)` reverses each maximal run of Hebrew codepoints in
  place; LTR runs and trailing spaces before LTR text are left untouched. A
  multi-word Hebrew phrase reverses as one unit (interior spaces join the run),
  so word order is correct — not just letters flipped within each word.
  `containsRTL()` reports whether any RTL codepoint is present. This is
  **deliberately not** the full Unicode Bidirectional Algorithm (UAX#9): mixed
  Hebrew + embedded numerals have a documented wrong-rendering case (design § 6),
  out of scope until a use case needs it. RTL = Hebrew today (reuses
  `utf8::isHebrew`); Arabic etc. fold in later by extending the predicate.
- **TextRenderer integration** — the three rendering paths (2D, 3D world,
  height-map) now decode the string and apply the visual reorder before
  emitting glyphs. Decoding uses a reused scratch buffer so the steady-state
  HUD pass stays allocation-free; the reorder is a no-op for pure-Latin text
  (one extra O(n) scan, no heap). `measureTextWidth` is unchanged — width is
  order-independent. The glyph-cap on over-long strings now clips in logical
  order before reordering, so a truncated RTL string keeps its logical head.
- Tests (`tests/test_rtl.cpp`): Latin passthrough, Hebrew reverse, mixed-run
  reversal, multi-word-phrase-as-unit, trailing-space-stays-LTR, empty input,
  `containsRTL` detection, and in-place/value-form parity. Full suite green
  (3377). Per-slice cold-eyes converged clean (one LOW truncation-order finding
  fixed).

### 2026-06-10 Localization L2 — multi-script font stack + bundled Hebrew serif

Second slice of the Phase 10 Localization bundle (follows L1's UTF-8 decoder +
codepoint Font API). The text renderer can now draw Latin, Greek, and Hebrew
from a single call site, with each script served by its own font atlas.

- **`FontStack`** (`engine/renderer/font_stack.{h,cpp}`) — an ordered font
  fallback chain. `lookup(codepoint)` returns the first font that has a real
  glyph; on a miss it returns the first font's `?` fallback (never null), so a
  pasted CJK/unsupported codepoint degrades to a visible box rather than a
  crash. Per-script atlases live in separate `Font` instances.
- **Bundled `assets/fonts/frank_ruhl_libre.ttf`** (SIL OFL 1.1) — a dedicated
  biblical-Hebrew serif by Yanek Iontef, the open-source revival of the classic
  Frank Rühl typeface. Chosen over the GPLv2 Culmus "Frank-Ruehl CLM" (which has
  no font-embedding exception — unsafe to bundle commercially). `ASSET_LICENSES.md`,
  `THIRD_PARTY_NOTICES.md`, and `assets/fonts/OFL.txt` updated to enumerate five
  bundled OFL fonts.
- **TextRenderer default stack** — `initialize()` now builds a 2-font stack: the
  passed UI face loaded with Latin + Greek ranges, plus Frank Ruhl Libre with the
  Hebrew range (auto-located in the same fonts dir; a missing Hebrew face is
  non-fatal — Hebrew degrades to the fallback glyph rather than blocking boot).
- **Per-font draw split** — all four glyph paths (2D, batched HUD, 3D world,
  height-map) group glyphs by source font and issue one bind+draw per font. A
  pure-script string (the HUD case) stays a single bind+draw, identical cost to
  pre-L2. A one-element MRU cache in the renderer skips the stack walk for
  consecutive same-font glyphs, so pure-script runs cost the same per glyph as
  the single-font baseline. The batched HUD buffers are reused across frames
  (capacity retained) — the steady-state HUD pass remains allocation-free.
- The temporary `Font::getGlyph(char)` shim from L1 is removed; callers use the
  `uint32_t` form.
- Tests: Hebrew/Greek coverage (≥27 Hebrew letters, ≥120 Greek glyphs), 2-font
  routing to distinct atlases, miss→fallback, MRU-skips-stack-walk, and a
  pre-init `measureTextWidth` null-safety regression test. Full suite green
  (3369 tests). Measured combined runtime atlas ≈ 0.8 MB (Latin+Greek 455 +
  Hebrew 53 glyphs) — well under the design's 4 MB ceiling, so the existing
  multi-row shelf packer was kept (no skyline-packer rewrite needed).

### 2026-06-10 Test harness — fix LeakSanitizer suite failure at root (drop suppression file)

The ASAN test build failed the whole suite under LeakSanitizer. Two distinct
third-party process-lifetime allocations were the cause, both now fixed at
source rather than masked:

- **Pango/fontconfig (~6.5 KB, the bulk):** on Wayland, GLFW loaded libdecor's
  GTK plugin for window decorations, pulling in Pango → GLib → fontconfig
  (`FcInit`). The hidden 16×16 test window needs no decorations, so the fixture
  now sets `glfwInitHint(GLFW_WAYLAND_LIBDECOR, GLFW_WAYLAND_DISABLE_LIBDECOR)`
  — the leaky library is never loaded.
- **GLFW/Mesa init+teardown and llvmpipe JIT shader state:** genuinely
  unfreeable driver allocations. New `tests/lsan_guard.h` (`ScopedLeakCheckDisable`,
  a no-op without a sanitizer) brackets the exact third-party call sites —
  GLFW init/teardown in `gl_test_fixture.cpp` and the `glDrawArrays` in
  `ShaderProgram::run`. More precise than a symbol suppression, and it works
  even when the fast unwinder can't symbolize the driver DSO (where the old
  `leak:glfwInit` entry silently missed and the leak surfaced as
  `<unknown module>` — the actual failure).

`asan_suppressions.txt` and its `LSAN_OPTIONS` ctest wiring are **deleted** — the
suite is now leak-clean under default options with zero suppressions. Verified
across native (radeonsi) full suite, llvmpipe (software), and the CI-equivalent
X11+llvmpipe path under Xvfb: 0 leaks each.

### 2026-06-10 Localization L1 — UTF-8 decoder + codepoint Font API

First shippable slice of the Phase 10 Localization bundle
(`docs/phases/phase_10_localization_design.md`). Lands the foundation that
lets the text renderer address any Unicode codepoint instead of truncating
multi-byte text into garbage. Additive for ASCII call sites — identical
output; non-ASCII previously rendered as mojibake.

- **utf8 codec** (part 1, committed 2026-06-06) — `engine/utils/utf8.{h,cpp}`:
  pure-function `decodeAt` / `decode` / `encode` / `isHebrew` / `isGreek`,
  with 11 conformance tests (invariants UTF8-INV-1..5; U+FFFD-on-invalid per
  Unicode TR-36).
- **Font codepoint API** — `Font`'s glyph map key migrates `char` → `uint32_t`;
  `getGlyph(uint32_t)` plus a temporary `char`-overload shim (L1 only, removed
  in L2) that zero-extends 0x80..0xFF to avoid sign-extension. New
  `Font::hasGlyph(uint32_t)` (real-glyph presence query) and
  `GlyphInfo::operator==` (field-wise). `loadFromFile` gains a
  `ranges = ASCII_RANGE` parameter (`CodepointRange` + Latin/Greek/Hebrew
  range constants); the load now skips codepoints the face lacks
  (`FT_Get_Char_Index == 0`) so `hasGlyph` never reports a `.notdef` box.
- **Text-renderer migration** — the 4 glyph loops (2D / 3D / height-map /
  measure) walk UTF-8 codepoints via `utf8::decodeAt`; per-call emission caps
  preserved.
- **Tests** — `Font.AsciiBackwardCompat` (real GL load of `arimo.ttf`, proves
  the 2-arg default == explicit `ASCII_RANGE`), range-scoping + Greek-range
  load tests, headless `operator==` / `hasGlyph` tests, and an ad-hoc UTF-8
  decode timing probe (non-gating; superseded by the L6 HUD-pass benchmark).
  Full suite green (3365 tests). Per-slice cold-eyes review run on the diff —
  clean (no CRITICAL/HIGH/MEDIUM).

### 2026-06-01 CE1–CE17 — Cold-eyes 2026-05-18 documentation follow-ups (16 of 17)

Closed the deferred documentation-review follow-ups (sibling sweep to the
Ts20 test-audit bundle). CE3 (land `engine/utils/result.h`) stays deferred
as a code slice; CE18 was opened for a pre-existing physics-spec layer-model
drift surfaced during the cold-eyes pass on this bundle.

- **CE1** — clang-tidy settled as per-developer config (no shared `.clang-tidy`,
  none planned); `CODING_STANDARDS.md §15` + `AUDIT_STANDARDS.md §3` de-hedged.
- **CE2** — pinned Dear ImGui (`4cb21e4a`), imgui-filebrowser (`47a18845`),
  ImPlot (`1351ab2c`) to exact commit SHAs in `external/CMakeLists.txt`
  (matching the ImGuizmo precedent; `GIT_SHALLOW` dropped for SHA pins).
  `THIRD_PARTY_NOTICES.md` "Branch-tracking deps" → "Branch-commit pins";
  `SECURITY.md §5` reconciled (incl. the stale Approved-Dependencies table).
- **CE4 / CE5** — locked settings-schema (v1→v2 shipped via Phase 10.5; v2→v3
  owned by Localization L5) and scene-format-version (1→2 owned by the audio
  music player doc) ownership in the relevant design docs.
- **CE6** — camera design §4.3 + CM7 rewritten to the approved `CinematicTake`
  bundle (§6 Q6).
- **CE7** — Phase 10.7 Slice A1 marked done (AudioBus field + serializer present).
- **CE8** — added `docs/phases/phase_10_index.md`.
- **CE9** — verified §8 budgets (8 specs already correct); fixed a redundant
  one-liner in `formula/spec.md`.
- **CE10** — `SPEC_TEMPLATE.md §15` codified open-only; audio spec migrated +
  renumbered.
- **CE11** — audio spec §5 streaming wording corrected to `stb_vorbis` for OGG.
- **CE12** — Phase 24 doc gained Accessibility + Change-log sections.
- **CE13** — renderer spec brittle line citations → function-name form.
- **CE14 / CE15** — verified (ARCHITECTURE §19 audit IDs valid; physics Q16
  drift already fixed in §30 — Q16 closed to §16).
- **CE16** — Table of Contents added atop `ROADMAP.md` and `CHANGELOG.md`.
- **CE17** — local maintainer runbook (`docs/RECOMMENDED_ROUTINES.md`,
  gitignored) refreshed: stale `apps/benchmark`/`apps/walkthrough` paths →
  `build/bin/vestige`; audit-report template inlined.

Cold-eyes review (4 cold loops) on the edited spec/design docs found and fixed:
a stale Jolt pin (`v5.2.0` → `v5.3.0`) across physics spec §3/§14/§15, a `§9 Q6`
→ `§6 Q6` mislabel, an `external/CMakeLists.txt:NNN` citation regression (line
numbers shifted by the CE2 edit — de-line-numbered in 6 docs), spec
header-vs-changelog version drift, and several smaller accuracy fixes.

### 2026-05-20 Ts20-PA* — parametrise repeated test bodies (6 items)

`/test-audit` 2026-05-18 Ts20 flagged 6 parametrisation findings where
near-identical test bodies differed only in data. Each collapses into a
table-driven `TEST_P` (or a shared helper where the assertions differ):

- **Ts20-PA1.** `tests/test_caption_map.cpp` — the four `FiresOnPlaySound*`
  announcer tests became one `TEST_P` over a `PlaySoundInvoker` table (one
  non-capturing lambda per `playSound*` overload).
- **Ts20-PA2.** `tests/test_color_vision_filter.cpp` — the three
  `*CoefficientsMatchBrettel` tests became one `TEST_P` over
  `{mode, expected matrix}`, comparing all 9 entries.
- **Ts20-PA3.** `tests/test_pbr_material.cpp` — the Metallic / Roughness /
  Ao / EmissiveStrength / Clearcoat / ClearcoatRoughness clamp tests became
  one `PbrScalarClamp` table (below-floor / above-ceiling / round-trip per
  field); `ClearcoatDefaultsAndClamping` slimmed to a defaults-only test.
- **Ts20-PA4.** `tests/test_editor_viewers.cpp` — extracted a
  `findTemplate(GameTemplateType)` helper returning `std::optional`; the six
  per-type `*Config` tests now use it instead of re-walking `getTemplates()`.
- **Ts20-PA5.** `tests/test_instanced_rendering.cpp` — the two threshold
  tests now assert batch size against the path-deciding constant
  `Renderer::MIN_INSTANCE_BATCH_SIZE` instead of a bare literal `2`. That
  constant was moved from `private` to `public` in `renderer.h` so the test
  tracks the live threshold (no behaviour change; it is the same compile-time
  value the draw loop already consults).
- **Ts20-PA6.** `tests/test_ui_world_projection.cpp` — the three `FadeAlpha`
  regime tests became one `TEST_P` over `{fadeNear, fadeFar, distance,
  expectedAlpha}`.

Test-only except the `MIN_INSTANCE_BATCH_SIZE` visibility change noted above.

### 2026-05-19 CI — cache apt packages, SHA-pin every third-party action

Two robustness/speed follow-ups to `c768aff` (ccache + apt retry + drop
submodules):

1. **apt-get install cached via `awalsh128/cache-apt-pkgs-action`** in
   the 4 jobs that install build deps (linux-build-test × 2 configs,
   audit-tool-tier1, cmake-compat × 2 versions, release linux-release).
   Cache hits skip the Ubuntu mirror entirely (~30-60 s saved per job
   on warm runs), which also removes the most common transient-mirror
   failure mode that the `nick-fields/retry@v3` wrapper from c768aff was
   working around. Retry wrapper removed in the same step since cache
   hits are no-op against the mirror; cache misses are still subject to
   mirror flakes and need a manual re-run.

2. **SHA-pin every third-party action.** `actions/checkout`,
   `actions/cache`, `actions/upload-artifact`, `hendrikmuhs/ccache-action`,
   `jwlawson/actions-setup-cmake`, `softprops/action-gh-release`,
   `awalsh128/cache-apt-pkgs-action`. Floating tags (`@v6`, `@v2`)
   are mutable — a compromised maintainer credential can re-point a
   tag at a malicious commit and every CI run on the repo pulls it
   silently. SHA pins close that window. The `# vN` comment beside
   each SHA keeps the version intent legible. Manual bumps replace
   the previous "tag auto-tracks upstream" behaviour — accept the
   cost in exchange for the supply-chain guarantee. See GitHub's
   security hardening guide for Actions for the canonical
   justification.

3. **Drop `submodules: recursive` from release.yml** (both linux- and
   windows-release jobs) for the same reason c768aff dropped it from
   ci.yml: the repo has no submodules (verified — no `.gitmodules`),
   so the recursion is wasted IO.

### 2026-05-19 Ts20-DU* — extract test helpers for repeated setup blocks (10 items)

`/test-audit` 2026-05-18 Ts20 flagged 10 duplication findings where the
same setup boilerplate was copy-pasted across multiple tests. Each is
now a shared helper / fixture / parametric test:

- **Ts20-DU1.** `tests/test_animation_sampler.cpp` — quaternion 2-keyframe
  setup duplicated in `LinearQuatIdentityToRotation` and
  `LinearQuatMidpoint`. New `makeQuatChannel(q0, q1, interp)` helper
  mirrors the existing `makeVec3Channel`.
- **Ts20-DU2.** `tests/test_logger.cpp` — thread-spawn + atomic start
  barrier duplicated across two F9 concurrency tests. Extracted
  `runConcurrent(nThreads, body)` template helper.
- **Ts20-DU3.** `tests/test_lip_sync.cpp` — 13-shape ARKit blendshape +
  morph-target wiring identical in `LipSyncPlayerTest` and
  `LipSyncAmplitudeTest` fixtures. Extracted `setupLipSyncPipeline()`.
- **Ts20-DU4.** `tests/test_command_history.cpp` +
  `tests/test_command_history_dirty.cpp` — `IncrementCommand` test
  command defined twice. Promoted to new
  `tests/editor_command_test_helpers.h` with an optional `delta`
  parameter (defaulted to +1) that covers both prior signatures.
- **Ts20-DU5.** `tests/test_cloth_collision.cpp` — file-local
  `makeTriangle` / `makeQuad` / `makeCube` mesh helpers promoted to
  `tests/cloth_test_helpers.h` for use by other cloth-mesh tests.
- **Ts20-DU6.** `tests/test_cloth_presets.cpp` — w×h grid + spacing 0.5
  setup repeated in 13 live-param tests. New
  `clothLiveParamConfig(w, h)` helper in `cloth_test_helpers.h`;
  callers tweak one extra field afterwards.
- **Ts20-DU7.** `tests/test_fabric_material.cpp` — PhysicsWorld
  init/shutdown + Entity setup boilerplate repeated across 7
  CollisionShapes tests. Extracted `CollisionShapeTest` fixture with
  `setEntityAt(position, name)` helper; tests now `TEST_F` and skip
  the shutdown call (handled by fixture TearDown).
- **Ts20-DU8.** `tests/test_motion_matching.cpp` — `createTestSkeleton`
  + `createWalkClip` + 1-entry clips + `db.build` repeated across 5
  MotionDatabase tests. Extracted `MotionDatabaseFixtureTest` with
  `buildDb(duration, tags)`.
- **Ts20-DU9.** `tests/test_subtitle.cpp` +
  `tests/test_subtitle_renderer.cpp` — `makeLine` Subtitle builder
  defined twice. Promoted to new
  `tests/subtitle_test_helpers.h`.
- **Ts20-DU10.** `tests/test_ui_theme_accessibility.cpp` — Vellum and
  Plumbline contrast tests byte-identical save for the theme
  factory. Converted to a `TEST_P` over `ThemeRegister{name, factory}`
  with `INSTANTIATE_TEST_SUITE_P` covering both registers — adding a
  third register now means one entry in the `Values(...)`, not three
  new TEST blocks.

All 3232 tests still pass after the refactor. No functional changes
to production code; helpers extracted are pure-test machinery.

### 2026-05-02 CI fix — LSan suppressions for GL parity tests

The shader-parity slices (commit `0547944`, `23e26d9`) were the first to
spin up a real GL context inside `vestige_tests`, surfacing two distinct
LSan failure modes on the Linux Debug runner:

1. **Mesa llvmpipe internal allocations.** CI's software rasterizer
   lazily allocates pipe-state and pixel-buffer structures on the first
   `glReadPixels` call. Frames originate in a separately-loaded DSO that
   LSan cannot symbolize (`<unknown module>`), but the next named frame
   up is always our `Vestige::Test::ShaderProgram::run`. 14 GL parity
   tests (smoke + IBL + bloom + colour-grading) were leaking 56–112 B
   each.
2. **GLFW partial-init leak.** Test #1278 (`EnvironmentForces.WindVelocityDependsOnPosition`,
   non-GL) tripped on a 12 KB leak coming from `_glfwConnectX11` when
   `glfwInit()` reached partial X11 setup before failing for that
   subprocess (likely `xvfb-run` race when ctest forks `-j $(nproc)`
   workers). The existing `_glfwInitGLX` and `extensionSupportedGLX`
   suppressions covered sibling code paths but missed this one.

Both are third-party-library lifetime issues (driver / GLFW), the same
class as the pre-existing `extensionSupportedGLX` suppression — not
Vestige bugs. Fix is two new entries in `asan_suppressions.txt`:

- `leak:glfwInit` — single suppression at the public entry point covers
  every GLFW backend (X11, GLX, EGL, Wayland), supersedes the narrower
  `_glfwInitGLX` and `extensionSupportedGLX` (consolidated into one).
- `leak:Vestige::Test::ShaderProgram` — scope-limited to test-only
  helper, so production code can never accidentally hide a real leak
  here.

Verified locally on Mesa 26.0.5 / RX 6600: 15 / 15 GL parity tests
green under `LSAN_OPTIONS=suppressions=...`. Net zero behaviour change
on real-hardware paths; CI red→green expected.

### 2026-05-02 Test-suite cleanup — prune obsolete bloom CPU helpers

`tests/test_bloom_parity.cpp` (slice 4 of the shader-parity work) now
covers `bt709Luminance`, `karisWeight`, and `softThreshold` against the
real GLSL via 1×1 FBO readback. That obsoletes two stale helpers in
`tests/test_bloom.cpp`:

- **`brightPass` + 3 `BrightPass*` tests deleted.** The CPU helper
  asserted a *hard*-threshold contract (`luma > t ? color : 0`); the
  production shader does *soft* threshold with a `contrib / (contrib + 1.0)`
  knee. Tests passed because they were checking the (wrong) helper
  against itself, not against the shader. Real coverage now lives in
  `BloomParityTest.SoftThresholdMatchesCpuAcrossLumaBands`.
- **`GAUSSIAN_WEIGHTS` + 2 `Gaussian*` tests deleted.** The 5-tap weight
  array doesn't appear in any current bloom shader. Downsample is a
  13-tap Karis-weighted box; upsample is a 3×3 tent. Tests were
  asserting invariants of a function the engine doesn't use.

What stays in `test_bloom.cpp`: 3 luminance ratio tests + 3 composite
tests, all matching the actual shader contract (`color += bloom * intensity`
in `screen_quad.frag.glsl:270`). Headless / no-GL-context cost is
preserved as a first-line check.

Net: 11 → 6 BloomTest cases. Test count: 3207 → 3202 (− 5).

### 2026-05-02 Test-suite audit — critical assertion fixes (slice 1 of audit triage)

Cold-eyes audit of all 175 test files / 3192 test cases (8 parallel
auditors covering audio, cloth/physics, rendering, animation,
scene/loaders, editor/UI, formula/scripting, and cross-file duplicate
detection). Full triaged finding list lives in the conversation summary;
this commit lands the three mechanical assertion-quality fixes whose
verdict was unambiguous after author-side verification. Larger
deletions and the `cloth_solver_improvements` "rename vs delete"
tests are surfaced for explicit user direction rather than acted on
autonomously, per CLAUDE.md global rules 9 and 11.

- **`tests/test_cloth_simulator.cpp::ClothSimulator.WindAppliesForce`.**
  Replaced `EXPECT_TRUE(true)` (which discarded the 30-frame `avgX`
  drift the test had already computed) with the assertion the test
  always meant to make: `EXPECT_GT(avgX, x0)`. With +X wind and a
  symmetric initial cloth, the mean-X must shift positive; per-particle
  drift can have either sign because wind force depends on triangle
  orientation, so the *mean* is the right oracle. Identified by
  cold-eyes audit C1.
- **`tests/test_audio_mixer.cpp::AudioEvictionAdmission`.** Renamed
  `CriticalIncomingEvictsEvenIfAllElseCritical` →
  `CriticalIncomingDoesNotEvictWhenAllElseCritical_TieToIncumbent`.
  The body asserts the eviction sentinel `-1` (no eviction); the old
  name claimed the opposite. Body was correct, name was a lie.
  Identified by cold-eyes audit C11.
- **`tests/test_system_registry.cpp::SystemRegistryTest.InitializeAllSortsBeforeInit_Sy1`.**
  Replaced `Engine* fakeEngine = nullptr; registry.initializeAll(*fakeEngine);`
  (technical UB even though `MockSystem` ignores the reference — UBSan
  and future optimizers may trap; the in-test `cppcheck-suppress` +
  10-line comment treated the workaround as deliberate but the right
  fix was sitting at line 179 of the same file) with
  `registry.initializeAll(dummyEngine())`, the helper every other
  initialize test in the file already uses. Closes a CLAUDE.md global
  rule 1 violation. Identified by cold-eyes audit C13.

3192 / 3191 / 1 (1 pre-existing GL skip) — same baseline as before this
commit, verified locally.

### 2026-05-02 Test-suite audit — delete tests that assert nothing (slice 2 of audit triage)

Ten tests deleted across four files. All shared the same shape: their
bodies admit in-comment that they cannot construct the SUT without an
OpenGL context, so they fall through to either a tautological
`EXPECT_TRUE(true)`, an inlined reimplementation of the production
math, a bare `GTEST_SKIP()`, or `std::ofstream` in place of the
production atomic-write path. The remaining contracts are covered by
integration tests that do have a GL context. Net: -10 unit tests, -1
pre-existing skip, -200 LOC, no coverage loss.

- **`tests/test_skybox.cpp` removed entirely.** Both tests
  (`DefaultProceduralMode`, `HasTextureDefaultFalse`) were bare
  `EXPECT_TRUE(true);  // Placeholder for contract documentation`. The
  comments themselves admit "GL context required for full test." File
  was a contract-documentation stub, not a test. Removed from
  `tests/CMakeLists.txt` in the same commit.
- **`tests/test_taa.cpp` — four tests removed.**
  `JitterModifiesOnlyColumn2`, `JitterMagnitudeIsSubPixel`,
  `FeedbackFactorDefault`, `FeedbackFactorClamping`. None constructed
  a `Taa`; each reimplemented the formula inline (`(Taa::halton(1, 2)
  - 0.5f) * 2.0f / 1920.0f`) or asserted `0.9f == 0.9f` against a
  local literal. The shader could regress and these tests would stay
  green because both copies drift together. The 8 remaining tests
  (Halton sequence + motion-vector math + AntiAliasMode enum) are
  pure-static-method coverage that doesn't need an instance and is
  what this file is actually pinning. The audit explicitly flagged 3
  of the 4; `JitterMagnitudeIsSubPixel` was not enumerated but is
  identical anti-pattern.
- **`tests/test_frustum_culling.cpp::MeshBoundsTest::UploadComputesLocalBounds`
  removed.** The body was a single `GTEST_SKIP() << "Mesh::upload()
  requires OpenGL context";` with no fallback. Replaced with a
  one-line comment pointing readers to where the contract is
  exercised (engine startup path, integration tests).
- **`tests/test_scene_serializer.cpp` — three tests removed, one
  renamed.** `SerializeEmptySceneToString`, `AtomicWriteCreatesFile`,
  `NoTmpFileLeftBehind` never invoked `SceneSerializer`; the first
  hand-built JSON and asserted on it, the latter two wrote via plain
  `std::ofstream` and asserted `fs::exists`. Real atomic-write
  coverage already lives in `tests/test_atomic_write_routing.cpp`,
  which exercises the production save path. `LoadRejectsFutureVersion`
  was renamed to `ReadMetadataEchoesRawFormatVersion` because the
  body only verifies that `readMetadata` echoes the int; the actual
  rejection happens later in `loadScene` (which the comment admitted
  it couldn't call). Honest name now.

3182 / 3182 / 0 — was 3192 / 3191 / 1, so -10 tests / -1 skip net.

### 2026-05-02 Test-suite audit — rename cloth-solver smoke tests to honest names (slice 3 of audit triage)

Five tests in `tests/test_cloth_solver_improvements.cpp` had names that
claimed behavioral comparisons their bodies could not back up. Each
admitted in-comment that the property they wanted to verify (sort
order, per-particle velocity, slide distance) is not exposed by the
public `ClothSimulator` API. The bodies all reduced to `EXPECT_FALSE
(std::isnan(...))` plus, for some, an `EXPECT_TRUE(sim.isInitialized())`
— which is a real survival contract worth pinning, but the names were
lying. Renamed to honest "…RemainsFinite" / "…SurvivesSortPath…"
forms and updated the comments to point at where the functional
behavior is exercised (integration replays, not unit tests). No
behavior change; smoke value preserved.

- `ConstraintOrdering.SortHappensAfterPinning` →
  `ConstraintOrdering.SimulationSurvivesSortPathWithPinnedRow`
- `AdaptiveDamping.FastMotionDampsMore` →
  `AdaptiveDamping.BothBackendsRemainFiniteWithAndWithoutAdaptive`
- `ClothFriction.ZeroFrictionAllowsSliding` →
  `ClothFriction.ZeroFrictionSimulationRemainsFinite`
- `ClothFriction.HighFrictionSlowsSliding` →
  `ClothFriction.BothFrictionLevelsSimulationRemainsFinite`
- `ClothFriction.FrictionWithSphereCollider` →
  `ClothFriction.FrictionWithSphereColliderSimulationRemainsFinite`

3182 / 3182 / 0 — same as slice 2; only test names + comments changed.

### 2026-05-02 Test-suite audit — M1 photosensitive sanitisation TEST_P refactor (slice 4)

Twelve `WCAG_2_3_1_*Sanitised*` / `*NegativeClamped*` tests in
`tests/test_photosensitive_safety.cpp` shared identical structure (4
clamp helpers × 3 sanitisation categories: NaN, ±Inf, negative) and
identical assertion shape (`EXPECT_FLOAT_EQ(fn(badInput, safeMode), 0.0f)`).
Replaced with three `TEST_P(PhotoSanitisationP, …)` bodies parameterised
over a `PhotoSafetyFn { name; fn_ptr; }` table, instantiated via
`INSTANTIATE_TEST_SUITE_P(AllClampHelpers, …)` over the 4 helpers. All
12 case instances retained at the gtest level (cases generated as
`AllClampHelpers/PhotoSanitisationP.WCAG_2_3_1_NaNSanitisedInBothPaths/clampFlashAlpha`
etc.) — no coverage change.

**Why this matters operationally.** Adding a new clamp helper (e.g.
`clampSaturation`, `limitContrast`) used to require copy-pasting three
new TEST blocks. Now it requires one line in the `INSTANTIATE_TEST_SUITE_P`
table; the helper automatically inherits all three sanitisation
contracts. Caught one author-error class (forgetting the new helper in
one of the three categories) at the type system instead of in code
review.

Source LOC dropped ~80 → ~30 in the F4 block. Other PhotoSafety tests
(DisabledIsIdentityFor*, F5 hard-cap, F4 DisabledPreservesFinitePositives)
were left as-is — they have per-fn-distinct sample values or are
helper-specific (StrobeHz only) so parametrisation buys nothing there.

3182 / 3182 / 0 — same as slice 3 (12 TEST cases → 12 TEST_P instances).
Suite count rose to 405 (was 404) because the parameterised suite is
its own gtest test-suite.

### 2026-05-02 Test-suite audit — outstanding Critical assertion fixes (slice 5 of audit triage)

Three tests upgraded from non-assertions to real pins; two findings
demoted as audit false positives after author-side verification of the
flagged code paths.

- **`tests/test_lip_sync_sandbox.cpp` — two tests renamed to honest
  `…DoesNotCrash_D11` form** (slice 3 pattern).
  `LoadTrackInsideRootPassesSandboxCheck_D11` was asserting
  `getSandboxRoots().size() == 1u` after calling `loadTrack`, which
  only echoes the `setSandboxRoots` call from setup — it doesn't pin
  anything `loadTrack` did. Same shape for
  `NoSandboxConfiguredAcceptsAnyPath_D11` (asserted `getSandboxRoots
  ().empty()` after `setSandboxRoots({})`). Renamed to
  `LoadTrackInsideRootDoesNotCrash_D11` and
  `LoadTrackWithoutSandboxConfigDoesNotCrash_D11` so the test names
  match the smoke-only contract their bodies actually pin. The
  meaningful sandbox-rejection contract is already covered by
  `LoadTrackOutsideRootReturnsFalse_D11`. Identified by audit C12.
- **`tests/test_entity_serializer_depth_cap.cpp::RejectsDepthAboveBoundary_D7`.**
  Replaced `SUCCEED() << "deserializer survived a >128-deep input"` (a
  non-assertion that the comment admitted was the best the test could
  do "without a tree-walk helper") with an inline `Entity::getChildren
  ()` walk that measures the deepest chain in the returned tree and
  asserts `EXPECT_LE(actualDepth, 128)`. The depth-walk lambda is
  five lines; the dependency was already there. Pin upgrade — fed a
  200-level chain, the test now confirms the deserialiser actually
  enforces the cap (would catch a regression that returned the full
  200-level tree). Identified by audit C14.
- **`tests/test_scripting.cpp::WhileLoopTerminatesAtSafetyCap`.**
  Replaced `SUCCEED()` with `EXPECT_TRUE(node->outputValues[internPin
  ("Clamped")].asBool())`. WhileLoop publishes a `Clamped` output pin
  (AUDIT Sc8) that fires `true` when the iteration cap engages — the
  perfect oracle for "the cap actually fired" rather than "the test
  reached this line". Now distinguishes "always-true condition was
  rejected by the cap" from "always-true condition somehow returned
  false on iteration 1". Identified by audit C16 (1/2).
- **`tests/test_scripting.cpp::GateOpenInputOpensTheGate`.**
  Replaced `SUCCEED()` with `EXPECT_GT(ctx2.nodesExecuted(), 0)` plus
  `EXPECT_LT(ctx2.nodesExecuted(), MAX_NODES_PER_CHAIN)`. Pins both
  "execution actually progressed" and "the gate-open path didn't hit
  the per-chain safety cap" (i.e. didn't infinitely recurse). Doesn't
  pin the gate's open/closed semantics — that's covered by
  `GateBlocksWhenClosed` and `GateCloseInputClosesTheGate` next door,
  which already use proper output-value reads. Identified by audit
  C16 (2/2).

Two findings demoted after verification — both flagged plausible
problems that the audit got wrong:

- **C10 — `tests/test_root_motion.cpp::SetModeResetsInitialization`**:
  audit called this a tautology (sets `APPLY_TO_TRANSFORM` twice). But
  `SkeletonAnimator::setRootMotionMode` unconditionally writes
  `m_rootMotionInitialized = false` regardless of whether the mode
  value changed (`engine/animation/skeleton_animator.cpp:567-571`), so
  the test does pin the reset behaviour: without it, the second
  `update()` would continue accumulated state and the asserted
  `delta.x ≈ 0` would fail. Surprising same-value reuse, but not a
  tautology. No fix.
- **C15 — `tests/test_settings.cpp::PhotosensitiveStoreApplySinkTolerantOfNullPointers`**:
  audit called `PhotosensitiveLimits any;` an "uninit struct UB risk".
  But `PhotosensitiveLimits` declares in-class default member
  initialisers for every field (`maxFlashAlpha = 0.25f`,
  `shakeAmplitudeScale = 0.25f`, `maxStrobeHz = 2.0f`,
  `bloomIntensityScale = 0.6f` per `engine/accessibility/photosensitive_safety.h:53-`).
  `PhotosensitiveLimits any;` is therefore default-initialised, not
  indeterminate; no UB. The trailing `SUCCEED()` is the legitimate
  "did not crash on null sinks" pin. No fix.

3182 / 3182 / 0 — same baseline as slice 4 (3 assertion upgrades, 2
test renames, no test count change).

### 2026-05-02 Test-suite audit — M2 architectural-tools TYPED_TEST refactor (slice 6)

`tests/test_architectural_tools.cpp` had four lifecycle contracts —
*starts-inactive*, *activate-makes-active*, *cancel-after-activate-resets*,
*cancel-when-inactive-is-noop* — duplicated by hand across five tools
(Wall / Room / Cutout / Roof / Stair) with uneven coverage (WallTool
had all four; StairTool had three; RoofTool had only two of the four).
Replaced with a single `ArchitecturalToolLifecycle` `TYPED_TEST_SUITE`
parametrised over all five tools via a `ToolTraits<T>` table that
encodes the per-tool *canonical activate verb* and *expected
active/inactive states*.

**Honest tradeoff disclosure.** The audit projected ~200 LOC reduction
for this refactor; the actual delta is *+2 LOC* (364 → 366), because
the `ToolTraits` boilerplate (5 specialisations × ~6 lines + suite
glue + the explanatory header docstring) eats roughly the same number
of lines that the duplicated test bodies took. The LOC savings claim
in the audit was wrong — the structural redundancy in the original
file was less than it appeared. The refactor lands anyway because the
*non-LOC* wins are real:

- **Coverage uniformity, +11 tests for free.** Original suite had 31
  hand-written cases with uneven contract coverage; the refactored
  suite now exercises all four contracts on all five tools (4 × 5 =
  20 generated TYPED_TEST cases + 22 retained tool-specific tests =
  42 cases total). RoofTool gains "starts inactive" + "cancel when
  inactive is no-op" pins it didn't have. StairTool gains
  "cancel-after-activate-resets" via the contract.
- **Adding a sixth tool is one traits specialisation plus one line in
  the type list** — not four copy-paste TEST blocks. The next
  architectural tool (truss / column / archway?) automatically
  inherits all four contracts.
- **Contract-name drift becomes impossible.** Renaming
  `StartsInactive` → something else propagates everywhere via the
  TYPED_TEST identity rather than requiring a five-file rename.

Tool-specific tests stay individual (DefaultParameters,
ParametersModifiable, mode-variant tests for Room / `showingDialog` or
`showingPanel` asserts for tools that have a panel) because the field
sets and surface APIs differ per tool — TYPED_TEST doesn't help those.

3192 / 3192 / 0 — was 3182 / 3182 / 0, so +10 tests net. Suite count
rose 405 → 410 because each TYPED_TEST instantiation is its own gtest
test-suite (`ArchitecturalToolLifecycle/0…4`). Build green on first
pass; no behavioural change in any tool.

### 2026-05-02 Shader-parity slice 1 — GL fixture + IBL CPU↔GPU parity (S1)

Closes the shader-parity anti-pattern flagged in the audit-triage
discussion: `tests/test_ibl.cpp` reimplements every IBL helper in C++
and asserts against itself, with no link to the `.glsl` source. A
typo in `prefilter.frag.glsl` would not fail any unit test. This
slice introduces real GPU execution into the test binary so the
production shader and the C++ oracle can be compared numerically.

**New infrastructure** (lives at `tests/`):

- `gl_test_fixture.h/.cpp` — `GLTestEnvironment` registers with gtest
  at static-init, brings up a hidden GLFW + OpenGL 4.5 core context
  once per process. `GLTestFixture` is the base class for any test
  needing GPU; it issues `GTEST_SKIP()` cleanly when the environment
  could not initialise (Mesa/Wayland headless edge cases, CI runners
  without a display). Hint set matches `engine/core/window.cpp` so a
  test running under the fixture sees the same context the engine
  would.
- `shader_parity_helpers.h/.cpp`:
    - `runShaderForVec4(fragSrc, uniforms)` — compiles a fragment
      shader against a fullscreen-triangle vertex shader, renders one
      pixel into an `RGBA32F` FBO, returns the four channels.
    - `readShaderFile(basename)` — reads from
      `${CMAKE_SOURCE_DIR}/assets/shaders` via `VESTIGE_SHADER_DIR`
      (already wired by the cloth Sh2/Sh3 text-parity tests).
    - `extractGlslFunction(src, name)` — slices a single function
      definition out of a shader by brace-counting. Each parity test
      then loads the production helper verbatim into the test fragment
      shader so a drift in the production helper fails the assertion.

**`tests/test_ibl_parity.cpp` — 6 parity tests** for the helpers in
`assets/shaders/brdf_lut.frag.glsl` + `assets/shaders/scene.frag.glsl`:

- `radicalInverse_VdC` — bit-reverse Van der Corput. Tolerance 1e-7
  (integer math + one float multiply, bit-exact across spectrum).
- `hammersley` — low-discrepancy 2D sequence. Tolerance 1e-7.
- `importanceSampleGGX` — chains sqrt + sin + cos + cross + normalize;
  tested across 4 cases including the `up`-fallback branch
  (`abs(N.z) >= 0.999`). Tolerance 1e-5 covers Mesa per-op rounding.
- `geometrySchlickGGX` + `geometrySmith` — Smith geometry term.
  Tolerance 1e-6.
- `fresnelSchlickRoughness` (lives in `scene.frag.glsl`, not
  `brdf_lut.frag.glsl`) — split-sum F-term. Tolerance 1e-6 across
  dielectric / metal / rough cases.

The CPU oracles in `test_ibl_parity.cpp` are independent of those in
`test_ibl.cpp` (re-stated locally) so any future divergence in the
test-file C++ doesn't silently propagate into the parity comparator.

**Caught-by-the-test-itself class of bugs the new tests would detect**:
shader rewritten with bad constants (e.g. `0.0405` vs `0.04045`),
helper renamed without the call sites updated, branch condition
flipped (`< 0.999` vs `<= 0.999`), missing extension on a different
GPU. The cloth team's text-grep parity (Sh1+Sh2+Sh3, commit 214747c)
catches structural drift; numerical parity catches formula drift.

**Collateral fix** (CLAUDE.md global rule 11 in-lane scope):
`tests/test_gpu_cloth_simulator.cpp::IsSupportedReturnsFalseWithoutGlContext`
asserted `EXPECT_FALSE(isSupported())` because the test binary used
to have no GL context. The new GL fixture changes that premise. The
test was renamed to `IsSupportedMatchesGlContextAvailability`,
branches on `GLTestEnvironment::wasInitialized()`, and asserts the
post-condition that's *actually* testable in either environment
(true with context, false without — both branches preserve the
no-crash invariant the original test pinned).

**Documented but unactioned in this slice** — see slice 5 plan-file
notes:
- `tests/test_ibl.cpp` still has its old C++-vs-self tests; left
  in place because they're a fast headless first line of defence and
  removing them would take coverage away during the parity-test
  warm-up. A future cleanup can decide whether to delete or keep.

3201 / 3201 / 0 — was 3192 / 3192 / 0, so +9 tests net (+3 smoke +6
IBL parity, the renamed cloth test stays in slot). Build green;
engine binary unaffected (no engine-side code changed).

### 2026-05-02 Shader-parity slice 2 — bloom CPU↔GPU parity (S2)

Mirrors slice 1's pattern for `assets/shaders/bloom_downsample.frag.glsl`.
Two production shader changes were necessary to make the parity test
land cleanly:

- **Promote `bt709Luminance(vec3)` from inline `dot(vec3, vec3)` to a
  named helper** at file scope. Identical formula; `karisWeight` and
  `softThreshold` now both call it instead of duplicating the
  constants `vec3(0.2126, 0.7152, 0.0722)`.
- **Promote the `SOFT_THRESHOLD` macro to a named `vec3 softThreshold
  (vec3, float)` function**. The macro form was 13 inline copies of a
  6-line block — not because it was hot (the soft threshold runs
  outside the inner downsample loop), but because the original author
  thought macros would inline guaranteed. Modern Mesa inlines short
  functions at `-O1`; the LLVM/ACO IR for the named-function form is
  identical to the macro form in `glslangValidator -S frag -V`.

Three new parity tests in `tests/test_bloom_parity.cpp`:

- `bt709Luminance` — across white / black / pure-channel /
  HDR-bright cases. Tolerance 1e-6.
- `karisWeight` — luminance-inverse weighting, including very-bright
  firefly cases. Tolerance 1e-6.
- `softThreshold` — soft luminance-keyed bright pass. Tolerance 1e-5
  (chains `bt709Luminance` + division by `luma + epsilon`; FP error
  accumulates).

**Honest gap surfaced** — `tests/test_bloom.cpp::brightPass` is a
*hard*-threshold C++ helper (returns `vec3(0)` if `luma <= threshold`,
else passes through) while the production shader's bright-pass is
*soft* (knee curve via `contrib / (contrib + 1.0)`). The C++ helper
mirrors a stale formula. This slice does *not* fix the C++ helper or
update its dependent tests — that's a CLAUDE.md global rule 11
in-lane scope call (the C++ helper isn't broken, it's just testing
something different than what production does). A follow-up slice
should either rename the C++ helper to clarify it's testing a
discontinued contract, or delete it and replace the dependent tests
with calls to the parity-pinned `softThreshold`.

3204 / 3204 / 0 — was 3201 / 3201 / 0, so +3 bloom-parity tests net.
Engine builds green; bloom shader output bit-identical at the
pixel level for all valid inputs (extracted-helper form is a
mechanical refactor, not a math change).

### 2026-05-02 Shader-parity slice 3 — colour-grading CPU↔GPU parity (S3)

Mirrors slices 1 + 2 for the 3D-LUT colour-grading path in
`assets/shaders/screen_quad.frag.glsl`. One production shader change:

- **Promote the inline LUT-apply (3 lines at the call site) to a
  named helper** `vec3 applyColorGradingLut(vec3 color, sampler3D lut,
  float intensity)`. The math is unchanged: half-texel sampling
  formula `c * ((N-1)/N) + 0.5/N`, sample, `mix(color, graded,
  intensity)`. The call site in `main()` becomes a one-liner.

Three new parity tests in `tests/test_color_grading_parity.cpp`:

- **`IdentityLutAtVoxelCentresMatchesCpuLookup`** — uploads a 32³
  identity LUT to a `GL_RGBA8` 3D texture, samples at voxel-centre
  inputs (`i/(N-1)` for i in {0, 7, 15, 23, 31}), and compares to
  `lutLookup_cpu` (formula-identical to `tests/test_color_grading.cpp::lutLookup`).
  Voxel-centre inputs make GPU trilinear and CPU nearest-neighbour
  agree to FP precision. Also asserts the round-trip identity
  property (output ≈ input) within the 8-bit quantisation budget
  (1/255 ≈ 4e-3, tolerance set at 5e-3).
- **`ZeroIntensityIsExactPassthrough`** — kills the LUT to all-zeros,
  sets intensity = 0, asserts exact `EXPECT_FLOAT_EQ` on the input
  passthrough. `mix(input, 0, 0.0)` rounds to `input` exactly under
  IEEE 754, so no tolerance needed.
- **`MixBlendMatchesCpuAcrossIntensities`** — pins `glsl mix(a, b, t)`
  against `glm::mix` across t ∈ {0, 0.25, 0.5, 0.75, 1.0}. Tolerance
  1e-6.

**Coverage limit acknowledged** — non-voxel-centre inputs would
exercise GPU trilinear interpolation which the CPU `lutLookup`
nearest-neighbour port doesn't model. A future slice could add a
trilinear CPU oracle if smooth-LUT regressions become a concern;
for the identity-LUT correctness test that's the most common
production case, voxel-centre inputs cover what matters.

3207 / 3207 / 0 — was 3204 / 3204 / 0, so +3 colour-grading parity
tests net. Engine builds green; screen-quad shader output
bit-identical for all inputs (named-helper extraction is a
mechanical refactor of a 3-line block).

### 2026-05-02 Shader-parity slice 4 — streamline parity tests (compile-once + central source cache)

Follow-up to slices 1-3. The original parity tests called
`runShaderForVec4(fragSrc, uniforms)` once per case, which compiles +
links the GLSL fragment shader from scratch every iteration. With
4-7 cases per test and 12 parity tests across IBL / bloom /
colour-grading, that meant ~60 GLSL compile-link cycles for what
should be 12. This slice replaces the per-case compile path with a
`ShaderProgram` RAII class — compile once in the test body, call
`prog.run(uniforms)` per case.

**Two streamlining wins**:

- **`ShaderProgram` (move-only RAII) in `shader_parity_helpers.{h,cpp}`**.
  Compiles vertex + fragment shaders, links the program, allocates a
  1×1 RGBA32F FBO + texture + VAO; `run(uniforms)` binds the FBO,
  sets uniforms, draws one pixel, reads back. `runShaderForVec4` is
  retained as a one-shot wrapper for the smoke tests. The IBL parity
  measurement showed `ColorGradingParityTest` going from 11 ms total
  → 2 ms (5× speed-up); the IBL and bloom suites had similar
  improvements but were already <10 ms so the relative win is
  smaller. Total suite still ~4.8 s end-to-end (parity tests are
  <1% of the budget either way) — the win is more about clarity of
  the per-case loop than wall-clock saved.
- **`readShaderFile` is now basename-cached** (one disk read per
  basename per process). Pre-streamline each parity-test file kept
  its own static `cachedSubsystemSrc()` that read the same file the
  next test also wanted. Now `readShaderFile("brdf_lut.frag.glsl")`
  is fast on the second call regardless of which test file is
  asking. The per-file static helpers (`brdfLutSrc`, `bloomDownsampleSrc`,
  `screenQuadSrc`) were removed; tests inline `readShaderFile(name)`
  at the call site.

**Dropped on second thought**: `extractGlslFunction` memoisation.
Initial design keyed the cache by `(src.data() pointer, fnName)` —
which is a real bug for callers passing temporary strings (the
pointer is only valid for the call, and a future temporary at the
same address would collide). Brace-counting is microseconds per call
anyway. Removed before commit; the diff stays a net improvement
without the broken cache.

**Refactors that were considered but rejected** (per CLAUDE.md
global rule 9 — push back when simpler path exists):

- TYPED_TEST / TEST_P parametrisation across the IBL helpers.
  `radicalInverse_VdC`, `hammersley`, `importanceSampleGGX`,
  `geometrySmith`, `fresnelSchlickRoughness` all have *different*
  signatures (uint vs vec2/vec3/float vs float/vec3/float) — a
  uniform fixture would need either per-row fragment-shader strings
  + function pointers (uglier than the current 6 TEST_F blocks) or
  type-erased uniform packs (premature abstraction for 6 cases). Six
  similar but distinct tests is below the Rule of Three threshold
  for parametrisation pain.
- A single shared FBO across the entire test environment. Saves
  microseconds, adds GL-state lifecycle entanglement across tests.
  Not worth it for a sub-1% test-suite slice.

3207 / 3207 / 0 — same baseline as slice 3 (no test count change,
internal API refactor only). Build green; full suite 4819 ms end-to-end
(was 4826 ms pre-streamline; within noise).



Slice 13 perf hygiene closes the LRA-build hot-spot. Pre-Pe8
`ClothSimulator::buildLRAConstraints` did O(P·N) work per call: scan every
pin for every non-pinned particle and pick the nearest. At a 256² cloth
with 256 pins (~production-scale clothing or banner that the editor preset
system can stamp out), one `rebuildLRA()` did 16.8M iterations. The
operation runs on every pin-set change in the editor — pin-drag, preset
apply, scene reload — so the cost shows up as visible UI hitch each time
the user touches a pin. This commit replaces the brute-force loop with a
uniform 3D spatial bucket of pin positions queried by concentric Chebyshev
rings around each particle's cell. Output is bit-identical to the old
loop (same nearest pin, same maxDistance) — pinned by a brute-force
agreement test on a 16×16 grid with scattered pins.

- **Pe8 — `ClothSimulator::buildLRAConstraints` bucketed nearest-pin.**
  `engine/physics/cloth_simulator.cpp` rewrites the build loop to (a)
  bucket-hash pin positions into `std::unordered_map<int64_t,
  std::vector<uint32_t>>` keyed on `(cellX, cellY, cellZ)` packed into a
  single int64 (21 bits / axis biased on 0 — comfortable for any sane
  cloth size), (b) for each non-pinned particle, walk concentric
  Chebyshev rings around its cell (ring 0 = own cell, ring 1 = the 26
  neighbours, etc.), (c) after each ring use `r * cellSize` as a lower
  bound on any pin in further rings — exit early when that bound exceeds
  the current best squared distance. Cell size = `4 × m_config.spacing`
  so a typical bucket spans 16 grid cells in 2D and most lookups
  terminate within ring 1. A defensive brute-force fallback is retained
  for the unreachable case where ring expansion hits the safety cap
  without finding any pin (shouldn't happen — `pinCount > 0` is checked
  up front and ring expansion is unbounded by problem size — but per
  CLAUDE.md Rule 1 it's there as belt-and-braces so the constraint is
  always correct rather than missing if the precondition somehow fails).
- **Why hand-rolled rather than reusing `SpatialHash`.** The cloth's
  existing `SpatialHash` (`engine/physics/spatial_hash.h`) hashes *all
  particle positions* per substep on a fixed-radius rolling-window
  query — different shape from what the LRA build needs. The LRA build
  only ever indexes pins (~256 entries, dwarfed by particles), only ever
  runs once per `rebuildLRA()` call (not per substep), and queries with
  an unknown radius (the nearest-pin distance is what we're computing).
  Reusing `SpatialHash` would have meant either (a) iteratively expanding
  the query radius until a pin is found, repeating the whole hash
  rebuild — high constant cost — or (b) calling it with a worst-case
  upper-bound radius that defeats the purpose. The 80-line bucketed
  loop is the natural shape for this query.
- **Why uniform-bucket rather than KD-tree.** A KD-tree of 256 pins is
  ~3 levels deep; a flat hash visit-touched ~27 cells per particle. Both
  hundreds of ops per query — no asymptotic edge for a tree at this
  scale. The hash has no tree-rebuild, allocation-free queries (the
  bucket map is built once before the per-particle loop), and matches
  the cloth's existing spatial-hashing patterns. KD-tree wins on
  unstructured 2D/3D point clouds at 10⁵+ scale; LRA build is a
  256-pin lookup per cloth.
- **API surface change.** `ClothSimulator::LRAConstraint` (the per-tether
  struct) moves from a private nested type to a public nested type.
  New public method `getLraConstraints() const` returns the post-build
  constraint set. Both serve test inspection; production callers
  (`engine/core/engine.cpp` × 3 + `cloth_component.cpp`) only call
  `rebuildLRA()` and never look at the constraints, so the visibility
  bump has no production blast radius. The struct definition itself is
  unchanged (`{particleIndex, pinIndex, maxDistance}`).
- **Tests.** 5 new `ClothSimulator.BuildLRA*_Pe8` tests in
  `tests/test_cloth_simulator.cpp`. Each-particle-gets-one-tether covers
  the coverage invariant; nearest-pin-and-exact-distance pins the contract
  on an 8×8 corner-pinned grid; matches-brute-force on a 16×16 grid with
  scattered pins (every 11th index — relatively prime to width=16, so
  pins land in interior cells, edge cells, and bucket-boundary cells)
  is the headline correctness pin (any algorithm change that returns
  the wrong pin or wrong distance fails here); single-pin tethers
  everything to the centre with correct radial distance; rebuild is
  idempotent (same constraint vector, no drift). 3192 / 3191 (+5 vs
  Pe1 baseline; 1 pre-existing GL-context skip unchanged).
- **Slice 13 status post-Pe8: 6 of 9 shipped (Pe1 ✅ Pe2 ✅ Pe4 ✅ Pe6 ✅
  Pe7 ✅ Pe8 ✅).** Pe3 (foliage triple-buffered persistent-mapped
  buffer), Pe5 (ResourceManager LRU + max-VRAM cap), and Pe9 (cloth
  per-substep spatial-hash sharing) remain open.

### 2026-05-02 Phase 10.9 — Sh1 + Sh2 + Sh3 (cloth shader CPU/GPU parity)

Slice 16 closes three of four shader-parity items that gate Slice 17 Cl1
(the CPU↔GPU cloth parity harness mandated by CLAUDE.md Rule 7). All
three changes target documented CPU behaviour as the parity contract; no
GL test context is established by the unit-test binary, so a new
`VESTIGE_SHADER_DIR` compile-definition lets test files read the GLSL
source directly to pin parity intent against future regression. Shader
compile is verified via `glslangValidator -S comp` on every modified
file. Sh4 (per-triangle aerodynamic drag — `setWindQuality()` value
stored but unused on GPU today) defers to a later slice that needs a
small design doc for the per-triangle scatter strategy (atomicAdd vs
colour-grouped triangle pass vs vertex-gather over incident triangles).

- **Sh1 — `cloth_constraints.comp.glsl` XPBD label.** Shader header
  previously claimed "XPBD per Macklin 2016 §3.5" but does not accumulate
  λ across iterations; an /indie-review reviewer flagged this as
  "PBD-with-compliance, not XPBD". Investigation showed the underlying
  math is the small-steps XPBD variant from Macklin "Small Steps in
  Physics Simulation" (2018) where λ resets per substep and the substep
  count compensates for the missing accumulator. The CPU side
  (`cloth_simulator.cpp:961`) explicitly cites the same approach. Sh1
  takes the doc-only path (cite Macklin 2018 small-steps + cross-reference
  the CPU comment) rather than retrofitting the multi-iteration
  accumulator and rebuilding the entire constraint dispatch — the
  small-steps form is mathematically equivalent under the project's
  default `MAX_SUBSTEPS = 64` and matches the CPU canon. Renaming the
  shader file would have desynchronised it from a CPU file that's already
  correctly named. Pure header-comment change; no behavioural delta.

- **Sh2 — `cloth_collision.comp.glsl` plane-collider parity.** CPU
  `ClothSimulator::applyCollisions` at `cloth_simulator.cpp:1163-1190`
  pushes plane penetration with `dist < 0` and corrects by `-n * dist`
  (no margin), with the explicit comment "no margin for planes — injects
  energy, causes drift". Pre-Sh2 the GPU shader added `collisionMargin`
  to plane penetration (`pen = collisionMargin - signedDist`), which made
  panels drift on flat plane colliders. The shader plane block is now
  rewritten as `if (signedDist < 0.0) p -= n * signedDist;` matching the
  CPU branch exactly. Sphere + ground branches keep their margin (CPU
  side does too — only planes are abstract boundaries). New
  `ClothCollisionShader.PlaneBlockHasNoMarginInPenetration_Sh2` test
  parses the shader file and rejects any reference to `collisionMargin`
  inside the plane-collider for-loop body, so a future regression that
  re-introduces margin under any variable name fails CI.

- **Sh3 — Coulomb friction across both backends.** CPU
  `ClothSimulator::applyFriction` (`cloth_simulator.cpp:990-1016`)
  implements two-tier static/kinetic friction: static-stick if
  `|vTangent| < staticFriction · |vNormal|`, else kinetic reduction by
  `kineticFriction · |vNormal| / |vTangent|`. Pre-Sh3 the GPU shader had
  zero friction term. Sliding particles behaved completely differently
  across backends — the CPU stuck on a tilted plane at default 0.4 / 0.3
  coefficients, the GPU slid indefinitely. Five-part change:
  - `IClothSolverBackend` gains `setFriction(float, float)` +
    `getStaticFriction() / getKineticFriction()` as pure virtuals so
    callers (the inspector panel, prefab loaders) can drive both backends
    through `IClothSolverBackend*`. Pre-Sh3 the setter only existed on
    the concrete CPU class, so any code that swapped to the GPU backend
    silently lost friction control at compile time.
  - CPU `ClothSimulator` retags its existing `setFriction` /
    `get{Static,Kinetic}Friction` methods with `override`. No behaviour
    change.
  - GPU `GpuClothSimulator` gains `m_staticFriction = 0.4f` /
    `m_kineticFriction = 0.3f` members (defaults match CPU exactly),
    `setFriction` clamps negatives to zero (mirrors CPU at
    `cloth_simulator.cpp:888-889` — negative would invert the friction
    direction and drive the particle along its tangent), and marks the
    Colliders UBO dirty so the next `simulate()` re-uploads.
  - `gpu_cloth_simulator.cpp::uploadCollidersIfDirty` extends
    `ColliderBlock`'s trailing scalar slot from 4 floats (`groundY`,
    `collisionMargin`, +2 implicit pad) to 4 floats (`groundY`,
    `collisionMargin`, `staticFriction`, `kineticFriction`), keeping the
    std140 16-byte alignment exactly the same — the existing
    `static_assert(sizeof(ColliderBlock) % 16 == 0)` continues to hold.
    Two trailing `_pad0` / `_pad1` fields preserve alignment for any
    future fields.
  - `cloth_collision.comp.glsl` adds a top-of-file `applyFriction(inout
    vec3 v, vec3 n)` GLSL helper that mirrors the CPU implementation
    line-by-line. Helper is called in the ground / sphere / plane
    branches after the inward velocity component is zeroed, matching the
    CPU call order. Cylinder / box / mesh colliders remain CPU-only per
    the design doc; their friction stays CPU-only too.
  - 4 new `GpuClothSimulator.*Friction*_Sh3` tests pin the C++ surface
    (defaults / setter round-trip / negative-clamp / interface-pointer
    contract). 2 new `ClothCollisionShader.*_Sh3` shader-source tests
    pin the helper's existence + 3 call sites + UBO field names — these
    catch a future refactor that drops a call site or renames a UBO
    field at the parser level rather than waiting for a parity-harness
    failure under GL.

  92 cloth tests green; full 3187-test suite green (pre-existing single
  GL-context-required mesh test still skipped); all three modified
  shaders pass `glslangValidator -S comp`.

### 2026-05-02 Phase 10.9 — Pe1 (text batch) + Pe4 (EventBus reentrancy) + Cl4 (dihedral compliance setter) + W6 (closed-by-Sy1)

Four more outstanding-fix closures bundled together — three substantive
implementations + one documentation-only mark for the W6 case that Sy1
already closed in code. Pinned by 12 new tests + 5 closures of latent perf
hotspots.

- **W6 — Listener-sync-after-camera (closed by Sy1).** The Phase 10.9 Slice 11
  Sy1 mechanism shipped with `AudioSystem::getUpdatePhase() override → UpdatePhase::PostCamera`,
  and `AudioSystem::update` calls `m_audioEngine.updateListener(...)` at the
  top of every tick. By the time the listener push runs, the camera has
  already advanced via the default-`Update`-phase systems that ran earlier
  in the dispatch loop. The original W6 alternative — splitting `AudioSystem`
  into `update()` + an explicit `syncListener()` post-camera hook — is
  unnecessary because the phase-tag mechanism subsumes the same ordering
  guarantee. No code change needed at W6 close time; this is a documentation-
  only mark.

- **Pe1 — TextRenderer batch across strings.** Pre-Pe1 a typical HUD frame
  issued ~18 separate text draws (FPS counter, each menu label, each keybind
  row, subtitles, toasts — every `renderText2D` call triggered its own
  upload + draw). Pe1 replaces the `u_textColor` uniform with a per-vertex
  `vec3 a_color` attribute (so a single batch can mix HUD colours), bumps
  the vertex layout from 4 floats to 7, grows the VBO to 8192 glyphs (~1.34
  MB), and adds opt-in batch API: `beginBatch2D(w, h)` / `endBatch2D()` /
  `isBatching()`. While a batch is open every `renderText2D` call appends
  glyphs to `m_batchVerts` instead of issuing its own draw; `endBatch2D`
  flushes the whole queue in one upload + draw. `appendGlyphVerts` extracted
  as a free helper so the immediate / batched / `generateTextHeightMap`
  paths share one source of truth (CLAUDE.md Rule 3). `UISystem::renderUI`
  wraps the entire HUD pass in `beginBatch2D` ↔ `endBatch2D` so all 21
  call sites keep their existing API and batch automatically. Engine
  launches clean with the new shader + vertex format on Mesa AMD. +4 tests
  pin the begin/end state machine headlessly.

- **Pe4 — EventBus reentrancy + deferred-add.** Pre-Pe4 every `publish<T>`
  copied the listener vector — `auto listeners = it->second;` — to defend
  against iterator invalidation when a callback subscribed/unsubscribed
  mid-dispatch. At 60 Hz across ~10 hot event types this burned ~600 heap
  allocs/sec for a contract the by-ref + tombstone pattern handles for free.
  Replaced with three coordinated mechanisms: (1) `m_dispatchDepth` counter
  + by-ref iteration over `[0, snapshot)` size captured at entry; (2)
  `subscribe` during dispatch routes to `m_pendingAdds[T]` instead of the
  live vector (avoids reallocation invalidating the iteration window); (3)
  `unsubscribe` during dispatch marks `valid = false` (tombstone) which the
  loop's `if (entry.valid)` check skips. `drainPending()` runs at the
  outermost publish unwind, compacting tombstones and folding queued adds.
  `subscribe-then-unsubscribe` entirely within dispatch nets to zero.
  Nested publishes don't prematurely drain — pending work waits for the
  outermost publish, not the innermost. +5 tests pin the contracts that
  the previous copy was implicitly enforcing; all 33 pre-existing EventBus
  tests still green.

- **Cl4 — Dihedral compliance setter.** Pre-Cl4 the GPU cloth backend
  hard-coded `dihedralCompliance = 0.01f` at SSBO build time, leaving no
  way to tune it at runtime — the inspector / preset path could change
  the CPU backend's value but not the GPU's, breaking parity. New
  `IClothSolverBackend::setDihedralBendCompliance(float)` + `getDihedralBendCompliance()`
  virtual surface. CPU `ClothSimulator` already had matching members; just
  retagged with `override`. GPU `GpuClothSimulator` gains `m_dihedralCompliance`
  member (default 0.01f matching CPU), `buildAndUploadDihedrals` reads from
  the member instead of a `constexpr` literal, and `setDihedralBendCompliance`
  clamps negative input to zero (mirrors CPU semantics — negative would flip
  the sign of the XPBD restoring force), walks `m_dihedrals.compliance`,
  and re-uploads the whole SSBO via one `glNamedBufferSubData`. Cheap O(N)
  in-place update — no rebuild of the colour-grouped dihedral graph. +3
  tests pin default = CPU default, setter / getter round-trip, negative
  clamp.

- **Tests**: 3179 / 3180 pass (+12 vs prior 3167; 1 pre-existing skip
  unchanged). +4 Pe1 + 5 Pe4 + 3 Cl4 + W6 doc-only.

### 2026-05-02 Phase 10.9 — I3 (gamepad axis bindings) + Ph3 (sphereCast) + Ed3 (multi-delete root canon)

Three focused outstanding-fix closures landing together — all small, mechanical,
each pinned by RED-then-GREEN tests. None depended on the others; bundled because
the user's session-end review explicitly named "outstanding fixes from the roadmap."

- **I3 — `InputDevice::GamepadAxis` + `axisValue` query.** Closes Slice 9.
  Pre-I3, analog sticks couldn't be bound to actions at all — the only gamepad
  slot was a digital button, so "MoveForward" on a gamepad meant binding to a
  D-pad button, not the left stick. New enum `InputDevice::GamepadAxis` plus
  `InputBinding::gamepadAxis(int glfwAxis, int sign = +1)` factory; `code`
  packs axis index (0-5) in the low byte and the sign bit at 0x100 via
  `packGamepadAxis(axis, sign)` / `unpackGamepadAxisIndex(code)` /
  `unpackGamepadAxisSign(code)` helpers — keeps the `InputBinding` storage
  shape (single int) so wire format and equality semantics need no changes.
  Display path renders sticks as `"Left Stick Y -"` / `"Right Stick X +"`;
  triggers (always positive 0..1) suppress the sign suffix and render bare
  `"Left Trigger"` so the rebind UI doesn't lie about the unidirectional
  nature. Wire string `"gamepadaxis"` added to `settings_apply.cpp`. Three new
  query APIs: pure free function `axisValue(map, actionId, probe)` returns
  `[0, 1]` magnitude across the action's slots (max-of-slots — keyboard-or-stick
  player gets full activation either way); `InputManager::bindingAxisValue`
  polls live GLFW gamepad state with sign already folded and trigger range
  remapped from `[-1, 1]` → `[0, 1]`; `InputManager::actionAxisValue` is the
  game-code wrapper. Digital `isBindingDown` for an axis slot delegates to
  `bindingAxisValue >= AXIS_DIGITAL_THRESHOLD` (0.5, the XInput / Steam-Input
  convention) so existing button-driven game code transparently sees stick
  deflection as "pressed". `findConflicts` device-gate from I4 already handled
  the new device correctly via the packed-code distinct sign halves; new
  `FindConflictsAxisHalvesAreIndependentBindings_I3` test pins the contract.
  10 new tests cover factory + accessors, pack/unpack round-trip, half-vs-half
  distinct-binding, stick display sign suffix, trigger sign suppression, wire
  device-string round-trip, missing-action zero, multi-slot probe magnitude,
  [0,1] clamp invariants. Slice 9 status post-I3: 6 of 6 (all green).

- **Ph3 — `PhysicsWorld::sphereCast` API.** Pulled forward from Phase 10.8 CM3
  so the camera-mode work consumes rather than authors the API. New overload
  `sphereCast(origin, direction, radius, maxDistance, &outBodyId,
  &outHitDistance, ignoreBodyId = {})` mirrors the Ph2 `rayCast` shape: unit
  direction + range separated, world-unit hit distance written, optional
  self-exclude filter via `JPH::IgnoreSingleBodyFilter`. Implementation is a
  Jolt `JPH::RShapeCast::sFromWorldTransform` over a `JPH::SphereShape` with
  a `ClosestHitCollisionCollector<CastShapeCollector>`; the no-ignore-body
  fast path skips the filter args, the with-ignore path uses the same
  three-default-then-IgnoreBody pattern as Ph2's rayCast for symmetry. Guards
  against zero/negative `radius` and `maxDistance` return false up front.
  Phase 10.8 CM3 (third-person camera boom-arm wall sweep — Skyrim / GTA
  convention to keep the camera from clipping into walls) and Phase 11B grab
  system (sphere-sweep test) are the named consumers. 4 new tests pin
  world-unit hit distance (sphere centre stops at x=3 against unit-sphere /
  unit-box geometry with front face at x=4), self-exclude semantics,
  zero/negative range or radius rejection, and empty-scene no-crash.

- **Ed3 — Multi-delete root canonicalisation.** Pre-Ed3 the editor's three
  multi-delete entry points (Edit menu, Delete-key in viewport, Delete-key in
  hierarchy panel) each issued one `DeleteEntityCommand` per selected id.
  When the user multi-selected `Parent + Child + Grandchild`, the parent's
  recursive removal in `Scene::removeEntity` wiped the descendants before
  their own commands ran; the second and third commands then operated on
  freed ids (silent-fail), and undo couldn't restore the original parent-
  child topology because per-id `DeleteEntityCommand` snapshots had captured
  nothing useful for descendants whose parent was already going. Two new
  helpers in `EntityActions` close it at the source:
  `filterToRootEntities(scene, ids)` walks each id's parent chain via
  `Entity::getParent` and drops any id whose ancestor is also in the same
  id-set (preserves relative order so undo replays the original sequence);
  `buildDeleteCommand(scene, ids)` wraps the filter + composes either a bare
  `DeleteEntityCommand` (one root) or `CompositeCommand` (multi-root). Per
  CLAUDE.md Rule 3 (reuse before rewriting) — collapsed three near-identical
  13-line build-the-composite blocks into one helper call across `editor.cpp`
  (×2) and `hierarchy_panel.cpp` (×1); now-unused includes of
  `delete_entity_command.h` and `composite_command.h` removed alongside the
  migration. 8 new tests cover: keeps disjoint siblings, drops descendants
  of selected parent, keeps child when parent not selected, mixed tree
  (sibling A keeps + AChild drops + BChild keeps), empty selection returns
  nullptr, single-root collapse to bare command (not 1-item Composite),
  the headline multi-delete-undo-restores-full-tree round-trip, and
  two-disjoint-trees produce a Composite with the expected description.

- **Tests**: 3167 / 3168 pass (+22 vs prior 3146; 1 pre-existing skip unchanged).
  +10 I3 + 4 Ph3 + 8 Ed3.

### 2026-05-02 Phase 10.9 — I1 (scancode-vs-keycode reconciliation)

- **I1.** Keyboard `InputBinding`s now store a GLFW **scancode** (physical key
  position, layout-independent) instead of a GLFW keycode (layout-mapped). Pre-I1
  a QWERTY user's `settings.json` had `code = GLFW_KEY_W = 87`; loaded on AZERTY,
  `glfwGetKey(window, 87)` polled "the key the OS currently maps to W" — physically
  the QWERTY-Z position — and WASD silently flipped. After I1 the binding is an
  OS-level physical-position id that survives any layout swap.
- **Factory rename**: `InputBinding::key(int glfwKey)` retired in favour of
  `InputBinding::scancode(int glfwScancode)`. Mouse + gamepad factories unchanged.
- **Capture path** (`engine/editor/panels/settings_editor_panel.cpp:598`): rebind
  capture now runs `glfwGetKeyScancode(glfwCode)` on the ImGui-derived keycode
  and drops the binding if the platform reports `-1` rather than persisting an
  unbound entry.
- **Default hotkeys** (`engine/core/engine.cpp:321-327`): F1/F2/F11/F12 defaults
  re-resolve through `glfwGetKeyScancode(GLFW_KEY_*)` at registration time.
- **Poll path** (`engine/core/input_manager.cpp::isBindingDown`): replaced
  `glfwGetKey(window, code)` (keycode-based) with a sparse
  `std::unordered_map<int, bool> m_keyDownByScancode` driven by the existing
  `keyCallback` — the `int scancode` parameter that was previously `/*unused*/`.
  Side benefit: input is event-driven instead of poll-based, removing the
  per-frame race against GLFW auto-repeat.
- **Display path** (`engine/input/input_bindings.cpp::bindingDisplayLabel`):
  two-stage lookup. A lazy scancode→name fallback table built once at first
  call by walking `GLFW_KEY_*` through `glfwGetKeyScancode` catches non-printable
  keys (Space, Shift, F-row, numpad, system keys) — preserving the I6 surface.
  `glfwGetKeyName(GLFW_KEY_UNKNOWN, code)` is the second-stage layout-aware path
  for printable letters/digits/punctuation that *should* change under a layout
  swap (`"W"` on QWERTY, `"Z"` on AZERTY for the same physical key). The
  fallback table runs first because GLFW returns a literal `" "` for Space and
  printable strings for some locale keys (WORLD_1/2 on certain layouts) which
  would clobber the rebind UI if `glfwGetKeyName` ran first.
- **Test surface**: 7 new I1 tests (factory contracts, wire round-trip,
  GLFW-fenced display) plus the I6 numpad/system-key test reframed under a
  `glfwInit`-fenced helper that gracefully skips on display-less CI. The
  pre-I1 `InputActionMap.KeyboardNamesAreReadable` headless display unit test
  was deleted — it was testing the prior keycode→name table directly, not a
  contract; coverage for printable display now lives in the GLFW-fenced I1
  tests + runtime engine launch, matching the project's
  `test_gpu_cloth_simulator.cpp` precedent for runtime-only verification.
- **Migration**: no `settings.json` migration shim. The data format already
  named the field `scancode` in the wire layer (since I2); the integer values
  were just keycodes mislabeled as scancodes. No shipped binaries with persisted
  bindings predate I1, so the clean break is safe.
- **Roadmap addition** (Slice 18): user requested a cold-eyes review of the
  test-suite surface itself (does each test test what it claims; missing/
  duplicate/redundant tests). Added as a new non-blocking Phase 10.9 slice.
- **Tests**: 3146 / 3147 pass (+6 vs Slice 10 E2 baseline; 1 pre-existing skip
  unchanged).

### 2026-05-02 Phase 10.9 — E3 closed by finding (mirrors W11 closure)

- **E3.** GPU foliage culling via `frustum_cull.comp.glsl` was *not* implemented;
  closed by pre-implementation audit finding. `FoliageManager::getVisibleChunks`
  (`engine/environment/foliage_manager.cpp:528`) already runs CPU per-chunk
  frustum culling via `isAabbInFrustum` (`engine/utils/frustum.h:62`) before
  the chunk list reaches `FoliageRenderer::render` — same p-vertex test the
  compute shader performs, just on the CPU. Wiring the compute shader at
  per-(chunk×type) MDI granularity would re-test AABBs the CPU already
  accepted, with dispatch + buffer-upload overhead exceeding the few-µs CPU
  loop on a typical few-thousand-chunk world. The compute shader only pays
  rent at per-instance scale (~millions of grass blades), and that requires
  the same per-instance compaction redesign W11 already named (per-instance
  AABB SSBO, atomic-counter compaction, MDI command-build on GPU) — multi-slice
  work that is a phase, not a slice item. Same closure shape as W11 (which
  deleted `GpuCuller` for the parallel reason in the renderer's MDI path).
  Kept: `assets/shaders/frustum_cull.comp.glsl` — its `commands[]`-SSBO +
  `objects[]`-SSBO contract still matches what a future per-instance
  compaction phase will consume. Retargeted `engine/renderer/renderer.h`'s
  future-caller comment block from "ROADMAP E3" to "future per-instance
  compaction phase" so the architectural pointer survives. No production
  code touched, no tests added or removed. Recorded as a finding because
  the right answer was "don't add code"; a future per-instance compaction
  phase should re-open under a new ticket scoped explicitly at that
  granularity rather than inherit E3's framing. Slice 10 closes with E1+E2
  shipped, E3 closed-by-finding, E4 already shipped.

### 2026-05-02 Phase 10.9 — E2 (`SplinePath::evaluateByArcLength` constant-speed accessor)

- **E2.** New `SplinePath::evaluateByArcLength(float s)` returns the
  point at arc length `s` from the start (in metres). Provides the
  constant-speed parameterisation required by Phase 10.8 CM7 cinematic
  camera — advancing `s` by a fixed amount per frame moves a fixed
  distance along the curve regardless of local curvature, so playback
  speed stays constant through curves. Implementation walks 256
  uniform-t samples chord-summing as it goes, brackets `s` between two
  adjacent samples, then linearly interpolates the local `t` and
  re-evaluates on the actual curve. Out-of-range `s` clamps to the
  endpoints. E1 (centripetal Catmull-Rom) is the hard prerequisite —
  uniform CR's t-vs-arc misalignment from cusps would defeat
  arc-length parameterisation. 6 new `SplinePathTest.EvaluateByArcLength*`
  tests: empty, single-point, linear-midpoint, past-end clamp,
  negative-s clamp, and a differential constant-speed contract test
  (asserts arc-length step spread is at least 2x tighter than
  uniform-t spread on the same curve — avoids the chord-vs-arc
  pitfall a literal "equal step distance" test would hit on curvy
  splines). 3139/3140 pass (1 pre-existing skip; +6 vs E1's 3133/3134).

### 2026-05-02 Phase 10.9 — E1 (centripetal Catmull-Rom in SplinePath)

- **E1.** `SplinePath::catmullRom` switched from uniform to centripetal
  parameterisation per Yuksel et al. 2011, "Parameterization and
  Applications of Catmull-Rom Curves" (Computer-Aided Design 43.7).
  Knots are now spaced by chord^0.5; the segment between any two
  control points is provably free of self-intersection and cusps,
  regardless of inter-point spacing. Implemented as the Barry-Goldman
  recursive form (three lerp pyramid levels) with a 1e-6 floor on knot
  intervals to handle coincident points safely.
  `SplinePath::catmullRomDerivative` switched to a centred finite
  difference in local-u space — callers normalise the result, so the
  small numerical error vs the analytic-uniform form is harmless for
  tangent direction. Consumers: foliage `clearAlongPath` (path-tool
  road / stream / brush authoring) and Phase 10.8 CM7 cinematic camera
  (which depends on E2's arc-length evaluator landing next).
  Regression-pinned by `SplinePathTest.CentripetalAvoidsCusp`, the
  canonical Yuksel four-point setup with 10:1 spacing skew — uniform
  produced ~0.48 x-overshoot at the centre segment, centripetal stays
  under 0.1. The parallel `engine/utils/CatmullRomSpline` (editor
  path-tool authoring class) is intentionally unchanged in this slice
  — same uniform-CR limitation applies but its only consumer is the
  editor preview, not gameplay-determinism-critical paths; tracked
  separately if needed.

### 2026-04-30 CMake floor 3.20 → 3.21 (OpenAL Soft 1.25.1 requirement)

- **Build.** `cmake_minimum_required` raised from 3.20 to 3.21. OpenAL
  Soft 1.25.1 (bumped in cb2e8fa) sets `C_STANDARD 17` on its own
  targets, which CMake added support for in 3.21 — the cmake-compat
  matrix runner pinned to 3.20.6 failed Configure with
  `C_STANDARD is set to invalid value '17'`. Fix is to bump the floor,
  not work around it: CMake 3.21 has been out since July 2021 and is
  available on every supported distro / CI runner. The cmake-compat
  matrix lower bound moves in lockstep to `3.21.0`. README,
  CONTRIBUTING, ROADMAP, and physics-research docs updated; comments
  in `external/CMakeLists.txt` and `engine/CMakeLists.txt` referencing
  the old floor refreshed.

### 2026-04-27 Phase 10.9 — Ph2 (rayCast self-exclude + double-scaling fix)

- **Ph2.** New `PhysicsWorld::rayCast` overload separates direction
  from range and writes the hit distance in world units:
  `bool rayCast(origin, direction, maxDistance, &outBodyId, &outHitDistance, ignoreBodyId = {})`.
  The older `(origin, direction, &outBodyId, &outFraction)` overload
  is kept for backward compat but the new shape is preferred for new
  code — it eliminates the `dir * range` then `fraction * range`
  double-scaling pattern (range had to appear at two call-sites in
  lockstep, which was easy to drift). `engine.cpp::handleKey(GLFW_KEY_E)`
  (the player interact-impulse path) is migrated to the new overload.
  The optional `ignoreBodyId` parameter wires `JPH::IgnoreSingleBodyFilter`
  for self-hit exclusion (Phase 11B combat + grab system prerequisite —
  the player's own collider must not block their own raycast).
  3 new tests in `tests/test_physics_world.cpp`:
  `Ph2_HitDistanceIsWorldUnits` (hit distance is in world units, not
  a fraction), `Ph2_IgnoreBodyExcludesSelfHit` (ignoring the closer
  body lets the cast land on a farther one), `Ph2_ZeroOrNegativeRangeMisses`.

### 2026-04-27 Phase 10.9 — Ph7 (Hughes-Möller slider basis)

- **Ph7.** `PhysicsWorld::addSliderConstraint` builds the
  `mNormalAxis1`/`mNormalAxis2` perpendicular via Hughes-Möller
  orthonormalize instead of a world-Y dot-product comparison with a
  world-X fallback. The previous approach crossed a 0.99 threshold for
  axes near vertical and snapped the basis to a different reference
  vector — two scenes with identical geometry rotated through that
  threshold solved differently. Hughes-Möller picks the
  smallest-magnitude component of the axis itself; the basis is a
  function of the axis vector only, never of a world axis. Logic
  extracted into the public-static helper
  `PhysicsWorld::computeSliderNormalAxis(const glm::vec3&)` so the
  math is testable without standing up Jolt. 3 new tests in
  `tests/test_physics_constraint.cpp`: `Ph7_OrthogonalAndUnitForArbitraryAxes`
  (perpendicular + unit-length over 9 axes), `Ph7_StableNearWorldYFallbackThreshold`
  (a small axis perturbation near vertical does not flip the basis the
  way the old world-Y threshold did), `Ph7_DeterministicSameInputSameOutput`.

### 2026-04-27 Phase 10.9 — Ph6 (deterministic constraint storage)

- **Ph6.** `PhysicsWorld::m_constraints` and `StasisSystem::m_stasisMap`
  switch from `std::unordered_map` to `std::map`. Hash-dependent
  iteration order would let break-order tests and Phase 11A replay
  diverge between runs (or across stdlib versions); `std::map` orders
  by index, which today matches insertion order because indices grow
  monotonically. The global `m_constraintGeneration` counter is gone —
  every fresh constraint slot starts at `generation = 1` (per-slot,
  not global). Indices are not reused, so the index alone disambiguates
  stale handles; the per-slot generation is in place for future slot
  recycling. 2 new tests in `tests/test_physics_constraint.cpp` pin
  the determinism contract: `Ph6_DeterministicAcrossWorlds` runs the
  same allocation script on two independent worlds and asserts the
  reported handle list is identical and ascending; `Ph6_NoIndexReuseAfterRemove`
  pins that remove-then-add yields a fresh index with `generation = 1`,
  not a recycled-with-bumped-generation slot.

Also cleaned three pre-existing `unused-includes` clangd diagnostics
in `tests/test_physics_constraint.cpp` (`jolt_helpers.h`, `<cmath>`,
`SphereShape.h`).

### 2026-04-27 Phase 10.9 — Wave 4 (audit fast-wins, 13 items)

Closes the next 13 items from the Phase 10.9 audit triage in numerical
order: A3, Cl2, Cl3, Cl7, E4, Ph9, Sc1, Sc2, Sc6, Sc7, W1, W7, W9.

**Animation (Slice 6).**

- **A3.** `MotionMatcher::buildQueryVector` now rotates the predictor's
  trajectory positions + directions by the inverse of the character's
  root yaw before handing them to `FeatureExtractor::extract`, so the
  query frame-of-reference matches the database (which pre-rotates at
  bake time in `MotionDatabase::extractFeatures`). Without this, the
  KD-tree search systematically biased toward "facing world-Z"
  matches. Rotation logic extracted into the public-static helper
  `MotionMatcher::rotateTrajectoryToRootSpace` so the math is testable
  without standing up a SkeletonAnimator. 4 new tests in
  `tests/test_motion_matching.cpp` cover identity, +π/2 yaw, round-trip,
  and nullable-side semantics.

**Physics (Slice 7).**

- **Ph9.** `RigidBody::syncTransform` writes the quaternion-derived
  local matrix into the Transform's matrix override on the dynamic-body
  branch, so a tumbling body's orientation is preserved exactly past
  ±90° pitch. The previous code path round-tripped through
  `glm::eulerAngles`, which has a singularity at ±π/2. The Euler
  `Transform.rotation` field is still updated as a best-effort approx
  for legacy readers (editor inspector display, scripting), but the
  rendered orientation now goes through the override matrix. New
  `RigidBody.DynamicSyncSetsMatrixOverrideQuaternionExact_Ph9` test
  pins the quaternion-exact invariant at the gimbal-lock pitch.

**Subsystem wiring (Slice 8).**

- **W1.** Deleted `AsyncTextureLoader` (`engine/resource/async_texture_loader.{h,cpp}`)
  and the `processAsyncUploads` plumbing in `ResourceManager` +
  `Engine::run`. The class was only ever instantiated by its standalone
  test fixture; `ResourceManager::m_asyncLoader` was never constructed
  in any production path, so `processAsyncUploads()` was a permanent
  no-op. CMakeLists entries (engine + tests) updated. Per the audit's
  wire-or-delete framing, taking the delete path is consistent with
  CLAUDE.md Rule 6 (no half-finished implementations).
- **W7.** `AudioEngine::setMixerSnapshot(const AudioMixer*)` replaces
  the previous `setMixerSnapshot(const AudioMixer&)` per-frame
  full-struct value-copy. The mixer is read on the same thread that
  publishes it (the `AudioSystem::update` path), so the pointer
  suffices and the "snapshot copy keeps it thread-safe" justification
  for the value-copy was never actually true — single-threaded today,
  and a value-copy of `std::array<float, 6>` was not atomic anyway.
  New private `AudioEngine::currentMixer()` helper falls back to a
  default-all-1 mixer when no snapshot has been published yet.
  `audio_system.cpp` updated to pass `&getAudioMixer()`. 3 new
  `AudioEngineMixerSnapshot.*_W7` tests pin: defaults to nullptr,
  stores pointer not copy, nullptr reverts.
- **W9.** Deleted the SSR pipeline. Three independent reviewers had
  converged on it: `m_ssrShader`, the 16-MB `m_ssrFbo` RGBA16F target,
  and `assets/shaders/ssr.frag.glsl` (with its 8 never-set uniforms)
  had zero call sites. The roadmap entry will reappear cleanly when
  the Phase-5 G-buffer lands and per-pixel roughness is available.
  Removed the load + FBO allocation from `renderer.cpp`; removed the
  6 SSR fields from `renderer.h`; deleted the shader file.

**Environment (Slice 10).**

- **E4.** `FoliageChunk::getBounds` now derives the Y range from the
  chunk's own foliage / scatter / tree instance positions (with a
  +50 m tree-height ceiling margin and a –1 m floor margin) rather
  than the previous magic `[-100, 200]` range — a 300 m vertical
  span shrinks to ~50 m for typical scenes, tightening the frustum
  culler at `foliage_manager::getVisibleChunks`. Empty chunks fall
  back to a ±1 m default (callers filter `isEmpty()` upstream, so the
  fallback is purely defensive). 2 new tests in
  `tests/test_foliage_chunk.cpp` pin populated-chunk-tracks-instances
  and empty-chunk-compact-bounds.

**Editor — none in this wave.**

**Performance — none in this wave.**

**Scripting (Slice 14).**

- **Sc1.** `ScriptContext::triggerOutput` now fires every connection
  fanning out from a single execution-output pin via the new
  `ScriptInstance::forEachOutputConnection<F>` accessor, not just the
  first match. Templates like `DoOnce.Then → {PlayAnim, PlaySound}`
  rely on this; the prior `findOutputConnection` (first-match)
  silently dropped the second target. The compiler's "runtime quirk"
  comment in `script_compiler.cpp` (formerly lines 176–179) is gone —
  exec fan-out is no longer a quirk. 2 new
  `NodeLibraryTest.ExecOutput*_Sc1` tests cover both-targets-fire and
  per-callee `m_entryPin` save/restore.
- **Sc2.** Recursion-depth caps on the four formula-tree builders /
  evaluators: `evalNode` (`expression_eval.cpp`), `ExprNode::fromJson`
  (`expression.cpp`), `NodeGraph::nodeToExpr` (`node_graph.cpp`), and
  `FromExprHelper::buildNode` (`node_graph.cpp`). `kMaxFormulaDepth =
  256` covers every shipped formula (max depth ≤ 24 in current
  templates) while rejecting hostile 100k-deep unary chains that
  blew the stack pre-Sc2. 3 new
  `FormulaDepthCap.*_Sc2` tests cover deep-chain rejection on the
  evaluator + JSON loader and shallow-chain acceptance.
- **Sc6.** `ScriptingSystem::isInstanceActive` gained a generation-aware
  overload: `isInstanceActive(instance, expectedGeneration)` returns
  true only when the instance is registered AND its current generation
  matches the captured one. Closes the ABA hazard at the EventBus
  dispatch sites — a re-initialised instance bumps `m_generation` in
  `ScriptInstance::initialize`, so a captured subscription whose
  underlying instance has been reset is now gated out before the
  trigger fires. The three subscribe sites
  (`subscribeOneEventNode`, `subscribeFilteredEventNode`, the
  `EntityDestroyedEvent` branch) capture generation at subscribe
  time. New `ScriptingSystemBridge.IsInstanceActiveGenerationGate_Sc6`
  test pins the gate.
- **Sc7.** `passDetectDataCycles` rewritten as a true iterative DFS
  with an explicit stack — the previous code claimed "explicit stack"
  in its comment but actually used a recursive `std::function` lambda
  that blew the C++ call stack on a 5000-node pure chain. New stack
  frames carry `(node_index, next-input cursor)` so a frame can resume
  scanning inputs after a child descent returns. New
  `ScriptCompiler.DeepPureChainNoStackOverflow_Sc7` test compiles a
  10k-node acyclic pure chain.

**Audio — none in this wave.**

**Cloth (Slice 17).**

- **Cl2.** `ClothComponent::syncMesh` calls the new
  `IClothSolverBackend::syncBuffersOnly()` method instead of
  `simulate(0.0001f)`. The previous call silently injected a 100 µs
  gravity tick into a refresh that should have been pure passthrough.
  CPU backend implements `syncBuffersOnly` as a `recomputeNormals()`
  call; GPU backend re-runs only the cloth_normals shader (factored
  out of `simulate()` into a new private `dispatchNormalsShader`
  helper) and flags the CPU mirror dirty. New
  `ClothSimulator.SyncBuffersOnlyDoesNotIntegrate_Cl2` test pins
  position-invariance across the call.
- **Cl3.** `GpuClothSimulator::uploadPinsIfDirty` no longer reads back
  the entire velocities SSBO, modifies it on the CPU, and re-uploads.
  The integrate shader short-circuits on `invMass==0` (so non-pinned
  velocity values can stay whatever they are), and the CPU-side
  zero-velocity-on-pin semantic is achieved via a per-pin
  `glNamedBufferSubData` of one `vec4(0)` — `O(numPins)` 16-byte
  writes instead of one full-buffer GPU stall on every editor pin
  drag.
- **Cl7.** `MAX_SUBSTEPS = 64` lifted into `cloth_solver_backend.h` as
  the shared upper bound. Both backends now clamp `setSubsteps` to
  `[1, MAX_SUBSTEPS]` — pre-Cl7, CPU's `setSubsteps` only clamped the
  lower bound and `simulate()` silently re-clamped to `[1, 64]` per
  frame; the GPU backend had no upper cap at all. 2 new
  `*Cloth*Substeps*_Cl7` tests pin both backends.

Test count: 3124/3125 pass (1 pre-existing GL skip unchanged); +13
versus Wave 3's 3111/3112 (after deleting 7 AsyncTextureLoader tests
via W1 and adding 20 new regression tests across the wave).

VERSION 0.1.56 → 0.1.57.

### 2026-04-27 Audit tool 2.18.0 — gtest-macro CI red-status fix

`tools/audit/audit_config.yaml` cppcheck args now define the gtest
test macros (`TEST_F`, `TEST`, `TEST_P`, `TYPED_TEST`) so cppcheck can
parse fixture-style test files. The Tier 1 audit step had been red on
every push since those files landed because cppcheck's parser bailed
on the unknown macro and emitted 9 spurious `[syntaxError]` findings;
the audit's exit-code-by-severity logic took those as HIGH-severity
gating errors. Plus an inline `cppcheck-suppress nullPointer` comment
in `tests/test_system_registry.cpp:843` for the deliberate-UB
fixture-engine pattern (real Engine construction needs GL + audio +
physics contexts the CI runner can't stand up). Audit now exits 0.

### 2026-04-27 Phase 10.9 — Wave 3 (audit fast-wins, 13 items)

**Build hygiene.**

- **ImGuizmo pinned** to commit `a15acd8` (LightRig Editor, 2025-12-27)
  in `external/CMakeLists.txt`. Upstream `master` introduced
  `vec_t(float, float, float)` uses on this date without adding the
  matching constructor; the build refused to compile under GCC 14.
  Re-evaluate the pin when upstream lands a fix.

**Animation correctness (Slice 6).**

- **A5.** `Inertialization::start` now derives axis-angle via
  `sqrt(1-w²) + atan2(sinHalf, w)` rather than `2·acos(w) + sin(angle/2)`.
  `acos(w)` loses precision near `w≈±1` (small rotations) and
  `sin(angle/2)` recomputes the same thing the new path obtains
  directly. The result is bit-identical for the well-conditioned cases
  and stable across the small-rotation cliff that the old form lost.
  3 new tests in `tests/test_motion_matching.cpp` cover the π-rotation
  identity, the near-identity stability case (the headline), and the
  zero-offset path.

**Subsystem wiring (Slice 8).**

- **W2.** Deleted `engine/resource/file_watcher.{h,cpp}` and removed it
  from `engine/CMakeLists.txt`. Zero callers anywhere in `engine/`,
  `app/`, `tools/`, or `tests/`; the docstring claimed callbacks the
  class did not have. Per CLAUDE.md Rule 6 (no over-engineering for
  hypothetical futures) and the audit's wire-or-delete framing, the
  delete is the right call. No test churn — there were none.
- **W5.** `AudioSystem`, `UISystem`, and `TerrainSystem` now override
  `isForceActive()` to return `true`. Each owns global state (OpenAL
  device + listener + caption queue; screen stack + theme + modal
  state; heightfield + splatmap + GPU buffers) rather than per-entity
  components, so the "scene has no owned components → deactivate"
  heuristic was the wrong policy for them. `LightingSystem` and
  `AtmosphereSystem` already had this override. Existing
  `*NotForceActive` tests rewrote to `*IsForceActive_W5` (3 tests
  changed) plus the `ForceActiveSystemsCorrectlyIdentified` invariant
  updated to expect the new force-active set.

**Input subsystem (Slice 9).**

- **I2.** `InputBindingWire`, `ActionBindingWire`, and the
  `bindingToJson` / `bindingFromJson` / `actionBindingToJson` /
  `actionBindingFromJson` helpers moved from `engine/core/settings.{h,cpp}`
  to `engine/input/input_bindings_wire.{h,cpp}`. Input-domain types
  belong in the input subsystem; `ControlsSettings` stays in
  `engine/core/settings` as the surrounding orchestrator and delegates
  per-binding work to the new home. PHASE10_SETTINGS_DESIGN.md slice
  13.4 had specified the goal state. 4 new tests in
  `tests/test_input_bindings.cpp` pin the round-trip in the new home.
- **I4.** `InputActionMap::findConflicts` now gates on physical device
  before the per-slot equality check. A keyboard binding can't
  collide with a gamepad-bound slot regardless of code value;
  `InputBinding::operator==` already covered the same case via the
  device field, but the explicit gate is defence against future `==`
  changes that drop device. 3 new tests in
  `tests/test_input_bindings.cpp`.

**Editor undo / hygiene (Slice 12).**

- **Ed4.** `RecentFiles::save()` and `WelcomePanel::markAsShown()` now
  route through `AtomicWrite::writeFile`. F7 in Wave 1 covered the
  prefab / scene / window / autosave paths; this closes the recent-
  files and welcome-flag corners. The pre-Ed4 truncate-and-stream
  pattern in `RecentFiles` could leave an empty or half-written JSON
  on a mid-flush kill that the next `load()` would reject, and the
  welcome flag could be left as a zero-byte file that still satisfies
  the `exists()` check on next launch. 2 new
  `RecentFilesAtomicWriteTest.*_Ed4` tests in
  `tests/test_atomic_write_routing.cpp` (sandboxed via
  `XDG_CONFIG_HOME`, per-process+per-test temp dir to keep
  `ctest -j` runs from racing) pin the routing.
- **Ed9.** Curve and gradient editor widget drag state migrated from
  file-static `s_dragIndex` / `s_dragId` / `s_dragStop` /
  `s_dragGradientId` / `s_selectedStop` / `s_selectedGradientId` to
  per-widget storage via `ImGui::GetStateStorage()`. Two simultaneously-
  rendered widgets (e.g. emission gradient + tint gradient on the
  same particle preset) used to share the static slots through their
  own ID qualifier; per-widget storage scoped under the `PushID(label)`
  block keeps each instance's selection and drag independent. No new
  tests — the failure mode requires a running ImGui frame which the
  headless CI build cannot stand up; the change is a structural
  refactor that does not alter the per-instance behaviour.

**Performance hygiene (Slice 13).**

- **Pe2.** `SpriteSystem` gained `m_entriesScratch` and `m_batchesScratch`
  member vectors that `render()` clears each frame instead of
  constructing fresh ones; `Physics2DSystem::update` walks
  `m_bodyByEntity` directly instead of `forEachEntity`. The audit's
  exact two complaints: per-frame heap allocation in member-state
  vectors, and O(scene-size) traversal where O(physics-body-count)
  was sufficient. Headless `buildBatches(entries, outBatches)`
  out-parameter overload added so the by-value form's tests still
  work and the new render-side path can reuse capacity. 3 new
  `SpriteSystem.BuildBatchesOutParam*_Pe2` tests pin matches-by-value,
  clear-before-refilling, and outer-capacity-preserved.
- **Pe6.** `glm::mat3(glm::transpose(glm::inverse(modelMatrix)))` lifted
  from `Renderer::drawMesh` and the per-cloth path into a single
  helper `engine/renderer/normal_matrix.h::computeNormalMatrix`.
  Detects uniform-scale model matrices (squared column lengths
  approximately equal) and returns `glm::mat3(model)` directly,
  saving the 4×4 inverse + 3×3 transpose for the common case. After
  the vertex shader's `normalize(N * normal)` step the result is
  bit-identical to the inverse-transpose path for uniform scale; non-
  uniform scale falls through to the full inverse-transpose. CLAUDE.md
  Rule 3 (reuse before rewriting). 5 new tests in
  `tests/test_normal_matrix.cpp` pin identity, uniform scale via
  direction equivalence, rotation-only exact match, non-uniform scale
  taking the inverse-transpose path, and translation not affecting
  normals.

**Scripting / formula safety (Slice 14).**

- **Sc3.** `ExpressionEvaluator::evaluate` now throws a descriptive
  error on `dot` (and any future vector op) that names the codegen
  split. Pre-Sc3 the generic "Unknown binary op: dot" left Workbench
  LM fits to silently fail when the formula contained `dot` (both
  `codegen_cpp` and `codegen_glsl` emit it; the scalar evaluator
  never could). The new message points the developer at the design
  boundary: scalar evaluator vs vector codegens. 2 new tests in
  `tests/test_formula_compiler.cpp`.
- **Sc5.** `MathDiv` script node aligned with `SafeMath::safeDiv` —
  exact-zero policy (`b == 0.0f`) instead of `std::abs(b) < 1e-9f`,
  plus an `isfinite` projection-to-0 belt-and-braces. Pre-Sc5 a
  Workbench-fit formula and the shipped runtime disagreed at the
  `[1e-12, 1e-9]` cliff edge: fitter would compute `a / b ≈ 1e12`
  and find an R²=0.99 fit; runtime would short-circuit to 0 and the
  scene would behave nothing like the fit. One policy across
  evaluator / codegen_cpp / codegen_glsl / script-node now. 2 new
  `NodeLibraryTest.MathDiv*_Sc5` tests pin the cliff-edge case
  (1e-12 divisor takes the real division path) and the
  isfinite-projection.

**Audio ergonomics (Slice 15).**

- **Au1.** Public `AudioEngine::stopSound(unsigned int handle)` API
  added. P7 already returned the OpenAL source ID from every
  `playSound*` overload, but the existing `releaseSource` was the only
  caller-side stop path and read like a generic resource-management
  op rather than the symmetric pair `playSound` deserved. The new
  alias makes the looping-caller's responsibility explicit (hold the
  handle, call `stopSound` to terminate); the docstring spells out
  that 32 looping `playSound` calls without the matching stops freeze
  the mixer for the OpenAL context's lifetime. 4 new
  `AudioEngineStopSound.*_Au1` tests in `tests/test_audio_stop_sound.cpp`
  pin the zero-handle no-op, stale-handle no-op, and the
  return-value-is-still-the-handle invariant.

**Cloth + renderer regressions (Slice 17).**

- **Cl8.** `ClothSimulator::initialize` rejects NaN / ±Inf on
  `particleMass`, `spacing`, `damping`, and any component of
  `gravity`, plus `spacing <= 0`. Pre-Cl8 only `particleMass <= 0`
  was checked; NaN passed every comparison silently and poisoned
  every inverse mass via `1.0f / NaN = NaN`, propagating through
  velocity, position, and the mesh upload until the cloth panel
  rendered as a single floating-point garbage pile or disappeared
  entirely. 6 new `ClothSimulator.*_Cl8` tests cover NaN/Inf mass,
  NaN/zero spacing, NaN damping, NaN/Inf gravity components.

**Test count.** 3111 / 3112 pass post-Wave-3 (1 pre-existing GL skip
unchanged); +34 vs Wave 2's 3077.

### 2026-04-27 Phase 10.9 — Wave 2 (audit fast-wins, 13 items)

**Animation correctness (Slice 6).**

- **A1.** `Skeleton::buildUpdateOrder()` builds a DFS pre-order index list at
  glTF skin load. `SkeletonAnimator::computeBoneMatrices` iterates that
  list so a parent's global transform is always written before any child
  reads it. Pre-A1 the runtime assumed `parentIndex < jointIndex` — a
  glTF spec gap that some exporters violate. Debug-build assert in
  `buildUpdateOrder` pins the parent-position-precedes-child invariant.
  6 new tests in `tests/test_skeleton.cpp` + 1 in
  `tests/test_skeleton_animator.cpp` (shuffled-vs-sorted bone-matrix
  equivalence).
- **A2.** CUBICSPLINE quaternion sampler aligns hemispheres before the
  Hermite blend. Pre-A2 antipodal keyframes (`q` and `-q` represent the
  same rotation) would interpolate through the zero quaternion, snapping
  through identity. `if dot(vk, vk1) < 0: flip vk1 and ak1`. 2 new
  tests in `tests/test_animation_sampler.cpp`.
- **A4.** Two-bone IK pole-vector alignment now (a) derives the
  post-solve mid offset via forward kinematics on `newStartGlobal`
  rather than re-rotating a stale pre-solve world bone vector, and (b)
  applies the pole rotation in start's *parent* frame (pre-multiplied)
  instead of in start's *local* frame (post-multiplied). The
  post-multiplied form let `r0`/`r2` unwind the pole alignment in the
  FK chain, so the mid joint ended up perpendicular to the pole hint
  for vertical-chain inputs. 2 new tests in `tests/test_ik_solver.cpp`
  pin that the mid joint lands on the pole-vector side of the
  start→target axis (and on the opposite side when the pole flips).

**Audio (Slice 6 / Phase 10).**

- **Au2.** Defence-in-depth clamp at `AudioEngine::initialize` — if a
  caller stamps a non-positive `speedOfSound` into `DopplerParams`
  before init, the clamp pushes a small positive value to OpenAL
  instead of silently leaving OpenAL on its 343.3 default while the
  engine's CPU-side math runs with 0 (divide-by-zero in the formula).
  Documented the strict-positive invariant on the field.
- **Au3.** `audio_engine.cpp::loadBuffer` initialises `ALuint buffer = 0`
  before `alGenBuffers`. If gen fails, the cleanup `alDeleteBuffers`
  no longer asks the driver to delete an indeterminate handle.

**Input (Slice 9).**

- **I5.** `InputActionMap::addAction` warns when re-registering an action
  whose live bindings differ from the new defaults. This catches the
  "addAction called after Settings::load() clobbers user rebinds"
  silent-nuke flow. 3 new tests in `tests/test_input_bindings.cpp`
  (divergent → warns, identical → silent, first-time → silent).
- **I6.** `keyboardName()` covers numpad (`KP_0..KP_9`, `KP_ADD`,
  `KP_SUBTRACT`, `KP_MULTIPLY`, `KP_DIVIDE`, `KP_ENTER`, `KP_DECIMAL`,
  `KP_EQUAL`), `Pause`, `PrintScreen`, `ScrollLock`, `NumLock`, `Menu`,
  `F13..F25`, `WORLD_1` / `WORLD_2`. Pre-I6 keyboard-primary users saw
  `"Key 320…"` for the entire numpad in the rebind UI. 1 new test.

**Editor (Slice 12).**

- **Ed6.** `CreateEntityCommand` records its sibling index in the
  constructor and again in `undo()`, then re-inserts via
  `Entity::insertChild(idx)` on redo. Pre-Ed6 redo appended via
  `addChild`, which silently bumped every later sibling's position
  after an undo→redo round-trip. Mirrors the existing
  `DeleteEntityCommand` pattern. 1 new test.
- **Ed10.** `RecentFiles::addPath` uses `fs::absolute(path, error_code)`
  — the throwing overload could escape the ImGui frame on invalid-UTF-8
  paths. Falls back to the as-supplied path with a warning when
  canonicalisation fails.

**Subsystem hygiene (Slice 8).**

- **W3.** `PostProcessAccessibilitySettings::depthOfFieldEnabled` and
  `motionBlurEnabled` documented as "awaiting consumer" — the toggles
  are forward-compat scaffolding for Phase 10 effects that haven't
  shipped. Settings UI now shows an italic "(effect not yet shipped —
  preference is saved)" hint under each checkbox so users don't expect
  immediate visual feedback.

**Performance (Slice 13).**

- **Pe7.** `FirstPersonController` joystick-presence rescan rate-limited
  to 1 Hz when no gamepad is connected. Pre-Pe7 the controller ran
  `glfwJoystickIsGamepad` over all 16 slots every frame (~960 probes/sec
  at 60 FPS) on machines without any gamepad attached. The
  connected-gamepad polling is unchanged — that's a single
  `glfwJoystickPresent()` per frame.

**Scripting (Slice 14 / Phase 9E).**

- **Sc4.** `ScriptValue::asInt` clamps the float→int conversion to
  `[INT32_MIN, INT32_MAX]`, maps NaN to 0, and clamps `uint32_t`
  values above `INT32_MAX`. Pre-Sc4 a hostile script could trigger UB
  via `static_cast<int32_t>` on NaN / out-of-range floats. 6 new tests
  pin the saturation behaviour at every boundary.
- **Sc8.** `WhileLoop` flow node surfaces a `Clamped` boolean output
  that fires `true` when the 10000-iteration safety rail terminates
  the loop (mirrors `ForLoop`'s existing `Clamped` pin). The `Completed`
  exec pin still fires after a clamp so chained logic continues. The
  cap is now an in-graph branchable signal, not a silent termination.
  Tooltip + log message updated to point at `WaitForSeconds` / event
  nodes as the override path for legitimate long loops.

3077 / 3078 pass (+21 vs Sy1's 3056, 1 pre-existing skip).

### 2026-04-27 Phase 10.9 — Slice 11 Sy1 (ISystem update-phase ordering)

**Sy1 — deterministic per-frame system ordering.** Before this change,
`SystemRegistry::updateAll` walked `m_systems` in registration order. Any
system whose update had a hard ordering dependency (AudioSystem reads the
camera transform to update the OpenAL listener; UISystem prepares
render-time ImGui state) relied on the registration-order accident
keeping it in the right slot — adding or reordering anything earlier
in the registration list would silently break the contract.

`engine/core/i_system.h` introduces `enum class UpdatePhase { PreUpdate
= -100, Update = 0, PostCamera = 100, PostPhysics = 200, Render = 300 }`
and a default-virtual `ISystem::getUpdatePhase()` returning
`UpdatePhase::Update`. `SystemRegistry::sortByUpdatePhase()` runs a
`std::stable_sort` over `m_systems` by phase tag — within-phase order
is preserved as registration order, so the bulk of systems that don't
override the default keep their existing relative ordering. The sort
runs automatically at the start of `initializeAll()`, before any
per-system `initialize()` fires, so per-frame dispatch is deterministic
without callers needing to know about the mechanism.

Two production overrides land with the foundation: `AudioSystem` →
`UpdatePhase::PostCamera` (closes the W6 listener-after-camera
dependency the next slice closes by leaning on this work);
`UISystem` → `UpdatePhase::Render` (UI prepares render-time state, so
any other system reading or mutating UI state during *its* update sees
a stable view from the previous frame, not a half-applied one).

The integer phase values exist only to make the comparator trivial;
production code should not depend on the specific numbers, only their
relative ordering. Slot semantics are documented on the enum in
`i_system.h` (PreUpdate = transform-sync; Update = default;
PostCamera = camera-state consumers; PostPhysics = post-step physics
consumers, reserved for Phase 11A; Render = render-time state
preparation).

`SystemRegistry` also gains `getSystemsForTest()` so phase-ordering
tests can read the live `m_systems` layout without going through full
engine initialisation. Production code should not call this — the
concrete vector layout is an implementation detail.

7 new tests in `tests/test_system_registry.cpp`'s `*_Sy1` suite pin:
default phase is `Update`, sort orders across all five slots, stable
sort preserves within-phase order, stable sort preserves order across
interleaved phases, sort is idempotent, `initializeAll` runs the sort
before per-system init, `updateAll` calls systems in phase order. The
existing `MockSystem` gained a `setUpdatePhase` helper + a private
`m_phase` member so existing 42 SystemRegistryTest tests stay
untouched.

3056 / 3057 pass (+7 vs Slice 5 D2's 3049; 1 pre-existing skip
unchanged).

### 2026-04-27 Phase 10.9 — Slice 5 D2 (tinygltf FsCallbacks sandbox)

**D2 — closes the confused-deputy / TOCTOU window in glTF loading.**
Before this change, tinygltf's default `FsCallbacks` would `open()` and
read every external buffer / image file referenced by a `.gltf`'s
`buffers[].uri` / `images[].uri` *before* our `resolveUri` saw the path.
A malicious `.gltf` with a URI like `../../etc/passwd` therefore caused
real disk reads off the engine's host even when our subsequent
`resolveUri` rejection would have prevented those bytes from ever
becoming a renderable asset — the bytes had already been read into
RAM by the time the rejection happened.

The fix installs a sandboxed `FsCallbacks` block on the `tinygltf::TinyGLTF`
loader before either `LoadASCIIFromFile` or `LoadBinaryFromFile` is
called. The wrapper computes `gltfDir = parent_path(filePath)` (falling
back to the current working directory for a bare filename, matching
tinygltf's own default base-dir behaviour) and runs every `FileExists` /
`ReadWholeFile` / `GetFileSizeInBytes` request through
`Vestige::PathSandbox::validateInsideRoots(path, [gltfDir])` — the same
canonicalising helper that backs D1's `ResourceManager` sandbox and
D11's `AudioEngine` sandbox. Paths outside the gltf directory are
rejected before the underlying default tinygltf implementation is even
consulted, so `open()` is never called on attacker-chosen paths.

`ExpandFilePath` and `WriteWholeFile` (the latter is unused during
load but `SetFsCallbacks` requires every slot non-null) pass through
to the default tinygltf implementations unchanged. `ExpandFilePath` is
already a no-op in upstream tinygltf for security reasons (no `~` or
`%ENV%` expansion since 2018, per their issue #368), so there is
nothing to wrap there.

The warning fires from `FileExists` rather than `ReadWholeFile` because
tinygltf calls `FileExists` first when probing where an external URI
lives — a sandbox-rejected `FileExists` short-circuits the search and
`ReadWholeFile` is never reached. Logging at the `FileExists` step
catches the attack the moment it's first probed (one warning per
attack, not zero). Genuinely-missing files inside the sandbox return
`false` quietly the same way they always have, so the warning is
attack-specific not noise.

The pre-existing `loadTextures` `resolveUri` check is now belt-and-braces
defence-in-depth: anything that reaches `loadTextures` has already
passed the FsCallbacks sandbox, but a future regression in either layer
is still caught by the other.

5 new tests in `tests/test_gltf_fs_sandbox.cpp` pin: same-dir buffer URI
accepted (positive control), `../escape/...` traversal URI rejected
before any disk read with a sandbox warning logged, absolute-path URI
rejected the same way, nested-subdir URI accepted (canonicalises inside
`gltfDir`), and embedded `data:` URIs accepted without the FS callback
ever firing (proves the sandbox only fires for on-disk reads, not
embedded payloads). 3049 / 3050 pass (+5 vs D12's 3044, 1 pre-existing
skip unchanged).

### 2026-04-25 Phase 10.9 — Slice 5 D3 + D4 (cube LUT hardening + OBJ MTL declared not-supported)

**D3 — `.cube` LUT loader hardening.** `engine/utils/cube_loader.cpp`
gains the same shape of choke-point as D1 (ResourceManager) and D11
(AudioEngine / LipSyncPlayer): a 128 MB file-size cap before parse,
plus an optional path sandbox configured via static
`setSandboxRoots` / `getSandboxRoots`.

The size cap routes through the existing
`JsonSizeCap::loadTextFileWithSizeCap` helper rather than reading the
`std::ifstream` directly — the file is buffered into memory first and
the parser reads from a `std::istringstream`. 128 MB leaves headroom
for a 128³ LUT (the max we accept; ~63 MB of float text) plus verbose
metadata while rejecting multi-GB OOM-style inputs.

The sandbox is process-wide static (CubeLoader exposes no instance
state); the roots vector lives in an anonymous-namespace function-local
static for well-defined initialisation order — same pattern as
LipSyncPlayer. Empty roots (the default) disable the sandbox,
preserving backwards compatibility.

**D4 — OBJ MTL declared not supported.** Vestige's OBJ loader does not
parse `.mtl` companion files and does not split a mesh by `usemtl`
boundaries — every triangle lands in one buffer regardless of the
active material name. The previous behaviour silently dropped the
material grouping, misleading importers of multi-material OBJs into
thinking the file had loaded faithfully. `obj_loader.cpp` now tracks
`sawUsemtl` / `sawMtllib` flags during parse and emits a single
end-of-load `Logger::warning`: *"OBJ MTL not supported — multi-material
file '<path>' loads as a single material."* One warning per load (not
one per directive) so a 50-material OBJ doesn't drown the console.

8 new tests across `tests/test_obj_mtl_warning.cpp` (3) +
`tests/test_cube_loader_hardening.cpp` (5). 3044 / 3045 pass (+8 vs
D10's 3036, 1 pre-existing skip unchanged).

### 2026-04-25 Phase 10.9 — Slice 5 D10 (glTF bounds checks + primitive-range drift fix)

`engine/utils/gltf_loader.cpp` `buildNodeHierarchy` now bounds-checks two
sites that previously stored attacker-controlled indices verbatim and
let downstream traversal walk off the end of `m_nodes`:

- `gltfNode.children` entries — out-of-range or negative indices are
  dropped with `Logger::warning("glTF: out-of-range child index N in
  node M (skipping)")`. Previously stored as-is.
- `scene.nodes` entries (the scene's root-node list) — same treatment;
  `Logger::warning("glTF: out-of-range root-node index N in scene S
  (skipping)")`.

The defaultScene → scene-array bounds clamp at `gltf_loader.cpp:1037`
already existed (clamps to 0) and is preserved.

The same commit eliminates a separate latent drift bug. `loadMeshes`
flattens each `gltfMesh.primitives[]` into `outModel.m_primitives`,
skipping non-triangle primitives, primitives without POSITION, and any
primitive whose accessor validation fails. `buildNodeHierarchy` then
needs the per-mesh `{startIdx, count}` mapping in `m_primitives` to wire
node-→-primitive references. The previous implementation rebuilt this
mapping with an independent pre-scan whose skip predicate (`mode !=
TRIANGLES && mode != -1` plus POSITION presence) had to stay in
lockstep with every `continue` inside the real loader. Any divergence
— for example, an accessor-validation failure deep in the loader that
the pre-scan didn't model — would shift every downstream mesh's
primitive offsets by one. The fix: `loadMeshes` now returns
`std::vector<MeshPrimRange> { int startIdx; int count; }` populated
from the actual `outModel.m_primitives` vector size before/after each
mesh's iteration, and `buildNodeHierarchy` consumes it directly. One
authoritative source, no lockstep predicate.

6 new tests in `tests/test_gltf_bounds_checks.cpp` drive minimal glTF
JSON files (asset + scenes + nodes only — no meshes or images, so the
test runs without an OpenGL context) through `GltfLoader::load` and
pin: valid graph loads cleanly, out-of-range child index dropped,
negative child index dropped, out-of-range root-node index dropped,
negative root-node index dropped, out-of-range default scene falls back
to scene 0. 3036 / 3037 pass (1 pre-existing skip unchanged; +6 vs
D11's 3030).

### 2026-04-25 Phase 10.9 — Slice 5 D11 (path-traversal guards on audio loaders)

Closes the audio-side analogue of D1's path sandbox. `AudioEngine`
gains `setSandboxRoots` / `getSandboxRoots` / private `validatePath`
mirroring `ResourceManager`; `loadBuffer` calls `validatePath` *before*
the `m_available` short-circuit so callers can't probe paths via the
audio API on machines without a device. Empty roots (the default)
disable the sandbox, preserving backwards compatibility with existing
test fixtures.

`LipSyncPlayer` (relocated to `engine/experimental/animation/` by W12)
gains static `setSandboxRoots` / `getSandboxRoots`. Per-instance state
would have been awkward — `LipSyncPlayer` is a `Component` constructed
many times per scene — so the sandbox config is process-wide. `loadTrack`
calls the static validator before opening the JSON file. Both empty-
roots backwards-compatibility and explicit rejection log paths are
covered. The static lives in an anonymous-namespace function-local
`std::vector` so initialisation order across translation units is well-
defined.

`MotionDatabase` (also experimental) was listed in the original D11
ROADMAP entry but does not have a file load path — it builds in
memory from clip data passed by `MotionPreprocessor`. No change here;
when serialisation lands, that loader inherits the same pattern.

10 new tests across `tests/test_audio_engine_sandbox.cpp` (5) +
`tests/test_lip_sync_sandbox.cpp` (5) pin the round-trip + rejection
contract. 3030 / 3031 pass (1 pre-existing skip; +10 vs D12's 3020).

**Parallel-test race fix (path-sandbox tests).** While verifying
D11, CI Linux Release surfaced a pre-existing race in
`test_path_sandbox.cpp` and `test_resource_manager_sandbox.cpp`:
both used a shared `/tmp/vestige_*_sandbox_test` dir, but CMake's
`gtest_discover_tests` spawns each TEST_F in its own process, so
`ctest -j $(nproc)` ran SetUp / TearDown concurrently across
processes. The CI failure was

```
filesystem error: cannot remove: Directory not empty
[/tmp/vestige_path_sandbox_test]
```

thrown when a SetUp's `remove_all` collided with a parallel
TearDown's writes. Local CI happened to win the race; the slower
runner disk lost. Fixed by appending `getpid()` + the gtest test
name to the temp-dir path (the same pattern
`test_atomic_write_routing.cpp` and `test_file_menu.cpp` already
use). Two new D11 tests inherit the pattern from the start so they
don't reintroduce the race.

### 2026-04-25 Phase 10.9 — Slice 5 D12 (glTF extensionsRequired allowlist)

`GltfLoader::load` now enforces the glTF 2.0 §3.12 contract: files
declaring `extensionsRequired` that the loader doesn't implement
must be REJECTED, not silently rendered with missing geometry /
materials.

The Vestige glTF loader does not explicitly handle any glTF
extension (tinygltf transparently handles a few on the parse
side, but our material / mesh paths ignore extension data
entirely), so the allowlist
(`kSupportedRequiredExtensions`) is deliberately empty. Every
required extension is unknown to us; every required-extension-
declaring file is rejected.

```
glTF: unsupported required extensions: KHR_materials_unlit, KHR_lights_punctual
in /path/to/model.gltf — refusing to load (per glTF 2.0 §3.12)
```

Files using `extensionsUsed` (optional extensions) continue to
load normally; only `extensionsRequired` triggers the rejection.

Add entries to `kSupportedRequiredExtensions` as specific
extension support lands. The set lives next to the check site
in `engine/utils/gltf_loader.cpp::GltfLoader::load`.

3020 / 3021 pass.

### 2026-04-25 Phase 10.9 — Slice 5 D6 (OBJ hash combiner)

`engine/utils/obj_loader.cpp::VertexKeyHash::operator()` was
`h1 ^ (h2 << 16) ^ (h3 << 32)`. The `<< 32` shift is undefined
behaviour on a 32-bit `size_t` (shift exceeds the type's bit
width). On 64-bit it wasn't UB, but it wasted entropy by
overlapping the three component hashes only in the top bits.

Replaced with the canonical Boost combiner:

```cpp
seed ^= h + 0x9e3779b9 + (seed << 6) + (seed >> 2);
```

applied iteratively across `posIndex` / `texIndex` / `normIndex`.
The constant `0x9e3779b9` is the fractional part of the golden
ratio scaled to 32 bits — the standard distributing constant
used because it spreads input entropy across all output bits.

The existing OBJ tests (15) continue to pass:
`SharedVerticesAreDeduplicatedViaIndices` is the practical
regression pin, since vertex-deduplication correctness depends
on the hash routing equal `VertexKey` values to the same
bucket — the new hash routes them identically.

3020 / 3021 pass.

### 2026-04-25 Phase 10.9 — Slice 5 D5 + D9 (small hardening)

Two small follow-up hardenings on top of D1 / D7 / D8.

**D5: `resolveUri` empty-return → default texture explicitly.**

In `engine/utils/gltf_loader.cpp` external-image branch: when
`resolveUri(gltfDir, image.uri)` returns empty (path-sandbox
rejection per D1), the code now pushes
`resourceManager.getDefaultTexture()` directly instead of calling
`loadTexture("")` and relying on the loader's internal default-
fallback. This eliminates the redundant `"Failed to load texture: "`
warning log with no path information that previously appeared on
every rejection. Behaviour-preserving for the texture output
(still defaults), but the log story is cleaner.

**D9: heightmap / splatmap per-file size cap.**

Defense-in-depth absolute file-size caps before the existing
`expectedSize == fileSize` match in both `loadHeightmap` (1 GB cap;
the realistic ceiling under D8 is `8193² × 4 ≈ 268 MB`) and
`loadSplatmap` (4 GB cap; ceiling `8193² × 16 ≈ 1.07 GB`). The
original ROADMAP figure of 256 MB was authored before D8's
`width ≤ 8193` cap landed; with D8 in place, legitimate maxima have
shifted. The two-stage attack (corrupt config so `expectedSize` is
enormous, then feed a matching binary) now hits the absolute-byte
cap before allocating, instead of relying on the size-match which
the attack is specifically constructed to satisfy.

3020 / 3021 pass (no test-count delta — both changes are guards
against pathological inputs that aren't easy to fixture in a
unit test without writing 1+ GB to disk).

### 2026-04-25 Phase 10.9 — Slice 5 D7 (scene-JSON depth cap)

Closes a JSON-stack-bomb DoS in scene-JSON deserialisation.

A maliciously-crafted scene file with deeply-nested
`{"children":[{"children":[...]}]}` blocks could blow the default
8 MB stack at depths around a few hundred entries. ROADMAP D7
cited 256 MB of nested children as the upper bound for a
practical attacker payload.

`deserializeEntityRecursive` (`engine/utils/entity_serializer.cpp`)
and `countJsonEntities` (`engine/editor/scene_serializer.cpp`)
gained a `depth` parameter (default 0) checked at function entry
against `kMaxEntityRecursionDepth = 128`:

- Deserialiser: `depth > 128` returns `nullptr` and logs
  `Logger::error`. Caller (`deserializeEntity`) starts at 0;
  recursive children call with `depth + 1`.
- Count function: `depth > 128` returns the partial count.
  Under-counting on an attacker-controlled input is acceptable
  since the deserialiser will reject the same document on the
  same boundary.

128 is well above realistic scene-graph depths (Sponza ≈ 5,
CesiumMan ≈ 15) yet far below the stack-frame budget.

The third function listed in the original ROADMAP entry —
`Scene::collectRenderDataRecursive` — operates on an
already-built `Entity*` tree, not on JSON, so the JSON
stack-bomb attack doesn't apply: the only way to populate that
tree from untrusted input is `deserializeEntity`, which is now
depth-capped, so the in-memory tree can never exceed 128 levels.
No depth parameter added to `collectRenderDataRecursive` to keep
the renderer hot path branch-free.

The proposed `pysr_parser::DepthGuard` RAII (which doesn't
currently exist in the tree) is overkill for two recursion
sites that already cleanly thread `depth` through their
signatures — the integer parameter approach is shorter and
equivalent.

3 new tests in `tests/test_entity_serializer_depth_cap.cpp`
pin: depth-128 chain accepted (the boundary), depth-200 chain
doesn't crash (the headline — pre-fix this would stack-overflow),
wide-and-shallow tree with 5000 children at depth 1 still accepted
(the cap is on depth, not breadth).

3020 / 3021 pass (one pre-existing skip; +3 vs D8's 3017).

### 2026-04-25 Phase 10.9 — Slice 5 D8 (terrain config size caps)

`Terrain::deserializeSettings` now hard-caps the dimension fields
that drive memory allocation. Before D8, attacker-controlled
scene JSON could set `width = depth = 100000`, asking for
`100000 * 100000 * sizeof(float) ≈ 37 GB` of heap on the very
first allocation inside `initialize()` — instant OOM kill.

Caps added immediately after the JSON-parsing try-catch:

- `width`, `depth` ∈ `[3, 8193]` (3 = 2×2 grid + 1, the smallest
  valid heightmap; 8193 = 2¹³+1, the practical upper bound for
  power-of-two-plus-one heightmaps).
- `gridResolution` ∈ `[3, 257]` (257 = 2⁸+1).
- `maxLodLevels` ∈ `[1, 10]`.

Out-of-range inputs log `Logger::error` with the offending value
and the allowed range, then short-circuit-return `false` without
calling `initialize()`. The validator runs without GL context.

7 new tests in `tests/test_terrain_size_caps.cpp` pin every
rejection case (excessive width, excessive depth, negative width,
zero dimension, excessive gridResolution, excessive maxLodLevels,
zero maxLodLevels). The happy-path success case is intentionally
not tested here — it would call `initialize()` which needs GL;
a GL-context test harness (R2 follow-up) covers it.

3017 / 3018 pass (one pre-existing skip; +7 vs D1's 3010).

### 2026-04-25 Phase 10.9 — Slice 5 D1 (path sandbox)

Lifts the `resolveUri` path-traversal guard out of `gltf_loader.cpp`
into a shared `engine/utils/path_sandbox.{h,cpp}` and wires
`ResourceManager` to gate every `loadTexture` / `loadMesh` /
`loadModel` call against a configurable list of allowed root
directories.

The original guard (Phase 5 / AUDIT M16) lived as a static helper
inside `gltf_loader.cpp` and only protected glTF asset URIs. Scene-
JSON paths, OBJ mesh paths, and editor file-picker paths all reached
the file layer through `ResourceManager::loadTexture` / `loadMesh` /
`loadModel` without traversal validation. D1 closes that gap.

**`engine/utils/path_sandbox.h`** exposes two public functions:

- `resolveUriIntoBase(base, uri)` — for relative URIs; replaces the
  static helper inside `gltf_loader.cpp` (now a thin forwarder that
  retains the glTF-specific Logger warning on rejection).
- `validateInsideRoots(absPath, roots)` — for already-absolute paths
  coming from trusted callers (file pickers, hard-coded install-asset
  references). Returns canonical path on success, empty string on
  escape / canonicalisation failure.

The AUDIT M16 separator-suffix rule (preventing
`base=/assets/foo` from accepting `/assets/foo_evil/x.png`) is
centralised in one private `insideOrEqual` helper that both public
functions share — adding a new asset loader can never re-introduce
the bug because there's only one place to copy from.

**`ResourceManager`** gained `setSandboxRoots(std::vector<fs::path>)`
and a private `validatePath(filePath)` choke-point. `loadTexture`,
`loadMesh`, `loadModel` each canonicalise their input through
`validatePath` before opening the file. Empty roots = sandbox
disabled (default), preserving backwards compatibility for tests
and the legacy single-process editor build. Production wires
`[install_root, project_root, asset_library_root]` once at startup
(separate slice — D1 ships the mechanism, the wiring follows when
the editor's project-root concept lands in Phase 10.5).

**`gltf_loader.cpp::resolveUri`** now forwards to
`PathSandbox::resolveUriIntoBase`. Same external contract, same
warning message, but the duplicated traversal-guard math is gone.

15 new tests across `tests/test_path_sandbox.cpp` (10) +
`tests/test_resource_manager_sandbox.cpp` (5) pin:
- relative URI accepted inside base
- parent-traversal (`../sibling/x`) rejected
- sibling-prefix-collision rejected (the AUDIT M16 case)
- empty URI returns empty (caller decides default-substitute per D5)
- base-itself accepted (`uri = "."`)
- absolute path accepted inside root
- absolute path rejected outside root
- multiple-roots accepts any matching root
- empty-roots returns canon unchanged (backwards-compat path)
- absolute-path sibling-prefix-collision rejected
- `getSandboxRoots()` starts empty
- `setSandboxRoots()` records the supplied roots
- `loadMesh` outside root returns `nullptr`
- `loadModel` outside root returns `nullptr`
- no-sandbox-configured doesn't additionally reject

3010 / 3011 pass (one pre-existing skip; +15 vs Slice 8 W11's 2995).

### 2026-04-25 Phase 10.9 — Slice 8 W11 (GpuCuller delete)

Closes the last open zombie of Slice 8 — and R5 by extension.

`GpuCuller` had zero callers since it landed: the class was
constructed and `init()`-ed in `Renderer::initialize`, but
`cull()` was never invoked. The MDI render path already
CPU-frustum-culls before batching (scene gather populates
`m_instanceBatches` only with visible items), so by the time
`m_indirectBuffer->draw()` runs, every command in flight is
expected to draw. Inserting a GPU-side per-batch cull between
`upload()` and `draw()` would either re-cull already-culled
batches (no-op) or require a full per-instance compaction
redesign (per-instance AABB SSBO, atomic-counter compaction,
GPU command-build) — multi-slice work that gates nothing.

Deleted: `engine/renderer/gpu_culler.{h,cpp}` (148 LoC), the
`m_gpuCuller` member + 7-line init block in `Renderer`, the
`renderer/gpu_culler.cpp` line in `engine/CMakeLists.txt`, the
`#include "renderer/gpu_culler.h"` in `renderer.h`. Kept:
`assets/shaders/frustum_cull.comp.glsl` — the shader's
`commands[]` + `objects[]` SSBO contract is exactly what
ROADMAP E3 (foliage GPU culling) plans to consume; deleting
the GLSL would force E3 to re-author it from scratch. The
renderer.h comment block above the MDI member declarations
points at E3 as the future caller so the orphaned shader
isn't a mystery to readers.

R5 ("`GpuCuller` — cache `GLint m_planeLocation0` at init,
upload via `glUniform4fv`") closes-by-deletion in the same
slice: the `std::to_string` allocations R5 sought to remove
are no longer reachable. If E3 later authors a foliage
caller for `frustum_cull.comp.glsl`, that consumer will use
`glUniform4fv` from the start — no need to retain the C++
class for that future work.

No new tests; the deletion is a straight remove and the
existing CPU-side `FrustumCuller` tests
(`test_frustum_culling.cpp`) continue to pin scene-gather
culling. 2995 / 2995 pass (one pre-existing skip, no
test-count delta — `GpuCuller` had no tests of its own).

### 2026-04-25 Phase 10.9 — Slice 8 W12–W15 (zombie-cleanup cluster)

Closes four of the five "wire-or-delete" decisions from Slice 8.
W11 (GpuCuller) deferred separately — it's gated by R5 which is
itself a separate ROADMAP item.

**W14 + W15 — wire path** (small, additive):

- `Editor` now instantiates `SpritePanel` + `TilemapPanel` and
  draws them in `Editor::drawPanels` alongside Audio /
  Navigation / UI panels (commit `c91c5ed`). Both classes
  shipped in Phase 9F-6 (~380 LoC + tests) but were never
  reachable from the editor; W14 closes that gap.
- `InspectorPanel::drawAudioSource()` (commit `e429b95`) gives
  every entity with an `AudioSourceComponent` a per-entity
  inspector view — clip path / playback / bus / volume /
  pitch / spatial / occlusion / priority. Mirrors
  `drawParticleEmitter`'s pattern. Closes F3's round-trip-gap
  visibility (the AudioPanel was scene-wide, not per-entity).

**W12 + W13 — relocate path** (large, code-movement):

- W12 (commit `e98f147`): 14 animation files (motion-matching
  cluster + lip-sync + facial-animation orchestrator,
  ~2,400 LoC) moved from `engine/animation/` to
  `engine/experimental/animation/`. Same `vestige_engine`
  library; the new path is the semantic. README at the new
  location documents the activation procedure.
- W13 (commit `b8a69b0`): 16 physics files (ragdoll /
  fracture / breakable / dismemberment / grab / stasis,
  ~3,000 LoC) moved from `engine/physics/` to
  `engine/experimental/physics/`. `DestructionSystem` (the
  empty pump at `engine/systems/destruction_system.cpp`) was
  rewritten as an explicit no-op stub returning empty
  `getOwnedComponentTypes()` because the prior
  `BreakableComponent` registration would require including
  from `experimental/` — which would re-establish the very
  zombie status W13 just removed.

**Production-to-experimental dependency rule** documented in
both READMEs and enforced at the implementation level:
production code must not `#include "experimental/..."`.
DestructionSystem's rewrite is the canonical example of how
this rule is preserved when a relocation removes the last
production caller.

**What stays live in the original directories:**

- `engine/animation/`: skeleton + skeleton_animator + animation
  clip / sampler / state-machine + easing + tween + IK solver +
  morph target + sprite animation. Production renderer / scene
  paths consume these.
- `engine/physics/`: physics_world (Jolt) + rigid_body +
  character_controller + constraints + cloth (entire pipeline
  including GPU compute) + fabric_material + BVH + collider
  generator + spatial_hash + deformable_mesh. The Jolt
  dynamics, character controller, and cloth simulation are all
  fully live.

**The morph-target SSBO upload + vertex-shader skinning that
FacialAnimator was supposed to drive remain live** at the
renderer / mesh layer; only the orchestrator class was dead.
Same for the rigid-body dynamics that DestructionSystem
nominally pumped — those run through PhysicsWorld in the
Engine main loop, not through DestructionSystem.

**Activation procedure** (per the READMEs): build a real
caller (character demo / death-trigger / grab interaction /
fracture spawn), `git mv` the consumed files back from
`experimental/` to their original directory, update
`engine/CMakeLists.txt` paths, update `#include` paths in
cluster + tests + (for physics) DestructionSystem, restore
DestructionSystem's `getOwnedComponentTypes()` registrations,
write at least one integration test at the production layer.

**Bump.** VERSION 0.1.39 → 0.1.40. Full suite: 2994 / 2995
pass (no test-count delta — pure path relocation +
additive UI surfaces).

**Slice 8 status post-W12–W15**: W14, W15 wired; W12, W13
relocated to experimental/. W11 (GpuCuller) deferred (gated
by R5, currently W11 is the only Slice 4 R item still open
because of GpuCuller's zombie status).

### 2026-04-25 Phase 10.9 — Slice 4 R2 (stepping-stone — batched async PBO readback)

The ninth Slice 4 item shipped today, in stepping-stone form.
The original R2 ROADMAP intent is "GPU compute SH projection
replacing per-face glReadPixels + CPU projection in
captureSHGrid." Full GPU compute is a multi-session item: the
project has no GL test harness today (all current tests are
CPU-only), and shipping a 200-300-line compute shader without
the CPU↔GPU SH parity test CLAUDE.md Rule 7 calls for would
court the exact silent-divergence pattern R7 just exposed
(π-magnitude SH error undetected for years).

**Stepping-stone scope.** Replace the per-face synchronous
`glReadPixels` (6 GPU stalls per probe) with a single batched
async PBO readback per probe. Render all 6 cubemap faces, issue
6 `glGetTextureSubImage` calls into a single Pixel Pack Buffer
at per-face offsets (async DMA), then `glMapNamedBufferRange`
once to read all 6 faces' data on the CPU side. Net: 6 stalls
→ 1 stall per probe.

**SH math unchanged.** The CPU projection path
(`SHProbeGrid::computeProbeShFromCubemap`) is the same one R7
fixed; existing R7 test fixtures pin the math and continue to
pass. Only the readback shape changed.

**Map-failure handling**: log a warning and skip the probe; next
bake retries. Safe degradation, no crash.

**No new tests.** The behaviour contract is unchanged (same SH
coefficients written to the probe grid); the existing R7
ShProbeGridTest cases pin the math. The performance contract
("fewer GPU stalls") is not unit-testable without a GPU profiler.

**ROADMAP entry**: R2 ticked `[~]` (partial — stepping-stone
shipped). A new `R2 follow-up: full GPU compute SH projection`
bullet captures the deferred work and its prerequisites (GL test
harness for parity testing, ~200-300 lines of compute-shader
code).

**Bump.** VERSION 0.1.38 → 0.1.39. Full suite: 2994 / 2995 pass
(no test-count delta — pure refactor with same SH math output).

**Slice 4 status post-R2 stepping-stone: R1, R3, R4 (full), R6,
R7, R8, R9, R10 fully shipped + R2 stepping-stone shipped =
9 of 10 advanced items today; R5 still gated on Slice 8 W11 +
R2 follow-up (full GPU compute path) deferred.**

### 2026-04-25 Phase 10.9 — Slice 4 R8 (SDSM async readback)

The eighth Slice 4 item shipped today. Replaces the synchronous
`glGetNamedBufferSubData` at `DepthReducer::readBounds` (line 97
of `depth_reducer.cpp`) with `glMapNamedBufferRange` +
`glUnmapNamedBuffer`. Pre-fix readback blocked the main thread
until every pending GPU op affecting the SSBO had flushed — a
hard stall that blocked 60 FPS on Mesa AMD.

**Why this works.** The double-buffering is already in place
(`m_writeIndex` swapped after each `dispatch()` call); the read
target's last write happened ≥1 frame ago and the GPU has
flushed. Map returns the data without sync. The bloom luminance
readback at `renderer.cpp:1113-1158` has shipped this technique
since Phase 4 and works on Mesa AMD without stalling.

**Map failure handling.** If `glMapNamedBufferRange` returns null
(driver pressure, buffer in unexpected state), `readBounds`
returns false without producing bounds; next frame retries. Safe
degradation, no crash.

**No new tests.** The behaviour contract (returns valid bounds
when GPU has produced them, returns false otherwise) is unchanged
and exercised by the existing `frame_diagnostics` + SDSM visual-
test paths. The performance contract ("no main-thread stall") is
not unit-testable without a GPU profiler.

**Bump.** VERSION 0.1.37 → 0.1.38. Full suite: 2994 / 2995 pass
(no test-count delta).

**Slice 4 status post-R8: R1, R3, R4 (full), R6, R7, R8, R9, R10
shipped — 8 of 10 items advanced today.** Remaining open: R2
(GPU compute SH projection — the only large item left). R5 still
gated on Slice 8 W11.

### 2026-04-25 Phase 10.9 — Slice 4 R6 (Mesa sampler-binding fallbacks at 4 sites)

The seventh Slice 4 item shipped today. Closes the systemic Mesa
AMD `GL_INVALID_OPERATION` hazard at four conditional-bind paths:
foliage no-shadow, water first-frame, GPU-particles no-collision,
procedural skybox. Mesa requires every declared sampler uniform
to have a valid texture of the matching type bound at its unit
at draw time, even if the shader path never samples from it.

**Helper.** `engine/renderer/sampler_fallback.{h,cpp}` ships
`SamplerFallbackImpl<Creator>` template + `GlTextureCreator`
production backend + `sharedSamplerFallback()` process-wide
singleton. Lazy-inits four 1×1 fallback textures (sampler2D
white, samplerCube black, sampler2DArray black, sampler3D black)
on first use; cached statically. `shutdown()` releases via the
same Creator interface; idempotent.

**Sites refactored.** Each was a missed conditional-bind in a
shader path that's only used in some frames or some scenes:

- `FoliageRenderer::render` no-shadow path: binds
  `getSampler2DArray()` to unit 3 + sets `u_cascadeShadowMap=3`.
- `WaterRenderer::render`: u_reflectionTex / u_refractionTex /
  u_refractionDepthTex / u_foamTex at units 3/4/5/6 now
  unconditionally bind either the real texture or
  `getSampler2D()`.
- `GPUParticleSystem::simulate` no-collision branch: binds
  `getSampler2D()` to unit 0 + sets `u_depthTexture=0`.
- Procedural skybox in `renderer.cpp`: binds `getSamplerCube()`
  to unit 0 + sets `u_skyboxTexture=0` when no real cubemap is
  loaded.

**Tests.** 7 new `SamplerFallbackTest.*_R6` cases via
`MockTextureCreator` recording create/delete calls. Pin: lazy-
init creates exactly once, repeated calls return cached handle,
each type cached independently, `shutdown()` releases all + is
idempotent + no-op without prior `get`, `get` after `shutdown`
re-creates.

The per-site bindings are not unit-tested — contract is "shader
has a valid sampler at its unit at draw time," not testable
without GL. Same precedent as the existing renderer.cpp:749-768
pattern. Mesa AMD visual confirmation is the validation step.

**Bump.** VERSION 0.1.36 → 0.1.37. Full suite: 2994 / 2995 pass
(+7 vs R4 rollouts' 2987; pre-existing skip unchanged).

**Slice 4 status post-R6: R1, R3, R4 (full), R6, R7, R9, R10
shipped — 7 of 10 items advanced today.** Remaining open: R2
(GPU compute SH), R8 (SDSM async readback). R5 still gated on
Slice 8 W11.

### 2026-04-25 Phase 10.9 — Slice 4 R4 (water + tree + particle rollouts)

Completes the R4 RAII rollout begun by the foliage trio earlier
today. Three small per-renderer commits applying the existing
`ScopedBlendState` and (for the tree LOD1 path) `ScopedCullFace`
guards at the remaining three subsystems.

- **Water rollout** (`40c98ee`): `WaterRenderer::render` now opens
  the alpha-blend pass with `ScopedBlendState{true, GL_SRC_ALPHA,
  GL_ONE_MINUS_SRC_ALPHA}`; the manual `glDisable(GL_BLEND)` at
  end-of-function deleted. Depth-mask save/restore stays bare
  (separate follow-up).
- **Tree rollout** (`377947b`): both LOD paths in
  `TreeRenderer::render` wrapped in inner `{}` scopes — LOD0
  mesh path with just `ScopedBlendState`, LOD1 billboard path
  with `ScopedBlendState` + `ScopedCullFace{false}` because
  billboards are two-sided quads. Each LOD's RAII fires its
  destructor before the next LOD's guards construct, keeping the
  per-LOD ordering intact.
- **Particle rollout** (`23304be`): both `ParticleRenderer::render`
  (CPU path) and `ParticleRenderer::renderGPU` bracket their
  per-emitter draw loops with `ScopedBlendState`. Per-emitter
  `glBlendFunc` calls inside each loop override the construction-
  time factors as each emitter's `BlendMode` dictates (additive
  vs alpha-blend); the RAII restores the caller's prior blend
  state on function exit.

**Bug closed across all four sites**: the pre-R4 manual restore
re-enabled cull-face / disabled blend on the way out regardless
of the caller's prior state, which broke any caller that ran
with cull off (editor debug-draw mode) or with blend on (an
outer compositor pass).

**No new tests** for the three rollouts. The RAII contract is
already pinned by `tests/test_scoped_blend_state.cpp` (4 tests)
and `tests/test_scoped_cull_face.cpp` (5 tests) from the foliage
trio; this batch applies the existing RAII at new sites.

**Bump.** VERSION 0.1.35 → 0.1.36. Full suite: 2987 / 2988 pass
(no test-count delta — pure refactor).

**Slice 4 status post-rollout: R1, R3, R4 (full), R7, R9, R10
shipped (6 of 10 items + R4 fully complete).** Remaining open:
R2 (GPU compute SH), R6 (Mesa sampler bindings), R8 (SDSM async
readback). R5 still gated on Slice 8 W11.

### 2026-04-25 Phase 10.9 — Slice 4 R4 (foliage: ScopedBlendState + ScopedCullFace RAII)

The sixth Slice 4 item shipped today. R4 in the ROADMAP requested
the new RAII rolled across foliage / water / tree / particle
renderers; this commit ships the RAII machinery + the foliage
rollout. Water / tree / particle subsystem rollouts deferred to
follow-up items so this trio stays focused.

**Why R4.** `FoliageRenderer::render` toggled `GL_BLEND` +
`GL_CULL_FACE` with bare `glEnable` / `glDisable` calls and
inverse manual restores at end-of-function. The restores assumed
the caller had blend off / cull on — fragile under cross-pass
composition. The editor's debug-draw mode runs with cull off, so
any foliage call from inside that mode incorrectly re-enabled
cull on the way out, corrupting subsequent draws.

**Code.** Two new headers/cpps:

  * `engine/renderer/scoped_blend_state.{h,cpp}` —
    `ScopedBlendStateImpl<Io>` template + `BlendStateGlIo` GL
    backend. Saves enable bit + per-channel factors via
    `glGetIntegerv(GL_BLEND_SRC_RGB / DST_RGB / SRC_ALPHA /
    DST_ALPHA)`; restores via `glBlendFuncSeparate`. Constructor
    accepts `(bool enable, GLenum src, GLenum dst)` for the
    inside-scope state.

  * `engine/renderer/scoped_cull_face.{h,cpp}` —
    `ScopedCullFaceImpl<Io>` template + `CullFaceGlIo` GL backend.
    Saves/applies/restores just the enable bit. Constructor
    accepts `(bool enable)`.

Both follow the R3 `ScopedShadowDepthState` template-injectable
IO pattern. Production callers use the typedefs without specifying
`Io`; tests inject a `RecordingBlendIo` / `RecordingCullIo` to
verify the bracket contract without a GL context.

`FoliageRenderer::render` now opens with `ScopedBlendState{true,
GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA}` + `ScopedCullFace{false}`;
the manual `glEnable(GL_CULL_FACE)` + `glDisable(GL_BLEND)` pair
at end-of-function deleted.

`FoliageRenderer::renderShadow` now opens with
`ScopedCullFace{false}`; the manual `glEnable(GL_CULL_FACE)`
restore at end-of-function deleted.

**Tests.** 9 new cases:

`tests/test_scoped_blend_state.cpp` (4):
- `ConstructionCallsSaveThenApply_R4` — ctor order pinned.
- `ApplyForwardsConstructorParameters_R4` — enable / src / dst
  flow through to the IO's apply call.
- `DestructionRestoresSnapshottedState_R4` — dtor restores via
  `Io::restore(saved)`.
- `RestorePreservesCallerHadBlendOnState_R4` — caller-was-on
  case (the false-positive case where caller-was-off would pass
  the empty-dtor stub via default-init match).

`tests/test_scoped_cull_face.cpp` (5):
- `ConstructionCallsSaveThenApply_R4` — ctor order pinned.
- `ApplyForwardsConstructorBool_R4` — enable bit flows through.
- `RestorePreservesCallerEnabledState_R4` — caller-was-on case.
- `RestorePreservesCallerDisabledState_R4` — caller-was-off case
  (passes the empty-dtor stub vacuously, kept as regression pin).
- `NestedGuardsRestoreInLifo_R4` — bracket order under nesting
  with `ASSERT_GE` bounds checks before `m_trace[N]` indexing,
  same SEGV-guard pattern as R3.

**ROADMAP entry marked `[~]` (partial).** Foliage shipped; water
/ tree / particle subsystem rollouts pending. The RAII
infrastructure is reusable across all three.

**Bump.** VERSION 0.1.34 → 0.1.35. Full suite: 2987 / 2988 pass
(+9 vs R9's 2978; the pre-existing skip unchanged).

**Slice 4 status post-R4: R1, R3, R4 (foliage), R7, R9, R10
shipped — 6 of 10 items advanced today.** Remaining open: R2
(GPU compute SH — large), R6 (Mesa sampler-binding fallbacks at
4 sites — multi-site), R8 (SDSM async readback — perf). R5 is
gated on Slice 8 W11 (GpuCuller zombie). R4's water / tree /
particle subsystem rollouts are tracked as follow-up items.

### 2026-04-25 Phase 10.9 — Slice 4 R9 (bloom Karis Jimenez weighting)

The fifth Slice 4 item shipped today (after R1, R3, R7, R10). The
2026-04-23 ultrareview flagged that `bloom_downsample.frag.glsl`'s
Karis path treated all 5 sample groups equally weighted by inverse
luminance only, dropping the canonical Jimenez 2014 slide 147
group weights (`0.5` centre + `0.125 × 4` corners). The result:
the inner-4-sample group's high-frequency content was reduced from
`4/5` to `1/5` of the first-mip output, producing a visible
"softness pop" between mip 0 (Karis path) and mip 1+ (standard
path which always used Jimenez weights).

**Fix.** Compose Karis luminance modulation with the fixed Jimenez
group weights:

```glsl
const float CENTRE_WEIGHT = 0.5;
const float CORNER_WEIGHT = 0.125;

vec3 numerator =
    CENTRE_WEIGHT * (g4 * w4)                            // inner group
  + CORNER_WEIGHT * (g0*w0 + g1*w1 + g2*w2 + g3*w3);     // corners

float denominator =
    CENTRE_WEIGHT * w4
  + CORNER_WEIGHT * (w0 + w1 + w2 + w3);

result = numerator / denominator;
```

For uniform input (all `w_i` equal) the denominator collapses to
`1.0` and the result is the Jimenez weighted average of the 5
groups. For luminance-asymmetric input the per-group `w_i` modulate
each group's contribution independently — bright fireflies still
get small `w_i` and are suppressed.

**CPU mirror.** New `engine/renderer/bloom_downsample_karis.h`
ships `bloomLuminance(c)`, `bloomKarisWeight(c)`, and
`combineBloomKarisGroups(centre, TL, TR, BL, BR)`. Pinned by
parity to the GLSL implementation per CLAUDE.md Rule 7 (CPU spec
+ GPU runtime). Header-only inline helpers — no separate `.cpp`
needed; the math is small enough that compile-time inlining and
the parity contract are both clearer when colocated.

**Tests.** 7 new `BloomDownsampleKaris.*_R9` cases in
`tests/test_bloom_downsample_karis.cpp`:

- `UniformInputProducesUniformOutput_R9` — sanity / regression
  pin (passes both pre-R9 bug and post-R9 fix).
- `CentreGroupHasFourTimesWeightOfCornerGroup_R9` — the headline.
  Inputs: centre = `(0.5, 0.5, 0.5)`, all 4 corners zero. Pre-R9
  result.r ≈ 0.0714; post-R9 result.r ≈ 0.2.
- `ZeroInputProducesZeroOutput_R9` — NaN guard.
- `CornersAreSymmetric_R9` — rotation invariance (passes both).
- `CornerFireflyIsSuppressedRelativeToCentre_R9` — Karis
  suppression unchanged by the fix.
- `CentreFireflyIsSuppressed_R9` — same for the centre group.
- `EnergyPreservedForUniformLuma_R9` — the second distinguishing
  case. Feeds 5 isolume colours (different chroma, same BT.709
  luminance) and asserts the result equals
  `0.5 × centre + 0.125 × Σ corners`. Pre-R9 failed because the
  bug averaged by 5 instead of by Jimenez weights.

**Bump.** VERSION 0.1.33 → 0.1.34. Full suite: 2978 / 2979 pass
(+7 vs R3's 2971; the pre-existing
`MeshBoundsTest.UploadComputesLocalBounds` skip is unchanged).

**Slice 4 status post-R9: R1, R3, R7, R9, R10 shipped (5 of 10);
R2, R4, R5, R6, R8 open.** R5 is gated on Slice 8 W11 (GpuCuller
zombie — must wire or delete before perf-tuning makes sense).
Next likely candidates: R6 (Mesa sampler-binding fallbacks at
four sites — multi-site refactor), R4 (`ScopedBlendState` +
`ScopedCullFace` RAII rolled across foliage / water / tree /
particle renderers — broader RAII rollout), or R8 (SDSM async
readback — the largest remaining perf item).

### 2026-04-25 Phase 10.9 — Slice 4 R3 (shadow-pass GL state RAII)

The fourth Slice 4 item shipped today (after R1, R7, R10). The
2026-04-23 ultrareview flagged that `Renderer::renderShadowPass`
toggled `GL_CLIP_DISTANCE0` and `GL_DEPTH_CLAMP` with bare
`glDisable` / `glEnable` calls and a stray `glDisable` at the end
— no snapshot of the caller's prior state. The water reflection
/ refraction passes set `GL_CLIP_DISTANCE0` for the underwater-
scene clip plane, so the first shadow render after a water pass
permanently disabled it; `GL_DEPTH_CLAMP` was restored to "off"
by assumption, not by snapshot.

**Fix.** Took the **sibling-RAII** path of the two roadmap
options. `ScopedForwardZ` semantically covers clip-mode +
depth-function flips; the shadow-pass-specific enable bits get
their own guard so the two shapes stay semantically separate
(rather than ballooning `ScopedForwardZ` into a "shadow + IBL +
cubemap-capture" omnibus).

**Code.** `engine/renderer/scoped_shadow_depth_state.{h,cpp}`:

```cpp
struct ShadowDepthGlIo {
    struct SavedState { bool clipDistance0; bool depthClamp; };
    static SavedState save();          // glIsEnabled snapshot
    static void applyShadowState();    // disable CLIP, enable CLAMP
    static void restore(const SavedState&);
};

template <typename Io = ShadowDepthGlIo>
class ScopedShadowDepthStateImpl {
public:
    ScopedShadowDepthStateImpl() : m_saved(Io::save()) { Io::applyShadowState(); }
    ~ScopedShadowDepthStateImpl() { Io::restore(m_saved); }
    /* non-copyable, non-movable */
private:
    typename Io::SavedState m_saved;
};

using ScopedShadowDepthState = ScopedShadowDepthStateImpl<ShadowDepthGlIo>;
```

`Renderer::renderShadowPass` now constructs the guard
immediately after `ScopedForwardZ`. The three manual GL state
toggles (lines 3224, 3229, 3347 pre-R3) are deleted; the RAII
handles all three on construction + destruction.

**Why a template-injected IO.** The bracket contract is GL state
behaviour. Without a GL test harness this project doesn't yet
have, the only way to unit-test the contract is to inject a
mock IO type that records save / applyShadowState / restore
calls. Same shape as Phase 10.9 R1's
`runIblCaptureSequenceWith<Guard>`.

**Tests.** 6 new `ScopedShadowDepthStateTest.*_R3` cases in
`tests/test_scoped_shadow_depth_state.cpp`:

- `ConstructionCallsSaveThenApply_R3` — ctor order pinned.
- `DestructionCallsRestoreWithSavedState_R3` — dtor restores
  the snapshotted state (the headline R3 invariant; fails
  against the empty-dtor RED stub).
- `RestoreFiresEvenOnEarlyScopeExit_R3` — RAII contract pin.
- `RestorePreservesClipDistance0OffState_R3` — preserves
  off → off with a trace-check guard against the false-positive
  where default-init `restored` matches "no restore called."
- `RestorePreservesBothOnState_R3` — preserves both bits = on
  rather than collapsing to off.
- `NestedGuardsRestoreInLifo_R3` — bracket order under nesting.

**SEGV caught and fixed.** The `NestedGuardsRestoreInLifo_R3`
test originally indexed `m_trace[4]` and `m_trace[5]` directly
after `EXPECT_EQ` size checks. Against the RED stub (no
restores), the size assertions fail but the subsequent index
operations dereference past `end()`, and gtest's failure-message
formatter SEGVs trying to print the resulting garbage as a
string. The systemd coredump hook caught the crash; added
`ASSERT_GE(m_trace.size(), N)` bounds-check before each
`m_trace[N]` access so the size-check failure halts the test
cleanly instead.

**Bump.** VERSION 0.1.32 → 0.1.33. Full suite: 2971 / 2972 pass
(+6 vs R10's 2965; the pre-existing
`MeshBoundsTest.UploadComputesLocalBounds` skip is unchanged).

**Slice 4 status post-R3: R1, R3, R7, R10 shipped; R2, R4, R5,
R6, R8, R9 open.** Next likely candidates: R4 (`ScopedBlendState`
+ `ScopedCullFace` RAII rolled out across foliage / water / tree
/ particle renderers — broader RAII rollout, same shape as R3),
R9 (Bloom Karis weights — pure GLSL math fix), or R6 (Mesa
sampler-binding fallbacks at four sites).

### 2026-04-25 Phase 10.9 — Slice 4 R10 (motion-overlay prev-world cache — unconditional clear)

The third item of Slice 4. The 2026-04-23 ultrareview flagged that
`Renderer::renderScene` updates the per-entity prev-frame world
matrix cache (`m_prevWorldMatrices`) only inside the
`if (isTaa)` end-of-frame block. Non-TAA modes (MSAA / SMAA /
None) therefore never touch the cache: a previously-populated
cache from a TAA session stays in memory across mode switches,
and a future toggle-back to TAA reads those stale matrices on
the per-object motion overlay path for entityIds that may have
been freed and reused by unrelated meshes in between.

**Fix.** Lifted the cache update into a templated free helper:

```cpp
template <typename ItemRange>
void updateMotionOverlayPrevWorld(
    std::unordered_map<uint32_t, glm::mat4>& cache,
    bool isTaa,
    const ItemRange& renderItems,
    const ItemRange& transparentItems);
```

Body: `cache.clear()` runs unconditionally; the per-entity
populate from `renderItems` + `transparentItems` runs only when
`isTaa` is true. Templated on `ItemRange` so production passes
`std::vector<SceneRenderData::RenderItem>` and tests pass a duck-
typed `std::vector<MockRenderItem>` without pulling
`scene/scene.h` into the test target. `Renderer::renderScene`
refactored to call the helper between the existing TAA
`swapBuffers` / `nextFrame` block and the `m_currentRenderData =
nullptr` clear; the original outer `if (isTaa)` was split into
two halves so the helper sits in the middle.

**Why TAA-gated populate, not unconditional populate.** The
cache is read by the per-object motion overlay only on the TAA
path (`renderer.cpp:980` — gated by the same `else if (isTaa)`
branch as line 980's enclosing block). Populating it in non-TAA
modes would be useless work. The clear, however, must be
unconditional — that's the only way to close the cross-mode-
switch staleness window.

**Tests.** 8 new `MotionOverlayPrevWorld.*_R10` cases in
`tests/test_motion_overlay_prev_world.cpp`:

- `NonTaaModeClearsCache_R10` — the headline R10 invariant.
- `NonTaaModeWithItemsStillClears_R10` — non-TAA never populates
  even when current frame has items to track.
- `TaaModeClearsAndPopulatesFromCurrent_R10` — TAA mode clears
  stale entries and brings in current ones.
- `TaaModeIncludesTransparentItems_R10` — both vectors traversed.
- `EntityIdZeroIsSkipped_R10` — preserves the existing sentinel
  behaviour.
- `EmptyRenderDataIsTaaClearsCache_R10` — even TAA with no items
  must clear (the previous frame's entries are no longer current).
- `RepeatedCallsConvergeOnLatestFrame_R10` — subsequent populate
  overwrites prior entries.
- `ModeSwitchTaaToNonTaaWipesCache_R10` — explicit reproduction
  of the cross-mode-switch staleness scenario.

The RED commit (`cea1d96`) shipped an empty stub body; all 8
tests failed. The GREEN commit (`b7d7858`) replaced the body with
`cache.clear()` + the TAA-gated populate; all 8 pass.

**Bump.** VERSION 0.1.31 → 0.1.32. Full suite: 2965 / 2966 pass
(+8 vs R7's 2957; the pre-existing
`MeshBoundsTest.UploadComputesLocalBounds` skip is unchanged).

**Slice 4 status post-R10: R1, R7, R10 shipped; R2, R3, R4, R5,
R6, R8, R9 open.** Next likely candidates: R3 (shadow-pass state
save/restore — same RAII shape as R1), R9 (Bloom Karis weights
math fix — pure-CPU testable like R7), or R6 (Mesa sampler-
binding fallbacks at four sites).

### 2026-04-25 Phase 10.9 — Slice 4 R7 (SH probe grid double cosine-lobe — fix is real)

The second item of Slice 4. The 2026-04-23 ultrareview flagged that
`Renderer::captureSHGrid` runs `projectCubemapToSH` then
`convolveRadianceToIrradiance` on the CPU before upload, and the
shader at `scene.frag.glsl::evaluateSHGridIrradiance` evaluates SH
using Ramamoorthi-Hanrahan 2001 Eq. 13 with constants `c1..c5` that
have the per-band cosine-lobe weights `A_ℓ` already folded in
(`c4 = √π/2 = A_0 × Y_00`). The CPU and shader paths were therefore
each multiplying by `A_ℓ` independently — band-0 ambient came out
exactly π× too bright. Every PBR material since Phase 4 has been
lit through this corrupted ambient.

A preliminary research read flagged R7 as a possible closed-wrong-
premise item (mirror of W10 contact-shadows). That read was wrong.
The RED test exhibited the bug at exactly the predicted magnitude:
input radiance `0.5` produced shader output `1.5707986`, which is
`0.5 × π` to seven significant figures.

**Fix.** Took Option 1 of the two roadmap-recommended patches: drop
the CPU-side `convolveRadianceToIrradiance` call; store radiance-SH;
let the shader's Eq. 13 (already designed for radiance-SH input by
the choice of `c1..c5`) produce irradiance.

**Code shape.**

  * `SHProbeGrid::computeProbeShFromCubemap(cubemap, faceSize, out)`
    — new public static helper that captures the entire CPU
    pipeline. Body is just `projectCubemapToSH`. Replaces the two-
    line inline sequence inside `Renderer::captureSHGrid`, so test
    and production share one code path.

  * `SHProbeGrid::evaluateIrradianceCpu(coeffs, normal)` — new
    public static helper that mirrors `evaluateSHGridIrradiance` in
    `scene.frag.glsl` byte-for-byte. CPU spec + GPU runtime
    (CLAUDE.md Rule 7) pinned by parity tests. Lives in production
    code (not test-only) so any future shader change has to update
    it.

  * `Renderer::captureSHGrid` now calls
    `SHProbeGrid::computeProbeShFromCubemap` instead of inlining
    `projectCubemapToSH` + `convolveRadianceToIrradiance`. No GL
    state changes; pure refactor.

  * `SHProbeGrid::convolveRadianceToIrradiance` stays declared.
    Docstring updated to flag the "legacy / unused" status. The
    helper has no production caller after R7 but its unit tests
    (`ConvolveAppliesRamamoorthiCoefficients`, `ConvolveZeroInputStaysZero`)
    pin the per-band `A_ℓ` constants which remain canonical
    reference material. Removing the helper would lose those tests
    for ~zero gain.

  * `setProbeIrradiance` / `getProbeIrradiance` docstrings now say
    "radiance-SH after R7"; the C++ signatures stay the same for
    API stability. The historical method name is retained because
    the storage-class change is a quiet semantic shift, not an
    interface change.

**Why Option 1 over Option 2.** Option 2 (replace shader `c1..c5`
with pure `Y_ℓm` basis and keep the CPU convolution) is also
mathematically valid — it just inverts which side of the pipeline
folds in `A_ℓ`. The reasons to prefer Option 1:

  1. Ramamoorthi-Hanrahan Eq. 13 is the canonical optimised
     evaluator for cosine-lobe-convolved diffuse SH. Replacing it
     with the unconvolved basis evaluator means we can no longer
     use the famous `c4 = √π/2` shortcut.

  2. The CPU side already runs the cubemap face capture and the SH
     projection per probe; adding a per-probe convolution multiply
     is wasted work when the shader is going to do equivalent work
     anyway. Option 1 deletes work, not moves it.

  3. The R2 follow-on (GPU compute SH projection — also under
     Slice 4) has a cleaner shape if the CPU pipeline is just
     "project," since the GPU compute path can mirror that
     directly without a second `A_ℓ` multiply pass.

**Tests.** 4 new `ShProbeGridTest.*_R7` cases in
`tests/test_sh_probe_grid.cpp`:

  - `UniformCubemapEndToEndEqualsRadiance_R7` (the headline) —
    asserts that for a uniform-radiance cubemap, the production
    CPU pipeline + shader-equivalent evaluator returns the input
    radiance for any normal. Failed RED with `e_x.r = 1.5707986`
    vs expected `0.5` (bug factor exactly π). Passes GREEN with
    `e_x.r ≈ 0.5`.

  - `UniformCubemapShaderEvalDirectionIndependent_R7` — direction
    independence for a uniform input. Passed RED too because π is
    a uniform multiplicative factor, but is now a regression pin
    against any future asymmetry bug.

  - `UniformCubemapEvaluatorIsLinearInRadiance_R7` — doubling the
    input radiance must exactly double the output irradiance. Same
    "passed RED, regression pin GREEN" status as the directional-
    independence test.

  - `ZeroCubemapEndToEndEqualsZero_R7` — zero in produces zero out
    (NaN guard).

**Visual impact.** Every PBR material since Phase 4 has been lit
with band-0 ambient that is π× too bright. Post-fix, the diffuse-
IBL contribution drops to one π-th of its previous value. Auto-
exposure and tone mapping may mask the change in some scenes; the
post-fix value is the scientifically correct one. Expect:

  - Indoor / overcast scenes: visibly darker, more contrasty.
  - Outdoor sunlit scenes: less visible difference because direct
    lighting dominates over the corrupted ambient term.
  - Pre-Phase 6 emissive-only test scenes: roughly the same
    because the SH grid is unused there.

**Bump.** VERSION 0.1.30 → 0.1.31. Full suite: 2957 / 2958 pass
(+4 vs R1's 2953; the pre-existing
`MeshBoundsTest.UploadComputesLocalBounds` skip is unchanged).

**Next.** Slice 4 R3 (shadow-pass state save/restore for
`GL_CLIP_DISTANCE0` + `GL_DEPTH_CLAMP`, extending `ScopedForwardZ`
or a sibling RAII), or R2 (GPU compute SH projection — would now
build on the cleaner radiance-SH CPU pipeline shipped here), or
R6 (Mesa sampler-binding fallbacks at four sites).

### 2026-04-25 Phase 10.9 — Slice 4 R1 (IBL capture paths wrapped in ScopedForwardZ)

The first item of Slice 4 (Rendering correctness). The 2026-04-23
ultrareview flagged that `EnvironmentMap::generate` and
`LightProbe::generateFromCubemap` run cubemap-face render passes
without a `ScopedForwardZ` bracket, plus the init-time first-
generation call at `renderer.cpp:683-692` has no save/restore at
all. `glClipControl` is global state — without an outer guard,
either the IBL passes render against a reverse-Z depth buffer
(corrupting the captured cubemap's depth-tested geometry) or the
engine is left in forward-Z afterward (corrupting every subsequent
scene draw, since the engine's main scene path runs reverse-Z with
`GL_GEQUAL` + clearDepth 0.0). Every PBR material rendered since
Phase 4 has therefore been lit with potentially-corrupted
irradiance / prefilter values when the init-time generate ran
between any prior scene draw and the next.

**Fix.** Lifted the bracket pattern into a shared helper
`engine/renderer/ibl_capture_sequence.{h,cpp}`:

```cpp
template <typename Guard, typename StepsList>
void runIblCaptureSequenceWith(const StepsList& steps)
{
    Guard guard;
    for (const auto& step : steps)
        if (step) step();
}

void runIblCaptureSequence(std::initializer_list<std::function<void()>> steps);
```

The template form is testable without a GL context — tests inject
a `RecordingGuard` whose ctor pushes "BEGIN" and dtor pushes "END"
to a per-test trace. The non-template overload fixes
`Guard = ScopedForwardZ` and is what production callers use. Both
live in the same translation unit so the production caller pulls
in the GL header transitively only when it instantiates the
non-template form.

**Call sites.**

* `EnvironmentMap::generate` — the four sub-passes (capture,
  irradiance convolution, GGX prefilter, BRDF LUT) are now lambdas
  inside one `runIblCaptureSequence({...})` call. Per-pass
  `glGetError()` drains move into each lambda so the existing
  diagnostic path is byte-for-byte preserved. Texture-delete
  cleanup at the top of `generate` runs outside the guard (no GL
  state churn that needs forward-Z; matches how the prior code
  structured the early reset).

* `LightProbe::generateFromCubemap` — irradiance + prefilter
  sub-passes wrapped in the same helper.

* `renderer.cpp:683-692` (init-time first-generation) — no
  caller-side change required. The guard now lives inside
  `EnvironmentMap::generate`, so the init-time call inherits the
  bracket. Closes the ROADMAP R1 note "currently no save/restore
  at all" at that line range.

**Why a helper, not inline `ScopedForwardZ`.** Both IBL entry
points run a sequence of 2-4 sub-calls under one bracket. A bare
inline `ScopedForwardZ guard;` would work but the identical
pattern at two call sites is the textbook case for CLAUDE.md
Rule 3 "Reuse before rewriting". The helper also makes the
bracket contract testable in isolation — the template form
accepts any `Guard` type, so a test can verify "guard opens
before any step, closes after every step has returned" without
needing a real GL context.

**Tests.** 6 new `IblCaptureSequenceTest.*_R1` cases in
`tests/test_ibl_capture_sequence.cpp`:

- `EmptyStepsListStillBracketsGuard_R1` — guard's ctor + dtor run
  even with zero steps (so a `generate()` that early-outs on a
  missing input still restores GL state correctly).
- `GuardOpensBeforeFirstStep_R1` — BEGIN appears before the first
  step in the trace.
- `StepsRunInOrderBetweenBeginAndEnd_R1` — capture / irradiance /
  prefilter / BRDF-LUT order is preserved.
- `GuardDestructsAfterLastStep_R1` — END appears after the last
  step (the load-bearing half: the post-generate scene draw
  needs reverse-Z to be already restored).
- `NullStepIsSkippedWithoutThrowing_R1` — null `std::function`
  entries are skipped without disturbing the bracket.
- `GuardLifetimeContainsEverySingleStep_R1` — strong-form
  invariant: every "STEP_*" entry's index in the trace lies
  strictly between BEGIN's and END's.

The RED commit (`e27e53e`) shipped a stub body that ran the steps
without constructing the guard; all 6 tests failed (no BEGIN, no
END). The GREEN commit (`c570101`) replaced the stub with the
real `Guard guard;` line and refactored the two IBL entry points
to call the helper; all 6 pass.

**Scope boundary.** Production-side parity (rendering a probe
with + without the wrap and diffing the prefilter output, as the
ROADMAP described) requires a GL test harness this project
doesn't yet have. The helper's bracket contract is unit-tested in
isolation; the production call sites inherit the contract by
virtue of using the same template, and the IBL capture itself
(face render loop, mip-chain prefilter, etc.) is unchanged from
its pre-R1 shipped form. Visual verification of the demo scene
post-R1 is the manual confirmation step.

**Bump.** VERSION 0.1.29 → 0.1.30. Full suite: 2953 / 2954 pass
(+6 vs P6's 2947; the pre-existing
`MeshBoundsTest.UploadComputesLocalBounds` skip is unchanged).

**Next.** Slice 4 R2 (GPU compute SH projection replacing per-face
`glReadPixels` + CPU projection in `captureSHGrid` — Editor "Bake
GI" moves from ~1 FPS to full pipeline speed) or R3 (shadow-pass
state save/restore for `GL_CLIP_DISTANCE0` + `GL_DEPTH_CLAMP`,
extending `ScopedForwardZ` or a sibling RAII).

### 2026-04-24 Phase 10.9 — Slice 2 P6 (narrator styling — both paths)

The last open Phase 10.9 Slice 2 item. `PHASE10_7_DESIGN.md §4.2`
originally called for "Narrator — italic white" but the project has
never shipped an italic font file, so the §4.2 compliance claim was
open (neither the spec nor an alternative was actually rendered).
P6 resolves the block by shipping both paths and handing the choice
to the game developer at the integration seam.

**Fix.** `SubtitleNarratorStyle { Italic, Colour }` exposed as a
setter on `SubtitleQueue` alongside `SubtitleSizePreset`:

1. `Italic` — the §4.2 original. White text rendered via the new
   `TextRenderer::renderText2DOblique`, which shears each glyph
   quad's vertices at emit time using a pure helper
   `text_oblique::applyShear(x, y, baselineY, factor)` — no second
   font atlas needed. Standard ~11° typographic oblique
   (`DEFAULT_SHEAR_FACTOR = 0.2f`). The upright path (`factor = 0`)
   stays byte-for-byte identical to the pre-P6 emit. Works on every
   font already loaded by the project.

2. `Colour` — warm-amber body (`{0.784, 0.604, 0.243}`, the theme-
   accent family), upright. The new default — accessibility-first.
   Italic typography is harder to read at low vision than colour
   differentiation, so
   amber-upright is the correct default. Developers who prefer the
   original §4.2 aesthetic opt in via
   `queue.setNarratorStyle(SubtitleNarratorStyle::Italic)`.

**Rendering path.** `styleFor(category, narratorStyle)` gained the
second parameter (defaults to `Colour` to match the queue default —
existing call sites compile unchanged). `SubtitleStyle` and
`SubtitleLineLayout` gained a `bool italic = false` flag;
`computeSubtitleLayout` reads `queue.narratorStyle()` and
propagates the flag. `renderSubtitles` branches per-row between
`renderText2D` (upright) and `renderText2DOblique` (italic). The
branch is closed over as a lambda so the wrapped-row and
fullText-fallback paths share a single call site.

**Shared impl.** `renderText2D` now delegates to private
`renderText2DImpl(..., shearFactor=0.0f)`;
`renderText2DOblique(..., shearFactor)` delegates to the same impl
with a non-zero factor. No duplication, and the fast path (upright,
the overwhelming majority of callers) is unchanged.

**Regression pins.** Dialogue's yellow speaker label and SoundCue's
cyan-grey body are unaffected by the narrator selector — only the
`SubtitleCategory::Narrator` branch of `styleFor` reads
`narratorStyle`. Three dedicated tests pin this. The pre-P6 test
`SubtitleRenderer.NarratorStyleIsWhite` described the old default
and has been updated to `NarratorStyleDefaultsToWarmAmber`; the
italic path's white colour is separately pinned in the new file.

**Updates `PHASE10_7_DESIGN.md` §4.2** to document both paths as
runtime alternatives (not spec vs revision) so future readers see
the shipping shape, not the historical block.

**Tests.** 14 new tests in `tests/test_subtitle_narrator_style.cpp`:
- 10 `SubtitleNarratorStyle.*` — default `Colour`, setter round-
  trip, colour path warm-amber-not-italic, italic path white-and-
  italic, two paths visually distinct, Dialogue unchanged by
  selector, SoundCue unchanged by selector, layout propagates
  italic when selected, colour layout not italic, dialogue never
  italic regardless of selector.
- 4 `TextOblique.*` — pure shear helper: at-baseline identity,
  above-baseline shifts right, below-baseline shifts left, zero
  factor identity.

**Bump.** VERSION 0.1.28 → 0.1.29. Full suite: 2947 / 2948 (+14 vs
S4's 2933; the pre-existing `MeshBoundsTest.UploadComputesLocalBounds`
skip is unchanged).

**Slice 2 status post-P6: 8 of 8 shipped. Slice 3 status: 9 of 9
shipped.** Phase 10.9 Slices 1–3 are now fully complete; next
slice is Slice 4 (Rendering correctness — IBL `ScopedForwardZ`
wrap, GPU SH projection, shadow-pass state save/restore, etc.).

### 2026-04-24 Phase 10.9 — Slice 3 S4 (UI keyboard navigation + focus ring)

The main-menu and pause-menu footer labels in `menu_prefabs.cpp` have
been advertising "UP DOWN NAVIGATE / ENTER SELECT / ESC QUIT" for a
phase, but no handler existed — a keyboard-only user (partially
sighted, trackpad-less, switch-access) could not actually traverse
or activate the menu. Only ESC was wired (through `applyIntent`);
Tab, arrows, Enter, Space all fell through to game bindings. This
is the missing XAG 102 (WCAG 2.1.1 Keyboard + 2.4.7 Focus Visible)
conformance on the menu path.

**Fix.** Four layers:

1. `UIElement::focused` — a public bool parallel to `interactive` /
   `visible`. Widgets read it at render time.

2. `UISystem` gained focus state + key routing:
   - `getFocusedElement()` / `setFocusedElement()` expose /
     manipulate the currently-focused element.
   - `handleKey(key, mods)` consumes GLFW key events:
     - `Tab` / `Down` / `Right`                     → next (wraps)
     - `Shift+Tab` / `Up` / `Left`                  → previous (wraps)
     - `Enter` / `KP_Enter` / `Space`               → fires focused onClick
   - Tab order is computed each keypress by walking the active
     canvas in insertion order, descending into children,
     skipping invisible subtrees and non-interactive elements.
     Modal traversal is trapped to the modal canvas — root
     elements are unreachable while a modal has any interactive
     child.
   - Returns `true` iff the key was consumed (caller swallows).
     Letter keys, F-keys, etc. return `false` so game bindings
     still receive them.

3. `UIButton::render` draws a focus ring outside the button bounds
   when `focused && !disabled`. Theme fields `focusRingOffset` and
   `focusRingThickness` were already defined (Phase 9C) and scaled
   by the accessibility preset; only the render-time opt-in was
   missing. Colour: `theme.accent`.

4. Live wire: `InputManager::keyCallback` now forwards the GLFW
   `mods` bitmask through `KeyPressedEvent` (new `int mods = 0`
   field with a default so existing scripting / subscriber code
   compiles unchanged). `Engine`'s `KeyPressedEvent` subscriber
   routes to `UISystem::handleKey` first when `getCurrentScreen()`
   is a menu screen (MainMenu / Paused / Settings) or any modal
   is on top; if `handleKey` returns true, the event is swallowed
   before game bindings see it. Repeats are allowed through the
   UI path so a held arrow auto-scrolls.

**Scope boundary.** Arrow keys step through tab order (one step
forward / backward) rather than spatial 2D-adjacency. Current menu
layouts are vertical columns where "Down = next below" is
semantically correct; a 2D-adjacency table is a Phase 10.9+
follow-up if side-by-side horizontal button rows come back.

**Tests.** 15 new tests in `tests/test_ui_focus_navigation.cpp`:
- 2 `UIElementFocus.*` — field default + mutability.
- 13 `UISystemFocus.*` — default-null focus, Tab advances / wraps /
  reverses with Shift, Tab skips non-interactive panels, arrow
  keys mirror Tab forward / back, Enter + Space fire focused
  onClick, Enter-without-focus returns false (lets game code
  receive it), advancing focus flips the previous element's flag
  off and the new one's on, modal canvas traps focus, unhandled
  keys (letters, F-keys) return false.

**Bump.** VERSION 0.1.27 → 0.1.28. Full suite: 2933 / 2934 (+15 vs
S2's 2918; the pre-existing `MeshBoundsTest.UploadComputesLocalBounds`
skip is unchanged).

**Slice 3 status post-S4: 7 of 9 shipped.** Remaining: **P6**
(narrator styling — italic atlas vs colour, blocked on asset-source
decision). **S2** (component mutation) and **S4** (keyboard nav)
complete.

### 2026-04-24 Phase 10.9 — Slice 3 S2 (Scene deferred-mutation queue)

An `OnUpdate` script-graph node that calls `SpawnEntity` or
`DestroyEntity` runs *inside* the per-frame scene walk — the node's
entity is reached by `Entity::update`, which calls the script
component, which calls `scene->createEntity` / `scene->removeEntity`.
Both methods used to mutate the walked hierarchy immediately:
`removeEntity` erased from the parent's `m_children` vector while the
outer `forEachEntity` iterator was advancing through it (classic
iterator invalidation = UB); `createEntity` `push_back`-ed into the
root's children vector which could reallocate and invalidate the same
iterator. This hadn't crashed yet only because no Phase 11 AI had
actually run scripts that do this yet — the first frame Phase 11B
enemy AI destroyed an enemy entity or spawned a projectile from a
script, it would.

**Fix.** `Scene` now tracks an update-depth counter (`m_updateDepth`).
`Scene::update` and `Scene::forEachEntity` wrap their traversals in a
new RAII helper `Scene::ScopedUpdate` which increments the counter on
entry and decrements on exit. While the counter is greater than zero,
the three mutation entry points (`createEntity`, `removeEntity`,
`duplicateEntity`) queue their work instead of applying it:

- Adds push a `{std::unique_ptr<Entity> owner, Entity* parent}` pair
  onto `m_pendingAdds`; the entity is indexed eagerly in
  `m_entityIndex` so a subsequent `findEntityById` in the same frame
  resolves (matches the SpawnEntity-writes-output, LaterNode-reads-
  input script-graph shape).
- Removes push the id onto `m_pendingRemovals`; the entity stays
  reachable to the in-flight traversal (the visit does not skip it —
  removal semantics are "apply after the current walk completes", not
  "drop from the walk").

When the outermost `ScopedUpdate` releases (depth → 0),
`drainPendingMutations` applies queued adds first (so a spawned-then-
destroyed entity flows through the normal `unregisterEntityRecursive`
+ `removeChild` path at drain — re-using the S1 active-camera null-out
for free), then coalesced removes (duplicate ids are deduped via a
local `std::unordered_set<uint32_t>` so two handlers destroying the
same target don't double-destroy).

**Immediate path unchanged.** `removeEntity` / `createEntity` called
outside any update pass (editor timeline, deserialiser, unit tests
using the Scene API directly) go down byte-for-byte the same code
path as before — no behavioural change for those callers.

**Tests.** 12 new tests in `tests/test_scene_deferred_mutation.cpp`:
- 3 plumbing: `isUpdating()` default-false, `forEachEntity` auto-
  wraps it true, `ScopedUpdate` nests safely (inner release doesn't
  drop depth to zero).
- 3 removal-during-traversal: self-destroy keeps the rest of the walk
  alive, unvisited-sibling removal is deferred-not-skipped, remove-
  outside-update stays immediate.
- 3 creation-during-traversal: spawn-mid-walk doesn't crash and the
  spawn is NOT seen by the current pass (no infinite loops), the
  spawn is reachable via `findEntityById` immediately, the next pass
  walks it.
- 1 interleaved spawn + destroy: both queue kinds drain on release.
- 1 idempotency: two `removeEntity(sameId)` calls mid-walk drain
  safely (only one destroy).
- 1 hierarchy: destroying a deep child during its own visit is
  deferred-not-immediate.

**Bump.** VERSION 0.1.26 → 0.1.27. Full suite: 2918 / 2919 (+12 vs
S9's 2906; the pre-existing `MeshBoundsTest.UploadComputesLocalBounds`
skip is unchanged).

**Next.** Remaining Slice 3: S4 (keyboard nav + focus ring for XAG
102 conformance). P6 (narrator styling) still blocked on asset-source
decision.

### 2026-04-24 Phase 10.9 — Slice 3 S9 (UITheme WCAG contrast)

The Vellum and Plumbline default palettes shipped in Phase 9C both
fell below WCAG 2.2's contrast floor for two specific fields —
`panelStroke` at ~1.6:1 composited (needs 3:1 per 1.4.11) and
`textDisabled` at ~2.4:1 (needs 4.5:1 per 1.4.3 comfort). The
shortfall had gone uncaught because there was no arithmetic check
on palette correctness — only visual review.

**Fix.** Two parts:

1. New `Vestige::ui_contrast::` free-function namespace with three
   WCAG 2.2 primitives — `relativeLuminance(srgb)`,
   `contrastRatio(a, b)` (symmetric), and `compositeOver(fg, bg)`
   (straight-alpha blend so alpha-modulated fields are measured
   against the rendered pixel rather than the raw source).

2. Palette bumps on both registers:
   - Vellum `textDisabled` (0.361, 0.329, 0.278) → (0.560, 0.520,
     0.440): 2.4 → 4.84:1 against `bgBase`.
   - Vellum `panelStroke.a` 0.22 → 0.48: composited 1.6 → 3.23:1.
   - Vellum `panelStrokeStrong.a` 0.48 → 0.72 to keep
     hover/active visibly louder than at-rest.
   - Plumbline `textDisabled` → (0.570, 0.550, 0.520): 2.1 → 5.82:1.
   - Plumbline `panelStroke.a` 0.12 → 0.45: 1.3 → 3.96:1.
   - Plumbline `panelStrokeStrong.a` 0.36 → 0.68.

The high-contrast register already cleared WCAG 2.2 AAA (7:1 body
text); tests now pin that so future edits can't regress it.

**Visible design shift.** Panel borders are now plainly visible
rather than decorative hairlines. Intentional per ROADMAP S9 —
"load-bearing for people with low vision". The
hover-louder-than-rest invariant is preserved and pinned by test
on both registers so any future palette tuning keeps the visual
convention.

**Tests.** 16 new tests in `tests/test_ui_theme_accessibility.cpp`:
- 8 `UIContrast.*` helper-math: luminance endpoints (black = 0,
  white = 1), canonical black-on-white = 21, self-contrast = 1,
  order independence, composite alpha-zero / alpha-one /
  half-alpha identities.
- 8 `UIThemeContrast.*` palette-WCAG: textDisabled ≥ 4.5:1 and
  panelStroke ≥ 3:1 on Vellum + Plumbline + HighContrast, plus
  the hover-louder invariant on both non-HC registers.

**Bump.** VERSION 0.1.25 → 0.1.26. Full suite: 2906 / 2907 (+16
vs S8's 2890; the pre-existing
`MeshBoundsTest.UploadComputesLocalBounds` skip is unchanged).

**Next.** Remaining Slice 3 items: S2 (component-mutation-inside-
update contract), S4 (keyboard nav + focus ring). P6 (narrator
styling) remains blocked on asset-source decision.

### 2026-04-24 Phase 10.9 — Slice 3 S8 (NavMeshQuery partial-result surface)

`NavMeshQuery::findPath` used to collapse Detour's `DT_PARTIAL_RESULT`
flag into the returned vector's emptiness — success-but-partial looked
identical to success-but-complete, so an agent routed to a target
inside a disconnected nav-island silently arrived ~20m short with no
hook for AI to notice or re-plan.

**Fix:** `PathResult { waypoints, partial }` struct + new overload
`findPathWithStatus(start, end)` that propagates the partial flag.
Existing `findPath` now forwards to the new overload and drops the
flag, so `NavigationSystem::findPath` and any other legacy call
site compiles unchanged. Phase 11A behaviour trees and Phase 11B
enemy AI can migrate to `findPathWithStatus` and branch on
`result.partial` to re-plan, notify, or give up.

**Testability.** The Detour-status-to-bool translation is extracted
into `detail::isPartialPathStatus(dtStatus)` and exposed so bit
arithmetic is unit-testable without building a live Recast/Detour
nav mesh. The helper treats `DT_FAILURE` as dominant: a failed
query never reports partial even if the partial bit is incidentally
set, because failure means no waypoints and "partial path"
semantically requires a valid-but-short path.

**Tests.** 8 new tests in `tests/test_nav_mesh_query.cpp`:
- 5 `NavMeshPartialStatus.*` pin the helper: success-without-partial
  (false), success-with-partial (true), failure-with-partial
  (false — failure dominates), success-with-unrelated-detail-bit
  `DT_OUT_OF_NODES` (false — not confused with partial),
  bare-partial-bit-without-DT_SUCCESS (false — requires success).
- 3 `NavMeshQueryWithStatus.*` pin the uninitialised-query
  contract (empty waypoints, partial=false) and the legacy
  `findPath` overload backward-compat.

**Bump.** VERSION 0.1.24 → 0.1.25. Full suite: 2890 / 2891 (+8 vs
S6's 2883; the pre-existing
`MeshBoundsTest.UploadComputesLocalBounds` skip is unchanged).

**Next.** Remaining Slice 3 items: S2 (component-mutation-inside-
update contract), S4 (keyboard nav + focus ring), S9 (UITheme
default contrast per WCAG 1.4.3 / 1.4.11). P6 (narrator styling)
remains blocked on asset-source decision.

### 2026-04-24 Phase 10.9 — Slice 3 S1 + S3 + S6 (+ S5, S7 closed as duplicates)

Five Slice 3 safety items shipped together — three TDD red/green
cycles plus two ROADMAP checkboxes that fell out as duplicates or
side effects.

**S1: `Scene::removeEntity` nulls `m_activeCamera` on subtree removal.**
`m_activeCamera` is a raw `CameraComponent*`. Deleting the entity
that owned it left the pointer dangling; the renderer dereferences
it every frame, so "delete camera entity" from the editor was a
guaranteed crash on the next frame. Fix: `unregisterEntityRecursive`
checks `entity->getComponent<CameraComponent>() == m_activeCamera`
and nulls the pointer before destroying the entity. The recursion
handles both direct ownership and subtree ownership in one place.
4 tests: direct removal, descendant removal, unrelated-entity
guard, clearEntities invariant.

**S7 closed — duplicate of S1.** The ROADMAP listed the same
fix twice under different IDs. S1's recursion covers both.

**S3: `UIElement::hitTest` recurses into children.** Pre-fix,
UIElement::hitTest checked only self-bounds and returned — m_children
was never visited, so any widget placed as a child of another was
silently unreachable to mouse input. UICanvas::hitTest walked only
top-level elements and relied on their hitTest to descend (which it
didn't). Fix: restructured hitTest to (1) short-circuit on !visible,
(2) walk m_children first with parent-absolute-position cascading
as each child's parentOffset, (3) gate the self-bounds test on
interactive. Side effects:
- Children render on top of parents, so child-first hit order
  matches visual stacking.
- A non-interactive container (UIPanel's typical use case) whose
  children caught no hit returns false, letting input pass through.
8 tests in new `tests/test_ui_hit_test.cpp`: baseline hit/miss,
three nested cases (overflow parent, non-interactive parent, hidden
subtree), three-level deep cascade, canvas walks nested, canvas
outside all elements.

**S5 closed — shipped as S3 side effect.** UIPanel inherits the
interactive-gated self-bounds logic; no UIPanel-specific override
needed. Pinned by `UIHitTest.NestedInteractiveChildIsReachable-
ThroughNonInteractiveParent_S3`.

**S6: `PressurePlateComponent` overlap query uses world position.**
Pre-fix, the sphere overlap-query centre was computed from
`owner.transform.position` (local-space). Any plate parented under
another entity fired its trigger at the parent's origin, not the
plate's rendered location — elevators, vehicles, and rotating
platforms with pressure-plate triggers silently misbehaved.

Implementation choice: extracted a pure helper
`computePressurePlateCenter(owner, detectionHeight)` that composes
its own world matrix by walking the parent chain
(`for (const Entity* e = &owner; e; e = e->getParent()) world =
e->transform.getLocalMatrix() * world`). Calling
`Entity::getWorldPosition()` directly would have been simpler but
ties the centre to `Entity::update()` call timing — brittle inside
physics steps, editor preview, and unit tests where
`m_worldMatrix` may not be populated yet. Walking the parent chain
is timing-independent.

4 tests: unparented entity, child of translated parent, grandchild
cascading through full hierarchy, zero detectionHeight.

**Totals**

- 16 new tests across `test_scene.cpp`, `test_ui_hit_test.cpp`,
  `test_pressure_plate.cpp`.
- 2882 / 2883 pass (+16 vs T0's 2866; 1 pre-existing skip unchanged).
- Net +82 / -10 lines across 6 source files.

**Doc commit** (this entry) — VERSION 0.1.23 → 0.1.24. ROADMAP
S1, S3, S5, S6, S7 ticked; S5 and S7 entries explicitly flagged
as shipped-by-sibling rather than standalone work.

**Slice 3 status post-S1+S3+S5+S6+S7: 5 of 9 shipped.** Remaining
Slice 3 items: S2 (component-mutation-inside-update contract), S4
(keyboard nav + focus ring), S8 (NavMesh partial-result surfacing),
S9 (UITheme default contrast).

---

### 2026-04-24 Phase 10.9 — Slice 0 T0: ROADMAP truth-up (zombie-feature audit)

Documentation-only slice. Phase 10.9's premise — "Phase 10.7 features
passed tests but delivered subsets of the design" — applies recursively
to the ROADMAP itself: ~17 `[x]` DONE claims in Phases 7 / 8 / 9B / 9F-6
point at classes that compile, have tests, and have zero non-test call
sites. W12, W13, and W14 in Slice 8 are the remediation slices for those
zombies; they needed a grep-verified baseline to trust what they were
being asked to wire or relocate.

**Grep audit result:**

*Confirmed zombies (17):*
- Animation: `LipSyncPlayer`, `FacialAnimator` (orchestrator class —
  morph targets are live independently), `EyeController`, `MotionMatcher`,
  `MotionDatabase`, `MirrorGenerator`, `Inertialization::apply` → W12.
- Physics: `Ragdoll` class + presets + powered-ragdoll, `GrabSystem`,
  `StasisSystem`, `Fracture` / `BreakableComponent::fracture`,
  `Dismemberment` → W13.
- Editor panels: `SpritePanel`, `TilemapPanel` (neither is a member of
  `Editor`; their `draw()` is never invoked) → W14.
- Renderer: SSR pipeline (`m_ssrShader`, `m_ssrFbo`, `ssr.frag.glsl`) → W9,
  `GpuCuller::cull` → W11.

*False positive (1):*
- **Contact shadows** — W10 claimed "same dead-subsystem pattern as SSR"
  but is actually LIVE at `renderer.cpp:1162-1185` (stage 5c of the
  render loop), gated by `m_contactShadowsEnabled && m_contactShadowFbo
  && m_resolveDepthFbo && m_hasDirectionalLight`. W10 amended to
  closed-wrong-premise. The Phase 10.9 intro paragraph's claim of
  "SSR + contact-shadow converged" is half right — SSR is genuinely
  dead (W9), contact-shadow is not.

*Ambiguous (1):*
- `DestructionSystem::update` is a 41-line empty pump. The ISystem is
  registered, so it's not strictly a zombie class, but the subsystems
  it claims to own (Ragdoll, Fracture, GrabSystem, Dismemberment) are
  zombies. W13 still needs to drive them from a non-empty `update()`
  OR relocate the primitives.

**Documentation actions:**

1. Phase 7 header (line 402) — added T0 audit block note listing the
   animation-cluster zombies with a pointer to W12. Phase header
   retained as "(COMPLETE — foundation; animation zombie cluster tracked
   in Phase 10.9 Slice 8 W12)" because glTF skeletal playback, IK,
   skeletal state machines, and morph targets *are* live.
2. Phase 8 header (line 487) — added T0 block note listing the
   destruction/ragdoll/grab/stasis/dismemberment zombies → W13.
3. Phase 9B "Domain Systems to Wrap" header (line 710) — added T0 block
   note noting the wrapping ISystem is live but the wrapped primitives
   include W12/W13 zombies. `Destruction & Physics System` and
   `Character & Animation System` wraps affected.
4. Phase 9F-6 editor-panel bullet (line 883) — appended T0 note stating
   `SpritePanel` + `TilemapPanel` never reach `Editor::drawPanels` → W14.
5. W10 — reframed from "delete contact-shadow" to "closed — premise was
   wrong". No renderer code change.
6. T0 checkbox itself (line 1186) — ticked `[x]` with the full audit
   summary inline.

**Per-line `[x]` → `[ ]` demotion NOT performed.** The original
"class shipped + tests pass" half of each `[x]` claim *is* true; only
the implicit "and it runs at engine runtime" half is false. Demoting
per line would understate the primitive-level work that exists, and
W12/W13/W14 will be the honest resolution point — wire or relocate +
demote together.

**Doc commit** (this entry) — VERSION 0.1.22 → 0.1.23.

**Tests:** none added (documentation-only). Full suite unchanged at
2866/2867 pass, 1 pre-existing skip.

**Slice 0 complete.** Downstream slices (W12, W13, W14) now have a
grep-verified zombie list they can trust; the list will not grow under
them. Slice 1 (F1–F12) and Slice 2 (P1–P5, P7, P8 = 7/8) remain as
already-documented.

---

### 2026-04-24 Phase 10.9 — Slice 1 F12: save-time warning for unregistered components

Twelfth and final Slice 1 item. F3 (2026-04-23) introduced the
`ComponentSerializerRegistry` and migrated 7 built-in component
types (plus AudioSource) off the old fixed allowlist — but the
engine ships ~26 component types. The other ~18 (ClothComponent,
RigidBody, BreakableComponent, CameraComponent, SkeletonAnimator,
TilemapComponent, 2D physics / camera / sprite components,
InteractableComponent, PressurePlateComponent, GPUParticleEmitter,
FacialAnimator, TweenManager, LipSyncPlayer, NavAgentComponent,
CameraMode, etc.) had no registry entry, so every `serializeEntity`
call silently dropped them. A user saving a scene with a ClothComponent
got a JSON file with no `ClothComponent` block, and the next load
rebuilt the entity without it.

**The F12 design choice** — two options were on the table:

1. **Register all 18 types properly.** Correct, but forces 18 new
   round-trip implementations in one slice — each one a new bug
   surface, several depending on subsystems whose own remediation
   is scheduled in later Phase 10.9 slices.
2. **Loud save-time warning.** Make the silent-drop visible without
   adding 18 schemas. Individual types migrate into the registry
   in their own slices as their owning subsystems land.

**Chose option 2.** The drop path already exists — the registry just
needs to know when an entity owned more components than it managed
to serialise, and tell someone about it.

**Red commit** — 4 tests pin the warning contract in
`test_entity_serializer_registry.cpp`:

- Two test-local component subclasses
  (`UnregisteredTestComponent`, `OtherUnregisteredTestComponent`)
  stand in for the 18 real unregistered types.
- `WarnsWhenComponentTypeIsUnregistered` — single unregistered
  component → warning naming the entity.
- `SilentWhenAllComponentsAreRegistered` — entity with only
  registered AudioSource → no warning (false-positive guard).
- `ReportsDropCountForMultipleUnregistered` — two unregistered
  components → warning mentions "2".
- `WarnsForEachAffectedEntityIndependently` — two `serializeEntity`
  calls → two distinct warnings.

3 of 4 fail on shipping code; the negative case passes vacuously
because nothing warned to begin with.

**Green commit** — 16 lines added to `serializeEntity` in
`engine/utils/entity_serializer.cpp`:

- Added a `std::size_t registeredHits` counter, incremented every
  time `entry.trySerialize(entity, resources)` returned non-null
  inside the existing registry-dispatch loop.
- After the loop, compared `entity.getComponentTypeIds().size()`
  against `registeredHits`. When the entity's count is higher, the
  difference is the drop count and a `Logger::warning` fires
  naming the entity, the count, and the remediation path
  ("Register via `ComponentSerializerRegistry::instance().registerEntry(...)`
  or relocate to `engine/experimental/`").
- Child entities are checked via the existing recursion, so a
  parent with zero unregistered components doesn't mask a child
  that has some.

**Doc commit** (this entry) — VERSION 0.1.21 → 0.1.22.

**Tests**: 2866/2867 pass (+4 vs P8's 2862, 1 pre-existing skip
unchanged).

**Scope boundary**:
- The warning names the entity but not the component *types* —
  detection is count-based, not name-based. `Component` has no
  `getTypeName()` virtual today; adding one would force a 26-
  subclass override patch for marginal warning-text improvement.
  The entity name + drop count is sufficient for an operator to
  locate the scene and identify the missing types in a debugger
  via `getComponentTypeIds()`.
- The warning fires *per `serializeEntity` call*. Saving a scene
  with 100 affected entities produces 100 log lines. The F9 ring
  buffer caps at ~1000 entries, so any scene-save batching path
  that holds more than ~10 warnings per entity (none today)
  should consolidate.
- Load-side is unchanged — an unknown `components` key in JSON
  already produces a registry-miss warning in the deserialise
  path (from F3). F12 is symmetric: save now warns as loudly as
  load already did.

**Slice 1 complete** — F1…F12 all shipped.

---

### 2026-04-24 Phase 10.9 — Slice 2 P8: HRTF init-order fix + `HrtfStatusEvent` listener

Eighth and final Slice 2 item. Two latent issues in the HRTF layer
that Slice 1's audit flagged:

1. **Init-order bug**: `AudioEngine::initialize()` called
   `applyHrtfSettings()` *before* setting `m_available = true`.
   `applyHrtfSettings` guards on `!m_available` at the top, so the
   first pass silently short-circuited. A user who called
   `engine.setHrtfMode(Forced)` *before* `initialize()` had their
   preference stored in `m_hrtf` but never applied — the driver
   stayed in its default state until some later mid-session
   `setHrtfMode` call re-triggered the apply.

2. **No way to notice driver downgrades**: the Settings UI could
   display what the user *asked for* (from `getHrtfSettings()`) and
   what the driver *actually did* (from `getHrtfStatus()`), but only
   by polling both every frame. There was no event that said "the
   driver just reset, here's what it decided". A `Forced` request
   silently becoming `UnsupportedFormat` looked identical to a user
   who had never set a preference.

**Red commit** — listener contract pinned by tests:

- Declared `HrtfStatusEvent { HrtfMode requestedMode;
  std::string requestedDataset; HrtfStatus actualStatus; }` and
  `composeHrtfStatusEvent(settings, actualStatus)` in `audio_hrtf.h`.
  Red stub ignores inputs and returns a default `{}`, so the
  composition tests fail on field comparison.
- Declared `AudioEngine::setHrtfStatusListener(HrtfStatusListener)`
  in `audio_engine.h` with `m_hrtfStatusListener` storage, but
  deliberately did **not** wire `applyHrtfSettings()` to call it.
  Setter stores the listener, nothing fires.
- Added 8 tests across `test_audio_hrtf.cpp`:
  - 3x `AudioHrtfStatusEvent.*` — composer forwards mode / dataset
    / status (`Forced+KEMAR+Enabled`, `Forced+UnsupportedFormat`
    downgrade, `Auto+Unknown` for the uninit case).
  - 5x `AudioEngineHrtfStatusListener.*` — fires on set-mode from
    an uninit engine (status reads as Unknown), fires on set-dataset,
    no-fire on unchanged-value early-return, fires-once-per-change
    over a 3-change sequence, no-crash when no listener registered.

5 of 8 fail at runtime (the other 3 pass vacuously — the default
`HrtfStatusEvent{}` already has `actualStatus = Unknown`, and the
"unchanged" + "no listener" tests pass regardless of wiring).

**Green commit** — three changes, two files:

1. `composeHrtfStatusEvent` (audio_hrtf.cpp): now forwards
   `settings.mode → requestedMode`, `settings.preferredDataset →
   requestedDataset`, `actualStatus → actualStatus`. Four lines.
2. `applyHrtfSettings` (audio_engine.cpp): the ALC device-reset
   block stays gated on `m_available + m_alcResetDeviceSOFT`, but
   the listener call is moved *outside* the guard. Pre-init
   set-mode / set-dataset calls fire the listener with
   `actualStatus = Unknown` (from `getHrtfStatus()`'s own
   `!m_available` short-circuit), post-init calls carry the driver's
   real decision.
3. `initialize()` (audio_engine.cpp): `m_available = true` now runs
   *before* `applyHrtfSettings()`. The apply's own guard still
   protects against the extension being absent, but the `m_available`
   short-circuit no longer swallows the first pass.

**Doc commit** (this entry) — VERSION 0.1.20 → 0.1.21.

**Tests**: 2862/2863 pass; +8 vs P7's 2855 total (1 pre-existing
skip unchanged).

**Scope boundary**:
- The listener is a point-in-time notification. Registering *after*
  an `applyHrtfSettings()` call does not see prior events — callers
  subscribe once at panel construction.
- The event does not include the driver's dataset name. The
  Settings UI already reads that from `getHrtfSettings()`; no need
  to duplicate on every call.
- `alcResetDeviceSOFT` failure still emits a `Logger::warning` as
  before. The event still fires; `actualStatus` reflects whatever
  the driver reports after the failed reset (typically unchanged
  from before the attempt).
- Pre-init listener firing is deliberate: the Settings UI surfaces
  a user's requested mode as soon as they change it, even before
  the device opens. The `Unknown` actualStatus during that window
  is the honest answer — the driver hasn't had a say yet.

**Slice 2 status post-P8: 7 of 8 shipped.** P6 (narrator styling —
italic atlas vs. colour differentiation) remains open, blocked on
an asset-source decision.

---

### 2026-04-24 Phase 10.9 — Slice 2 P7: Voice-eviction wiring + priority on `AudioSourceComponent`

Sixth Slice 2 item. The Phase 10.4 `chooseVoiceToEvict` primitive
has existed as a tested pure function since the mixer shipped, but
the `AudioEngine` source-pool exhaustion path never called it.
Until P7, when all 32 slots were in use, every new `playSound*`
returned 0 and the caller got silence — no matter how important
the incoming sound was. Dialogue, boss stingers, and objective
audio (the Critical tier the priority enum was designed for) were
indistinguishable from a background footstep.

**Red commit** — admission-gate primitive + component field:

- Declared `chooseVoiceToEvictForIncoming(voices, incomingPriority)`
  in `audio_mixer.h` with a deliberately-wrong always-return-`-1`
  stub in the cpp. Added 8 spec tests to `test_audio_mixer.cpp`:
  empty-list sentinel across priorities, lower-incoming-loses,
  equal-incoming-loses-to-incumbent, strict-higher-incoming-wins,
  picks-lowest-keep-score-among-eligible, all-Critical-Critical
  ties-to-incumbent, lowest-score-victim-still-ineligible-falls-through,
  mixed-tier-High-evicts-Low.
- Added `SoundPriority priority = SoundPriority::High` (wrong
  default) to `AudioSourceComponent` + 3 tests in
  `test_audio_source_component.cpp` (default-is-Normal,
  assignable, clone-preserves). Clone intentionally not wired so
  the clone-preserves test fails too.
- Extended `test_entity_serializer_registry.cpp` `populateDistinctive`
  + `AudioSourceAllFieldsRoundTrip` with
  `asc.priority = SoundPriority::Critical` — serializer doesn't
  handle priority yet, so the round-trip fails.

6/12 red tests fail at runtime for the right reasons (stubs always
say "no eviction", default is High, clone drops priority,
serializer drops priority). 6 pass incidentally because the stub's
-1 matches the "incoming loses" cases.

**Green commit** — three layers of wiring:

- **Pure admission gate**: `chooseVoiceToEvictForIncoming` delegates
  to `chooseVoiceToEvict` for victim selection, then applies a
  strict-greater priority-tier check. Ties go to the incumbent so
  rapid same-priority bursts (e.g. a Normal footstep cluster)
  don't churn the pool.
- **Component + round-trip**: default restored to `Normal`;
  `AudioSourceComponent::clone()` copies priority;
  `entity_serializer.cpp` adds `soundPriorityToString` /
  `soundPriorityFromString` helpers and round-trips the field as a
  JSON string (`"Low"` / `"Normal"` / `"High"` / `"Critical"`). An
  absent field deserialises as `Normal` — pre-P7 scenes stay
  identical.
- **Engine wiring**: `AudioEngine::SourceMix` grows `priority` +
  `startTime` (std::chrono::steady_clock). `acquireSource` takes a
  `SoundPriority` parameter (default Normal for fire-and-forget
  callers) and on pool exhaustion walks `m_livePlaybacks` into a
  `VoiceCandidate` list (effective gain = `resolveSourceGain(mixer,
  bus, volume, duck)`, age = now − startTime), asks
  `chooseVoiceToEvictForIncoming` for a victim, releases that
  source, and retries the free-slot scan. If no voice qualifies
  (incoming tier ≤ every existing voice), returns 0 with a
  `Logger::warning` explaining why. All four `playSound*` overloads
  gained a trailing `SoundPriority priority = SoundPriority::Normal`
  parameter and pass it through to `acquireSource`; they also
  populate the expanded `SourceMix` with the priority + start
  timestamp. `AudioSystem` passes `comp->priority` when
  auto-acquiring component-driven sources.

12/12 new tests pass. Full suite 2855/2855.

**Scope boundary**: the eviction retry is one-shot — if the first
victim's releaseSource somehow fails to free a slot (pool state
desync), a defensive warning fires and 0 is returned rather than
looping. Retry-on-desync would hide a real bug; the one-shot + log
surfaces it. The victim's current playback state is not saved for
resume; an evicted voice is lost, which matches FMOD / Wwise
eviction semantics — the caller chose priority tiers to say "this
moment is more important than whatever that Low voice was doing".
Pre-P7 scene JSON without the `priority` field deserialises as
`Normal`, preserving existing authoring. No behavioural change for
callers that don't opt into `SoundPriority` — the default Normal +
equal-ties-to-incumbent admission rule means the only observable
difference for shipping code is that an incoming Normal sound no
longer silently drops when the pool happens to be full of a
smaller-tier voice; today that's a near-impossible scenario
because every shipping sound is Normal.

Version bumped 0.1.19 → 0.1.20.

### 2026-04-24 Phase 10.9 — Slice 2 P2: AudioSourceComponent per-frame pass

Fifth Slice 2 item and the biggest one — turns nine dead fields on
`AudioSourceComponent` into live AL state. Before P2, the audio path
only applied mixer × bus × duck × volume to sources acquired via
direct `AudioEngine::playSound*` calls; authored
`AudioSourceComponent` instances in the scene never had their
`pitch` / `velocity` / `attenuationModel` / `minDistance` /
`maxDistance` / `rolloffFactor` / `autoPlay` / `occlusionMaterial` /
`occlusionFraction` fields read, never had AL state pushed, never
even auto-acquired a source when marked `autoPlay=true`. Editor
users who placed a positional sound source in a scene heard nothing
until game code manually called `playSound*` for that clip path.

**Red commit `4c2f1c3`** — pure-compose contract first:

- New `engine/audio/audio_source_state.h`: `AudioSourceAlState`
  struct mirroring the per-frame `alSource*f` set + prototype
  `composeAudioSourceAlState(comp, entityPosition, mixer,
  duckingGain)`.
- New `engine/audio/audio_source_state.cpp`: deliberately-wrong
  stub returning `AudioSourceAlState{}` with position only.
- New `tests/test_audio_source_state.cpp`: 12 spec tests covering
  position / velocity / pitch / attenuation params / spatial flag /
  gain composition / occlusion (Air pass-through, Stone attenuation,
  fraction-zero clear-through) / full-chain regression.
- Wired into `engine/CMakeLists.txt` + `tests/CMakeLists.txt`.

Ten of twelve red tests fail at runtime on the stub; two pass
(position copy that the stub does do, and Air-material transmission
which equals the stub's default gain of 1.0).

**Green commit `a96cccd`** — four layers of green:

- **Pure compose**: full composition now runs through the occlusion
  / mixer / duck pipeline. Occlusion derives from
  `computeObstructionGain(openGain=1, material.transmissionCoefficient,
  fractionBlocked)` and folds into the `volume` input of
  `resolveSourceGain` (P3's 4-arg overload) so the existing
  mixer × bus × duck × clamp pipeline applies uniformly — no new
  clamp site.
- **AL state push**: `AudioEngine::applySourceState(source, state)`
  issues AL_POSITION / AL_VELOCITY / AL_PITCH / AL_GAIN /
  AL_REFERENCE_DISTANCE / AL_MAX_DISTANCE / AL_ROLLOFF_FACTOR /
  AL_SOURCE_RELATIVE. Same call shape as `playSoundSpatial`'s
  initial upload but callable every frame so runtime edits
  (pitch slider moved in editor, moving projectile updates
  velocity, door opens and flips occlusion material) are heard
  live rather than only on the next acquire.
- **Source-alive probe**: `AudioEngine::isSourcePlaying(source)`
  wraps `alGetSourcei(source, AL_SOURCE_STATE, ...)` so the reap
  pass doesn't reach into AudioEngine internals.
- **Per-frame iteration** in `AudioSystem::update`:
  `std::unordered_map<std::uint32_t, unsigned int> m_activeSources`
  + a `scene->forEachEntity` pass that (1) auto-acquires an AL
  source for any `AudioSourceComponent` with `autoPlay=true` and
  non-empty `clipPath` that isn't tracked yet, (2) pushes the
  composed state every frame for tracked entries via
  `applySourceState`, (3) reaps entries whose source has stopped
  or whose entity has disappeared from the scene. Exposed via
  `activeSources()` const accessor for test observation.

**Debt fixes folded into this commit (per "no debt whatsoever"):**

- **playSound* signatures**: every overload (playSound,
  playSoundSpatial×2, playSound2D) now returns `unsigned int`
  (the acquired AL source ID, or 0 on failure). The previous
  void return forced AudioSystem to guess or use a sentinel
  workaround. Fire-and-forget callers discard the return; per-frame
  trackers store it.
- **Latent duck-on-initial-upload bug**: the three `playSound*`
  implementations' initial AL_GAIN compose used the 3-arg
  `resolveSourceGain` and therefore did NOT apply the P3 duck
  snapshot on their first frame — only subsequent `updateGains`
  passes did. All three now pass `m_duckingSnapshot` so a sound
  acquired *during* a duck is audible at the ducked level from
  frame 1 rather than jumping to full gain for one frame before
  the duck catches up.

**Test coverage:**

- 12 pure-compose tests cover the full component → AL state
  mapping.
- 1 source-alive-probe test covers the reap-helper contract.
- 13 new tests total this cycle (2844 / 2844 pass, was 2831).

**Test suite: 2844 / 2844 passing** (1 pre-existing skip unchanged;
+13 new tests vs. P3's baseline of 2831).

**Files changed (green):** new `engine/audio/audio_source_state.{h,cpp}`
(+78 / -3 in green + red), modified `engine/audio/audio_engine.{h,cpp}`
(+61 / -28 — applySourceState, isSourcePlaying, playSound* return
types, duck-on-initial-upload), modified
`engine/systems/audio_system.{h,cpp}` (+110 / -2 — m_activeSources +
per-frame loop), new `tests/test_audio_source_state.cpp` (+248 / -0)
+ modified `tests/test_audio_mixer.cpp` (+14 / -0 for the probe test),
+ CMake wiring in two files.

**Net: +540 / -68 lines across ten files. Every field on
AudioSourceComponent now reaches AL.**

**Next in Slice 2:** **P7** (voice-eviction wiring —
`chooseVoiceToEvict` into `playSound*` retry when the source pool
is exhausted; adds `SoundPriority` to `AudioSourceComponent`),
then **P8** (HRTF init-order fix + `HrtfStatusChanged` device-reset
event). **P6 (narrator styling) is held for your decision.**

### 2026-04-24 Phase 10.9 — Slice 2 P3: ducking fold into `resolveSourceGain`

Fourth Slice 2 item. Closes the "feature ships but never actually
applies" gap for ducking: Phase 10.7's `DuckingState` /
`DuckingParams` / `updateDucking` shipped with full unit-test
coverage, but `resolveSourceGain` never accepted the ducking gain,
`AudioEngine::updateGains` never read a duck snapshot, and the
editor AudioPanel kept a *local* copy of the state that applied only
to its own preview. A user who enabled the Debug-tab "Ducked"
trigger saw the slew animate in the editor — and heard zero dip in
the actual mix. The state machine was a toy. P3 wires it to AL.

**Red commit `389af46` + amend `5fdf618`** — the math contract +
full wiring contract pinned before any green line:

- `resolveSourceGain(mixer, bus, volume, duckingGain)` 4-arg
  overload declared; cpp stub ignores the new parameter so the math
  tests fail at runtime (F10 / F11 / P1 discipline).
- `AudioEngine::setDuckingSnapshot(float)` /
  `::getDuckingSnapshot()` declared; cpp stub silently discards on
  set so `SetStoresClamped_P3` fails.
- `Engine::getDuckingState()` / `::getDuckingParams()` declared with
  `m_duckingState` / `m_duckingParams` members (defaults match
  `DuckingState{1.0f, false}` and `DuckingParams{0.08s, 0.30s, 0.35}`).

Five math tests + two snapshot tests + three panel-wire tests in
three test files: 5 of 10 fail at runtime on the stubs, 5 pass
(unity-defaults, no-op 3-arg compat, and the panel-local fallback
pin that holds with or without the fix).

**Green commit `2eda0ff`** — three-layer wire-up:

- **Math** (`audio_mixer.cpp`): 4-arg overload multiplies
  `clamp01(duckingGain)` after the existing
  `master × bus × volume`, then clamps the product to [0, 1].
- **Storage** (`audio_engine.cpp`): `setDuckingSnapshot` clamps on
  ingest (canonical [0, 1] downstream); `updateGains` threads
  `m_duckingSnapshot` through every `resolveSourceGain` call so
  every live source's `AL_GAIN` upload includes the duck.
- **Publish** (`audio_system.cpp`): `AudioSystem::update` advances
  `updateDucking(m_engine->getDuckingState(), ...)` by the frame
  delta, then publishes `currentGain` to
  `m_audioEngine.setDuckingSnapshot`. Lives in the same pass that
  publishes the mixer snapshot — one paired write per frame.
- **Single source of truth** (`audio_panel.{h,cpp}` +
  `engine.cpp`): `AudioPanel::wireEngineDucking(state*, params*)`
  mirrors the existing `wireEngineMixer` pattern. When wired, the
  panel's `duckingState()` / `duckingParams()` accessors read and
  write through the engine pointers; the Debug tab's trigger
  checkbox + attack/release/floor sliders mutate the authoritative
  state AudioSystem advances. `Engine::initialize` calls the wire
  alongside the mixer wire. The panel keeps a local fallback
  (panel-local `m_duckingState` + `m_duckingParams`) for standalone
  and test usage; `nullptr` wire args select the fallback.

**No debt left standing:**

- No stub cpp implementations remain (`resolveSourceGain` 4-arg
  body does the real math; `setDuckingSnapshot` stores the clamped
  value; Engine accessors return the real members).
- No duplicate state: Engine owns the DuckingState, AudioPanel
  reads through a pointer when wired. The `m_duckingState` on the
  panel is the fallback path explicitly documented as
  "standalone / test only", not a rival store.
- No TODO / FIXME / "wire later" comments added.
- Every new public symbol (`setDuckingSnapshot`,
  `getDuckingSnapshot`, `getDuckingState`, `getDuckingParams`,
  `wireEngineDucking`, 4-arg `resolveSourceGain`) has a doxygen
  comment pinning the contract.

**Test suite: 2831 / 2831 passing** (1 pre-existing skip unchanged;
+10 new tests vs. P4's baseline of 2821).

**Files changed (green):** `engine/audio/audio_mixer.cpp` (+8 / -1),
`engine/audio/audio_engine.cpp` (+9 / -1), `engine/audio/audio_engine.h`
(+22 / -0), `engine/systems/audio_system.cpp` (+13 / -1),
`engine/editor/panels/audio_panel.h` (+32 / -4),
`engine/editor/panels/audio_panel.cpp` (+5 / -5),
`engine/core/engine.h` (+12 / -0), `engine/core/engine.cpp` (+9 / -0),
`tests/test_audio_mixer.cpp` (+60 / -0),
`tests/test_audio_panel.cpp` (+52 / -0).

**Net: +222 / -12 lines across ten files. Phase 10.7's ducking
feature now actually applies to what the user hears.**

**Next in Slice 2:** **P2** — `AudioSystem` per-frame
`AudioSourceComponent` iteration pass (per-entity `m_activeSources`
map, per-frame `AL_POSITION` / `AL_VELOCITY` / `AL_PITCH` /
`finalGain` push). Brings the 11 dead fields on
`AudioSourceComponent` live. P3's duck snapshot is the gain hook
for P2's per-source compose.

### 2026-04-24 Phase 10.9 — Slice 2 P4: caption auto-enqueue on playSound*

Third Slice 2 item. Closes the Phase 10.7 slice B3 promise that the
design doc made and the unit tests never actually verified: *"When
an AudioSourceComponent plays a clip with a matching key, the audio
system auto-enqueues a caption."* `CaptionMap::enqueueFor()` was
implemented and tested in isolation, but nothing called it at
clip-play time — the B3 wiring was never built. Captions shipped
as a feature that only worked when game code manually called
`captionMap.enqueueFor(clip, queue)` alongside its `playSound` —
and no game code did.

**Red commit `e8c2308`** — new `CaptionAnnouncer` callback API on
AudioEngine + eight RED tests in `tests/test_caption_map.cpp` (the
natural home — the end-to-end integration test instantiates both a
CaptionMap and a SubtitleQueue there already):

- `using CaptionAnnouncer = std::function<void(const std::string&)>;`
- `AudioEngine::setCaptionAnnouncer(CaptionAnnouncer)` setter +
  private `m_captionAnnouncer` member (may be empty — purely
  optional hook, no engine-level dependency on the caption
  subsystem).
- Contract pinned by tests: every `playSound*` overload
  (`playSound`, two `playSoundSpatial`, `playSound2D`) must
  invoke the announcer exactly once per call, with the clip path,
  **before** the `!m_available` availability check.

Six of eight tests fail at runtime on the unwired cpp. The two
passing (NoAnnouncerIsSafe_P4, UnmappedClipEnqueuesNothing_P4)
verify safety invariants that hold by default and stay pinned.

**Green commit `5986736`** — caller sites + engine wiring:

- `audio_engine.cpp`: all four `playSound*` overloads gain a
  three-line `if (m_captionAnnouncer) { m_captionAnnouncer(filePath); }`
  at the top, before the `!m_available` short-circuit. Firing
  before the availability check is the accessibility contract:
  a user with broken audio hardware, zero-volume output, or
  deafness / hearing loss still sees the caption when game code
  *intends* to play a sound. Captions are the accessibility
  substitute for the audio itself, not a side-effect of audio
  actually reaching the speakers.
- `engine.cpp`: `Engine::initialize()` installs the announcer
  immediately after `m_captionMap.loadFromFile(...)`:
  ```
  audio->getAudioEngine().setCaptionAnnouncer(
      [this](const std::string& clipPath) {
          m_captionMap.enqueueFor(clipPath, m_subtitleQueue);
      });
  ```
  The captured `this` is stable for the engine lifetime
  (AudioSystem is owned by m_systemRegistry, outlives the wiring).

**No new wire-up needed at individual call sites.** Every existing
`playSound*` call site in the engine and game code now routes
captions as a side-effect — script-graph `PlaySound` nodes,
`AudioSourceComponent` autoplay, ambient emitters, UI clicks,
dialogue triggers — they all go through AudioEngine, which now
all go through the announcer.

**Test suite: 2821 / 2821 passing** (1 pre-existing skip unchanged;
+8 new tests vs. P5's baseline of 2813).

**Files changed:** `engine/audio/audio_engine.h` (+24 / -0 — API
+ member), `engine/audio/audio_engine.cpp` (+20 / -0 — four
three-line fire-before-check blocks), `engine/core/engine.cpp`
(+14 / -0 — startup wiring), `tests/test_caption_map.cpp`
(+162 / -3 — eight spec tests + include block).

**Net: +220 / -3 lines across four files. One design-doc promise
now has an actual wire.**

**Next in Slice 2:** **P2 + P3** (bundled). P2 adds the
`AudioSystem` per-frame `AudioSourceComponent` iteration pass
(+ `m_activeSources` map, per-frame `AL_POSITION` / `AL_VELOCITY`
/ `AL_PITCH` / `finalGain` push) to bring the 11 dead fields on
`AudioSourceComponent` live. P3 folds `DuckingState::currentGain`
into `resolveSourceGain` — P2 is the hook, so they ship together.

### 2026-04-24 Phase 10.9 — Slice 2 P5: subtitles-enabled consumer read path

Second Slice 2 item. Closes the "settings toggle writes a flag nothing
reads" gap for the Accessibility tab's **Subtitles: on / off** switch:
`SubtitleQueueApplySink::setSubtitlesEnabled` stored a local
`m_enabled` bool, but every consumer polled
`Engine::getSubtitleQueue().activeSubtitles()` directly — so when the
user toggled subtitles off, captions kept rendering. The sink test
passed because it only checked `sink.subtitlesEnabled()`; nothing
observed the queue, which is what the renderer actually consults.

**Red commit `2e91605`** — adds the consumer-view API to
`SubtitleQueue` plus seven RED tests, shipping a deliberately-wrong
stub so the new tests fail at runtime (F10 / F11 / P1 discipline):

- `SubtitleQueue::setEnabled(bool)` / `::isEnabled()` public API
  (header declares it, stub returns `m_active` unfiltered).
- `SubtitleQueue::activeSubtitles()`, `::size()`, `::empty()` change
  from inline to out-of-line so they can branch on `m_enabled` in
  green (red stub still returns the raw view).
- Seven tests: three fail at runtime on the stub, four pass because
  they verify the intact tick / enqueue side-effect path rather
  than the hidden-view contract itself.

**Green commit `cd16aa5`** — two minimal changes:

- `subtitle.cpp`: `activeSubtitles()` returns a static empty vector
  when disabled; `size()` returns 0; `empty()` returns true. Internal
  `m_active` keeps ticking so captions still expire in the
  background — re-enabling shows only captions that would still be
  on screen, not stale ones.
- `settings_apply.h`: `SubtitleQueueApplySink::setSubtitlesEnabled`
  forwards to `m_queue.setEnabled(enabled)`. Dropped the local flag
  so there is one source of truth (the queue). `subtitlesEnabled()`
  queries the queue directly.

**Semantics the tests pin:**

| Action | activeSubtitles() | internal m_active |
|--------|-------------------|-------------------|
| `setEnabled(false)` with 2 captions | empty | 2 (still ticking) |
| `tick(1.0)` while disabled | empty | countdowns decrement |
| `setEnabled(true)` after 1 s | 2 (unexpired) | 2 (remaining -1 s) |
| Expire during disabled window | empty on re-enable | dropped at tick |

**No renderer change required** — `UISystem::renderUI` already
early-returns when `activeSubtitles().empty()` is true, so the empty
view is sufficient to stop the overlay pass.

**Test suite: 2813 / 2813 passing** (1 pre-existing skip unchanged;
+7 new tests vs. P1's baseline of 2806).

**Files changed:** `engine/ui/subtitle.{h,cpp}` (+34 / -11 — API doc +
filtering logic), `engine/core/settings_apply.h` (+6 / -3 — sink
delegation + doc), `tests/test_subtitle.cpp` + `tests/test_settings.cpp`
(+98 / -2 — seven new spec tests).

**Net: +138 / -16 lines across four files. One dead settings wire
brought live.**

**Next in Slice 2:** **P4** — Caption auto-enqueue on `playSound*`
entry (closes the Phase 10.7 B3 design doc's declarative caption
routing). Depends on F1's ComponentSerializer registry — F1 shipped,
so P4 is unblocked.

### 2026-04-24 Phase 10.9 — Slice 2 P1: subtitle soft-wrap + multi-line plates

First Slice 2 item. Slice 1 closed the 11 Foundation findings; Slice 2
("Phase 10.7 completion") closes the accessibility / audio / subtitle
gaps where a feature passed its unit tests but delivered a subset of
the design doc. P1 is the subtitle-wrap gap:
`PHASE10_7_DESIGN.md` §4.2 specifies **"soft-wrap at 40 characters;
hard max 2 lines per entry"**, but shipping code did not wrap at all —
any narrator caption or bracketed SoundCue longer than ~35 chars at
1080p quietly overflowed the background plate. Unit tests passed
because they only checked composition ("Moses: Draw near.") and plate
sizing relative to `fullText`; nothing verified the design's readability
ceiling.

**Red commit `23f845a`** — three new header contracts in
`engine/ui/subtitle.h` plus eight wrap / five layout spec-tests:

- `SUBTITLE_SOFT_WRAP_CHARS = 40` (FCC 2024 caption-display rule / GAG).
- `SUBTITLE_MAX_LINES = 2` (BBC caption guidelines; Romero-Fresco 2019).
- `wrapSubtitleText(text, maxChars, maxLines) -> vector<string>` —
  word-boundary-preserving wrap with ellipsis-truncate tail.
- `SubtitleLineLayout::wrappedLines` + `::lineStepPx` fields (added to
  the existing struct — `fullText` preserved for back-compat so
  existing composition tests keep passing unchanged).
- A deliberately-wrong stub in `subtitle.cpp` returns the whole input
  on one line, so the new tests fail at runtime (not link/compile) —
  same F10 / F11 red discipline.

Eight of thirteen new tests fail on the stub as predicted. The five
that pass on the stub are degenerate short-string cases + the
bottom-margin anchor invariant (which holds trivially for any
one-row plate).

**Green commit `3248476`** — `wrapSubtitleText()` implementation
(greedy word packing, hard-break on overlong tokens, ellipsis cap)
and `computeSubtitleLayout()` rewrite to drive plate sizing from
wrapped rows:

- Plate **width** = `max(measureText(row)) × textScale + 2 × padX`.
  Matches the longest rendered row, not pre-wrap total — two-line
  captions get the right-sized plate (no "wide enough for both lines
  end-to-end" dead space).
- Plate **height** = `lineHeightPx + (rows - 1) × (basePx + lineSpacingPx)`.
  Single-row captions keep the existing one-line height exactly so no
  existing test budges; N-row captions grow taller.
- **Y anchor** stays pinned at `screenHeight × (1 - bottomMarginFrac)`
  so taller plates rise UPWARD from that baseline rather than slide
  off the bottom of the viewport.
- `renderSubtitles()` emits one `TextRenderer::renderText2D` call per
  wrapped row, stepped by `lineStepPx`. Falls back to `fullText` when
  `wrappedLines` is empty (defensive — no live caller hits this path
  but it keeps the renderer robust against a future caller that forgets).

**Wrap policy summary:**

| Input | Output |
|-------|-------|
| `""` | `[]` (empty vector, no plate) |
| short text | `[text]` |
| two words that fit | `[joined]` |
| 45 chars natural wrap | `[first-40, rest]` |
| 55-char single token | `[XXXX…XXXX (40), rest (15)]` |
| 3-line input | `[line1, line2 + "…"]` (U+2026 marker) |

**Test suite: 2806 / 2806 passing** (1 pre-existing skip unchanged;
+13 new tests vs. F11's baseline of 2793).

**Files changed:** `engine/ui/subtitle.{h,cpp}` (+138 / -2 — wrap
helper + constants), `engine/ui/subtitle_renderer.{h,cpp}`
(+55 / -35 — wrappedLines field, multi-line plate sizing, per-row
text draw).

**Net: +193 / -37 lines across four files. One design-doc promise
now matched by behaviour.**

**Next in Slice 2:** **P5** — `SubtitleQueueApplySink::setSubtitlesEnabled`
→ consumer read path (the toggle currently writes a flag nothing
reads). Smaller plumbing item; P4 + P2/P3 + P7 follow.

### 2026-04-24 Phase 10.9 — Slice 1 F11: strobe-slider WCAG honesty

Eleventh Slice 1 item. Closes the Accessibility tab's "Max strobe Hz"
slider lie, whose direct victims are people with low vision:
the slider was drawn only when `photosensitiveSafety.enabled` is true,
but was bounded at `[0, 10] Hz` even though
`PhotosensitiveSafety::clampStrobeHz()` runtime-caps effective output
at `min(limits.maxStrobeHz, WCAG_MAX_STROBE_HZ)` — `WCAG_MAX_STROBE_HZ
= 3.0f` per WCAG 2.2 SC 2.3.1 ("Three Flashes or Below Threshold").
So a user could drag the slider to 7.0, watch the settings file
persist 7.0, and never realise every value above 3 Hz was silently
discarded. Accessibility UI that lies to its audience is strictly
worse than no accessibility UI.

**Red commit `c6db868`** — two new tests in `tests/test_settings.cpp`
plus a bridge constant that deliberately encodes the shipping lie:

- `SettingsEditorPanel::SAFE_MODE_STROBE_HZ_SLIDER_MAX` added to
  `engine/editor/panels/settings_editor_panel.h` with value `10.0f`
  (matches shipping slider, so the failure is at RUNTIME not at
  compile time — F10-style proper red). The slider call in
  `settings_editor_panel.cpp:516` refactored to consume the constant
  so the fix has one home.
- `SafeModeStrobeSliderMaxEqualsWcagCeiling_F11` — asserts the
  constant equals `WCAG_MAX_STROBE_HZ`. Red output: "10 vs 3".
- `SafeModeStrobeSliderMaxIs3Hz_F11` — belt-and-braces assertion that
  the constant equals `3.0f` literal. Red output: "10 vs 3". This
  second pin guards against a hypothetical future refactor that
  re-bases `WCAG_MAX_STROBE_HZ` away from 3.0 — if that ever happens
  the test surfaces and both pins get re-reviewed together rather
  than silently realigned.

**Green commit `5d52006`** — one-line change in
`settings_editor_panel.h`:

```
- static constexpr float SAFE_MODE_STROBE_HZ_SLIDER_MAX = 10.0f;
+ static constexpr float SAFE_MODE_STROBE_HZ_SLIDER_MAX = WCAG_MAX_STROBE_HZ;
```

Plus a `#include "accessibility/photosensitive_safety.h"` in the
panel header so the constexpr can reference the WCAG constant
directly. One source of truth for the WCAG ceiling across the panel
and the runtime clamp — no way for the two to drift.

**No Settings schema change.** `validate()` still clamps persisted
`maxStrobeHz` to `[0, 30]` (F8) — that's the reasonable-value fence
for the underlying data structure. F11 closes the narrower
"what can the safe-mode-enabled user move the slider to" gap, which
is strictly tighter. If a caller really wants to author a strobe at
4 Hz (e.g. an editor-time test fixture), they still can via the
JSON path; the F11 contract is that the safe-mode UI does not offer
them the loaded gun.

**Test suite: 2793 / 2793 passing** (1 pre-existing skip
`MeshBoundsTest.UploadComputesLocalBounds`, unchanged; 2 new tests
vs. F10's baseline of 2791).

**Files changed (green):** `engine/editor/panels/settings_editor_panel.h`
(+3 / -1 — include the photosensitive-safety header and swap the
constant's initialiser to `WCAG_MAX_STROBE_HZ`).

**Net: +3 / -1 lines in one header. One accessibility lie closed —
the UI now shows only values the runtime honours.**

**Slice 1 complete.** F1–F11 all shipped. Foundations are in place:
F1–F3 (component / serializer plumbing), F4–F6 (input-validation
perimeter), F7–F8 (settings clamp policy), F9 (Logger
thread-safety), F10 (SystemRegistry partial-init rollback), F11
(accessibility UI honesty). **Next in Phase 10.9: Slice 2 — P1…P10
"Phase 10.7 completion"** (gain-chain ducking application, subtitle
caption wiring, HRTF dataset surface). Begin when Slice 1 has
settled.

### 2026-04-24 Phase 10.9 — Slice 1 F10: `SystemRegistry` partial-init cleanup

Tenth Slice 1 item. Same red / green / doc discipline as F1–F9. Direct
response to the partial-init-leak finding: `SystemRegistry::initializeAll`
returned false on the first `system->initialize()` failure but left every
already-initialized system still holding its engine-owned resources (GL
handles, OpenAL sources, Jolt bodies, etc.). `~SystemRegistry` does not
call `shutdown()`, and `shutdownAll()` early-returns on `!m_initialized`
(which stays false after a failed init) — so the 0..N-1 prefix was
orphaned until process exit, with its destructor-only cleanup running
during `~Engine` after the Renderer / Window / GL context were already
gone (AUDIT.md §H17 territory).

**Red commit `bd6ebe8`** — five new tests in
`tests/test_system_registry.cpp`:

- `InitializeAllShutsDownPrefixInReverseOnFailure_F10` — A, B, C
  registered; B's `initialize()` returns false. Asserts the call log is
  `A::init, B::init, A::shutdown`. Pre-F10 the log stops after
  `B::init` — A never gets its `shutdown()`.
- `InitializeAllShutsDownEveryPrecedingOnFailure_F10` — five-system
  fixture (A, B, C, D, E) with D failing. Asserts all three of C, B, A
  get `shutdown()` in reverse, and E is never touched.
- `InitializeAllFailureOnFirstSystemShutsDownNothing_F10` — edge case:
  the very first system fails. There is no prefix to clean up; call log
  is just `A::init`. Passes on shipping code (nothing to break) and
  pins the invariant for F10.
- `InitializeAllFailureDeactivatesPrefix_F10` — after rollback the
  previously-initialized systems must not still report `isActive()`.
  Without the fix a later `updateAll()` would tick subsystems whose
  resources have been released.
- `InitializeAllFailureLeavesRegistryReInitable_F10` — `m_initialized`
  stays false (so `shutdownAll()` is a no-op), and `clear()` runs
  destructors exactly once. No double-destruction.

Three of the five tests fail on shipping code (the prefix-rollback
invariants). The other two — first-system-failure and re-initable —
pass as-is and serve as regression pins.

**Green commit `840c651`** — 19 lines in
`engine/core/system_registry.cpp`, no header change:

- `initializeAll()` tracks a local `initializedCount` of systems that
  cleanly returned true from `initialize()`.
- On failure, a reverse loop walks
  `[0, initializedCount)` and calls `shutdown()` + `setActive(false)`
  on each before returning false.
- System N itself gets no `shutdown()` — its `initialize()` returned
  false, meaning the resource contract was never established. This
  matches the existing single-system convention (initialize-failed ⇒
  no paired shutdown) so individual subsystems don't need to be
  defensive against shutdown-without-successful-init.
- Each rollback step logs `SystemRegistry: rolling back 'Name'` so
  boot-time failures produce a legible audit trail rather than a
  silent false return.

`m_initialized` stays false on the failure path, so a subsequent
`shutdownAll()` remains a clean no-op (idempotency preserved) and
`clear()` continues to run destructors exactly once.

**Test suite: 2791 / 2791 passing** (1 pre-existing skip
`MeshBoundsTest.UploadComputesLocalBounds`, unchanged; 5 new tests
vs. F9's baseline of 2786).

**Files changed (green):** `engine/core/system_registry.cpp`
(+19 / -0 — `initializedCount` counter + reverse rollback loop +
comments pinning the F10 contract and the "system N gets no shutdown"
boundary). Header unchanged; the fix is internal to the existing
`bool initializeAll(Engine&)` signature.

**Net: +19 / -0 lines in one file. One resource leak closed,
destructor-only cleanup converted into explicit rollback.**

**Next in Slice 1:** **F11** — "Max strobe Hz" slider honesty at
`settings_editor_panel.cpp:516`: drop slider max to WCAG 2.2 SC 2.3.1's
3 Hz ceiling (or render a helper text exposing the cap). The current
0..10 Hz slider persists values the F5 runtime clamp silently discards,
lying to the people with low vision it is supposed to serve.

### 2026-04-24 Phase 10.9 — Slice 1 F9: `Logger` thread-safety

Ninth Slice 1 item. Same red / green / doc discipline as F1–F8. Direct
response to the Logger-race finding: `AsyncTextureLoader` already logs
from a worker thread alongside main-thread log calls, and
`Logger::log()` mutates two pieces of shared state without any
synchronisation — `s_entries` (a `std::deque<LogEntry>` ring buffer)
and `s_logFile` (an `ofstream`). Concurrent `deque::push_back` /
`pop_front` is UB by the standard (can crash, drop entries, or corrupt
iterators); concurrent ofstream writes can tear a formatted line
mid-character. Neither is hypothetical — the new RED tests reproduce a
deterministic `SIGSEGV` inside `Logger::log` on the unfixed code.

**Red commit `a113e32`** — two new tests in `tests/test_logger.cpp`:

- `ConcurrentLoggingPreservesAllEntries_F9` — 8 threads × 100
  `Logger::info` calls (800 total, under `MAX_ENTRIES = 1000`), all
  released from a spin-wait to maximise overlap. Asserts
  `Logger::getEntries().size() == 800`. Shipping code SEGVs inside
  `deque::push_back` on most runs.
- `ConcurrentLoggingRespectsRingBufferCap_F9` — 8 threads × 500
  `Logger::info` calls (4000 total, overflows `MAX_ENTRIES`). Asserts
  the buffer keeps exactly `1000`. Stresses the
  `pop_front` + `push_back` trim path, which is the race window that
  corrupts the deque's internal pointers. Also SEGVs on shipping
  code.

**Green commit `87818fa`** — one private static `std::mutex` in
`logger.cpp` (`s_logMutex`) plus a `std::lock_guard` in every
function that touches the shared state:

1. `Logger::log()` — lock after the early level-filter return (so
   filtered messages stay lock-free) and before any console / file /
   deque writes. The single lock covers all three pieces of shared
   state in one critical section, because `std::cerr` / `std::cout`
   formatted writes are themselves not atomic against each other and
   torn lines would defeat half the point of having a logger.
2. `Logger::clearEntries()` — lock around the `s_entries.clear()`.
3. `Logger::getEntries()` — **API change.** Now returns
   `std::deque<LogEntry>` **by value**, not `const std::deque&`. The
   old reference-returning signature was racy by construction: the
   editor console panel reads on the main thread while the worker
   logs, and no amount of internal locking could make an
   externally-held reference safe. Under the lock, `getEntries()`
   copies the deque and returns the snapshot; callers iterate the
   snapshot with no thread-safety concern. Both existing call sites
   in `editor.cpp` already iterate the whole deque for a per-frame
   debug panel, so per-frame copy of ~1000 small entries (`LogLevel`
   + `std::string`) is trivial.

`openLogFile` / `closeLogFile` deliberately left unlocked —
single-threaded startup / shutdown lifecycle calls, no F9 race
lives there. Lock scope was kept minimal (log()'s early-out for
level-filtered messages stays lock-free) so the common case of
trace/debug messages in a release build pays zero synchronisation
cost.

Both F9 RED tests now pass. Full suite green, zero regressions.

**Test suite: 2785 / 2785 passing** (1 pre-existing skip
`MeshBoundsTest.UploadComputesLocalBounds`, unchanged; 2 new tests
vs. F8's baseline of 2783).

**Files changed (green):** `engine/core/logger.h` (+3 / -1 — return
type change + doc block referencing F9); `engine/core/logger.cpp`
(+16 / -2 — `<mutex>` include, `s_logMutex`, three `lock_guard`s,
and the comment that pins the shared-state inventory).

**Net: +19 / -3 lines across two files. One UB race closed.**

**Next in Slice 1:** **F10** — `SystemRegistry::initializeAll`
partial-init cleanup (reverse-shutdown the 0..N-1 prefix on failure
of system N; current behaviour leaks GL/AL/Jolt resources through
destructor-only cleanup).

### 2026-04-23 Phase 10.9 — Slice 1 F8: `SettingsEditor::mutate` validate-before-push

Eighth Slice 1 item. Same red / green / doc discipline as F1–F7. Direct
response to the runtime-UI-bypasses-persistence-policy finding: every
ImGui slider wrapped in `m_editor->mutate(...)` was writing raw values
straight into `m_pending` and pushing through the apply sinks without
running the same `validate()` chain that `Settings::fromJson` uses on
load. Live previews could therefore drive subsystems into states the
persistence layer would have rejected.

**Red commit `357f8a9`** — three tests in `tests/test_settings.cpp`
pin the clamp contract on `SettingsEditor::mutate`:

- `MutateClampsAudioBusGainBeforePushingToSink_F8` — sets
  `busGains[0] = 2.5f` through `mutate()` with an audio sink attached;
  asserts both `editor.pending().audio.busGains[0]` and the sink
  received `1.0f` (the `[0.0, 1.0]` policy). Pre-F8 the `AudioMixer`
  saw raw `2.5` — clipping every sample.
- `MutateClampsRenderScaleBeforePushingToSink_F8` — sets
  `renderScale = 3.5f`; asserts pending reflects `2.0f` (the
  `[0.25, 2.0]` GPU-budget cap).
- `MutateClampsStrobeHzBeforePushingToSink_F8` — sets
  `maxStrobeHz = 120.0f`; asserts pending reflects `30.0f` (the
  persisted ceiling; runtime further clamps to `3 Hz` via
  `clampStrobeHz` when photosensitive safety is enabled — F5 of
  this slice).

All three FAILED against shipping code: raw slider values survived
`mutate()` and reached the sinks unchanged.

**Green commit `92af103`** — two changes, one contract:

1. `validate(Settings&)` lifted from the anonymous namespace in
   `engine/core/settings.cpp` into the `Vestige` namespace, with a
   new declaration in `engine/core/settings.h`. Validation helpers
   (`clamp01`, `isValidScalePreset`, `isValidSubtitleSize`,
   `isValidColorVisionFilter`) stay in the anonymous namespace —
   they're `validate()`'s implementation detail, not part of the
   contract.
2. `SettingsEditor::mutate` now calls `validate(m_pending)` between
   the mutator invocation and `pushPendingToSinks()`. `Settings::fromJson`'s
   existing call to `validate()` on load is unchanged; F8 is the
   symmetric wire-up on the runtime side so live and persisted
   state can never disagree about what the policy is.

All three red tests go green. `pending()` now reflects the clamped
value in every case, and the sinks receive the clamped value.

**Test suite: 2783 / 2783 passing** (1 pre-existing skip
`MeshBoundsTest.UploadComputesLocalBounds`, unchanged).

**Files changed (green):** `engine/core/settings.h` (+13 lines — public
declaration + doc block); `engine/core/settings.cpp` (+/- 3 lines —
move the anon-namespace closer up so `validate()` is at namespace
scope); `engine/core/settings_editor.cpp` (+6 lines — the
`validate(m_pending)` call plus explanatory comment citing the three
clamp classes it covers).

**Net: +22 / -3 lines across three files. One bypass closed.**

**Next in Slice 1:** **F9** — `Logger` thread-safety (`std::mutex`
around `s_logFile` / `s_entries`; `AsyncTextureLoader` already logs
from a worker thread → live race on the log file `ofstream` and the
in-memory entry deque).

### 2026-04-23 Phase 10.9 — Slice 1 F7: atomic-write unification

Seventh Slice 1 item. Same red / green / doc discipline as F1–F6.
Direct response to the duplicated-persistence finding from the second
/indie-review sweep: five save paths existed, only one (`AtomicWrite::
writeFile`) did the full POSIX-safe dance, and the other four each
skipped different steps of it.

**Red commit `26e5e62`** — `tests/test_atomic_write_routing.cpp` pins
the atomic-write-helper routing via the `PrefabSystem::savePrefab`
surface (the narrowest hole — direct `std::ofstream`-to-target, with no
`.tmp` step at all):

- `POSIXRename_PrefabSaveClearsStaleTmpSidecar_Rule3` — plants a stale
  `TestPrefab.json.tmp` next to the target, invokes `savePrefab`, and
  asserts (a) the target was written and (b) the stale `.tmp` is gone.
  Pre-F7 the direct write never opens the `.tmp`, so the stale sidecar
  from a prior crashed save survives indefinitely; post-F7 the helper
  overwrites the `.tmp` in its write step then renames it away.
- `POSIXRename_PrefabSaveLeavesNoTmpArtifact` — companion check that a
  fresh save leaves no `.tmp` residue (rename step completed).

Test names cite POSIX `rename(2)` atomicity and CLAUDE.md Rule 3
("Reuse before rewriting"). Ran against shipping code: first test
FAILED (stale `.tmp` survived); second PASSED (no `.tmp` ever
created). Red behaves exactly as the `ofstream`-direct model predicts.

**Green commit `ea1e133`** — routes every persistence path through
`engine/utils/atomic_write.cpp`, deleting the duplicates in place:

- `engine/editor/scene_serializer.cpp` — the 50-line
  `atomicWriteFile` static that ran tmp+rename *without* `fsync(file)`
  or `fsync(dir)` is deleted. Both scene-save call sites now invoke
  `AtomicWrite::writeFile`; errors surface the `Status` via
  `describe()` in the existing error-message string.
- `engine/editor/prefab_system.cpp` — `savePrefab` goes from a
  truncate-in-place `std::ofstream` to one `AtomicWrite::writeFile`
  call. Prefab library is now durable; stale `.tmp` sidecars get
  reaped on next save.
- `engine/core/window.cpp` — `saveWindowState` was a best-effort
  `ofstream` that silently ignored write errors. Still best-effort
  (window layout is UX convenience), but now logs a warning on failure
  and the half-write window is closed by `rename(2)` atomicity.
- `engine/editor/file_menu.cpp` — `performAutoSave`'s manual
  tmp+rename (50 lines, no `fsync`) collapses to one
  `AtomicWrite::writeFile`. The `.path` breadcrumb sidecar that records
  the original scene path also routes through the helper, so recovery
  state survives the same crash-window as the autosave itself.
- `engine/environment/terrain.cpp` — `saveHeightmap` and `saveSplatmap`
  were raw binary `std::ofstream` writes. Converted to `string_view`
  payloads over the float / vec4 grids (binary-safe — `string_view`
  may hold NULs) + `AtomicWrite::writeFile`. Scene autosave's terrain
  sidecars now share the atomicity guarantee of the `.scene` file.

Net: 134 lines deleted, 62 added (-72 net) in `engine/`. Five
durability bugs closed by removing four copies of a contract the
codebase already had one correct implementation of. All 2781 unit
tests pass (1 pre-existing `MeshBoundsTest.UploadComputesLocalBounds`
skip unchanged).

**Doc commit** — this CHANGELOG entry, ROADMAP F7 tick, VERSION bump
`0.1.9` → `0.1.10`.

**Next in Slice 1**: F8 — `SettingsEditor::mutate` validate-before-push
(one-line `validate(m_pending)` before `pushPendingToSinks()` so the
runtime-UI slider path stops bypassing every clamp policy).

### 2026-04-23 Phase 10.9 — Slice 1 F6: OBJ negative-index support + 1 MiB per-line cap

Sixth Slice 1 item. Same red / green / doc discipline as F1–F5.

**Red commit `371c8bc`** — added three spec-tagged tests to
`tests/test_obj_loader.cpp` pinning the Wavefront OBJ spec Appendix B
negative-index rule ("-1 refers to the most recent vertex") and a
CWE-400 per-line read cap:

- `OBJSpec_AppendixB_NegativeIndicesResolveRelativeToCurrentListEnd` —
  `f -3 -2 -1` after three `v` lines must resolve to v#1 / v#2 / v#3.
  The pre-F6 parser ran `stoi("-1") - 1 = -2`, tripped the
  `key.posIndex >= 0` guard, and silently emitted three vertices at the
  origin — a valid-looking triangle with all corners collapsed.
- `OBJSpec_AppendixB_NegativeIndicesAreRelativeAtParseTime` — negative
  indices must resolve against the list size at the face's parse point,
  not the file's final size. Interleaved `v` + `f` blocks would be
  mis-resolved otherwise.
- `CWE_400_OverLongSingleLineIsRejected` — a file whose first line is a
  1.5 MiB comment must be rejected, not read into an unbounded
  `std::string`. Pre-F6 `std::getline` happily allocated whatever the
  line was.

**Green commit `f6c2375`** — two targeted changes in
`engine/utils/obj_loader.cpp`:

- `resolveObjIndex(const std::string& s, size_t listSize)` replaces the
  old `safeStoi`. Positive → `raw - 1`; negative → `listSize + raw`
  (e.g. -1 → last, -2 → second-last); zero/malformed → -1 (invalid).
  `parseFaceVertex` now takes the three list sizes so each slot
  (position / texcoord / normal) is resolved against its own list.
- `readBoundedLine` replaces `std::getline` with a per-char reader
  capped at `kMaxLineBytes = 1 MiB` (= 1048576 bytes). Over-limit
  returns `LineStatus::TooLong`; the parser logs `"OBJ line N exceeds
  1048576-byte cap"`, clears the output buffers, and returns false.
  The cap bounds worst-case memory growth without touching the legal
  256 MiB overall file-size guard.

**Full suite:** 2778/2779 pass (1 pre-existing skip —
`MeshBoundsTest.UploadComputesLocalBounds`). All 15 ObjLoaderTest cases
pass (12 pre-existing + 3 new).

### 2026-04-23 Phase 10.9 — Slice 1 F5: `clampStrobeHz` hard-caps at WCAG 3 Hz

Fifth Slice 1 item. Same red / green / doc discipline as F1–F4.

**Red commit `559b4bd`** — added four tests to
`tests/test_photosensitive_safety.cpp` (`PhotosensitiveSafety.WCAG_2_3_1_StrobeHz*`)
pinning the WCAG 2.2 SC 2.3.1 3 Hz ceiling as a hard cap on top of any
caller-supplied `PhotosensitiveLimits::maxStrobeHz`. One test failed
against the pre-F5 implementation:

- `StrobeHzHardCapsEvenWhenLimitsRelaxed` — with a mis-tuned
  `PhotosensitiveLimits{.maxStrobeHz = 29.0f}`, `clampStrobeHz(10.0f,
  true)` returned `10.0` (the caller's cap of 29 never pulled it down),
  and `clampStrobeHz(29.0f, true)` returned `29.0`. A 29 Hz strobe
  shipping to a user with safe mode *enabled* violates the whole point
  of photosensitivity safe mode.

The other three tests (`StrobeHzBelowWCAGCeilingStillPassesThrough`,
`StrobeHzTighterCallerCapStillWins`, `StrobeHzHardCapDoesNotApplyWhenDisabled`)
passed against the pre-F5 implementation but are load-bearing
regressions against obvious over-corrections — e.g. implementing the
hard-cap as a global `clamp(x, 0, 3)` would regress the
disabled-is-identity contract from F4.

**Green commit `778fb29`** — published
`WCAG_MAX_STROBE_HZ = 3.0f` as a module-level `inline constexpr` in
`engine/accessibility/photosensitive_safety.h` and applied it inside the
enabled-path arm of `clampStrobeHz`:

```cpp
const float cap = std::min(limits.maxStrobeHz, WCAG_MAX_STROBE_HZ);
return std::min(safe, cap);
```

Semantics:

- **Caller tighter than WCAG** (e.g. `maxStrobeHz = 0.5f` for a horror
  beat) — caller still wins. Safe mode is a one-way tightening; user
  intent to restrict further must not be overridden by a WCAG *floor*
  that doesn't exist.
- **Caller looser than WCAG** (e.g. `maxStrobeHz = 29.0f` from a
  mis-tuned accessibility config or an untrusted mod) — WCAG wins. The
  user's safe-mode toggle is not defeated by config drift.
- **Safe mode disabled** — unchanged. F4's identity contract still
  dominates; a 60 Hz flicker round-trips unmodified because the user
  has explicitly opted out.

After green, re-added `StrobeHzConstantIsThreeHz` to pin the exact
`3.0f` value so a future refactor cannot "round it up to 4 Hz" without
tripping a test. Header docstring on `clampStrobeHz` now names the
hard-cap rule alongside the existing cap/scale semantics.

**Full suite:** 2775/2776 pass (1 pre-existing skip —
`MeshBoundsTest.UploadComputesLocalBounds`). All 31 PhotosensitiveSafety
tests pass.

### 2026-04-23 Phase 10.9 — Slice 1 F4: photosensitive clamp helpers sanitise NaN / ±inf / negatives

Fourth Slice 1 item. Same red / green / doc discipline as F1–F3.

**Red commit `c7023ae`** — added 13 WCAG-tagged tests to
`tests/test_photosensitive_safety.cpp` (`PhotosensitiveSafety.WCAG_2_3_1_*`)
asserting all four helpers (`clampFlashAlpha`, `clampShakeAmplitude`,
`clampStrobeHz`, `limitBloomIntensity`) sanitise NaN / +inf / -inf /
negative inputs to `0.0f` in *both* enabled and disabled paths. Tests
authored from WCAG 2.2 SC 2.3.1 ("Three Flashes or Below Threshold") and
ROADMAP Phase 10.9 Slice 1 F4 — the photosensitive guarantee must not
depend on whether the user has toggled safe mode. 12 of 13 failed
against the pre-F4 implementation:

- Disabled path was a bare `return x;` — all four helpers leaked NaN /
  ±inf / negative values straight through.
- Enabled min-style helpers (flash, strobe): libstdc++ propagates
  `std::min(NaN, cap) = NaN`; `-inf` passes through as `min(-inf, cap) =
  -inf`; `inf` collapses to the cap (`0.25` / `2.0` Hz) and silently
  hides the upstream bug rather than reporting it.
- Enabled scale-style helpers (shake, bloom): `NaN * scale = NaN`,
  `inf * scale = inf`, `-5 * 0.25 = -1.25` — the renderer would have
  received a negative / infinite / NaN brightness multiplier.

The 13th test (`WCAG_2_3_1_DisabledPreservesFinitePositives`) passed at
red and pins the disabled-path pass-through for finite non-negatives, so
a future refactor cannot regress the disabled path into a global ceiling
while "fixing" sanitisation.

**Green commit `50aa1bc`** — factored a private
`sanitiseNonNegative(x)` helper in `photosensitive_safety.cpp`
(non-finite → 0, negative → 0, else x) and applied it at the top of all
four clamp helpers before the enabled/disabled branch runs. Header
docstrings updated to name the sanitisation contract alongside the
existing cap/scale semantics. All 26 `PhotosensitiveSafety.*` tests now
pass; full suite **2771/2771** (1 pre-existing skip, unrelated).

**Effect on shipping behaviour.** A buggy upstream producing NaN / ±inf
/ negative values — e.g. a physics subsystem integrating a divide-by-
zero into shake amplitude, or a custom post-process supplying
`intensity = -1.0f` by mistake — can no longer paint an uncontrolled
brightness on the framebuffer. Well-formed finite non-negative upstream
code is unchanged in both enabled and disabled paths. No ABI change
(pure policy refinement inside the existing free functions).

**Why WCAG 2.3.1 requires sanitisation on both paths.** The safe-mode
toggle is a user preference for *additional* restriction, not an opt-in
to sanitisation. SC 2.3.1 is a conformance gate on the content itself,
and the renderer cannot reason about what a NaN pixel will decode to
after blending/tonemap — so a non-finite value must never reach it,
regardless of the user's safe-mode state.

### 2026-04-23 Phase 10.9 — Slice 1 F3: ComponentSerializerRegistry

Third Slice 1 item. Follows the same red / green / doc discipline
as F1 and F2.

**Red commit `4056ce0`** — added `tests/test_entity_serializer_registry.cpp`
with four spec tests authored from ROADMAP Phase 10.9 Slice 1 F3
and the `AudioSourceComponent::bus` docstring at
`audio_source_component.h:35-49` (which references the Phase 10.7
slice A1 mixer-bus design). The focused test —
`AudioSourceBusRoundTrips_Phase10_7_A1` — exercises the latent
bug: a Music-bus scene entity saved to JSON deserialises as a
Sfx-bus default because the entity serializer's fixed 7-entry
allowlist (MeshRenderer, DirectionalLight, PointLight, SpotLight,
EmissiveLight, ParticleEmitter, WaterSurface) silently drops every
other component type on save. All four tests failed against the
pre-fix serializer.

**Green commit `f640d1c`** — introduced
`engine/utils/component_serializer_registry.{h,cpp}`. The registry
holds `{typeName, trySerialize, deserialize}` tuples; each
concrete type registers itself via `ensureBuiltinsRegistered()` on
first use. `serializeEntity` now walks the registry once and
serialises every component the entity owns; `deserializeEntity`
dispatches each JSON key to the matching entry (unknown keys log a
warning rather than silently dropping).

Registered built-ins (8 types):
- MeshRenderer, DirectionalLight, PointLight, SpotLight,
  EmissiveLight, ParticleEmitter, WaterSurface (pre-F3 allowlist,
  behaviour-preserved)
- AudioSource (NEW) — every user-editable field now round-trips:
  clipPath, volume, bus (enum ↔ string), pitch, minDistance,
  maxDistance, rolloffFactor, attenuationModel (enum ↔ string),
  velocity, occlusionMaterial (enum ↔ string), occlusionFraction,
  loop, autoPlay, spatial. Absent fields hydrate to the
  Phase 10.7-documented defaults (e.g. `bus` → `Sfx`, matching the
  pre-A1 implicit routing per `audio_source_component.h:44-48`).

All four Red-commit tests now pass. Full suite: 2757/2758 (1
pre-existing skip, unrelated).

**Effect on shipping behaviour.** Scene save / load and prefab
instantiation now preserve `AudioSourceComponent` fields across
JSON round-trips; previously every AudioSource on a saved scene
was dropped and re-instantiated from defaults when the scene
loaded. No other serialised behaviour changes — the seven pre-F3
types serialise identically.

**CameraMode persistence hook.** The registry is also the Phase 10.8
CM* / Slice 10 hook for `CameraComponent` / `CameraMode` serialisation:
adding one more registration call adds camera persistence with no
core-file edits. Deferred to the slice that introduces the
serialisable fields.

**F1 checkbox housekeeping.** Ticked the Phase 10.9 Slice 1 F1
checkbox in ROADMAP.md — F1 actually shipped under commits
`7b9f116` (red) / `5572aa5` (green) / `4641124` (nit) on 2026-04-23,
but the checkbox was never flipped. Retroactive correction so the
ROADMAP matches the git history.

### 2026-04-23 Phase 10.9 — Slice 1 F2: Component::clone() pure-virtual + ClothComponent backfill

Second Slice 1 item. Follows the same red / green / reviewer
discipline as F1.

**Red commit `f911aa5`** — added `tests/test_component_clone.cpp`
enumerating every concrete default-constructible `Component`
subclass (22 cases) and asserting `clone()` returns a non-null
instance of the expected dynamic type. The test is authored from
the `Component::clone()` header docstring + ROADMAP Phase 10.9
Slice 1 F2, not from the current code. 21 of 22 cases passed
immediately; `ClothComponent` failed because it inherited the
base's nullptr-returning `clone()` default, which
`Entity::clone()` silently dropped — i.e. copying any entity
carrying a `ClothComponent` (via `Scene::duplicateEntity` or the
editor duplicate action) lost the cloth with no error path.

**Green commit `75b64a3`** — promoted `Component::clone()` to pure
virtual so the compiler enforces the deep-copy contract on every
future subclass. Added `ClothComponent::clone()` following the
same shape as `WaterSurfaceComponent` / `GPUParticleEmitter`:
clones config + backend policy + shader path + material + preset
+ enabled flag, and leaves `initialize()` to rebuild the solver
backend + `DynamicMesh` on the clone (the live solver state owns
non-copyable GPU buffers on one path and trivially rebuildable
CPU arrays on the other, so a live-state copy is not meaningful).
Dropped the now-dead `if (cloned)` guard in `Entity::clone()` per
CLAUDE.md's "no error paths for scenarios that can't happen".
Added trivial `clone()` overrides to the `TestComponent` /
`OtherComponent` stubs in `tests/test_entity.cpp` so they remain
instantiable under the pure-virtual base. All 22 ComponentClone
tests pass; full suite: 2754/2754 (1 pre-existing skip).

**Serializer allowlist audit (F2 side task).** While auditing
`clone()` coverage, surveyed the allowlist in
`engine/utils/entity_serializer.cpp` — it covers seven component
types (MeshRenderer, DirectionalLight, PointLight, SpotLight,
EmissiveLight, ParticleEmitter, WaterSurface). All other
concrete component subclasses — including AudioSourceComponent,
CameraComponent, Camera2DComponent, SpriteComponent,
TilemapComponent, Collider2DComponent, RigidBody2DComponent,
CharacterController2DComponent, PressurePlateComponent,
InteractableComponent, GPUParticleEmitter, ClothComponent,
BreakableComponent, RigidBody, NavAgentComponent, SkeletonAnimator,
FacialAnimator, LipSyncPlayer, TweenManager, and the forthcoming
CameraMode subclasses — are silently dropped when an entity
tree is serialised to a prefab or scene JSON. This is the exact
latent-data-loss shape Slice 1 F3
(`ComponentSerializerRegistry`) is slated to fix; captured here
so F3 lands with a concrete coverage list rather than rediscovering
the gap.

**Effect on shipping behaviour.** Entity duplication (editor
"Duplicate", `Scene::duplicateEntity`, and the prefab
instantiation path that calls `Entity::clone()`) now carries
`ClothComponent` into the copy. No other behaviour change —
every other concrete subclass already had a working `clone()`,
so their entities already duplicated correctly.

### 2026-04-23 Phase 10.9 — Slice 1 F1: caption-path double-concat fix

First ship of Phase 10.9 (post-ultrareview remediation) per the
red/green + independent-reviewer process discipline established
at phase open.

**Red commit `7b9f116`** — extracted the pre-fix join at
`engine.cpp:412` (`m_assetPath + "assets/captions.json"`) verbatim
into a new `engine/core/engine_paths.{h,cpp}` choke-point so the
pre-fix behaviour could be unit-tested in isolation. Added four
spec-driven tests in `tests/test_engine_paths.cpp` authored from
`PHASE10_7_DESIGN.md` §4.2 ("the caption map lives at
`<assetPath>/captions.json`") and the existing engine convention
of `<assetPath>/<sub>` used throughout engine.cpp for fonts,
scenes, shaders. All four tests failed against the extracted
verbatim bug — evidence the tests were capable of failing.

**Green commit `5572aa5`** — fixed the helper to
`stripTrailingSlash(assetPath) + "/captions.json"`, with a
bare-filename short-circuit for empty asset roots. All four tests
pass. Full suite: 2731/2732 (1 pre-existing skip).

**Reviewer pass** — independent subagent given only the two diffs
+ the design-doc clause, no session context. Returned "Accept
with nit": judged the fix correct, judged the red commit
genuinely failing (not a fake red/green), judged the tests
spec-anchored rather than code-mirroring, and judged the helper
extraction justified for its unit-test surface. Nit: document
that `stripTrailingSlash` is POSIX-separator-only because the
fragments we append are also `/`-rooted; addressed in a follow-up
nit commit.

**Effect on shipping behaviour.** `Engine::initialize` now loads
`<assetPath>/captions.json` as PHASE10_7_DESIGN.md §4.2 specified,
rather than `<assetPath>assets/captions.json`. Projects that ship
caption maps will see their captions fire when clips play (once
Slice 2 P4 wires the auto-enqueue call path — today no
`playSound*` overload invokes `CaptionMap::enqueueFor`). Projects
shipping no captions are unchanged — the file is optional; the
loader treats absent as empty.

### 2026-04-23 ROADMAP: Phase 10.9 post-ultrareview remediation phase

Added Phase 10.9 (Post-Ultrareview Remediation) between Phase 10.8
and Phase 11A as the single source of truth for all follow-up work
from the 2026-04-23 independent multi-agent code review.

The review ran fourteen independent reviewer agents in parallel,
each scoped to one subsystem (`audio`, `accessibility`, `animation`,
`core`, `editor`, `environment`, `input`, `physics`, `renderer`,
`resource`, `scene`, `systems`, `ui`, `utils`). Each reviewer saw
only design docs + source — never the test files. This deliberately
broke the "self-marking homework" loop where tests encode what the
code does rather than what the design doc says.

The sweep surfaced 14 CRITICAL and ~47 HIGH findings. Five of the
CRITICAL findings were Phase 10.7 features that passed every test
we wrote but shipped a subset of the design doc — the tests
verified the implementation, not the spec.

Phase 10.9 is organised into 13 slices ordered by dependency:

1. **Foundations** — the cheap, isolated fixes every later slice
   benefits from (caption-path typo, `Component::clone()` pure-
   virtual, serializer registry, clamp-helper NaN guards, WCAG
   hard-cap on strobe Hz, OBJ negative indices).
2. **Phase 10.7 completion** — finish the gain chain, subtitle
   wrap, caption auto-enqueue, voice eviction, ducking
   application, HRTF init order.
3. **Safety surfaces** — dangling active-camera, component
   mutation during update, UI hit-test recursion, keyboard nav,
   pressure-plate world-space query.
4. **Rendering correctness** — IBL ScopedForwardZ wrap (fixes
   silent IBL corruption tainting every PBR material since day
   one), GPU SH projection, shadow-pass state save/restore,
   blend/cull RAII, `GpuCuller` upload consolidation.
5. **Data / asset parsing robustness** — path-sandbox choke-point,
   tinygltf `FsCallbacks`, `.cube` loader hardening, OBJ MTL
   support, portable vertex-hash.
6. **Animation correctness** — skeleton DFS ordering, CUBICSPLINE
   quaternion double-cover, motion-matching frame-of-reference,
   IK pole-vector, inertialisation axis-angle stability.
7. **Physics determinism** (gates Phase 11A replay) — fixed-
   timestep fold for character + breakable, raycast filters,
   `sphereCast` API, rotation-lambda break force, character pair
   filter.
8. **Subsystem wiring / dead-code cleanup** — finish-or-delete
   for `AsyncTextureLoader`, `FileWatcher`, accessibility no-op
   toggles, screen-reader bridge, AudioSystem force-active,
   listener-sync order, mixer-snapshot pointer, buffer-cache
   eviction.
9. **Input spec-vs-code reconciliation** — scancode vs keycode
   (currently contradicts the design doc), serialization
   ownership, axis-binding device, conflict-filter scope,
   re-registration assertion.
10. **Environment / splines** — centripetal Catmull-Rom (research
    doc mandated but not implemented), arc-length spline
    evaluator (Phase 10.8 CM7 cinematic cam needs it), GPU
    foliage culling, chunk-bounds terrain query.
11. **Systems update-order mechanism** — `ISystem::getUpdateOrder`
    or coarse phase tags so registration-order stops being the
    implicit contract.
12. **Editor undo / hygiene** — fix the `IsItemDeactivatedAfterEdit`
    pattern that drops drag-release events, add undo brackets to
    five inspector types that currently bypass `CommandHistory`,
    atomic prefab writes, panel registry.
13. **Performance hygiene** — `TextRenderer` batching, sprite /
    physics-2D per-frame allocations, foliage buffer grow-in-
    place, event-bus reentrancy sentinel.

Three items originally inside Phase 10.8 — `sphereCast`, centripetal
Catmull-Rom, arc-length spline — moved to Phase 10.9 Slices 7 + 10
and cross-referenced from Phase 10.8's header note. Reason: they
turned out to be more general primitives than a single-consumer
Phase 10.8 slice, and they need to land with their own test
coverage before Phase 10.8 CM4 / CM7 consume them.

Process discipline for this phase: every slice ships failing
design-doc-first regression tests as a "red" commit, then the fix
as a "green" commit — evidence that the test could have failed.
Each slice also triggers an independent-reviewer subagent pass
before ship, matching the pattern the ultrareview established.

No code changed in this commit; ROADMAP.md + CHANGELOG.md only.

### 2026-04-23 Phase 10.8 — Slice CM1: CameraMode base types

First slice of Phase 10.8 per the approved
`docs/phases/phase_10_8_camera_modes_design.md` — pure interface, no
concrete modes yet (those are CM2–CM7).

Added:

- `engine/scene/camera_mode.h` — `CameraModeType` enum,
  `CameraViewOutput` POD, `CameraInputs` per-frame context,
  abstract `CameraMode : public Component` base class.
- `engine/scene/camera_mode.cpp` — `blendCameraView(from, to, t)`
  transition-lerp primitive (linear mix on position / FOV / ortho
  / near / far, slerp on orientation, discrete snap at `t = 0.5`
  for projection type; `t` clamped to [0, 1]). Drives the 1st↔3rd
  toggle lerp per design §4.5.
- `tests/test_camera_mode.cpp` — 9 tests covering
  `CameraViewOutput` equality, `blendCameraView` endpoints /
  midpoint interpolation / orientation slerp / projection snap /
  `t` clamping, and a minimal `StubCameraMode` subclass proving
  the base-class clone contract compiles.

Design decisions landed in code:

- **Architecture M3** (ECS activation + blend utility) — `CameraMode`
  inherits `Component`, attaches per-entity. No priority queue; the
  scene's existing `setActiveCamera` pointer stays the single
  selector.
- **FOV authority F1** — `CameraViewOutput.fov` is the authoritative
  field each mode writes; `CameraComponent.fov` becomes display-only
  once CM2 ships.
- **Shake-composition contract (§4.6)** — pre-wired. `computeOutput`
  is a pure function; Phase 11A's shake offset will be stored
  separately on `CameraComponent` and applied at render-matrix
  assembly, never mutating the authoritative state.

Tests: 2727 pass / 0 fail / 1 skip (pre-existing); build clean.
No behaviour change in the shipping engine — the new types have no
call sites yet. CM2 lights up the first consumer by extracting the
existing first-person driving code into `FirstPersonCameraMode`.

### 2026-04-23 ROADMAP: sync Open-Source Release section with actual launch state

The "Still pending before flipping public" checklist in the
Open-Source Release section was stale — every item on it was
completed at the 2026-04-15 launch, but the ROADMAP still read as
if the repo hadn't gone public yet. Replaced that list with the
actual launch note + the four items still genuinely open post-
launch, each with a `docs/PRE_OPEN_SOURCE_AUDIT.md` cross-reference:

- **Pending:** VestigeAssets visibility flip + CI default restore
  (blocked on `milnet01/VestigeAssets` going public at ~v1.0.0)
- **Pending:** Third-party clean-clone build validation (maintainer
  did the 2026-04-15 dry-run; first community PR closes this
  asynchronously)
- **Pending:** Biblical content migration to private `Tabernacle`
  repo (maintainer cross-machine sync; not blocking engine work)
- **Pending:** Trademark decision on the "Vestige" name (deferred
  until there's something worth protecting at scale)

Also added two ongoing-discipline bullets to Post-Release
Commitments (weekly triage, quarterly ROADMAP revisit), both
referenced from `docs/PRE_OPEN_SOURCE_AUDIT.md` §224-225. The
quarterly-revisit bullet calls out today's Phase 10/11/16
restructure as the canonical example of what that revisit should
catch early.

No code changed.

### 2026-04-23 ROADMAP: resolve consumer-before-system dependency inversions

Audited the ROADMAP for features scheduled before their underlying
systems and restructured to make every ordering dependency explicit.
No code changed; this is a planning document rewrite.

**Changes:**

- **New Phase 10.8 — Rendering & Camera Prerequisites.** Pulled
  Camera Modes, Decal System, and Post-Processing Effects Suite
  out of Phase 10's tail bullets into their own phase that gates
  Phase 11B. These three sections were Phase 10 bullets with no
  stated ordering relationship to Phase 11; Phase 11B combat, damage
  feedback, hit decals, and vehicle cameras all depend on them.
  Phase 10 now holds pointers to the moved sections.
- **Phase 11 split into 11A (infrastructure) + 11B (features).**
  Phase 11A contains the runtime subsystems every Phase 11B feature
  consumes: CameraShakeSystem (finally consumes the shipped
  `clampShakeAmplitude`), ScreenFlashSystem (finally consumes
  `clampFlashAlpha`), Save File Compression (zstd — shared with
  Phase 12 asset packaging), Replay Recording Infrastructure
  (recorder / player / `.vreplay` format / determinism contract,
  moved out of the original Phase 11 Replay section), Behavior
  Tree Runtime (moved from Phase 16), and AI Perception System
  (moved from Phase 16). Phase 11B retains the original gameplay
  features (combat, health, inventory, save/checkpoint, hazards,
  vehicle, horror action, replay features) with references updated
  to cite Phase 10.8 and Phase 11A by name.
- **Phase 16 — Behavior Trees + AI Perception stubbed to pointers
  into Phase 11A.** Both sections were load-bearing for Phase 11B
  enemy / traffic / opponent AI; scheduling them in Phase 16 was
  the single biggest consumer-before-system inversion in the
  roadmap.
- **Phase 12 — added explicit ffmpeg pipeline bullet** under Asset
  Pipeline. Previously the Phase 11 replay "Export to MP4 via
  ffmpeg" referenced a pipeline that existed nowhere on the roadmap.
- **Phase 13 — cross-reference notes on duplicate entries** (SSS,
  volumetric lighting). Clarifies that Phase 10 ships the basic
  implementation and Phase 13 is the upgrade path, so readers don't
  mistake the duplication for two separate origins.
- **Fixed factual error in Phase 11B Horror Action Polish.** The
  "Diegetic holographic UI" bullet claimed `UIElement::worldProjection`
  and `engine/ui/ui_in_world.{h,cpp}` already exist. They don't —
  `find` across the engine tree returns no matches. Replaced with
  an explicit "not yet shipped" world-space UI pathway bullet that
  must land before the diegetic-UI features that consume it.
- **Phase 11B Damage feedback, status effects, vehicle cameras**
  updated to cite Phase 10.8 PP / Decal / Camera Modes and Phase 11A
  shake / flash by name, so readers can see the dependency chain
  without reconstructing it.

**Why:** the user asked whether systems are in place before features
that require them. An audit of Phase 10 → Phase 24 surfaced several
inversions — behavior trees / AI perception scheduled in Phase 16
but consumed by Phase 11 AI; camera shake / flash clamp consumers
not scheduled anywhere after Phase 10.7 deferred them; zstd only
mentioned as a Phase 12 asset bullet but needed by Phase 11 save;
ffmpeg referenced by Phase 11 replay but scheduled nowhere. Each
would have surfaced at implementation time as scope creep; the
split makes them named infrastructure bullets with explicit
consumers and predecessors.

### 2026-04-23 Phase 10.7 — Slice A3: AudioPanel unification

Completes Slice A by removing the parallel mixer state in the
editor AudioPanel. Bus-gain sliders now route through
`SettingsEditor::mutate` so edits flow through the Settings
persistence layer and land in the engine-owned mixer via the
existing `AudioMixerApplySink`. Mute / solo / ducking stay
panel-local — they're editor-only affordances, not user
preferences.

**Panel wiring** (`engine/editor/panels/audio_panel.{h,cpp}`).
New `wireEngineMixer(AudioMixer* engine, SettingsEditor* editor)`
hook. Once wired:
- `mixer()` returns the engine mixer instead of the local
  fallback — reads always reflect the authoritative state.
- Bus-gain slider edits call `editor->mutate([idx, g](Settings& s)
  { s.audio.busGains[idx] = g; })` which triggers the existing
  audio apply-sink path.
- `computeEffectiveSourceGain` follows the engine mixer, so the
  panel's meter / mute / solo logic always sees live state.
- Passing nullptr for either pointer keeps the panel on its
  local fallback — tests and standalone usage stay supported
  without a live engine.

**Engine wiring** (`engine/core/engine.cpp`). Right after
`wireSettingsEditorPanel`, the engine calls
`m_editor->getAudioPanel().wireEngineMixer(&m_audioMixer,
m_settingsEditor.get())` so the panel sees the authoritative
state from the first frame the editor is available.

**What stays panel-local** (per design decision B3):
- Mute / solo sets (per-entity editor-only affordances).
- Ducking state + params (authoring knobs, not user prefs).
- Reverb / ambient zone draft lists (editor staging for a
  future scene-owned runtime component).
- Zone overlay toggle.

**Tests.** 5 new `AudioPanelWire` cases in
`tests/test_audio_panel.cpp`:
- Unwired panel uses its local fallback mixer.
- Wiring an engine mixer redirects reads through the pointer.
- Wiring a null engine mixer keeps the local fallback.
- `computeEffectiveSourceGain` tracks the engine mixer's live
  state — external mutation shows up on the next read.
- `SettingsEditor` pointer alone (no engine mixer) is tolerated
  and stays on the local fallback (the slider path requires
  both pointers before it re-routes through Settings).

Full suite: 2718 passing (+5), 1 pre-existing skip. Slice A is
complete; Phase 10.7 now delivers every milestone in the
approved design:
- Subtitles: tick + render + declarative caption map (B1–B3).
- Photosensitive: bloom + flicker retrofits (C1–C2); shake +
  flash deferred to Phase 11 per scope reduction.
- Audio: bus tagging + per-frame gain-chain pass + panel
  unification (A1–A3).

Camera shake and flash overlay are the only deferred items —
and they remain deferred because their *originating subsystems*
don't exist in the codebase yet. When Phase 11 builds them, the
clamp helpers (`clampShakeAmplitude`, `clampFlashAlpha`) are
unit-tested and ready for wiring.

### 2026-04-23 Phase 10.7 — Slice A2: per-frame gain-chain pass

Mid-play Settings slider moves are now audible. `AudioEngine`
maintains a playback registry keyed by OpenAL source ID that
stores each live source's bus + authored volume; a per-frame
`updateGains()` sweep composes `master × bus × sourceVolume`
via `resolveSourceGain` and re-uploads `AL_GAIN` for every
still-playing source. Prior to this slice the initial gain was
set once at acquisition and never revisited — sliding the Music
bus to 0 while a cue played had no effect until the next
acquisition.

**Pure helper** (`engine/audio/audio_mixer.{h,cpp}`). New
`resolveSourceGain(mixer, bus, sourceVolume)` returns the
clamped `master × bus × volume` product. Source volume is
pre-clamped to [0, 1] before the multiply so an authoring bug
cannot push composed gain above 1.0. Kept pure-function so the
gain math is unit-testable without an AL context.

**Registry** (`engine/audio/audio_engine.{h,cpp}`). Adds
`std::unordered_map<ALuint, SourceMix>` where
`SourceMix = { AudioBus bus, float sourceVolume }`. Every
`playSound*` / `playSound2D` now:
- Accepts an optional `AudioBus bus` parameter (Sfx default,
  Ui for `playSound2D`).
- Records the pair into the registry at acquisition.
- Uploads `resolveSourceGain(snapshot, bus, volume)` as the
  *initial* gain instead of the raw `volume`, so bus-gain
  moves take effect on the first played frame, not the second.
- Deregisters on `releaseSource` / `stopAll` /
  `reclaimFinishedSources`.

**Sweep** (`AudioEngine::updateGains`). Reaps `AL_STOPPED`
sources first (via the existing `reclaimFinishedSources`),
then iterates the remaining registry and uploads the
recomposed gain. No-op when audio is unavailable or the
registry is empty.

**Wiring** (`engine/systems/audio_system.cpp`).
`AudioSystem::update` publishes the current engine mixer via
`setMixerSnapshot(m_engine->getAudioMixer())` and calls
`updateGains()` each frame, so the audio engine's snapshot
stays fresh and the registry sweep runs at frame rate.

**Tests.** 7 new `AudioMixerResolve` cases in
`tests/test_audio_mixer.cpp`:
- Default mixer + unity volume → unity gain on every bus.
- `master × bus × volume` composition (0.5 × 0.8 × 0.75 = 0.30).
- Negative source volume clamps to 0.
- Above-unity source volume clamps to 1.
- Master bus does not double-apply its own gain.
- Zero master silences every bus.
- Zero bus silences only that bus.

The registry + AL sweep is not directly unit-tested — testing
it would need a live AL context, which the project policy
excludes from the CPU-unit test suite (see test_audio_hrtf.cpp
for the same trade-off). The sweep's gain values come from
`resolveSourceGain`, which is fully covered.

Full suite: 2713 passing (+7), 1 pre-existing skip. Next:
A3 — AudioPanel unification.

### 2026-04-23 Phase 10.7 — Slice A1: AudioBus field on AudioSourceComponent

Adds `AudioBus bus` to `AudioSourceComponent` so every source can
be routed through one of the 6 mixer buses (Master / Music /
Voice / Sfx / Ambient / Ui). Defaults to `AudioBus::Sfx` — the
implicit routing the engine used before the mixer landed, so
existing scenes sound identical until authors explicitly re-tag
a source.

Component `clone()` preserves the bus. No serializer work
(`entity_serializer.cpp` does not yet handle
`AudioSourceComponent` — that's existing scope, not introduced
by this slice).

Sets up the per-frame gain-chain pass in Slice A2, which will
iterate owned components and compose
`master × bus × volume × occlusion × ducking → AL_GAIN` each
frame so Settings slider moves are heard mid-play rather than
only on the next clip acquisition.

Tests: `tests/test_audio_source_component.cpp` — 5 cases:
- Default bus is Sfx.
- Bus is assignable.
- `clone()` preserves bus and other fields.
- Cloned component has independent bus state (no shared state).
- Every bus in `AudioBusCount` is round-trippable.

Full suite: 2706 passing (+5), 1 pre-existing skip.

### 2026-04-23 Phase 10.7 — Slice C: photosensitive consumer retrofits

Closes the Settings → runtime gap for photosensitive safe mode
on the two consumers that actually exist in the codebase today
(per §4.3 of the design doc). Camera shake and flash overlay
retrofits remain deferred to Phase 11 when the originating
subsystems land.

**C1 — bloom intensity clamp.** `Renderer` gains
`setPhotosensitive(enabled, limits)` and reads the stored state
at the bloom upload site:
```cpp
const float bloomIntensityUpload = limitBloomIntensity(
    m_bloomIntensity,
    m_photosensitiveEnabled,
    m_photosensitiveLimits);
m_screenShader.setFloat("u_bloomIntensity", bloomIntensityUpload);
```
The authored `m_bloomIntensity` is preserved; only the uploaded
value is clamped. Disabling safe mode returns bloom to its
authored look without any per-frame cost (the helper is an
identity pass when `enabled == false`).

`Engine::run()` pushes the engine's current photosensitive state
into the renderer once per frame in the existing
`AccessibilityTick` profiler scope so a mid-session Settings
toggle takes effect on the next drawn frame.

**C2 — particle flicker clamp.** `ParticleEmitterComponent::
getCoupledLight` gains optional `photosensitiveEnabled` +
`limits` parameters (defaults preserve existing behaviour for
any caller that doesn't thread state through). The emitter's
`flickerSpeed` is an angular coefficient; the retrofit converts
it to Hz (`speed / 2π`), runs `clampStrobeHz`, and converts back
— so a `flickerSpeed` of 20 (≈ 3.18 Hz) clamps down to ≈ 12.57
when safe mode is on (2 Hz × 2π). The harmonic 3.1× modulation
stays intact; it sits within the WCAG 10 % ΔL band even when the
base runs at the ceiling.

`Scene::collectRenderData` gains matching optional parameters
and threads the state through `collectRenderDataRecursive` into
every `getCoupledLight` call. The main render path in
`Engine::run` passes the engine's state; offline paths (SH grid
bake, cubemap probe capture) keep the defaults — bakes capture
the authored look, not the safe-mode look, which is the right
call for asset authoring.

**Tests.** `tests/test_photosensitive_retrofit.cpp` — 5 cases:
- Safe mode off + safe mode on with inert limits produce
  identical coupled-light diffuse output (identity preservation).
- Above-ceiling flicker (`flickerSpeed = 20`, ≈ 3.18 Hz) under a
  2 Hz cap produces a *different* diffuse than the unclamped
  version — the clamp is actually doing work.
- Below-ceiling flicker (`flickerSpeed = 10`, ≈ 1.59 Hz) under
  the default 2 Hz cap is an identity pass.
- The coupled light is still emitted when safe mode clamps
  (safe mode slows flicker, never suppresses the light).
- Sanity on the Hz conversion: 20 → 3.18309886 Hz → clamp to
  2 Hz → 12.566371 angular coefficient.

The C1 bloom clamp is validated through the existing
`test_photosensitive_safety.cpp` coverage of `limitBloomIntensity`
— the uniform-upload retrofit itself is a one-line wrap that
would need a live GL context to test end-to-end, outside the
unit-test budget.

Full suite: 2701 passing (+5), 1 pre-existing skip. Slice C
complete; Phase 10.7 now proceeds to Slice A (audio bus tagging
+ gain chain — the largest remaining slice).

### 2026-04-23 Phase 10.7 — Slice B3: declarative caption map

`CaptionMap` is the data layer that lets a project author captions
in JSON once and have them fire automatically when the matching
clip plays. It is a pure lookup primitive — load once from
`assets/captions.json` at engine init, then `enqueueFor(clipPath,
queue)` pushes a `Subtitle` into the engine-owned queue when the
clip has a mapped entry, or no-ops silently when it doesn't.

**Schema** (one-per-game, root object keyed by clip path):
```json
{
  "audio/dialogue/moses_01.wav": {
    "category": "Dialogue",
    "speaker":  "Moses",
    "text":     "Draw near the mountain.",
    "duration": 3.5
  }
}
```

- `category` stringifies to `SubtitleCategory`; unknown values
  default to `Dialogue` (least surprising for authored content).
- `speaker` is optional, empty for non-dialogue.
- `duration` in seconds; ≤ 0 or missing falls back to
  `DEFAULT_CAPTION_DURATION_SECONDS = 3.0`.
- Entries with empty `text` are skipped at load (authoring noise).

**Wiring.** `Engine` gains `m_captionMap` + `getCaptionMap()`.
During `initialize()`, the engine calls `m_captionMap.loadFromFile(
assetPath + "assets/captions.json")`. Missing file = empty map
(silent — not every project ships captions). Malformed JSON or
non-object root logs a warning and leaves the map empty.

**Size-capped load.** Uses the canonical
`JsonSizeCap::loadJsonWithSizeCap` path so a malicious caption
file can't OOM the process (AUDIT H4 / M17–M26 discipline).

**Call-site integration.** For this slice game code invokes
`engine.getCaptionMap().enqueueFor(clipPath, engine.getSubtitleQueue())`
alongside `playSound(clipPath, …)` manually. Auto-trigger on
playback lands naturally in Slice A2, where the new per-frame
AudioSystem pass iterates `AudioSourceComponent`s and can fire the
caption look-up at the same time. Keeping the two decoupled means
B3 can ship before the audio rework and the audio rework doesn't
carry caption-authoring concerns.

**Tests.** `tests/test_caption_map.cpp` — 15 cases covering:
- Defaults: empty map, null lookup.
- Parsing: Dialogue / Narrator / SoundCue categories; unknown →
  Dialogue; missing and non-positive durations → default.
- Authoring hygiene: entries with empty text are skipped.
- Malformed inputs: invalid JSON and non-object roots leave the
  map empty without crashing.
- `reload` clears previous entries.
- `enqueueFor` no-ops for unknown clips; pushes onto the queue
  for mapped clips.
- `clear()` empties the map.
- `parseSubtitleCategory` known + unknown strings.

Full suite: 2696 passing (+15), 1 pre-existing skip. Slice B is
now complete; Phase 10.7 proceeds to Slice C (photosensitive
consumer retrofits — bloom + flicker).

### 2026-04-23 Phase 10.7 — Slice B2: subtitle HUD render pass

Captions now appear on screen. `UISystem::renderUI` picks up
`Engine::getSubtitleQueue().activeSubtitles()` once per frame and
draws them through a new `SubtitleRenderer` as the last pass of
the 2D overlay — on top of both the root canvas and the modal
canvas so system-critical captions are never occluded by gameplay
UI.

**Pure-function layout** (`engine/ui/subtitle_renderer.{h,cpp}`).
`computeSubtitleLayout(queue, params, measure)` emits one
`SubtitleLineLayout` per active caption with every pixel pre-
computed. The measure callable takes the production
`TextRenderer::measureTextWidth`; tests pass a deterministic stub
so the 12 layout tests run without GL. The separation is the same
shape the engine uses for fog + photosensitive safety — pure spec
layer + thin GL dispatch.

**Layout recipe.**
- `basePx = 46 × (viewport_h / 1080) × subtitleScaleFactorOf(preset)`
  — Game Accessibility Guidelines baseline, scaled linearly with
  resolution so a 4K display renders at 92 px before preset scaling.
- Plate: black @ 50 % alpha, 8 px horizontal / 4 px vertical padding.
- Stack: newest caption at bottom, older captions above, 4 px gap.
- Per-category styling: Dialogue (yellow speaker label + white body,
  TLOU2 convention); Narrator (plain white); SoundCue (bracketed,
  cyan-grey — Sea of Thieves convention).

**Draw pass.** Plates go through the existing
`SpriteBatchRenderer`; the batch is flushed; text goes through
`TextRenderer::renderText2D`. Two draw calls per frame at typical
caption volumes (1–3 active). Depth test off, standard alpha
blending, nestled between root-canvas and end-of-overlay cleanup
so subtitles inherit `UISystem`'s GL state save/restore.

**Tests.** `tests/test_subtitle_renderer.cpp` — 16 cases:
- `styleFor` returns expected category colours.
- Empty queue → empty layout.
- Dialogue composes speaker prefix; SoundCue wraps in brackets;
  Narrator is plain body.
- Base pixel scales linearly with viewport height (1080p → 2160p).
- Size preset (Small 1.0× → XL 2.0×) multiplies base exactly.
- Plate width equals measured text width + 2× padding.
- Plate is horizontally centred.
- Newest caption sits at the bottom; gaps are constant.
- Plate bottom edge aligns with `screenHeight × (1 - bottomMarginFrac)`.
- Text baseline sits inside plate padding.
- Null measure callable degrades to padding-only plate.

**Pending** — Slice B3 is the declarative `assets/captions.json`
→ auto-enqueue wiring. Until it lands, captions must be enqueued
through `Engine::getSubtitleQueue().enqueue(...)` by game code.

### 2026-04-23 Phase 10.7 — Slice B1: SubtitleQueue tick wired into run loop

`Engine::run()` now calls `m_subtitleQueue.tick(deltaTime)` each
frame as step 4d (between domain-system update and controller
update). Previously the engine owned `m_subtitleQueue` but never
ticked it — any caption `enqueue()` would sit at its full
duration forever because the countdown was never driven.

Wrapped in a `VESTIGE_PROFILE_SCOPE("AccessibilityTick")` so the
frame profiler attributes the ~sub-microsecond cost correctly
and leaves room for adjacent per-frame store ticks (audio
gain-pass in slice A2, ducking slew when that slice lands).

Render-side consumption arrives in slice B2 — enqueued captions
now expire at the correct time, but aren't visible until B2
lands the 2D HUD pass. No new test: 17 existing
`tests/test_subtitle.cpp` tests already cover `tick(dt)`
semantics across durations, overshoots, and negative deltas;
the wire-up itself is a one-line integration that slice B2
validates visually.

### 2026-04-23 Phase 10.7 — design doc approved, scope reduced

`docs/phases/phase_10_7_design.md` drafted + approved on the same day. Six
blocking §6 questions signed off: audio gain chain runs per-frame
(A1); editor `AudioPanel` unifies via `SettingsEditor` with mute /
solo / ducking staying panel-local (B3); renderer bloom takes a
setter (P1) while the subtitle HUD pass takes `Engine&` (P2);
captions load from a single `assets/captions.json` at engine init;
photosensitive Slice C reduced to 2-of-4 consumers.

**Scope honesty for Slice C.** Camera shake and flash overlay
subsystems do not exist in the codebase today — grep finds no
shake accumulator, no hit-flash, no screen-wipe. Their clamp
helpers (`clampShakeAmplitude`, `clampFlashAlpha`) sit idle.
Phase 10.7 does not invent these subsystems just to clamp them
(CLAUDE.md Rule 6); both retrofits are deferred to Phase 11,
which must wire the clamp helper into the originating subsystem
as part of its initial implementation. `ROADMAP.md` Phase 10.7
amended accordingly.

**Slice order:** B (subtitles) → C (photosensitive) → A (audio).
B first for smallest blast radius and most visible progress; A
last as the largest slice.

### 2026-04-22 Phase 10 — Slice 13.5e: remaining live-apply sink wiring

Closes every `SettingsEditor::ApplyTargets` slot. Before this slice,
audio / subtitle / HRTF / photosensitive sinks were abstract-only:
the design was in place but the engine had no central stores for
them to write into. This slice adds those stores as `Engine`
members, introduces the two missing concrete sinks, and routes
all seven sinks through `SettingsEditor` at construction.

**Engine-owned stores** (`engine/core/engine.{h,cpp}`):
- `m_audioMixer` — authoritative bus-gain table. Previously only the
  editor's `AudioPanel` owned an `AudioMixer`; now the engine owns
  one and exposes it via `getAudioMixer()`.
- `m_subtitleQueue` — central caption queue. Game code enqueues
  captions; the not-yet-wired HUD render pass will tick + draw.
- `m_photosensitiveLimits` + `m_photosensitiveEnabled` — central
  photosensitive-safety state. Read via `photosensitiveLimits()` +
  `photosensitiveEnabled()`; consumers pass these to the existing
  `clampFlashAlpha` / `clampShakeAmplitude` / `clampStrobeHz` /
  `limitBloomIntensity` helpers.

**New concrete sinks** (`engine/core/settings_apply.{h,cpp}`):
- `AudioEngineHrtfApplySink` — wraps `AudioEngine::setHrtfMode` so
  the HRTF toggle actually reaches OpenAL. Safe on non-initialized
  AudioEngine (the underlying `applyHrtfSettings` guards with
  `m_available`).
- `PhotosensitiveStoreApplySink` — writes `enabled` + `limits` to
  pointers into the engine's stores. Null-pointer tolerant for test
  cases that only care about orchestration calls.

**Engine wiring** (`Engine::initialize`):
- Constructs `AudioMixerApplySink`, `SubtitleQueueApplySink`, and
  `PhotosensitiveStoreApplySink` unconditionally (the stores always
  exist).
- Constructs `AudioEngineHrtfApplySink` conditionally on the
  `AudioSystem` being present in the registry — HRTF requires
  AudioEngine access.
- All four sinks land in `ApplyTargets` alongside the existing
  display / renderer-accessibility / UI-accessibility / input sinks.

**New tests** (`tests/test_settings.cpp`): 5 additions —
- `PhotosensitiveStoreApplySinkWritesEnabledAndLimits`
- `PhotosensitiveStoreApplySinkTolerantOfNullPointers`
- `PhotosensitiveStoreApplySinkRoundTripsFromSettings`
- `AudioEngineHrtfApplySinkForwardsMode`
- `AudioHrtfApplyPicksAutoWhenEnabled`

**Follow-on scope (Phase 10.7 on ROADMAP.md).** The stores are
authoritative but downstream consumers don't read from them yet:
- AudioSource playback doesn't multiply in `AudioMixer` bus gains
  — the OpenAL gain resolution needs retrofitting.
- `SubtitleQueue::tick` isn't called from the per-frame loop,
  and no HUD render reads `activeSubtitles()`.
- Photosensitive clamps are called at call sites that pass their
  own local `PhotosensitiveLimits` (usually default-constructed),
  not the engine's central store.

These consumer retrofits are a separate phase because each affects
multiple unrelated files and warrants its own testing surface.

Full suite 2666 passing (up from 2661 with the 5 new sink tests;
build clean, 0 warnings).

**Phase 10 settings chain — all 7 ApplyTargets slots now live.**

### 2026-04-22 Post-Phase-10 audit fixes

Mandatory post-phase audit (CLAUDE.md Rule 9) triggered by Phase 10 +
Phase 10.5 completion. Scans: `tools/audit/audit.py -t 1 2 3`, cppcheck,
clang-tidy, semgrep (`p/security-audit` + `p/c`), gitleaks (re-scoped
to source only — `build/` artifacts excluded). 0 critical / 0 high /
~15 actionable out of 1503 raw findings (~99% noise floor as expected
for a mature codebase).

**Real bug fix:**
- `engine/audio/audio_music_stream.cpp` — `bugprone-branch-clone`:
  `if (framesNeeded >= chunk)` and its else-arm both set
  `frames32 = chunk`. Dead branching collapsed to a single assignment.
  Behaviour unchanged; the vestigial branch was cleanup debt.

**Integer-overflow hardening** — feature-index math in motion matching
was computed as `int * int` before widening to `size_t`. Safe for
current motion-DB sizes but fragile for future large DBs. Widened each
operand to `size_t` before the multiply so pointer arithmetic no
longer goes through int32:
- `engine/animation/kd_tree.cpp` — 6 call sites (`reserve`,
  `nth_element` lambda × 2, `splitValue` lookup, `searchRecursive`,
  `bruteForceSearch`).
- `engine/animation/motion_database.cpp` — 7 call sites across
  `build`, `extractFeatures`, `search`'s linear-scan fallback, and
  the mirrored-rebuild path.

**Audit-surfaced perf / style:**
- `engine/animation/sprite_animation.{h,cpp}` — `clipNames()` now
  returns `const std::vector<std::string>&` instead of by-value
  (avoids copy on every call; no callers outside the definition).
- `engine/core/settings_editor.{h,cpp}` — `ApplyTargets` constructor
  arg taken by const reference (was pass-by-value).
- `engine/audio/audio_clip.cpp` — `MAX_AUDIO_FRAMES` constant uses
  `48000ULL * 60 * 30` so the multiplication widens explicitly
  instead of happening in int first.
- `tests/test_first_run_wizard.cpp` — `FilterTmpDir::m_root` moved
  to the constructor initializer list.

**False positives documented in triage (no action):**
`safe_math.h` ternary guard on `std::log`, `system_registry.h` cppcheck
misparse of a function template as a member, `audio_clip.cpp`'s
intentional `stb_vorbis.c` header-only include, 14 × clang-tidy
`init-variables` on C-decoder output params, 100 × `shared_ptr` pattern
hits on motion-matching owned clips, 88 × OpenGL-state unbind calls,
576 × clang-tidy style (readability-math-missing-parentheses etc.
per `feedback_clang_tidy_stop_chasing.md` — advisory, not gates),
and 83 × gitleaks hits in `build/` CMake artifacts.

All 2661 tests pass after fixes (build clean, 0 new warnings).

### 2026-04-22 Phase 10 — Live-apply sink wiring (slice 13.5d)

Closes out Phase 10 settings. Wires the concrete production sinks
to the real engine subsystems so `SettingsEditor::mutate()` calls
from the panel drive subsystems in real-time.

- `engine/core/engine.{h,cpp}` now owns three concrete sink
  instances as `std::unique_ptr` members:
  - `WindowDisplaySink`   — wraps the live `Window`.
  - `RendererAccessibilityApplySinkImpl` — wraps the live `Renderer`.
  - `UISystemAccessibilityApplySink`     — wraps the live `UISystem`
    fetched from the system registry.
- These are constructed right after Settings load and passed into
  `SettingsEditor::ApplyTargets` alongside the already-wired
  `inputMap` pointer. Resolution / fullscreen / vsync / colour
  vision mode / post-process toggles / UI scale / high-contrast /
  reduced-motion now live-update as the user drags sliders in the
  Settings panel.
- `forceLiveApply()` is called once after construction so any
  persisted state (e.g. reducedMotion=true from a previous
  session) is pushed to subsystems immediately on launch, rather
  than waiting for the user to touch a control.
- Audio + subtitle + HRTF + photosensitive sinks remain abstract-only
  — the engine doesn't currently centralise the subsystems they
  target (AudioSystem has no exposed mixer gain surface,
  SubtitleQueue isn't engine-owned, the photosensitive caps are
  consumed at individual call sites rather than from a central
  store). Wiring those lands once each subsystem exposes an
  engine-owned store.

No new tests — sinks are unit-tested at construction in slices
13.3a / 13.3b, the orchestrator is unit-tested with recording mocks
in 13.5a, and the new code in `Engine::initialize` is straight
pointer plumbing. The user-visible acceptance gate is opening
`Help → Settings...` in the editor and observing the live preview.

Full suite 2661 passing.

**Phase 10 settings chain complete end-to-end** (slices 13.1 → 13.5d).

### 2026-04-22 Phase 10 — Click-to-rebind capture (slice 13.5c)

Completes the interactive keybinding surface in the Settings editor.
The Controls tab's three-column binding table now captures real
keyboard / mouse input when a slot is clicked.

- `settings_editor_panel.{h,cpp}` — rebind modal:
  - Each cell in the Action / Primary / Secondary / Gamepad table
    is now a button showing the current binding label. Clicking
    enters capture mode for that action + slot.
  - A modal popup prompts `Press any key or mouse button…` +
    Esc-cancels + Delete-clears.
  - Capture polls `ImGui::IsKeyPressed` for a curated set of
    supported keys (A-Z, 0-9, F1-F12, Space, Enter, Tab, Backspace,
    arrows, Shift/Ctrl/Alt) + `IsMouseClicked` for LMB/RMB/MMB.
  - ImGuiKey → GLFW_KEY_* mapping table keeps the on-disk format
    (GLFW keycodes carried in `InputBinding::code`) consistent
    with the rest of the engine.
  - Conflict detection: the modal shows a warning colour + message
    if the captured binding already fires other actions. Does NOT
    block assignment — intentional double-bindings are rare but valid.
  - Capture is non-blocking for the Settings editor — the modal
    runs as ImGui popup and the rest of the panel stays interactive.
- `Engine` now owns an `InputActionMap m_inputActionMap` with four
  demo actions pre-registered (`ToggleWireframe` → F1,
  `CycleTonemap` → F2, `Screenshot` → F11, `ToggleFullscreen` →
  F12) so the rebind UI has something to exercise out of the box.
  Persisted keybindings from `Settings.controls.bindings` are
  applied on top via `applyInputBindings` right after registration.
- `Editor::wireSettingsEditorPanel` now receives the input map
  pointer, so the Controls tab shows a populated table. Game
  projects that build on Vestige can add / override / clear the
  default actions before calling `Settings::apply`.

Full suite 2661 passing (1 pre-existing skip). Phase 10 settings
chain is now **feature complete end-to-end** through slices 13.1 →
13.5c. Remaining follow-on: slice 13.5d (wiring the live-apply
sinks to the real Renderer / AudioMixer / UISystem instances so
mutations in the panel drive subsystems in real-time).

### 2026-04-22 Phase 10 — Settings editor panel (slice 13.5b)

ImGui editor panel wrapping the `SettingsEditor` orchestrator.
User-facing Settings UI now lives in the editor — reachable via
`Help → Settings...`. Slice 13.5c adds click-to-rebind capture;
slice 13.5d wires the live-apply sinks to the real subsystems.

- `engine/editor/panels/settings_editor_panel.{h,cpp}` — five-tab
  panel (Display / Audio / Controls / Gameplay / Accessibility)
  + footer with per-category Restore + Restore All + Revert +
  Apply buttons and a live dirty indicator.
- Widgets per tab:
  - **Display**: resolution inputs, fullscreen / vsync checkboxes,
    quality preset combo, render-scale slider, Restore button.
  - **Audio**: six bus-gain sliders (Master / Music / Voice / SFX
    / Ambient / UI), HRTF toggle, Restore button.
  - **Controls**: mouse sensitivity, invert Y, gamepad left +
    right deadzone sliders. Three-column keybinding **table**
    (Action / Primary / Secondary / Gamepad) with `(Rebind capture
    lands in slice 13.5c)` placeholder note. Restore button.
  - **Gameplay**: doc-stub; game projects mutate
    `SettingsEditor::pending().gameplay` directly for their own UI.
    Restore button.
  - **Accessibility**: UI scale combo, high-contrast + reduced-motion
    + subtitles-enabled checkboxes, subtitle-size combo, color-vision
    filter combo, post-process accessibility toggles (DoF / motion
    blur / fog + intensity slider), photosensitive safe-mode
    section (shown when enabled: max flash alpha, shake scale,
    max strobe Hz). Restore button.
- Footer: dirty indicator (`All changes saved.` vs `Unsaved changes.`),
  `Restore All Defaults`, `Revert` (disabled when clean), `Apply`
  (disabled when clean, saves via `SettingsEditor::apply`).
- Every widget mutation routes through `SettingsEditor::mutate`
  so the live-apply contract holds once sinks are wired (13.5d).
- `Editor::wireSettingsEditorPanel(editor*, inputMap*, path)` +
  member `m_settingsEditorPanel`. `Help → Settings...` entry opens
  it. `Help → First-Run Wizard` also added so users can rerun
  onboarding without digging through settings.
- `Engine` owns the `SettingsEditor` (std::unique_ptr). Constructs
  it after loading `Settings` from disk; passes to the editor
  panel via `wireSettingsEditorPanel`. Apply targets are null in
  this slice (panel still works end-to-end for persistence, restore,
  revert, apply; live-apply plumbing is the next slice).

No new tests — the orchestrator tests from 13.5a cover the mutation
surface, and ImGui panels are hard to unit-test cleanly without
an ImGui context (the panel is a thin wrapper that forwards widget
events into `SettingsEditor::mutate` calls, which are already
exhaustively tested). Visual verification on the editor's
`Help → Settings...` menu entry is the acceptance gate.

Full suite 2661 passing (1 pre-existing skip).

Next: slice 13.5c — click-to-rebind modal in the Controls tab, +
slice 13.5d — live-apply sink wiring for audio / ui / renderer
subsystems.

### 2026-04-22 Phase 10 — SettingsEditor orchestrator (slice 13.5a)

Final slice of the Phase 10 settings chain begins. Ships the
`SettingsEditor` state machine that sits behind every UI — the
load-bearing piece — and is fully headless-testable.

- `engine/core/settings_editor.{h,cpp}` — `SettingsEditor`:
  - Owns `m_applied` (last-committed, matches disk + subsystems)
    and `m_pending` (user's in-progress edits).
  - **Live-apply semantics**: every `mutate()` pushes the modified
    `m_pending` through every configured sink so users see the
    change immediately. `apply()` performs only the persistence
    step (save to disk + advance `m_applied`); a failed write
    leaves the editor still dirty so the user can retry / revert
    without silent data loss.
  - **Per-category restore granularity**: five dedicated reset
    methods (`restoreDisplayDefaults`, `restoreAudioDefaults`,
    `restoreControlsDefaults`, `restoreGameplayDefaults`,
    `restoreAccessibilityDefaults`) plus `restoreAllDefaults`.
    Granular so a user's `2.0×` scale + `high-contrast` survives
    a single-category reset.
  - **Onboarding + schemaVersion preservation across Restore All**:
    a full reset does NOT clear `onboarding.hasCompletedFirstRun`
    or revert `schemaVersion`, so clicking "Restore All Defaults"
    cannot accidentally re-trigger the first-run wizard or break
    the next load's migration path.
  - `ApplyTargets` struct holds raw pointers to every apply sink
    (display / audio / hrtf / ui-accessibility / renderer / subtitle
    / photosensitive / input map). Any target may be null — caller
    wires only what they want driven by this editor. Non-owning.
  - `revert()` re-pushes `m_applied` through every sink so live
    preview rolls back. `forceLiveApply()` is an escape hatch for
    callers that want the editor to drive subsystems from scratch.
  - `restoreControlsDefaults` / `restoreAllDefaults` also call
    `InputActionMap::resetToDefaults()` when one is attached, so
    the live rebind state follows the struct reset.

Tests: 13 new in `tests/test_settings.cpp`:
- Initial state matches applied, not dirty.
- Mutate diverges pending, marks dirty.
- Mutate pushes through every configured sink once per call.
- Apply commits + persists + clears dirty; reloading from disk
  round-trips the values.
- Apply with failed write keeps editor dirty (retry path).
- Revert restores from applied + re-pushes through sinks.
- Per-category restores are isolated (only their section resets).
- Restore All preserves onboarding + schemaVersion.
- Per-category restore is live-applied through sinks.
- Dirty tracking is correct across mutate/apply/revert cycles.
- RestoreControls resets the attached InputActionMap's bindings.

Full suite 2661 passing (1 pre-existing skip).

Next (slice 13.5b): ImGui `SettingsEditorPanel` wiring the orchestrator
to per-category widgets. Slice 13.5c adds the 3-column keybinding
rebind dialog.

### 2026-04-22 Phase 10 — Input bindings extract + apply (slice 13.4)

Bridges `Settings::controls.bindings` (the on-disk
`std::vector<ActionBindingWire>`) to the in-memory `InputActionMap`.
Second-last slice of the Phase 10 settings chain.

- `extractInputBindings(map) → std::vector<ActionBindingWire>` —
  serialises every registered action in `map.actions()` order.
  Covers all three slots (primary / secondary / gamepad). Device
  → wire-string mapping: Keyboard → `"keyboard"`, Mouse → `"mouse"`,
  Gamepad → `"gamepad"`, None → `"none"`. Empty `map` extracts
  to an empty vector.
- `applyInputBindings(wires, map)` — reverse direction. Enforces
  the init-order contract documented in
  `PHASE10_SETTINGS_DESIGN.md`: game code registers actions before
  `Settings::load`; an id in `wires` that doesn't resolve to a
  registered action is **dropped with a logged warning** (prevents
  typos in a hand-edited `settings.json` from creating ghost
  actions, and protects against stale saves referencing actions
  removed from a newer engine build). Actions registered on the
  map but absent from `wires` keep their current bindings (no
  clobbering to defaults).
- Unbound-binding normalisation: a wire with `device == "none"` or
  `scancode < 0` (either condition) collapses to the fully-unbound
  `InputBinding::none()` on apply, so `isBound()` stays consistent.

Wire-format limitation documented inline: `scancode` currently
carries the in-memory GLFW *key code* rather than a true scancode.
Layout-preserving scancode translation (WASD stable across AZERTY /
Dvorak) needs `glfwGetKeyScancode` + a reverse table and lands in
a follow-on slice. Keep-values-identical means 13.4's round-trip
is testable without a GLFW context and matches what users see when
hand-editing `settings.json`.

Tests: 10 new in `tests/test_settings.cpp` (design-doc target: 10):
- Extract emits every action in insertion order.
- Extract round-trips device strings across all four device enum
  values.
- Extract preserves all three binding slots.
- Apply updates bindings of registered actions (remap flow).
- Apply drops phantom ids without auto-registering — map size
  stays at its registered count.
- Apply preserves actions that are registered but absent from the
  wire list (no clobber).
- Unknown device string falls back to None.
- Negative scancode on an otherwise-valid wire collapses to fully
  unbound.
- Full extract → apply round-trip is lossless across all three
  device kinds.
- End-to-end via `Settings::controls.bindings` — a wire populated
  through the settings struct reaches a registered map's action
  intact.

Full suite 2648 passing (1 pre-existing skip). Slice 13.4 complete.

Next: slice 13.5 — Settings UI wiring (per-category control widgets
into `buildSettingsMenu`) + Apply / Revert / Restore Defaults buttons.

### 2026-04-22 Phase 10 — Renderer + subtitle + HRTF + photosensitive apply (slice 13.3b)

Completes slice 13.3 — adds the four remaining accessibility / audio
apply paths that 13.3a deferred. Every `Settings::accessibility`
field and the `audio.hrtfEnabled` bool now have a typed apply sink
+ production forwarder + pure-function orchestrator.

- `RendererAccessibilityApplySink` — color vision mode +
  post-process (DoF / motion blur / fog + fog intensity + reduce-motion
  fog) pushed through `Renderer` in one call per field group.
  `applyRendererAccessibility` translates the wire-format colour-vision
  string (`"none"` / `"protanopia"` / `"deuteranopia"` / `"tritanopia"`)
  to the typed `ColorVisionMode` enum, maps `PostProcessAccessibilityWire`
  → `PostProcessAccessibilitySettings`.
- `SubtitleApplySink` + `SubtitleQueueApplySink` — `subtitlesEnabled`
  bool + `subtitleSize` string (`"small"` / `"medium"` / `"large"` /
  `"xl"`). The `enabled` flag is held on the sink until slice 14's UI
  wiring queries it at render time (SubtitleQueue doesn't currently
  expose an enable toggle; its owner drains it regardless).
- `AudioHrtfApplySink` — `audio.hrtfEnabled` bool → `HrtfMode`.
  `true` → `HrtfMode::Auto` (driver decides based on headphones
  detection), `false` → `HrtfMode::Disabled` (force off).
- `PhotosensitiveApplySink` — `photosensitiveSafety.enabled` bool +
  `PhotosensitiveLimits` struct (maxFlashAlpha / shakeAmplitudeScale
  / maxStrobeHz / bloomIntensityScale). No production-concrete impl
  yet — the caps are consumed by individual effect-site call sites
  (`clampFlashAlpha`, `clampShakeAmplitude`, …), so "applying" means
  writing to a central engine-side store. The abstract sink + pure
  apply function land now; the engine store lands when the first
  effect that reads from it needs to.

Tests: 9 new in `tests/test_settings.cpp` — every colour-vision
string → enum (4 values), unknown fallback, post-process wire-field
forward, every subtitle size → enum (4 values), subtitle enabled
forward, HRTF bool → HrtfMode (both polarities), photosensitive
enabled + limits forward, end-to-end JSON → fromJson → applyRenderer
round-trip, SubtitleQueue production sink mutates state. Full suite
2638 passing (1 pre-existing skip).

Slice 13.3 is now complete end-to-end. Next: slice 13.4 — input
bindings toJson/fromJson with scancode wire format.

### 2026-04-22 Phase 10 — Audio + UI accessibility apply (slice 13.3a)

Continues the Phase 10 settings chain. Adds runtime apply paths for
the audio block and the UI-side accessibility triad (scale /
contrast / motion). Renderer-side accessibility (color-vision
filter, post-process, photosensitive safety) + HRTF + subtitles are
deferred to a follow-on slice — keeps this change focused on the
most-used knobs.

- `AudioMixer::setBusGain(AudioBus, float)` + `getBusGain(AudioBus)`
  centralise the [0, 1] clamp policy. `audio_panel.cpp` migrated
  off direct `busGain[i]` array access so the clamp is consistent.
- `UISystem::applyAccessibilityBatch(scale, contrast, motion)`
  coalesces the three individual setters (each of which triggers a
  `rebuildTheme`) into one rebuild. Equivalent outcome; one-third
  the work per apply.
- `AudioApplySink` + `AudioMixerApplySink` in `core/settings_apply.{h,cpp}`.
  `applyAudio(AudioSettings, AudioApplySink&)` pushes all six bus
  gains in enum order. HRTF stays on `AudioEngine` and is a
  follow-on; this sink covers only `AudioMixer`.
- `UIAccessibilityApplySink` + `UISystemAccessibilityApplySink`
  sibling. `applyUIAccessibility(AccessibilitySettings, sink)`
  translates the wire-format scale-preset string (`"1.0x"` /
  `"1.25x"` / `"1.5x"` / `"2.0x"`) to the typed `UIScalePreset`
  enum — unknown strings fall back to 1.0× consistent with the
  Settings validation policy.

Tests: 12 new in `tests/test_settings.cpp` (design-doc target: 12):
- AudioMixer API: clamp policy + getBusGain is raw not master-product.
- Audio apply: forwards all 6 buses in order, sink actually mutates
  mixer state, sink clamps out-of-range input, JSON → fromJson →
  apply round-trip preserves values.
- UI accessibility apply: string→enum mapping for each preset,
  unknown-string fallback, contrast/motion pass through verbatim,
  batch call is one rebuild not three, full preset-string table
  is pinned, JSON → fromJson → apply round-trip.

Full suite 2629 passing (1 pre-existing skip).

Next: slice 13.3b — renderer accessibility (color vision, post-process,
photosensitive safety) + HRTF + subtitle size. Or slice 13.4
(input bindings toJson/fromJson) if the renderer coupling turns
out to want more design work first.

### 2026-04-22 Phase 10.5 — First-run wizard engine wiring (slice 14.4)

Fourth and final slice of the first-run wizard work. Wires the
wizard into the live engine and editor loops; Phase 10.5 onboarding
flow is now end-to-end.

- `Settings` now loads from `Settings::defaultPath()` during
  `Engine::initialize`. ParseError / MigrationError falls back to
  in-memory defaults + logs a warning; Ok and FileMissing both
  honour the legacy-flag promotion shipped in 14.1.
- `Engine` owns a `Settings m_settings` member, wires the
  `onboarding` sub-struct into the editor's wizard via
  `Editor::wireFirstRunWizard(onboarding*, assetRoot, applyDemoFn)`.
  `applyDemoFn` is a `std::function` that captures `this` and calls
  the private `setupDemoScene()`, so the wizard's "Show me the Demo"
  option works without promoting the method to public.
- `Editor::drawPanels` dispatches the wizard's returned `SceneOp`:
  `ApplyEmpty` → new `applyEmptyScene(scene, resources)` helper
  (one camera, one directional light, one ground plane — Q2
  resolution); `ApplyDemo` → `m_applyDemoCallback()`; `ApplyTemplate`
  → `TemplateDialog::applyTemplate` with the wizard's selected index
  against `allWizardTemplates()`. Each op clears selection + marks
  the file dirty.
- Edge-triggered persistence: `Editor::consumeWizardJustClosed()`
  returns true on the single frame the wizard transitioned from
  open → closed. The engine's frame loop polls it and calls
  `Settings::saveAtomic(Settings::defaultPath())` exactly once,
  so the frame cost in steady state is zero.
- `WelcomePanel::initialize` no longer auto-opens on first launch
  (Q3 resolution). The keyboard-shortcuts reference is retained
  as `Help → Welcome Screen`.

Tests: 4 new in `tests/test_first_run_wizard.cpp` (design-doc target: 3):
wizard auto-opens when onboarding is incomplete, stays closed when
complete, re-opens via `openFromHelpMenu()` after completion with
Step reset to Welcome, and `WelcomePanel::initialize` no longer
auto-opens on a fresh config dir. Full suite 2617 passing (1
pre-existing skip).

Phase 10.5 onboarding is now feature-complete. Remaining Phase 10.5
items (command palette, contextual help, guided tour, preview
thumbnails, etc.) live in the larger Editor Usability Pass; this
closes out the "first-run welcome dialog" roadmap bullet.

### 2026-04-22 Phase 10.5 — Template visibility filter (slice 14.3)

Third slice of the first-run wizard. Adds the template availability
filter so private-repo-only templates stay hidden in public clones.

- `GameTemplateConfig::requiredAssets` — new `std::vector<std::string>`
  field (default empty = always visible). Paths resolved relative
  to the engine's `assetPath`.
- `filterByAvailability(templates, assetRoot)` free function in
  `first_run_wizard.{h,cpp}`. Kept as a free function so the biblical
  walkthrough template landing in the private sibling repo (Q4
  resolution) surfaces on the maintainer's machine without a code
  change — just file presence on disk. Empty `assetRoot` disables
  filtering (useful for tests + early init before asset path is known).
- `FirstRunWizard::initialize(OnboardingSettings*, assetRoot)` — new
  optional asset-root parameter threaded into the panel state. The
  picker's draw path filters both featured and more buckets by
  availability at render time.
- Design contract pinned by `FirstRunWizardFilter.NonWizardMenuListsAllUnconditionally`:
  the `File → New from Template…` menu path (served by
  `TemplateDialog::getTemplates`) does NOT run the filter. Power
  users always see what exists; wizard users see only what works.

Tests: 4 new in `tests/test_first_run_wizard.cpp` (design-doc target):
empty-required-assets always visible, missing-asset hides the template,
present-asset shows it, non-wizard menu lists all 8 unconditionally.
Full suite 2613 passing (1 pre-existing skip).

Next: slice 14.4 — Engine-level wiring (wizard opens at cold-start
when onboarding.hasCompletedFirstRun is false, scene ops dispatched
to applyEmptyScene / setupDemoScene / TemplateDialog::applyTemplate,
WelcomePanel auto-open stripped, Help menu wiring added).

### 2026-04-22 Phase 10.5 — First-run wizard state machine + panel (slice 14.2)

Second slice of the first-run wizard. Ships the panel class and
its pure-function state machine; engine wiring lands in slice 14.4.

- `engine/editor/panels/first_run_wizard.{h,cpp}` — new panel.
  - Pure-function `applyFirstRunIntent(step, onboarding, intent, nowIso)`
    → `FirstRunTransition{step, onboarding, sceneOp, closed}`.
    Zero ImGui or Scene dependencies; fully headless-testable.
    Injecting `nowIso` keeps tests deterministic and production
    uses a `<chrono>` + `gmtime`/`gmtime_s` wall-clock wrapper.
  - Intents: `PickTemplate`, `StartEmpty`, `ShowDemo`, `SkipForNow`,
    `Back`, `FinishWithTemplate`, `CloseAtWelcome`, `CloseAtPicker`.
  - Scene ops: `None`, `ApplyEmpty`, `ApplyDemo`, `ApplyTemplate`.
    Scene construction is delegated to the UI layer — the pure
    function only tags the op so slice 14.4 can dispatch to
    `TemplateDialog::applyTemplate` / `Engine::setupDemoScene` /
    a minimal empty scene.
  - Q7 skip semantics: `SkipForNow` + `CloseAtWelcome` increment
    `skipCount`; on the second skip the wizard auto-completes
    (hasCompletedFirstRun = true, completedAt stamped). Close-at-picker
    routes to Back without bumping skipCount.
  - Q1 template filter: `featuredTemplates()` surfaces the four
    archetype-coverage picks (First-Person 3D, Third-Person 3D,
    2.5D Side-Scroller, Isometric); `moreTemplates()` holds the
    remaining four (Top-Down, Point-and-Click, 2D Side-Scroller,
    2D Shmup) behind a "More templates" expander.
  - Q8 reduced-motion: no transition animation yet (the two steps
    swap instantly), so the question is satisfied vacuously —
    revisit if 14.4 or a follow-on adds any crossfade.
- `TemplateDialog::applyTemplate` promoted from `private` instance
  method to `public static` — it uses no `this` state, and the
  wizard shares the same scene-construction implementation rather
  than duplicating it. No behaviour change.

Tests: 11 new in `tests/test_first_run_wizard.cpp` (8 state-machine
per design-doc target + 3 template-filter invariants the doc
didn't list but are worth pinning). Full suite 2609 passing
(1 pre-existing skip).

Next: slice 14.3 — `GameTemplateConfig::requiredAssets` filter so
the picker can hide templates whose assets are absent (enables
the private-repo biblical template to surface only when the
maintainer's assets are on disk).

### 2026-04-22 Phase 10.5 — First-run wizard foundation (slice 14.1)

First slice of the Phase 10.5 first-run wizard work
(`docs/phases/phase_10_5_first_run_wizard_design.md`, approved 2026-04-22).
Ships the persistence layer underneath the wizard — no UI yet;
slices 14.2 – 14.4 add the panel, the template visibility filter,
and the engine wiring.

- `OnboardingSettings` section on `Settings`: `hasCompletedFirstRun`,
  `completedAt` (ISO-8601 UTC, empty until completion), `skipCount`
  (bumped by "Skip for now"; after two, `hasCompletedFirstRun`
  auto-flips — Q7 resolution in the design doc).
- Schema version bumped **v1 → v2**. First exercise of the chained
  migration scaffolding shipped in slice 13.1.
  `migrate_v1_to_v2(j)` inserts the `onboarding` block with
  defaults; idempotent on a tree that already carries one.
- Legacy flag promotion in `Settings::loadFromDisk`. Pre-v2 builds
  wrote `<configDir>/welcome_shown` from `WelcomePanel::markAsShown`.
  Upgraders whose first post-upgrade launch predates any Apply
  click have only that signal; loading now promotes it to
  `onboarding.hasCompletedFirstRun = true` and deletes the legacy
  file (best-effort). Lossless: struct mutation happens before
  file deletion, so a crash between them just re-runs on the
  next launch. Runs on both the Ok and FileMissing load paths.
- Tests: 6 new in `tests/test_settings.cpp` — defaults, JSON
  round-trip, v1→v2 migration inserts block, legacy flag
  promotion (file-missing path), promotion deletes the flag
  file, promotion skipped when struct is already complete.
  Full suite 2598 passing (1 pre-existing skip).

Next: slice 14.2 — `FirstRunWizard` panel class wrapping the
existing Phase 9D `TemplateDialog`.

### 2026-04-22 Public default scene + tester onboarding

Two open-source-release drive-bys landed together.

**Default scene is now the neutral demo, not the Tabernacle.** A fresh
public clone opens `Engine::setupDemoScene()` (four CC0 textured blocks
on a grey ground, sky-blue clear colour) instead of
`setupTabernacleScene()`, which referenced assets under
`assets/textures/tabernacle/` that live in a separate private repo and
are gitignored in the public repo. The Tabernacle scene is still
reachable for the maintainer via a new `--biblical-demo` CLI flag
(`EngineConfig::biblicalDemo`, default `false`).

- `EngineConfig::biblicalDemo` — maintainer opt-in; default `false` so
  public clones no longer silently fall back on missing textures.
- `engine.cpp` — `setupDemoScene()` now owns its renderer baseline
  (skybox disabled, sky-blue clear, bloom + SSAO with sane defaults,
  manual exposure 1.0) rather than inheriting Tabernacle-tuned values
  by accident. The Tabernacle path keeps its own overrides.
- `app/main.cpp` — `--biblical-demo` flag + `--help` entry.
- `ASSET_LICENSES.md` — clarifies the default-scene policy.

**Tester onboarding documentation.** The engine is ready for broader
testing but hadn't published a "how to test without writing C++" path.

- `TESTING.md` — 10-minute smoke-test script, 30-minute deeper pass,
  hardware gaps the maintainer cannot cover (NVIDIA, Intel, Windows,
  non-RDNA AMD), and pointers to the release binaries + issue templates.
- `.github/ISSUE_TEMPLATE/tester_feedback.md` — companion to the
  existing `bug_report.md`; captures hardware, version, frame-rate
  observations, and suggestions for "works / rough / would-change" reports.
- `.github/workflows/release.yml` — first-cut tag-triggered release
  workflow. `v*` tag push (or manual dispatch) builds Linux x86_64
  tarball + Windows x86_64 zip, attaches both to a draft GitHub
  Release. AppImage + code-signing are follow-ons.
- `README.md` + `CONTRIBUTING.md` — cross-link `TESTING.md` so
  non-developers arriving at either doc see the tester path.

### 2026-04-22 Phase 10 — Video-mode runtime apply (slice 13.2)

Unblocks the "Window is immutable after construction" blocker
from the settings design (§5 #1). Adds runtime resolution /
fullscreen / vsync changes and wires `DisplaySettings` into a
testable apply layer.

- `Window::setVideoMode(width, height, fullscreen, vsync)` — single
  entry point for runtime video-mode changes. Uses GLFW's
  `glfwSetWindowMonitor` for the windowed ↔ fullscreen toggle
  (preserves the GL context across the transition — no window
  reconstruction needed, contra the design-doc's conservative
  "one-frame GL context validity gap" worry), remembers the prior
  windowed rectangle on entering fullscreen so the reverse toggle
  restores it, and falls back to windowed mode if no primary monitor
  is connected. The framebuffer-size callback fires automatically,
  so renderer framebuffers re-allocate via the existing
  `WindowResizeEvent` subscription — zero extra wiring.
- `Window::isFullscreen()` — queries `glfwGetWindowMonitor`.
- `engine/core/settings_apply.{h,cpp}` — apply layer between
  `Settings` and subsystems. Introduces `DisplayApplySink`
  (abstract base) so tests can supply a recording mock, with
  `WindowDisplaySink` as the production forwarder. `applyDisplay(
  DisplaySettings, DisplayApplySink&)` pushes width/height/fullscreen
  /vsync at the sink in a single call. Render scale and quality
  preset are intentionally deferred — they belong to the Renderer
  and per-subsystem shader-variant wiring, coming in later slices.
- Tests: 4 new `SettingsApply` tests in `tests/test_settings.cpp`
  — forwards all four fields verbatim, handles the default
  windowed case, is idempotent across repeated calls, and survives
  a full JSON → fromJson → apply round-trip. Full suite 2591
  passing (1 pre-existing skip).

Next: slice 13.3 — `AudioMixer::setBusGain` + wiring the `audio`
and `accessibility` blocks into the apply layer.

### 2026-04-22 Phase 10 — Settings primitive + atomic-write + config-path (slice 13.1)

First slice of the Settings system. Ships the persistence primitive
itself — JSON schema v1, load / save / migrate / validate lifecycle,
durable atomic writes, and the shared per-user config-path resolver.
No engine wiring yet; slices 13.2 – 13.5 add per-subsystem apply
paths.

- `engine/utils/config_path.{h,cpp}` — `ConfigPath::getConfigDir()`
  returns the Vestige per-user directory
  (`$XDG_CONFIG_HOME/vestige/` → `$HOME/.config/vestige/` → `/tmp/vestige/`
  on POSIX; `%LOCALAPPDATA%\Vestige\` via `SHGetKnownFolderPath` on
  Windows). Factored out of `editor/recent_files.cpp` so Settings,
  save-games, and any future persistence use one resolver.
  `RecentFiles::getConfigDir` now forwards to the helper.
- `engine/utils/atomic_write.{h,cpp}` — crash-safe file replacement
  via tmp → fsync → rename → fsync-dir on POSIX, `MoveFileExW(MOVEFILE_
  REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)` on Windows. A crash
  mid-write leaves either the old file or the new one, never a
  truncated hybrid. Status-code return (`Ok` / `TempWriteFailed` /
  `FsyncFailed` / `RenameFailed` / `DirFsyncFailed`) so callers own
  logging policy.
- `engine/core/settings.{h,cpp}` — root `Settings` struct with five
  sections (`display`, `audio`, `controls`, `gameplay`,
  `accessibility`). `loadFromDisk` parses via
  `JsonSizeCap::loadJsonWithSizeCap` (1 MB cap), runs the migration
  chain, applies validation clamps, and returns a `LoadStatus`
  (`Ok` / `FileMissing` / `ParseError` / `MigrationError`). A
  corrupt file is moved to `<path>.corrupt` so the user can recover
  it manually. `saveAtomic` serialises to JSON, hands off to
  `AtomicWrite::writeFile`, and returns a `SaveStatus`.
  `Settings::defaultPath()` resolves to
  `$XDG_CONFIG_HOME/vestige/settings.json` on Linux.
- `engine/core/settings_migration.{h,cpp}` — chained migration
  scaffolding driven by the root `schemaVersion` integer. v1 is
  current so the chain is a no-op today; the scaffolding is in
  place so v1 → v2 slots in cleanly when the schema evolves.
  Future-version files are refused (we do not downgrade).
  Migrations must be idempotent.
- Schema coverage (see `docs/phases/phase_10_settings_design.md` §4.3 for
  the JSON shape):
  - `display`: windowWidth/Height, fullscreen, vsync,
    qualityPreset (low/medium/high/ultra/custom), renderScale.
  - `audio`: six-bus gain table (master/music/voice/sfx/ambient/ui)
    + HRTF toggle.
  - `controls`: mouse sensitivity, invertY, gamepad deadzones,
    keybinding array (scan-code wire format).
  - `gameplay`: untyped `string→JsonValue` map — per-game values.
  - `accessibility`: UI scale preset, high-contrast, reduced-motion,
    subtitles, color-vision filter, photosensitive-safety caps,
    post-process motion toggles (DoF / motion-blur / fog).
- Validation: render scale clamped to [0.25, 2.0]; bus gains to
  [0, 1]; mouse sensitivity to [0.1, 10.0]; gamepad deadzones to
  [0, 0.9]; non-positive resolutions snap to 1280×720; unknown
  uiScalePreset / subtitleSize / colorVisionFilter strings fall
  back to defaults with a logged warning; malformed keybinding
  entries (missing or wrongly-typed `id`) dropped silently.
- Forward/backward compat: unknown JSON fields ignored on load;
  missing fields get struct-initialiser defaults.
- Tests: `tests/test_settings.cpp` — 36 tests covering
  `ConfigPath` env-var policy, `AtomicWrite` success/parent-dir/
  tmp-cleanup/empty-payload/`describe()`, `Settings` round-trip
  (including partial JSON + unknown fields + gameplay map),
  validation clamps for every bounded field, migration chain
  (no-op / missing-version / future-version), and disk
  load/save (corrupt-file sidecar, parent-dir creation).

Next: slice 13.2 — `Window::setVideoMode` for runtime resolution /
vsync / fullscreen changes + wiring the `display` block into Apply.

### 2026-04-22 Phase 10 — Settings system design approved (slices 13.1–13.5)

Design-review checkpoint. `docs/phases/phase_10_settings_design.md` is
approved; all eight §12 open questions signed off as proposed.
No code ships in this commit — the design doc is the deliverable
and it unblocks slice 13.1 implementation.

Key decisions recorded in the sign-off log (doc tail):

- **Format/location.** Single JSON at
  `$XDG_CONFIG_HOME/vestige/settings.json` (Linux) /
  `%LOCALAPPDATA%\Vestige\settings.json` (Windows), root-level
  `schemaVersion: 1`, nlohmann_json (engine's existing serialiser).
- **Schema.** Five top-level sections: `display` (resolution /
  vsync / fullscreen / quality preset / render scale), `audio`
  (six-bus gains + HRTF), `controls` (mouse sensitivity, invert-Y,
  gamepad deadzones, keybindings as GLFW scancodes), `gameplay`
  (untyped `string→JsonValue` map — per-game), `accessibility`
  (UI scale preset, high-contrast, reduced-motion, subtitles,
  color-vision filter, photosensitive safety, post-process toggles).
- **Lifecycle.** Chained migration functions (not discard-on-error),
  ignore-unknown + default-missing, `.corrupt` sidecar on parse
  failure. Atomic writes via tmp→fsync→rename→fsync-dir (POSIX)
  / `MoveFileExA(MOVEFILE_REPLACE_EXISTING)` (Windows). Apply /
  Revert / Restore Defaults mapped to `m_applied` / `m_pending`
  state copies. No Apply-on-close — explicit Apply required.
- **Accessibility policy.** "Restore All Defaults" spares the
  Accessibility tab; Accessibility gets its own explicit
  "Restore accessibility defaults" button so a partially-sighted
  user doesn't lose their 2.0× UI scale to a reset click.
- **Blockers inventoried.** `Window` is immutable after
  construction (fixed in slice 13.2 via `setVideoMode`);
  `AudioMixer::busGain` has no setter (added in slice 13.3);
  `UITheme` rebuilds clobber overrides (batched in slice 13.5).
- **Slice plan.** 13.1 Settings primitive + atomic-write + config-
  path helper factoring; 13.2 video runtime apply; 13.3 audio +
  accessibility apply; 13.4 input bindings JSON; 13.5 Settings UI
  wiring + Restore Defaults. Five slices, each independently
  testable and commitable. ~68 new tests planned across all five.

### 2026-04-22 Phase 10 — Text rendering bullet (TrueType fonts)

Documentation-only tick. The roadmap's Phase 10 Features →
"Text rendering (TrueType fonts)" bullet is now checked. The
underlying implementation (`engine/renderer/font.{h,cpp}` +
`engine/renderer/text_renderer.{h,cpp}` — FreeType-backed TTF
loader + 2D/3D text rendering + glyph atlas) shipped earlier as
part of Phase 9C / 9F / 10 UI work and is exercised by
`tests/test_text_rendering.cpp` and every menu / HUD / FPS counter
/ interaction prompt built on top of it. The design doc for the
slice-12 UI system called this out (§2 inventory: "The next
roadmap bullet 'Text rendering (TrueType fonts)' is quietly
already done"); this entry formally retires the bullet so the
remaining Phase 10 Features list reflects actual outstanding work
(scene config, settings, loading screens, info plaques).

### 2026-04-21 Phase 10 UI — Toasts + HUD + editor panel (slices 12.3–12.5)

Closes the "In-game UI system" roadmap bullet. Slices 12.1 (pure
`GameScreen` state machine) and 12.2 (`UISystem` screen stack + Engine
integration + menu-prefab signal wiring) landed earlier in the same
day; these three close the remaining gaps identified in
`docs/phases/phase_10_ui_design.md` §2 (inventory).

- **Slice 12.3 — Notification toast primitives.** New
  `engine/ui/ui_notification_toast.{h,cpp}`:
  - `NotificationSeverity::{Info, Success, Warning, Error}` plus
    `Notification { title, body, severity, durationSeconds }`.
  - `NotificationQueue` — FIFO with `DEFAULT_CAPACITY = 3`
    (mental-model parity with `SubtitleQueue::DEFAULT_MAX_CONCURRENT`),
    push-newest / drop-oldest eviction, `advance(dt, fadeSeconds)` tick.
  - Pure `notificationAlphaAt(elapsed, duration, fade)` envelope:
    fade-in → plateau → fade-out. `fade ≤ 0` collapses to a
    rectangle (reduced-motion snap); short durations degenerate to
    a triangle so an in-and-out ramp still happens.
  - `UINotificationToast` — `UIElement` subclass rendering one
    `ActiveNotification` as a panel + left-edge severity accent
    strip + title label + optional body. Alpha multiplies every
    drawn colour so the envelope fade is one knob. Accessibility
    role `Label`; `label` carries the title, `description` carries
    the body so a future TTS bridge announces the whole entry in
    one utterance.
  - `UISystem::update` now advances the queue against
    `UITheme::transitionDuration` each frame.

- **Slice 12.4 — Default HUD prefab.** New
  `buildDefaultHud(canvas, theme, textRenderer, uiSystem)` in
  `engine/ui/menu_prefabs.{h,cpp}`:
  - Crosshair at `CENTER` (theme-coloured, small).
  - FPS counter at `TOP_LEFT`, **hidden by default** (debug-only).
  - Interaction-prompt anchor — transparent `UIPanel` at
    `BOTTOM_CENTER`, 4 body-lines above the bottom edge — reserved
    slot for game code's `UIInteractionPrompt` widgets.
  - Notification stack — `UIPanel` container at `TOP_RIGHT` with
    three pre-created `UINotificationToast` children (matching the
    queue cap), all at alpha 0 until populated.
  - `GameScreen::Playing` now has a built-in `ScreenBuilder` default
    that points at `buildDefaultHud`, so `setRootScreen(Playing)`
    yields a working HUD without any game-project plumbing.

- **Slice 12.5 — Editor `UIRuntimePanel`.** New
  `engine/editor/panels/ui_runtime_panel.{h,cpp}`, four tabs
  mirroring the `AudioPanel` discipline:
  - **State** — current root / top-modal readout, a button grid
    firing every `GameScreenIntent`, and a 20-entry scrollback
    recording every `(from, to, intent)` transition with a Clear
    button.
  - **Menus** — combo selector for MainMenu / Paused / Settings
    preview, "Rebuild" button, live element-count readout. The
    offscreen composite FBO path is left as an explicit TODO
    (pending editor-viewport cooperation); the structural readout
    lands now so prefab changes are visible without a game build.
  - **HUD** — four checkboxes (crosshair / FPS counter /
    interaction anchor / notification stack) that write through to
    the live `UISystem` canvas when the root screen is `Playing`.
  - **Accessibility** — scale-preset combo + high-contrast and
    reduced-motion checkboxes that call straight into
    `UISystem::setScalePreset` / `setHighContrastMode` /
    `setReducedMotion`, so a user can compose all three transforms
    and see every menu prefab + the HUD react immediately.
  - `Editor` gains `setUISystem(UISystem*)` and
    `m_uiRuntimePanel` is drawn from the main editor loop; the
    engine wires `setUISystem(m_systemRegistry.getSystem<UISystem>())`
    next to `setAudioSystem`.

- **Tests (new, ~45 cases).** `tests/test_notification_queue.cpp`
  covers severity labels, FIFO eviction, capacity changes,
  negative-duration clamp, the full alpha envelope (ramps /
  plateau / reduced-motion snap / short-duration triangle /
  past-expiry zero), severity → theme colour mapping under default
  and high-contrast palettes, and every `UINotificationToast`
  update path (title-only, title+body, alpha-only no-rebuild fast
  path, alpha clamp). `tests/test_default_hud.cpp` pins the four
  root elements, their expected anchors, the FPS-hidden invariant,
  the transparent interaction anchor, the three-slot notification
  stack, and the `Playing`-defaults-to-HUD screen-builder wiring.
  `tests/test_ui_runtime_panel.cpp` covers panel open/close, the
  screen-log capacity cap, menu-preview rebuild across all three
  menus, HUD toggle round-trips, the `applyHudTogglesTo` clamp to
  `min(canvasCount, HUD_ELEMENT_COUNT)`, and the no-op guard when
  the root screen is not `Playing`.

- **Roadmap.** Phase 10 Features → "In-game UI system (menus, HUD,
  information panels/plaques)" is now checked. Remaining
  unchecked bullets in Phase 10 Features: text rendering,
  scene/level configuration, settings system, loading screens,
  information plaques.

### 2026-04-21 Phase 10 fog — Accessibility transform (slice 11.9)

Third Phase 10 fog slice. The accessibility-settings struct shipped
ahead of the fog feature (`PostProcessAccessibilitySettings`) already
carried `fogEnabled`, `fogIntensityScale`, and `reduceMotionFog`
fields with unit-tested defaults, but nothing *applied* those flags —
the GPU simply uploaded whatever was authored. This slice closes the
gap so a user who opens Settings → Accessibility and toggles the fog
sliders actually sees the render change.

- `engine/renderer/fog.{h,cpp}` — new `FogState` struct (a snapshot of
  every authorable fog parameter: mode + distance params + height-fog
  enable/params + sun-inscatter enable/params) plus the pure-function
  `applyFogAccessibilitySettings(authored, settings) → effective`
  transform. Rules:
  - `fogEnabled = false` is the **master switch** — every layer goes
    off, ignoring intensity + reduce-motion. The one-click
    accessibility toggle is unambiguous regardless of flag order.
  - `fogIntensityScale` scales per-layer:
    - **Linear distance fog** — `end` is pushed outward by
      `start + (end - start) / scale` (scale 0.5 → roughly half the
      perceived density, scale 1 → identity). `scale ≤ 1e-3`
      collapses to `FogMode::None` (avoids a divide-by-zero and
      gives the expected "no fog" experience at the floor).
    - **Exponential / Exponential² distance fog** — density is
      multiplied by scale. scale = 0 produces density 0 which is
      pass-through in `computeFogFactor`.
    - **Height fog** — both `groundDensity` and `maxOpacity` scale
      so the transmittance floor can't pin a ghost layer at scale 0.
    - **Sun inscatter lobe** — colour (not exponent) scales so the
      lobe *shape* stays authored but peak brightness dims.
  - `reduceMotionFog = true` further halves the sun-inscatter colour
    (on top of intensity scale), matching WCAG 2.2 SC 2.3.3 / Xbox
    AG 117 photosensitivity guidance that restricts rapid-onset
    flashing. Distance + height fog are frame-static so the flag is
    a no-op for them today; volumetric fog (slice 11.6+) will
    consult the same flag for temporal reprojection disable.

- `engine/renderer/renderer.{h,cpp}` — adds
  `setPostProcessAccessibility(settings)` / `getPostProcessAccessibility()`
  plus the `m_postProcessAccessibility` member. The composite-pass
  upload now builds a `FogState` from the authored members, runs the
  transform, and uploads the effective values. Authored state is
  **never mutated** — users can toggle accessibility without losing
  their scene-authored look.

- `tests/test_fog.cpp` — 12 new `FogAccessibility` cases:
  `DefaultsArePassThrough`, `MasterDisableCollapsesEveryLayer`,
  `IntensityHalfScalesExponentialDensity`,
  `IntensityZeroTurnsExponentialDensityOff`,
  `IntensityHalfPushesLinearEndOutward`,
  `IntensityZeroCollapsesLinearToNone`,
  `IntensityHalfScalesHeightFogGroundDensityAndMaxOpacity`,
  `IntensityScalesSunInscatterColourNotExponent`,
  `ReduceMotionFogHalvesSunInscatterColour`,
  `ReduceMotionFogDoesNotAffectDistanceOrHeightFog`,
  `SafePresetProducesHalfIntensityReducedMotionFog` (end-to-end via
  `safeDefaults()`), `MasterDisableBeatsIntensityOneAndReduceMotion`
  (flag-precedence guard). All 48 fog-related tests pass.

Corresponds to slice 11.9 in `docs/phases/phase_10_fog_design.md`. Remaining
non-volumetric fog slices: 11.5 (screen-space god rays) and 11.10
(editor FogPanel). Volumetric slices 11.6 – 11.8 are the heavy-lift
remainder of Phase 10 fog.

VESTIGE_VERSION: 0.1.7 → 0.1.8

### 2026-04-21 Phase 10 fog — Shader integration (distance + height + sun inscatter)

Second Phase 10 fog slice. The CPU-side primitives shipped in the
previous slice (`Vestige::computeFogFactor`,
`computeHeightFogTransmittance`, `computeSunInscatterLobe`) are now
evaluated by the final composite shader and produce a visible
contribution on screen. Only the non-volumetric fog stack — volumetric
froxels and god-rays remain deferred per the
`docs/phases/phase_10_fog_design.md` 10-slice rollout plan.

- `assets/shaders/screen_quad.frag.glsl` — adds `u_fogMode`,
  `u_fogColour`, `u_fogStart`, `u_fogEnd`, `u_fogDensity`,
  `u_heightFogEnabled` (+ colour / Y / density / falloff / maxOpacity),
  `u_sunInscatterEnabled` (+ colour / exponent / startDistance),
  `u_sunDirection`, `u_fogDepthTexture` (unit 12, shared with SSAO /
  contact shadows and re-bound in the composite for Mesa declared-
  sampler safety), `u_fogInvViewProj`, `u_fogCameraWorldPos`. GPU
  formula ports `fog.cpp` byte-for-byte. Composition order matches
  `docs/phases/phase_10_fog_design.md` §4: SSAO → contact shadows → **fog
  mix** → bloom add → exposure → tonemap → LUT → colour vision →
  gamma. Bloom therefore samples fogged radiance in linear HDR, which
  is the UE / HDRP convention.

- Reverse-Z world-space reconstruction — `u_fogInvViewProj` takes the
  per-pixel NDC + depth back to world space, so the height-fog ray
  integral uses real world-Y rather than a view-space proxy. Sky
  pixels (reverse-Z depth == 0) skip fog so the skybox colour passes
  through untouched.

- `engine/renderer/fog.{h,cpp}` — new `FogCompositeInputs` struct and
  `composeFog(surfaceColour, inputs, worldPos)` helper that mirror the
  GLSL composite byte-for-byte. Acts as the shared CPU / GPU spec —
  `test_fog.cpp` pins the CPU form, the shader pins the GPU form, and
  the unit tests catch drift between the two.

- `engine/renderer/renderer.{h,cpp}` — new `FogMode` / `FogParams` /
  `HeightFogParams` / `SunInscatterParams` state plus `setFogMode` /
  `setFogParams` / `setHeightFogEnabled` / `setHeightFogParams` /
  `setSunInscatterEnabled` / `setSunInscatterParams` setters (and
  matching getters). Composite uniforms are pushed each frame between
  the contact-shadow and LUT uniform blocks. `m_cameraWorldPosition`
  is cached inside `renderScene()` when not on an override view
  (cubemap-face captures skip fog — the state only matters for the
  main composite).

- 7 new `FogComposite` unit tests — all-disabled identity; distance
  fog at far-end gives pure fog colour; distance fog near camera
  gives pure surface; sun-inscatter warps distance-fog colour to the
  sun tint at `cosθ=1`; height-fog fully obscures surface when
  ground-density is saturated; exact 50/50 two-layer composition
  algebra (0.25, 0.25, 0.5 expected from 0.5·(red,green) mixed with
  0.5·blue); zero-view-distance is a pass-through even when every
  layer is enabled.

All 2436 unit tests pass (2437 total, 1 pre-existing GPU-only skip).

VESTIGE_VERSION: 0.1.6 → 0.1.7.

### 2026-04-21 Roadmap — Add Phase 10.5 Editor Usability Pass

New phase inserted between Phase 10 (Polish and Features) and Phase 11
(Gameplay Systems). Scope principle: no new major features — every
item is about making existing editor functionality findable, obvious,
and fast. Sections:

- Discoverability (command palette, contextual help, searchable
  settings, panel launcher, in-editor glossary).
- Onboarding (first-run dialog, guided tour, sample scenes,
  opt-in local-file telemetry).
- Workflow ergonomics (keyboard parity, chord shortcuts, universal
  undo/redo, unified copy/paste, drag-and-drop, multi-select,
  auto-save, project-relative paths).
- Tooltips & contextual help (every widget, status-bar hints,
  inline warnings, "why is this greyed out?").
- AI assistance integration hooks (editor-exposed command API,
  scene-state snapshot format, optional chat panel, prompt
  templates, keyboard agent invocation). Rule: editor must be
  fully functional without AI.
- Performance & responsiveness (per-panel ms budgets, async
  imports, incremental saves, aggressive panel collapse).
- Editor-side accessibility (scaling presets, high-contrast mode,
  screen-reader labels on ImGui widgets, colourblind-safe gizmos,
  keyboard-only workflow).
- Docs surface (in-editor markdown browser, inline video tooltips,
  troubleshooting decision tree).

Milestone: a person who has never opened Vestige can follow the
first-run tour and produce a buildable scene without reading source
code or external tutorials. Keyboard-only users can drive every
action without a mouse.

### 2026-04-21 Formula Workbench 1.17.0 — Weighted LM, max-abs metric, step sweeps

Three backwards-compatible extensions surfaced by the Phase 10 fog
research (`docs/phases/phase_10_fog_research.md` §8 /
`docs/phases/phase_10_fog_design.md` §9). All three unlock rendering-formula
fits (phase functions, tonemap curves, BRDF lobes) that the existing
fitter could almost — but not quite — handle. Prepares the Workbench
for the Schlick-to-Henyey-Greenstein phase-function fit in Phase 10's
volumetric-fog slice.

- **Weighted LM** — `CurveFitter::fitWeighted` new overload in
  `engine/formula/curve_fitter.{h,cpp}`. Per-sample weight vector
  parallel to data; minimises `sum(w_i · r_i²)`. Empty / mismatched
  weights degrade to uniform LM. Negative / non-finite weights clamp
  to 0. Reported rmse / maxError / rSquared stay unweighted so the
  numbers remain comparable across fits.
- **`max_abs_error_max`** — new optional expected-block field in
  reference-case JSON. Checks `FitResult::maxError` (already
  computed) and fails when worst-case residual exceeds bound.
  Rendering fits fail on worst-case error, not mean. Default
  `+infinity` keeps existing cases unchanged.
- **Step-based input sweeps** — optional `step` field on
  `InputSweep` alongside `min` / `max` / `count` / `values`. Three
  sweep forms in priority order: explicit values → step → count.
  Endpoint always included (tail sample appended if range isn't an
  integer multiple of step).
- **Documented N-dimensional Cartesian product** — harness already
  supported multi-axis sweeps via multi-key `input_sweep`; now has
  unit-test coverage.
- **Tests** — 5 new curve-fitter tests (weighted path, empty-weights
  parity, mismatch-falls-back-to-uniform, zero-weight-drops-row,
  negative-weights-clamp-to-zero, skewed-data weighted optimum); 7
  new harness tests (step endpoint, non-divisible tail, step=0
  fallback, 2-axis cardinality, max-abs JSON parse, max-abs default
  infinity, weights mismatch failure, uniform weights pass-through).

WORKBENCH_VERSION: 1.16.0 → 1.17.0.

### 2026-04-21 Phase 10 fog — Non-volumetric foundation (distance, height, sun inscatter)

First Phase 10 fog slice. Ships the pure-function primitives for the
three canonical distance-fog modes, the Quílez analytic exponential
height-fog integral, and the UE-style directional sun-inscatter lobe —
plus accessibility toggles so users with motion / contrast sensitivity
can tune the look without losing it entirely.

Follows the Phase 10 audio cadence: ship pure-function primitives
first (exhaustively tested, editor + tests can exercise the math),
wire into the GPU composite in a follow-up slice.

- `docs/phases/phase_10_fog_research.md` — 2,400-word research report with 20
  citations across UE5 Exponential Height Fog, Unity HDRP, Godot 4,
  Wronski 2014 and Hillaire 2015 (volumetric), Mitchell 2008 (god
  rays), Quílez 2010 (height-fog integral), D3D9 fog-formula spec,
  and accessibility standards (WCAG 2.2 SC 2.3.1 / 2.3.3, Xbox AG
  117/118, Game Accessibility Guidelines).
- `docs/phases/phase_10_fog_design.md` — 10-slice rollout plan, HDR
  composition order, performance budgets per slice, Workbench
  applicability analysis, and three proposed Workbench improvements
  (2D input grids, max-abs-error metric, weighted-LM support).

- `engine/renderer/fog.{h,cpp}` — pure-function primitives:
  * `FogMode` enum (`None` / `Linear` / `Exponential` /
    `ExponentialSquared`) + `FogParams` (colour, start, end,
    density).
  * `computeFogFactor(mode, params, distance)` — canonical
    Linear / GL_EXP / GL_EXP2 formulas (OpenGL Red Book §9; D3D9
    fog-formulas). Returns surface *visibility* in `[0, 1]`. Guards
    degenerate params (start==end, negative density, negative
    distance) with sensible pass-through behaviour.
  * `HeightFogParams` + `computeHeightFogTransmittance` — closed-form
    Quílez integral of `d(y) = a·exp(-b·(y - fogHeight))` along a
    view ray. Uses `expm1` for numerical stability near
    `density·rayDirY·rayLength ≈ 0`. Separate horizontal-ray branch
    collapses to Beer-Lambert when `|rd.y| < 1e-5` so the shader
    doesn't spike at the horizon line. `maxOpacity` clamp matches UE
    `FogMaxOpacity` so the sky doesn't fully vanish on long
    sightlines.
  * `SunInscatterParams` + `computeSunInscatterLobe` — cosine-lobe
    directional scattering (UE "DirectionalInscatteringColor"
    pattern). Zero below `startDistance`, zero on backlit rays.
  * `applyFog(surface, fog, factor)` — CPU mirror of GLSL
    `mix(fog, surface, factor)` with `[0, 1]` clamp.
  * `fogModeLabel(mode)` — stable strings for the editor + tests.

- `tests/test_fog.cpp` — 29 headless unit tests covering:
  * Label stability across every enum value.
  * `None` mode pass-through at any distance.
  * Zero/negative distance pass-through for every mode.
  * Linear knees: unity below `start`, zero at `end`, 0.5 at
    midpoint, zero-span returns unity, clamped past `end`.
  * Exponential: factor = 0.5 when `density·d = ln 2`,
    zero-density returns unity, negative-density clamps to zero,
    monotonic decay across 200 samples.
  * Exponential-squared: factor = `exp(-1)` at `density·d = 1`,
    softer onset than GL_EXP at matching density (the defining
    property of the squared form), monotonic decay.
  * `applyFog` byte-for-byte parity with GLSL `mix()` at
    factor ∈ {0, 0.5, 1} and out-of-range clamp.
  * Height fog: zero-length / zero-density pass-through, monotonic
    decay across distance, horizontal-ray ↔ Beer-Lambert equivalence,
    thinner at altitude, maxOpacity floor, small-angle ↔
    horizontal-branch agreement.
  * Sun inscatter: zero inside start distance, unity when looking
    into sun, zero on backlit, tighter lobe at larger exponent,
    negative exponent defensive clamp.

- `engine/accessibility/post_process_accessibility.{h,cpp}` —
  three new fields: `fogEnabled` (default `true`),
  `fogIntensityScale` (default `1.0`), `reduceMotionFog` (default
  `false`). Rationale documented in the header — disabling fog
  entirely creates a harsh fog-horizon cutoff that's *worse* for
  low-contrast-sensitivity users than keeping fog on at half
  density. `safeDefaults()` therefore keeps fog on, halves density
  (`fogIntensityScale = 0.5`), and enables reduced-motion mode so
  the (future) volumetric temporal reprojection and sun-inscatter
  lobe can't flash on rapid camera pans.

- `tests/test_post_process_accessibility.cpp` — 4 new tests:
  defaults for the three new fields, safe-preset keeps fog on at
  half intensity, per-field equality coverage, per-field
  independence.

**Follow-up slices, explicitly deferred:**
- Shader integration (`screen_quad.frag.glsl` uniforms, depth
  reconstruction, mix-before-bloom HDR composition) — renderer
  surgery, own commit.
- God rays (Mitchell screen-space radial blur).
- Volumetric fog — froxel grid, compute-shader injection,
  Beer-Lambert accumulation, Halton-jitter temporal reprojection.
- Volumetric phase function — Schlick approximation to
  Henyey-Greenstein, **fit via Formula Workbench** per CLAUDE.md
  Rule 11. The Workbench improvements (below) land before this.
- Editor FogPanel (mirror of AudioPanel four-tab pattern).

All formulas in this slice are closed-form / textbook — no
coefficients to fit, Formula Workbench not applicable (the
Workbench-fit slice is the Schlick-to-HG approximation in
volumetric-fog).

### 2026-04-21 Phase 10 audio — Editor AudioPanel closes Phase 10 audio

Tenth Phase 10 audio slice. Ships the last remaining bullet
("Editor integration") and with it, all of Phase 10 audio.

- `engine/editor/panels/audio_panel.{h,cpp}` — new `AudioPanel`
  class following the `NavigationPanel` pattern: non-GL state
  (mixer, ducking, zone lists, mute/solo sets, overlay toggle)
  is exposed through getters so unit tests exercise every
  mutator without an ImGui context.
- Four tabs:
  * **Mixer** — per-bus sliders (Master / Music / Voice / Sfx /
    Ambient / UI), dialogue-duck trigger checkbox, attack /
    release / floor sliders, live current-gain readout.
  * **Sources** — iterates the active scene via
    `Scene::forEachEntity`, displays each `AudioSourceComponent`
    with per-entity Mute + Solo checkboxes, volume / pitch /
    min-max-distance sliders, and the attenuation-model label.
  * **Zones** — editor-draft reverb zones (name + center +
    core-radius + falloff-band + preset combo) and ambient zones
    (name + center + clip path + radii + max volume + priority);
    add / remove / select with selection-shift-on-remove so the
    selected index stays on the intended zone when an earlier
    entry is removed.
  * **Debug** — audio-availability indicator, distance model,
    Doppler factor, speed of sound, HRTF mode + status +
    dataset + available-dataset enumeration, viewport overlay
    toggle for the zone falloff spheres.
- `computeEffectiveSourceGain(entityId, bus)` — panel exposes
  the routing math so the AudioSystem can consult it for
  live playback gain decisions. Rules (matching every DAW's
  convention): mute beats solo (hard kill), solo-exclusive
  routing when any source is soloed, otherwise
  `master · bus · duckGain` clamped to [0, 1].
- Engine wiring: `Editor::setAudioSystem(AudioSystem*)` mirrors
  `setNavigationSystem`. `Engine::initialize` calls
  `setAudioSystem(m_systemRegistry.getSystem<AudioSystem>())`.
  Editor's main draw loop calls `m_audioPanel.draw(m_audioSystem,
  scene)` right after the NavigationPanel.
- `tests/test_audio_panel.cpp` — 18 headless tests: defaults
  (closed / empty zone lists / −1 selections / mixer unity /
  duck untriggered at 1.0), open/close + toggle, reverb zone
  add-returns-index + remove-shifts-selection-down +
  remove-selected-clears-selection + out-of-range no-op, ambient
  zone mirror of same invariants, mute/solo set state
  operations + `hasAnySoloedSource` flag, effective-gain routing
  (muted = 0, solo-exclusive, mute-beats-solo convention, bus ×
  ducking product, [0, 1] clamp), and overlay toggle.

This closes Phase 10 audio. The final audio suite covers:
distance attenuation curves (Phase 10.1), Doppler shift
(10.2), HRTF selection (10.3), material-based occlusion /
obstruction (10.4), reverb zones (10.5), environmental ambient
(10.6), dynamic music (10.7), mixer buses + ducking + voice
eviction (10.8), streaming-music decode state machine (10.9),
and now the editor surface (10.10). Ten slices, 173 new unit
tests, 2384 tests passing overall.

### 2026-04-21 Phase 10 audio — Streaming-music decode state machine

Ninth Phase 10 audio slice. Closes the "Audio engine integration"
parent bullet in ROADMAP.md by landing the last missing sub-item
(streaming playback for music — the one-shot path and the
`AudioSourceComponent` were already in place).

- `engine/audio/audio_music_stream.{h,cpp}` — `MusicStreamState`
  models the decoder-side pipeline independent of OpenAL. Tracks
  `totalFramesDecoded`, `totalFramesConsumed`, `sampleRate`,
  `loopCount`, `maxLoops` (−1 = infinite, 0 = one-shot),
  `minSecondsBuffered` / `maxSecondsBuffered` targets,
  `framesPerChunk`, and an explicit `finished` flag set when the
  consumer has drained everything after EOF.
- `notifyStreamFramesConsumed(state, n)` advances the consumer
  cursor and flips `finished` once `trackFullyDecodedOnce &&
  consumed >= decoded`. `notifyStreamFramesDecoded(state, n,
  eofReached)` advances the decoder cursor and increments
  `loopCount` each time the decoder reports EOF.
- `computeStreamBufferedSeconds(state)` returns
  `(decoded − consumed) / sampleRate`, guarded against zero
  sample rate and consumer overrun (defensive floor at 0 rather
  than negative).
- `planStreamTick(state, decoderAtEof)` is the pure-function
  policy brain that the engine-side MusicPlayer calls once per
  update. Decision tree:
    1. Stream already `finished` → return `trackFinished`.
    2. Buffered seconds ≥ `maxSecondsBuffered` → back-pressure,
       no decode work.
    3. `decoderAtEof` + loops exhausted → mark `finished`.
    4. `decoderAtEof` + loops remaining → `rewindForLoop` +
       request a chunk after the seek.
    5. Otherwise → request one chunk (rounded up to
       `framesPerChunk`) to move toward `minSecondsBuffered`.
  One chunk per tick so a slow frame doesn't avalanche decoder
  work.
- `tests/test_audio_music_stream.cpp` — 16 new tests: buffered
  seconds at start / mid-stream / zero-sample-rate /
  consumer-overrun, notify counters (consumed advance, decoded
  advance + loopCount on EOF, finished after full drain,
  not-finished until full drain, not-finished if EOF not seen),
  plan back-pressure at cap, plan chunk-refill below min, plan
  refill after consumer drain, plan rewinds on EOF under
  infinite policy, plan finishes on EOF when loops exhausted,
  finite-loop policy allows exact N playthroughs, finished
  stream keeps reporting finished.

Also closes the ROADMAP bullet "Audio engine integration":
OpenAL Soft (zlib license) chosen over FMOD for MIT-open-source
compatibility; no runtime licensing concerns for the Steam
launch path. One-shot playback already shipped in Phase 9C via
`AudioEngine::playSound` + `AudioClip::loadFromFile`; streaming
playback lands now via the primitives above; the
`AudioSourceComponent` has been accreting fields across the
Phase 10 audio slices (attenuation / velocity / occlusion).

Per CLAUDE.md Rule 6: ratio / threshold / integer counters —
no coefficients to fit.

### 2026-04-21 Phase 10 audio — Mixer buses, ducking, voice eviction

Eighth Phase 10 audio slice. Ships the three primitives the
engine-side AudioSystem needs to route sources into mixer buses,
duck ambient while dialogue plays, and pick which voice to drop
when the OpenAL source pool is full.

- `engine/audio/audio_mixer.{h,cpp}`:
  * `SoundPriority` enum (Low / Normal / High / Critical) +
    `soundPriorityRank(p)` returning 0..3. Used as the dominant
    axis of the eviction score.
  * `AudioBus` enum (Master / Music / Voice / Sfx / Ambient /
    Ui) + `AudioMixer` struct (per-bus gain table defaulting to
    1.0) + `effectiveBusGain(mixer, bus)` returning `master * bus`
    clamped to [0, 1]. Querying the Master bus returns just the
    Master gain (no Master*Master double-apply). Settings UI
    writes bus gains; the AudioSystem reads `effectiveBusGain`
    when setting `AL_GAIN` on each source.
  * `DuckingState` (currentGain + triggered) + `DuckingParams`
    (attackSeconds + releaseSeconds + duckFactor) +
    `updateDucking(state, params, dt)` — slew `currentGain`
    toward `duckFactor` (triggered) or 1.0 (released) at a rate
    that travels the full swing `(1 − floor)` in the configured
    time. Clamped to [duckFactor, 1]. Zero-duration attack /
    release uses an epsilon so the slew is fast rather than
    inf/nan. Negative dt is a no-op.
  * `VoiceCandidate` (priority + effectiveGain + ageSeconds) +
    `voiceKeepScore(v) = rank·1000 + gain·10 − age` +
    `chooseVoiceToEvict(voices)` returning the index of the
    lowest-score entry (or sentinel `-1` when empty). The 1000×
    priority weight guarantees priority dominates realistic
    gain+age combinations; gain breaks ties within a tier;
    age breaks ties within gain.
- `tests/test_audio_mixer.cpp` — 19 new tests:
  * Labels: priority labels, bus labels, priority ranks
    monotonically increasing.
  * Bus gains: default unity per bus, Master multiplies with
    each bus, Master bus ignores self-double, clamps to
    [0, 1] on both sides.
  * Ducking: attacks toward floor over the configured duration,
    releases toward unity over its own duration, clamps at
    floor (no below-floor overshoot under huge dt), clamps at
    unity, negative dt is a no-op, zero-duration falls back to
    an epsilon-guard that still lands in the valid range.
  * Eviction: empty list returns the sentinel, lower priority
    evicts before higher, within a tier the quieter voice goes
    first, within tier+gain the oldest voice goes first,
    Critical survives against a loud-fresh Low, keep-score
    ordering matches priority rank.

Per CLAUDE.md Rule 6: linear slew + product-of-bus-gains +
integer-weighted score are canonical forms with no coefficients
to fit — Formula Workbench doesn't apply.

### 2026-04-21 Phase 10 audio — Dynamic music system primitives

Seventh Phase 10 audio slice. Three pure-function / pure-data
primitives that the engine-side MusicSystem composes into an
adaptive soundtrack.

- `engine/audio/audio_music.{h,cpp}`:
  * `MusicLayer` enum (Ambient / Tension / Exploration / Combat
    / Discovery / Danger) + `MusicLayerState` (currentGain,
    targetGain, fadeSpeedPerSecond) + `advanceMusicLayer(state,
    dt)` — per-layer slew toward `targetGain` at the fade-speed
    limit, clamped to [0, 1], no overshoot. Callers can write
    `targetGain` every frame; the slew absorbs the twitchiness.
  * `intensityToLayerWeights(intensity, silence)` — maps a
    single [0, 1] gameplay signal to the per-layer mix via
    triangle envelopes with peaks at 0.00 (Ambient) / 0.25
    (Exploration) / 0.50 (Tension + Discovery as subtler bed) /
    0.75 (Combat) / 1.00 (Danger). Adjacent layers meet at
    0.5/0.5 at every midpoint so intermediate intensities are a
    genuine blend rather than one layer winning hard. The
    `silence` parameter multiplicatively scales every layer so
    scripted quiet beats drop the full mix without disturbing
    the intensity routing.
  * `MusicStingerQueue` — FIFO queue with fixed capacity
    (DEFAULT_CAPACITY=8); push-newest / drop-oldest eviction so
    the latest event always wins. `advance(dt)` decrements
    every entry's delay and returns the fired stingers in FIFO
    order. `setCapacity(n)` trims in place; `clear()` discards
    pending; negative delta is a no-op so framerate stalls can't
    mass-fire.
- `tests/test_audio_music.cpp` — 21 new tests:
  * Layer labels stable.
  * Slew: reaches target after sufficient time, no overshoot
    under large fadeSpeed, fades down as well, clamps
    currentGain to [0, 1] defensively, zero delta keeps current.
  * Intensity routing: 0.00 → Ambient only, 1.00 → Danger only,
    0.25 → Exploration peak with zero Ambient (zero crossover),
    0.125 → Ambient+Exploration blend at 0.5/0.5 (mid-envelope),
    Tension peaks at 0.5, Combat peaks at 0.75, clamps at both
    ends.
  * Silence: scales every layer down uniformly, silence=1
    collapses to zero, ratios between layers preserved under
    partial silence.
  * Stinger queue: enqueue + fire after delay, FIFO multi-fire,
    capacity-based eviction of oldest, setCapacity trims in
    place, zero capacity rejects enqueue, clear drops pending,
    negative delta does not cause fire.

Per CLAUDE.md Rule 6: triangle envelope + linear slew +
multiplicative scaling are canonical forms with no coefficients
to fit — Formula Workbench doesn't apply.

### 2026-04-21 Phase 10 audio — Environmental ambient audio primitives

Sixth Phase 10 audio slice. Ships three independent pure-function
primitives that the engine-side AmbientSystem composes into the
full ambient pipeline (no coupling between them, so each is
unit-testable in isolation).

- `engine/audio/audio_ambient.{h,cpp}`:
  * `AmbientZone` struct (clipPath + coreRadius + falloffBand +
    maxVolume + priority) with `computeAmbientZoneVolume(zone,
    distance)` reusing the reverb-zone falloff profile so both
    subsystems share a single sphere-with-linear-falloff curve.
    Priority orders overlapping zones (cave ambience overrides
    outdoor wind in the falloff band).
  * `TimeOfDayWindow` enum (Dawn / Day / Dusk / Night) +
    `TimeOfDayWeights` struct (dawn, day, dusk, night) +
    `computeTimeOfDayWeights(hourOfDay)` — triangle-envelope
    mapping of a 24-hour clock to the four windows with peaks at
    06 / 13 / 20 / 01. Weights are normalised so they sum to 1.0
    at every hour — ensures `clip.volume * weight` budgets stay
    predictable under future peak retuning. Wraps around the 24h
    clock (hour=25 ≡ hour=1, hour=-2 ≡ hour=22).
  * `RandomOneShotScheduler` (minIntervalSeconds,
    maxIntervalSeconds, timeUntilNextFire) +
    `tickRandomOneShot(scheduler, dt, sampleFn)` — cooldown
    scheduler that draws a fresh interval from [min, max] each
    time it fires, using a caller-injected uniform-sample
    function in [0, 1] so tests stay deterministic and the
    engine plugs in `std::uniform_real_distribution`. Fires at
    most once per tick so a framerate stall can't avalanche
    one-shots. Null sampler falls back to the midpoint; negative
    delta treated as zero.
- Weather-driven modulation (rain intensity, thunder, wind howl)
  deliberately *not* wired here — once the Phase 15 weather
  controller publishes its rain/wind intensity outputs, the
  engine-side AmbientSystem applies them as a thin multiplier on
  top of these primitives. Keeping the pure-function layer free
  of Phase-15 dependencies preserves headless testability.
- `tests/test_audio_ambient.cpp` — 17 new tests:
  * AmbientZone volume: inside core returns maxVolume, outside
    falloff returns 0, mid-falloff is linear, maxVolume>1 clamps.
  * TimeOfDay: window labels stable, weights always sum to 1
    (sampled every 15 min across the full day), each peak makes
    its window dominant over all others, wrap-around symmetry on
    both sides of [0, 24], midnight makes night dominate.
  * RandomOneShot: fires when cooldown expires, does not fire
    when cooldown remains, only fires once per tick even under a
    huge delta, uses sampler value to pick interval, clamps
    sampler to [0, 1], null sampler falls back to midpoint,
    negative delta is zero, draws fresh interval per fire from a
    deterministic sampler sequence.

Per CLAUDE.md Rule 6: triangle envelope + linear interpolation
are canonical forms with no coefficients to fit — Formula
Workbench doesn't apply.

### 2026-04-21 Phase 10 audio — Reverb zones with smooth crossfade

Fifth Phase 10 audio slice. Ships the preset / zone-weight / blend
primitives needed to drive EFX reverb across a scene with
continuous transitions as the listener moves between rooms.

- `engine/audio/audio_reverb.{h,cpp}` — new `ReverbPreset` enum
  (`Generic` / `SmallRoom` / `LargeHall` / `Cave` / `Outdoor` /
  `Underwater`) paired with a `ReverbParams` struct that mirrors
  the non-EAX subset of the OpenAL EFX reverb model (`decayTime`,
  `density`, `diffusion`, `gain`, `gainHf`, `reflectionsDelay`,
  `lateReverbDelay`). `reverbPresetParams(preset)` returns values
  adapted from Creative Labs `efx-presets.h` (`EFX_REVERB_PRESET_*`
  entries) — kept to the subset that round-trips through
  `AL_REVERB_*` properties so the engine stays compatible with
  drivers that don't ship EAX reverb.
- `computeReverbZoneWeight(coreRadius, falloffBand, distance)` —
  sphere-with-linear-falloff weight function. Inside `coreRadius`
  returns 1.0; between `coreRadius` and `coreRadius + falloffBand`
  decays linearly to 0.0; outside returns 0.0. `falloffBand == 0`
  gives a hard step at the radius. Negative inputs clamp.
- `blendReverbParams(a, b, t)` — component-wise linear blend across
  every field with `t` clamped to [0, 1]. The engine-side
  ReverbSystem picks the highest-weighted zone and the next-highest
  neighbour, then passes their relative weights to this function so
  the crossfade through doorways / cave mouths is continuous rather
  than stepped.
- Auto-detection of room geometry → decay time is *not* in this
  slice — that step needs physics AABBs / mesh volumes and belongs
  one layer up in the engine-side ReverbSystem. The pure-function
  layer intentionally carries no geometry awareness so tests run
  headless.
- `tests/test_audio_reverb.cpp` — 13 new tests: label stability,
  every preset stays inside sensible EFX ranges (decay [0.1, 20],
  all ratios [0, 1]), ordering invariants (SmallRoom shortest
  decay, Cave longest, Underwater strongest HF damping), weight
  falloff cases (inside core, band=0 hard step, linear mid-band,
  negative clamps), and blend math (t=0/0.5/1 + out-of-range
  clamp, plus exact equality at boundaries).

Per CLAUDE.md Rule 6: the blend is a canonical linear lerp; the
preset values come from an established industry table — no
coefficients to fit, so the Formula Workbench flow doesn't apply.

### 2026-04-21 Phase 10 audio — Material-based occlusion + obstruction

Fourth Phase 10 audio slice. Gives the engine a canonical gain /
low-pass model for sound passing through solid geometry — walls,
doors, windows, water — so the AudioSystem can set final per-source
gain and EFX filter values once the physics raycaster has measured
the obstruction.

- `engine/audio/audio_occlusion.{h,cpp}` — new
  `AudioOcclusionMaterialPreset` enum (Air / Cloth / Wood / Glass /
  Stone / Concrete / Metal / Water) paired with an
  `AudioOcclusionMaterial` struct (`transmissionCoefficient`,
  `lowPassAmount`). Preset values are calibrated for first-person
  walkthroughs (Concrete transmits 0.05 with 0.90 low-pass, Cloth
  transmits 0.70 with 0.30 low-pass, etc.) — relative ordering not
  dB-measured accuracy. `computeObstructionGain(openGain,
  transmission, fraction)` blends open-path and transmitted-path
  gain via the canonical `openGain · (1 − f · (1 − t))` form;
  `computeObstructionLowPass(amount, fraction)` produces the
  matching EFX low-pass target. Both clamp out-of-range inputs.
- `AudioSourceComponent` — new `occlusionMaterial` +
  `occlusionFraction` fields (default `Air` / 0.0 so existing
  sources stay unaffected); `clone` carries them. The
  engine-side raycaster writes these each frame; the AudioSystem
  reads them to compute the final gain + filter values.
- Diffraction explicitly *not* modelled in this layer. The
  engine-side raycaster is responsible for picking a secondary
  source position that hugs the diffraction edge and feeding that
  into the normal attenuation + obstruction path, keeping the
  pure-function layer blind to geometry for testability.
- `tests/test_audio_occlusion.cpp` — 15 new tests: label stability
  for all presets, Air is fully transparent, Concrete is the
  least-transmissive solid, Cloth is the least-muffling non-Air,
  all presets inside [0, 1] on both axes, gain blend math
  (zero-fraction / full-fraction / half-fraction), out-of-range
  clamps on both fraction and transmission, and matching coverage
  for the low-pass path.

Per CLAUDE.md Rule 6: the blend is a canonical linear form with
no coefficients to fit; the numeric preset values are judgement
calls calibrated to listening rather than laboratory measurements,
so the Formula Workbench flow doesn't apply. Values are
deliberately exaggerated over real transmission-loss tables so
material differences stay audible without pushing source gains
into headroom.

### 2026-04-21 Phase 10 audio — HRTF selection closes Spatial audio parent

Third Phase 10 spatial-audio slice. Completes the "Spatial audio"
parent in ROADMAP.md (distance attenuation + Doppler + HRTF all
shipped) and lets players opt into head-tracked stereo-headphone
rendering via the OpenAL Soft `ALC_SOFT_HRTF` extension.

- `engine/audio/audio_hrtf.{h,cpp}` — new `HrtfMode` enum
  (`Disabled` / `Auto` / `Forced`), `HrtfStatus` enum mirroring
  `ALC_HRTF_STATUS_SOFT` values (`Disabled` / `Enabled` / `Denied` /
  `Required` / `HeadphonesDetected` / `UnsupportedFormat` /
  `Unknown`), `HrtfSettings` struct (mode + preferredDataset name),
  and the pure-function `resolveHrtfDatasetIndex(available,
  preferred)` that maps a user-chosen dataset name onto the
  driver-reported list (case-sensitive; empty preferred picks index
  0; unknown name returns -1). Headless — no OpenAL linkage so the
  tests run without an audio device.
- `AudioEngine::setHrtfMode(mode)` / `setHrtfDataset(name)` store
  the desired configuration and call `applyHrtfSettings()` which
  runs `alcResetDeviceSOFT` with the appropriate attribute list
  (`ALC_HRTF_SOFT=false` for `Disabled`, unset for `Auto`,
  `ALC_HRTF_SOFT=true` for `Forced`, plus `ALC_HRTF_ID_SOFT` when a
  valid dataset is named). Extension function pointers are loaded
  via `alcGetProcAddress` after `alcIsExtensionPresent` confirms
  availability — drivers without `ALC_SOFT_HRTF` leave the pointers
  null and every HRTF method becomes a no-op.
- `AudioEngine::getHrtfStatus()` queries `ALC_HRTF_STATUS_SOFT` and
  maps it to the portable `HrtfStatus` enum so settings UI / debug
  overlays can report what the driver actually decided (e.g.
  `Forced` → `Denied` on surround output).
- `AudioEngine::getAvailableHrtfDatasets()` enumerates the driver's
  `ALC_NUM_HRTF_SPECIFIERS_SOFT` + `ALC_HRTF_SPECIFIER_SOFT` pair
  and returns a `std::vector<std::string>` — empty if the extension
  is absent or the driver ships no datasets. Index order is
  driver-defined; index 0 is the default target when the user
  hasn't picked a dataset.
- `tests/test_audio_hrtf.cpp` — 10 new headless tests: mode labels
  stable, status labels stable, default settings (`Auto`, empty
  dataset), equality considers both fields, resolver handles empty
  available list / empty preferred / exact match / unknown name /
  case-sensitivity + trailing whitespace.

Rationale for the policy layer: HRTF is markedly worse than plain
panning on speakers (the listener's own ears double-convolve the
signal), so the engine ships with `Auto` as the default — the
driver's own headphone-detection heuristic flips HRTF on when a
stereo headset is present and leaves it off otherwise. `Forced`
exists for users whose driver doesn't auto-detect headphones
reliably; `Disabled` is the escape hatch for output configurations
where HRTF would degrade rather than improve positioning.

Reference: OpenAL Soft `ALC_SOFT_HRTF` extension specification and
the accompanying `alhrtf.c` example.

### 2026-04-21 Phase 10 audio — Doppler shift for fast-moving sources

Second Phase 10 spatial-audio slice, landing the Doppler sub-bullet
under "Spatial audio" in ROADMAP.md. Gives the engine a canonical
pitch-shift formula that matches what OpenAL evaluates natively, so
CPU-side priority / preview code and GPU-side playback agree.

- `engine/audio/audio_doppler.{h,cpp}` — new `DopplerParams`
  (`speedOfSound` defaults 343.3 m/s for dry air at 20 °C,
  `dopplerFactor` defaults 1.0 matching OpenAL 1.1 defaults) and
  pure-function `computeDopplerPitchRatio(params, srcPos, srcVel,
  listenerPos, listenerVel)`. Implements the OpenAL 1.1 §3.5.2
  formula `f' = f · (SS − DF·vLs) / (SS − DF·vSs)` with velocity
  projections clamped to [−SS/DF, SS/DF]; co-located source and
  listener return unity (no well-defined axis) and `dopplerFactor
  <= 0` disables the effect entirely.
- `AudioEngine::setDopplerFactor(factor)` / `setSpeedOfSound(speed)`
  push the values to `alDopplerFactor` / `alSpeedOfSound` and keep
  the engine's `DopplerParams` in sync with OpenAL's native state.
  `getDopplerParams()` exposes the current settings for CPU-side
  uses (virtual-voice priority, editor preview).
- `AudioEngine::setListenerVelocity(vec3)` — stores listener
  velocity; the next `updateListener` call uploads it as
  `AL_VELOCITY` (previously always hard-zero, which suppressed
  Doppler entirely).
- `AudioEngine::playSoundSpatial(path, position, velocity, params,
  volume, loop)` — new overload that sets per-source `AL_VELOCITY`
  in addition to the existing attenuation parameters. The
  velocity-less overload still zeroes `AL_VELOCITY` so stationary
  one-shots stay unaffected.
- `AudioSourceComponent` — new `glm::vec3 velocity` field (zero
  default so stationary emitters cost nothing to ship). `clone`
  carries it.
- `tests/test_audio_doppler.cpp` — 14 new tests: defaults match
  OpenAL spec, zero-velocity / co-located / disabled-factor /
  non-positive-speed pass-throughs, source-approach and
  source-recede sign conventions, listener-approach and
  listener-recede sign conventions, perpendicular motion producing
  no shift, both-approaching amplifies more than either alone,
  `dopplerFactor` scaling, and the [−SS/DF, SS/DF] velocity clamp
  for supersonic inputs staying finite and sign-correct.

Per CLAUDE.md Rule 6: the Doppler formula is canonical textbook
with no coefficients to fit, so the Formula Workbench flow (author
via fit + export) doesn't apply — the module ships as hand-written
math, matching the same treatment given to the distance-attenuation
curves in the previous slice.

### 2026-04-20 Phase 10 audio — Distance attenuation curves

First Phase 10 audio slice. Adds selectable distance-attenuation
curves for spatial sources, replacing the previous single-curve
(inverse-distance-clamped, hard-coded refDist=1 / maxDist=50)
behaviour with three canonical curves + a pass-through.

- `engine/audio/audio_attenuation.{h,cpp}` — new `AttenuationModel`
  enum (`None` / `Linear` / `InverseDistance` / `Exponential`) +
  `AttenuationParams` (referenceDistance / maxDistance /
  rolloffFactor). Pure-function `computeAttenuation(model, params,
  distance)` reproduces OpenAL's math for CPU-side uses (priority
  sorting, virtual-voice culling, editor preview).
- `alDistanceModelFor(model)` maps each model to the matching
  `AL_*_DISTANCE_CLAMPED` constant, returned as `int` so the header
  doesn't pull in `<AL/al.h>`.
- `AudioEngine::setDistanceModel(model)` swaps the engine-wide
  curve (defaults to `InverseDistance`, matching the Phase 9C
  behaviour — adoption is non-breaking).
- `AudioEngine::playSoundSpatial(path, position, params, volume,
  loop)` — new overload accepting `AttenuationParams`. Sets
  `AL_REFERENCE_DISTANCE`, `AL_MAX_DISTANCE`, `AL_ROLLOFF_FACTOR`
  per-source. The legacy `playSound` overload still ships its
  previous hard-coded values.
- `AudioSourceComponent` — new `attenuationModel` + `rolloffFactor`
  fields; `clone` carries them. Defaults match engine-wide defaults.
- `tests/test_audio_attenuation.cpp` — 15 new tests: model labels;
  model → AL-constant mapping; unity-gain-below-reference invariant
  across every curve; `None` pass-through at any distance; linear
  hits zero at max-distance, halfway point is half gain, clamps
  past max; inverse-distance matches classic formula at d=2 and
  d=5, monotonic falloff, clamps at max; exponential matches power
  formula including inverse-square at rolloff=2; flat at rolloff=0;
  clamps at max; negative-distance safety; zero-span linear safety;
  rolloff=0 flattens inverse-distance.

*Rule 11 note*: These are textbook canonical forms (OpenAL 1.1 spec
§3.4). They have no coefficients to fit against reference data, so
the Formula Workbench rule — use workbench for numerical design —
doesn't apply here. Each formula is documented inline with its
spec-section reference.

Follow-ups within the *"Spatial audio"* parent bullet: HRTF support
(OpenAL Soft ALC_HRTF_SOFT extension) and Doppler effect
(`alDopplerFactor` + per-source velocity).

### 2026-04-20 Phase 10 — DoF + motion-blur accessibility toggles

Final Phase 10 accessibility slice. Closes the last two accessibility
items on the roadmap: *"Depth-of-field toggle (off by default in
accessibility preset)"* and *"Motion-blur toggle (off by default in
accessibility preset)"*.

- `engine/accessibility/post_process_accessibility.{h,cpp}` — new
  `PostProcessAccessibilitySettings` struct with
  `depthOfFieldEnabled` + `motionBlurEnabled` bool fields, both
  defaulting to `true` (normal visual quality). `safeDefaults()`
  factory returns the struct with both flags flipped to `false` —
  the one-click "Accessibility preset" the settings screen applies
  when the user opts for the safest motion configuration.
- `tests/test_post_process_accessibility.cpp` — 5 new tests:
  both-effects-default-on (guards against a silent regression in
  shipped defaults), safeDefaults-disables-both, safeDefaults-
  distinct-from-zero-init (proves the one-click preset is not a
  no-op), equality matches all fields, per-field toggles are
  independent (migraine-from-DoF-only users can disable just one).

*Why ship the toggles before the effects?*  The DoF and motion-blur
effects themselves land in the Phase 10 Post-Processing Effects
Suite. Shipping the canonical toggle home now means (a) the settings
UI + persistence layer can wire the full accessibility preset today,
(b) user preferences survive the moment the effects appear — on
merge day each effect reads a single boolean from a settled location,
and (c) the "Accessibility preset" concept has a real type to hang
off rather than being a loose collection of individual toggles
invented on the fly.

References: WCAG 2.2 SC 2.3.3 ("Animation from Interactions"); Game
Accessibility Guidelines ("Avoid motion blur; allow it to be turned
off"); Xbox / Ubisoft accessibility guidelines (camera-blur
effects should be opt-out).

**Phase 10 accessibility complete** — all eight roadmap items shipped:
UI scale presets, high-contrast mode, colour-vision-deficiency
simulation, photosensitivity safe mode, subtitles, screen-reader
labels, remappable controls, DoF + motion-blur toggles. Suite:
2226 passing + 1 pre-existing GL-context skip.

### 2026-04-20 Phase 10 — Remappable controls (action map)

Sixth Phase 10 accessibility slice. Addresses the roadmap bullet
*"Fully remappable controls (keyboard, mouse, gamepad)"*. Ships the
data model + query path + GLFW integration; persistence and per-
game default loading are follow-ups.

- `engine/input/input_bindings.{h,cpp}` — new action-map
  architecture (Unity Input System / Unreal Enhanced Input / Godot
  InputMap pattern). `InputDevice` enum (None / Keyboard / Mouse /
  Gamepad). `InputBinding` with factory helpers (`key(glfwKey)`,
  `mouse(btn)`, `gamepad(btn)`, `none()`), equality, and
  `isBound()`. `InputAction` with id + label + category + three
  binding slots (primary / secondary / gamepad) + `matches(binding)`
  any-slot predicate.
- `InputActionMap` — insertion-order registry with a parallel
  defaults snapshot. APIs: `addAction` (re-registering an id
  replaces both the live entry and the defaults snapshot, matching
  editor hot-reload expectations), `findAction`,
  `findActionBoundTo` (reverse lookup), `findConflicts(binding,
  excludeSelfId)` (for rebind-UI "already assigned to X" warnings —
  excludes the currently-rebinding action so it doesn't flag
  itself), per-slot setters, `clearSlot(id, slot)`,
  `resetToDefaults()` (map-wide), and
  `resetActionToDefaults(id)` (single action — other user rebinds
  kept).
- `bindingDisplayLabel(binding)` — readable name for every GLFW
  key / mouse button / gamepad button. Gamepad names follow GLFW's
  Xbox layout convention (A / B / X / Y / LB / RB / D-Pad Up …);
  PlayStation users see that vocabulary per GLFW's documented
  translation. Unbound renders as em-dash "—".
- Pure-function `isActionDown(map, id, bindingChecker)` is the
  query path. `bindingChecker` is caller-supplied so tests run
  without a GLFW context. Handles null-checker + unknown-id
  gracefully.
- `engine/core/input_manager.{h,cpp}` — thin GLFW shim:
  `InputManager::isBindingDown` dispatches to
  `glfwGetKey` / `glfwGetMouseButton` / `glfwGetGamepadState` (the
  last polling every connected joystick slot so single-player
  users don't have to pick "player 1" before remaps work).
  `InputManager::isActionDown(map, id)` is a one-liner wrapping
  the free function with its own `isBindingDown` closure.
- `tests/test_input_bindings.cpp` — 30 new tests covering:
  `InputBinding` default / factory / equality; `InputAction`
  `matches()`; map insertion order; lookup; re-registration
  replacement; reverse lookup; conflict detection including
  self-exclusion; per-slot setters returning false for unknown
  ids; `clearSlot` valid + invalid indices; map-wide and single-
  action reset-to-defaults; keyboard / mouse / gamepad display
  labels; unbound em-dash; `isActionDown` true/false paths; any-
  of-three-slots sufficiency; unknown-id; no-slots-bound; null
  binding checker.

Follow-ups (intentionally not in this slice): JSON save/load of
user rebinds (trivial additional I/O layer once Phase 10's
settings-persistence story is chosen), per-game default action-map
bundles, and routing the existing `FirstPersonController` /
engine input paths through the action map (currently they still
call `isKeyDown(GLFW_KEY_W)` directly — a mechanical swap best
done as a dedicated slice so input regressions are easy to
bisect).

### 2026-04-20 Phase 10 — Screen-reader / ARIA-like UI semantics

Fifth Phase 10 accessibility slice. Addresses the roadmap bullet
*"Screen-reader friendly UI labels (ARIA-like semantic tags on
widgets where feasible)"*. Ships the metadata layer and tree-walk
enumeration that a future TTS / screen-reader bridge consumes — the
bridge itself is deferred pending a platform-dependent design
decision (AT-SPI vs. UIAutomation vs. a cross-platform VoiceOver-
style in-engine reader).

- `engine/ui/ui_accessible.{h,cpp}` — new `UIAccessibleRole` enum
  (`Button` / `Checkbox` / `Slider` / `Dropdown` / `KeybindRow` /
  `Label` / `Panel` / `Image` / `ProgressBar` / `Crosshair` /
  `Unknown`) + `UIAccessibleInfo` struct (role + label +
  description + hint + value, mirroring WAI-ARIA 1.2's
  `role / aria-label / aria-describedby / aria-keyshortcuts /
  aria-valuetext`). `uiAccessibleRoleLabel(role)` returns a stable
  human-readable string used by tests and debug panels.
- `engine/ui/ui_element.{h,cpp}` — every `UIElement` now carries
  an `m_accessible` member exposed via `accessible()` getter pair.
  New virtual `collectAccessible(vector<Snapshot>&)` walks the
  subtree and emits an entry per element that has either a non-
  `Unknown` role or a non-empty label. Hidden subtrees are skipped
  entirely (a screen reader must not announce UI the sighted user
  cannot see).
- `engine/ui/ui_canvas.{h,cpp}` — new `UICanvas::collectAccessible()`
  returns the canvas-wide flat snapshot list.
- Every shipping widget sets its role in its constructor:
  `UIButton` → Button, `UICheckbox` → Checkbox, `UISlider` → Slider,
  `UIDropdown` → Dropdown, `UIKeybindRow` → KeybindRow,
  `UILabel` → Label, `UIPanel` → Panel, `UIImage` → Image,
  `UIProgressBar` → ProgressBar, `UICrosshair` → Crosshair.
  Context-specific strings (label / value / hint) stay caller-side:
  menus set `btn->accessible().label = "Play Game"` where the
  widget is wired up.
- `tests/test_ui_accessible.cpp` — 13 new tests covering: role-label
  lookup, per-widget default role, default-empty strings, mutable
  label / description / hint, Unknown-with-empty-label omission,
  role-alone-is-enough, label-alone-is-enough, hidden-subtree
  exclusion, interactive-flag carry-over, child-order walk,
  unlabelled container passthrough, canvas enumeration, empty
  canvas returns empty vector.

Scope note: ImGui editor widgets are a separate surface. They need
per-call-site label attachment rather than per-type constructor-
set roles, so they are deliberately out of scope for this slice.

### 2026-04-20 Phase 10 — Subtitle / closed-caption queue + size presets

Fourth Phase 10 accessibility slice. Addresses the roadmap bullet
*"Subtitle / closed caption system for spatial audio cues, with size
presets (Small / Medium / Large / XL)"*.

- `engine/ui/subtitle.{h,cpp}` — headless `SubtitleQueue` FIFO with
  per-tick countdown and push-newest / drop-oldest overflow. Default
  concurrent cap is 3, matching BBC caption guidelines and the
  2–3-lines-at-once recommendation from Romero-Fresco 2019 reading-
  speed research. `clear()` for scene transitions;
  `setMaxConcurrent(n)` trims in-place if n < current size.
- `Subtitle` authored struct: `text`, `speaker`, `durationSeconds`,
  `category` (`Dialogue` / `Narrator` / `SoundCue`), and
  `directionDegrees` (0 = front, 90 = right, … — ready for spatial
  audio integration to surface a direction hint).
- `SubtitleSizePreset` ladder (`Small` 1.00× / `Medium` 1.25× /
  `Large` 1.50× / `XL` 2.00×) with `subtitleScaleFactorOf(preset)`
  helper. Ratios intentionally mirror `UIScalePreset` so a user who
  knows the UI ladder understands the caption ladder, and the two
  compose: a consumer multiplies `UITheme::typeCaption` by the
  subtitle factor, then by the UI-wide scale factor.
- `tests/test_subtitle.cpp` — 17 new tests: size-preset ladder;
  empty-queue baseline; enqueue / tick countdown; zero-second
  expiry; over-budget long-frame expiry; selective expiry; FIFO
  order; overflow eviction; `setMaxConcurrent` trim-in-place; raising
  the cap no-op; `clear`; category + spatial-direction round-trip;
  dialogue-speaker preservation; negative-duration clamp.

Rendering is deliberately out of scope for this slice — the queue is
headless so it can be unit tested without GL context and reused by any
future UI register (HUD caption strip, log overlay, etc.). Rendering
lands when audio-event wiring is designed, at which point the renderer
reads `queue.activeSubtitles()` and draws each entry at
`typeCaption × subtitleScaleFactor × uiScaleFactor` pixels.

### 2026-04-20 Phase 10 — Photosensitivity safe mode (reduced flashing)

Third Phase 10 accessibility slice. Addresses the roadmap bullet
*"Reduced-flashing / photosensitivity safe mode (caps camera shake,
strobes, muzzle-flash alpha)"*.

- `engine/accessibility/photosensitive_safety.{h,cpp}` — new
  `PhotosensitiveLimits` struct with published, research-grounded caps
  (WCAG 2.2 SC 2.3.1 "Three Flashes or Below Threshold", Epilepsy
  Society photosensitive-games guidance, IGDA GA-SIG / Xbox / Ubisoft
  accessibility best-practice bullets): max flash α 0.25, shake scale
  0.25, max strobe 2 Hz, bloom intensity scale 0.6. Four pure-function
  helpers — `clampFlashAlpha`, `clampShakeAmplitude`, `clampStrobeHz`,
  `limitBloomIntensity` — that subsystems call before handing values
  downstream. Identity pass-through when disabled — zero runtime cost.
  Per-caller override of the defaults (e.g. a horror sequence tightening
  the flash ceiling) via an optional `limits` parameter.
- `engine/ui/ui_theme.{h,cpp}` — new `UITheme::withReducedMotion()`
  pure transform that zeroes `transitionDuration` (the reduce-motion
  hook that was already flagged in the field's doc comment). Palette
  and sizing are left untouched so the transform composes cleanly.
- `engine/systems/ui_system.{h,cpp}` — `setReducedMotion(bool)` /
  `isReducedMotion()` accessibility accessors. `rebuildTheme` now
  composes **scale → high-contrast → reduced-motion**, so users can
  run any combination of the three accessibility toggles
  simultaneously.
- `tests/test_photosensitive_safety.cpp` — 13 new tests covering:
  disabled-is-identity for every helper, published default limits,
  flash-alpha ceiling clamping, shake amplitude scaling, strobe-Hz
  ceiling, bloom intensity scaling, and per-caller override of the
  defaults.
- `tests/test_ui_theme_accessibility.cpp` — 5 new tests covering:
  `withReducedMotion` zeros `transitionDuration`, leaves palette +
  sizes untouched, `UISystem::setReducedMotion` rebuilds the active
  theme, reduced-motion composes with scale + high-contrast, and
  toggling off restores the base transition timing.

Today's accessibility composition surface: UI scale 1.0×/1.25×/1.5×/
2.0× + high-contrast mode + reduced-motion mode + colour-vision-
deficiency simulation. Each stage is an independent pure transform;
all four can run simultaneously. The clamp helpers are ready for
future shake/flash/strobe systems to consult — they currently wire
only into the UI transition duration because that's the only
reduced-motion-sensitive system the engine ships today.

### 2026-04-20 Phase 10 — Colorblind simulation filter (CVD matrices)

Second Phase 10 accessibility slice. Addresses the roadmap bullet
*"Colorblind modes (Deuteranopia, Protanopia, Tritanopia LUT modes
applied post-tonemap)"*.

- `engine/renderer/color_vision_filter.h/.cpp` — new `ColorVisionMode`
  enum (`Normal`, `Protanopia`, `Deuteranopia`, `Tritanopia`) and a
  `colorVisionMatrix(mode)` lookup returning the 3×3 RGB simulation
  matrix. Coefficients are the canonical Viénot/Brettel/Mollon 1999
  dichromat projections — the dataset cited by Unity, Unreal, and the
  IGDA GA-SIG accessibility guidance. `colorVisionModeLabel(mode)`
  provides a stable string for future settings UIs.
- `assets/shaders/screen_quad.frag.glsl` — two new uniforms
  (`u_colorVisionEnabled`, `u_colorVisionMatrix`) applied between the
  artistic color-grading LUT and the sRGB gamma conversion, so the
  simulation reflects the final displayed colour. Clamped to `[0,1]`
  to contain any minor over/undershoot from the matrix multiply.
- `engine/renderer/renderer.{h,cpp}` — added `setColorVisionMode` /
  `getColorVisionMode` and `m_colorVisionMode` (default `Normal`).
  The composite pass sets `u_colorVisionEnabled=false` in the Normal
  case so the multiply is skipped — zero-cost when off.
- `tests/test_color_vision_filter.cpp` — 12 new tests covering:
  identity transform, labelling, Brettel coefficient values per mode,
  row-sum-1 invariant (equivalent to preserving achromatic input),
  characteristic dichromat projections (red→yellow for protanopes,
  green shifted toward red for deuteranopes, blue→cyan-band for
  tritanopes), and black/white fixed-point preservation across all
  three modes.

Composes with the existing UI accessibility state: a partially-sighted
user with colour-vision deficiency can run UI scale 1.5× + high-
contrast + a CVD simulation mode simultaneously; each stage is an
independent transform. The simulation is off by default; enable via
`Renderer::setColorVisionMode(ColorVisionMode::...)` or a future
settings panel.

### 2026-04-20 Phase 10 — UI scaling presets + high-contrast mode

First Phase 10 accessibility slice. Addresses two roadmap bullets
directly: *"UI scaling presets (1.0× / 1.25× / 1.5× / 2.0× — minimum
1.4× recommended for partially-sighted users)"* and *"High-contrast
mode for UI elements"*.

- `engine/ui/ui_theme.h/.cpp` — added `UIScalePreset` enum + free
  function `scaleFactorOf(preset)` returning the numeric multiplier.
  Added two pure-function transforms on `UITheme`:
  - `UITheme::withScale(factor)` — returns a copy with every pixel
    size field (buttons, sliders, checkboxes, dropdowns, keybinds,
    type sizes, crosshair, focus ring, panel borders, progress bars)
    multiplied. Palette, motion timing (`transitionDuration`), and
    font family names are intentionally left untouched.
  - `UITheme::withHighContrast()` — returns a copy with a pure-
    black / pure-white palette, full-alpha panel strokes, and a
    saturated amber accent. Sizes stay untouched so high-contrast
    composes cleanly on top of any scale preset.
- `engine/systems/ui_system.{h,cpp}` — `UISystem` now tracks a base
  theme (`m_baseTheme`), a scale preset, and a high-contrast flag.
  New API: `setBaseTheme`, `getBaseTheme`, `setScalePreset`,
  `getScalePreset`, `setHighContrastMode`, `isHighContrastMode`.
  Each setter triggers an idempotent `rebuildTheme` that composes
  `withScale` then (if enabled) `withHighContrast` onto the base.
- `tests/test_ui_theme_accessibility.cpp` — 14 new tests: preset
  factors, full-field scale coverage at 1.5×, palette-and-motion
  invariants under scale, identity-at-1.0 fixed point, high-contrast
  palette invariants (pure-black bg, pure-white text, full-alpha
  strokes, discriminable disabled text), UISystem defaults, scale
  rebuild, high-contrast rebuild, composition of the two, toggle-off
  round-trip, and `setBaseTheme` preserving active scale. Suite
  2117 → 2131.

### 2026-04-20 ROADMAP housekeeping — Phase 9F-4 checkbox flipped

Line 873 was a stale unchecked *"2D character controller"* item that
had actually been shipped in commit ec62677 (Phase 9F-4) alongside
the 2D camera. Flipped to `[x]` with a backpointer to the
implementation location and the feature set that landed (coyote
time, jump buffering, variable-jump cut, wall slide, ground/air
acceleration, ground friction).

### 2026-04-20 Cursor Bridge — MCP-driven editor tab management

Shipped a two-part local bridge that lets Claude Code (or any MCP
client) drive Cursor / VS Code tab state. A companion to the official
Claude Code extension which already handles inline diffs and
selection-as-context — this adds tab *management* (open, focus, close-
others, list, reveal) that the official extension does not expose.

Lives under `tools/cursor_bridge/`:

- `extension/` — VS Code extension, Cursor-compatible via the standard
  extension API. TypeScript, listens on `127.0.0.1:39801` (loopback
  only — no remote exposure). NDJSON protocol, one request per line:
  `{ id, command, args }` → `{ id, ok, result | error }`. Six commands:
  `ide_open_file`, `ide_focus`, `ide_close_others`,
  `ide_close_all_except`, `ide_get_open_tabs`, `ide_reveal_in_explorer`.
  Non-file tabs (settings, walkthroughs, diff editors) are left alone
  by the close helpers.
- `mcp_server/` — Node MCP server (stdio transport). Registers the six
  tools, forwards each call over TCP to the extension. Short-lived
  per-call connections + 5 s timeout so a reloaded extension doesn't
  leave the server in a bad state.
- `README.md` with install steps (sideload the .vsix, register the MCP
  server in `~/.claude/mcp_config.json`, restart Claude Code).

Both TypeScript projects compile cleanly with `npm run compile` and
ship their own `.gitignore` so `node_modules/` and `dist/` stay out of
the tree.

### 2026-04-20 Phase 9F-6 — Editor 2D panels + template dialog wiring

Shipped the editor-side hooks that let designers work with 2D scenes
without leaving the IDE.

- `engine/editor/panels/sprite_panel.{h,cpp}` — loads a TexturePacker
  JSON atlas, lists its frames, assigns the atlas (and optionally a
  specific frame) to the selected entity's SpriteComponent. Adds the
  component when the selected entity doesn't already have one.
- `engine/editor/panels/tilemap_panel.{h,cpp}` — layer list
  (active-layer picker + add), resize knobs, tile palette picker (keyed
  off `TilemapComponent::tileDefs`), and headless `paintCell` /
  `eraseCell` for the viewport brush (wired from the viewport click
  pipeline — the paint helpers are already public so scripted/tested
  flows can drive them).
- Template dialog: added `GameTemplateType::SIDE_SCROLLER_2D` and
  `SHMUP_2D` (total 6 → 8). Dispatch in `applyTemplate` routes 2D types
  to `createSideScrollerTemplate` / `createShmupTemplate` from Phase
  9F-5 instead of the 3D flow.
- 6 new tests covering atlas load, panel visibility toggles, and
  paint/erase operations. Updated `test_editor_viewers.cpp`'s
  `TemplateCount` test from 6 → 8. Full suite **2120 → 2126 passing**.

Auto-tiling, slicing from a raw PNG, and the viewport-click paint
pipeline are Phase 18 polish per the design doc.

### 2026-04-20 Phase 9F-5 — 2D game-type templates (Side-Scroller + Shmup)

Ship two starter-scene generators designers can instantiate from the
editor (9F-6 wires them into the TemplateDialog). Each template
composes the existing 2D components (SpriteComponent, RigidBody2D,
Collider2D, CharacterController2D, Camera2D, Tilemap) into a wired
scene that Just Works out of the box.

- `engine/scene/game_templates_2d.{h,cpp}`:
  - `createSideScrollerTemplate(scene, config)` — player (capsule,
    fixedRotation, CharacterController2D), ground, two platforms, and a
    smoothed-follow camera clamped to world bounds.
  - `createShmupTemplate(scene, config)` — kinematic gravity-free player,
    scrolling-backdrop tilemap on sorting layer -100, locked
    orthographic camera.
  - Optional atlas binding via `GameTemplate2DConfig`: when provided,
    the template attaches SpriteComponents with the config-specified
    frame names; when omitted the structure ships without sprites so
    designers can drop assets later.
- 9 new unit tests covering entity layout, component presence / types,
  camera configuration, and graceful no-atlas fallback.

### 2026-04-20 Phase 9F-4 — 2D camera + platformer character controller

Shipped the 2D camera (ortho smooth-follow with deadzone + world bounds)
and the platformer character controller (coyote time, jump buffering,
variable jump cut, wall slide, ground friction). Both ship as
component + free-function pairs rather than new ISystem classes —
callers decide when to step them (editor, game loop, scripted sequence)
without paying for an auto-drive in scenes that don't use them.

- `engine/scene/camera_2d_component.{h,cpp}` — orthoHalfHeight, follow
  offset, deadzone, smoothTimeSec, maxSpeed, worldBounds clamp. The
  critical-damped spring integrator is the same formula Unity's
  SmoothDamp uses; first-frame snap avoids a visible sweep-in.
  `updateCamera2DFollow(camera, target, dt)` is the step helper.
- `engine/scene/character_controller_2d_component.{h,cpp}` — tuning
  (maxSpeed, acceleration, airAcceleration, groundFriction,
  jumpVelocity, variableJumpCut, coyoteTimeSec, jumpBufferSec,
  wallSlideMaxSpeed) + runtime state (onGround, onWall,
  timeSinceGrounded, jumpBufferRemaining, jumpingFromBuffer).
  `stepCharacterController2D(ctrl, entity, physics, input, dt)` reads
  the body's current velocity, applies input + timers + friction +
  wall-slide, writes a new velocity, returns true on jump so callers
  can trigger SFX / particles.
- 16 new unit tests: camera deadzone suppression, follow after leaving
  deadzone, bounds clamp, zero-smooth instant snap, clone reset;
  controller acceleration, jump on ground, coyote-time late jump,
  buffered jump on landing, buffer expiry, variable jump cut, wall-slide
  cap, ground friction decel. Full suite **2086 → 2111 passing**.

### 2026-04-20 Phase 9F-3 — Tilemap component + renderer helper

Shipped multi-layer tilemaps with animated tiles. The tilemap is just
another consumer of the sprite atlas — tilemap cells convert into
SpriteInstance records that feed the existing SpriteRenderer, so there
is no dedicated tilemap shader or draw path. This keeps sprites and
tilemaps in a single z-ordered pass.

- `engine/scene/tilemap_component.{h,cpp}` — TilemapLayer (dense grid,
  row-major bottom-first), TileId (uint16, 0 = empty), TilemapTileDef
  (maps an ID to an atlas frame or an animated sequence),
  TilemapAnimatedTile (frame list + framePeriodSec + ping-pong flag).
  Animation time wraps at 1 hour to keep float precision tight in long
  gameplay sessions.
- `engine/renderer/tilemap_renderer.{h,cpp}` — pure helper
  `buildTilemapInstances(tilemap, worldMatrix, depth, outInstances)` —
  no GL, no state. Called by the sprite pass to emit one instance per
  visible cell. Tilemap origin = entity position; column 0 / row 0 at
  the origin.
- 12 new unit tests covering layer resize overlap, out-of-bounds set/get,
  animated-tile time-based resolution, forEachVisibleTile short-circuit,
  clone semantics, and instance-vector construction.

### 2026-04-20 Phase 9F-2 — 2D physics via Jolt Plane2D DOF lock

Shipped the 2D physics subsystem on top of the existing Jolt 5.2.0 build.
No new third-party dependency — per-body `EAllowedDOFs::Plane2D` locks Z
translation and X/Y rotation, so 2D bodies share the same broadphase,
narrowphase, and contact solver as the 3D world. A mixed 2D+3D scene now
works out of the box.

- `engine/scene/rigid_body_2d_component.{h,cpp}` — BodyType2D (Static /
  Kinematic / Dynamic), mass, friction, restitution, damping, gravity
  scale, fixedRotation, collision bits; runtime fields (bodyId,
  linearVelocity, angularVelocity) cached from Jolt each step.
- `engine/scene/collider_2d_component.{h,cpp}` — shape descriptor
  (Box / Circle / Capsule / Polygon / EdgeChain), trigger-mode sensor
  flag, zThickness + zOffset for the extruded-slab representation.
- `engine/systems/physics2d_system.{h,cpp}` — ISystem registered after
  SpriteSystem. Shares the Engine's PhysicsWorld via
  `getPhysicsWorld()`; `ensureBody` / `removeBody` / `applyImpulse` /
  `setLinearVelocity` / `setTransform` expose a 2D-native API that
  hides JPH::Vec3 plumbing. Dedicated `setPhysicsWorldForTesting` test
  seam lets the test suite spin up a standalone PhysicsWorld without
  Engine bootstrap.
- Jolt `cDefaultConvexRadius = 0.05f` collision: authored zThickness
  smaller than 0.12 is silently widened in `makeShape` so designers
  don't have to think about Jolt's internal margin.
- **15 new unit tests** — DOF lock, gravity fall, static-floor rest,
  impulse/velocity, shape coverage (box, circle, capsule, polygon,
  edge chain), degenerate-shape rejection, sensor pass-through,
  fixed-rotation lock. Full suite now **2074 tests**.

### 2026-04-20 Phase 9F-1 — sprite foundation (atlas, animation, instance-rate renderer)

Shipped the 2D-sprite rendering foundation. Sprites now have atlas-backed
frame lookup, Aseprite-compatible per-frame animation, and an instance-rate
batched renderer separate from the UI's `SpriteBatchRenderer`. Game sprites
pack one affine transform + UV rect + tint + depth per instance (80 bytes)
and draw in a single `glDrawArraysInstanced` per (atlas, pass). The
`SpriteSystem` collects, sorts, and batches — all three steps are headless
so tests validate the CPU pipeline without a GL context.

- `engine/renderer/sprite_atlas.{h,cpp}` — TexturePacker JSON loader
  (array + hash forms), pre-normalised UVs, optional per-frame pivots.
- `engine/animation/sprite_animation.{h,cpp}` — per-frame-duration clips,
  forward / reverse / ping-pong direction, loop control.
- `engine/scene/sprite_component.{h,cpp}` — attachable component with
  atlas + frameName + tint + pivot + flips + pixelsPerUnit + sorting
  layer/order + sortByY + isTransparent.
- `engine/renderer/sprite_renderer.{h,cpp}` — instance-rate VBO with a
  static 4-vertex corner quad; depth / blend state restored on `end()` so
  the sprite pass doesn't disturb the 3D pipeline.
- `engine/systems/sprite_system.{h,cpp}` — `ISystem`, registered in
  `Engine::initialize` after `NavigationSystem`. Render path not yet
  wired into the frame loop (waits for Phase 9F-4's 2D camera for a
  proper view-projection).
- `assets/shaders/sprite.vert.glsl` / `sprite.frag.glsl` — shared shader
  pair; vertex shader reconstructs the 2D affine from two packed rows to
  avoid wasted floats per instance.
- **27 new unit tests** across atlas, animation, sort/batch, instance
  packing, depth monotonicity, and component cloning. Full suite now at
  **2059 tests** (was 2032).
- Fixed a move-before-read bug in `SpriteAnimation::addClip` surfaced by
  the replace-clip test: cache the key before `std::move(clip)`.
- Design doc: `docs/phases/phase_09f_design.md`.

### 2026-04-20 Post-Phase-9E audit — formula-workbench dangling-temp fix + audit 2.14.1

Ran the full audit stack (cppcheck, semgrep p/security-audit, gitleaks,
custom `tools/audit/audit.py` tiers 2-3) against the post-Phase-9E
working tree. Baseline clean: build 0 warnings / 0 errors, 2032 tests
passing, 0 HIGH/CRITICAL from any tool. Findings breakdown:

- **Fixed — dangling const-ref to ternary temporary**
  (`tools/formula_workbench/formula_node_editor_panel.cpp:196`).
  `const std::string& sweepLabel = cond ? std::string("<auto>") :
  m_preview.sweepVariable;` technically works (the common-type
  materialised temporary gets lifetime-extended through the const ref)
  but is brittle and cppcheck flags it `danglingTemporaryLifetime`.
  Dropped the `&` — now stores by value, same cost under NRVO/elision,
  no lifetime question.
- **Audit-tool 2.14.1 — `c_style_cast` FP filter.** All 19 tier-2
  Memory-Safety matches were FPs (parameter decls with `/*comment*/`
  names that `skip_comments` preprocessed into `(float )`, plus
  function-pointer type syntax like `float (*)(float)` where the
  trailing `(float)` matched the cast regex). Tightened the regex to
  require an operand after the close paren — tier-2 finding total
  dropped 231 → 212 with zero lost signal. See
  `tools/audit/CHANGELOG.md` [2.14.1].
- **Ignored (false positives).** 83 gitleaks hits in
  `build/_deps/imgui-src/` (third-party). 2 cppcheck
  `returnDanglingLifetime` in `engine/scene/entity.cpp` — already have
  inline suppressions, manual cppcheck invocation was missing
  `--inline-suppr` (audit.py passes it correctly). 2
  `duplicateAssignExpression` on Ark-of-the-Covenant dimensions
  (1.5 cubits = 1.5 cubits per Exodus 25:10) and cube-face mip dims.
  3 semgrep hits in `tools/audit/lib/` (dedicated `run_shell_cmd`
  wrapper with explicit contract; NVD API URL uses fixed domain + url-
  encoded query + 16 MB body cap per AUDIT.md §L7).

### 2026-04-20 Phase 9E-3 runtime verification closed — node layout survives restart

Runtime-verified the Script Editor's imgui-node-editor integration end-to-end
(clean shutdown + layout restore), closing the last unchecked box under
Phase 9E-3. The shutdown SEGV fix from the earlier commit already worked,
but dragged node positions reset to the template defaults on every relaunch
because the template-load code force-called `ed::SetNodePosition` for every
node — stomping the positions the library had just restored from
`~/.config/vestige/NodeEditor.json`.

- `NodeEditorWidget` now parses `NodeEditor.json` at init and exposes
  `hasPersistedPosition(nodeId)`. The parse handles the library's
  `"node:<id>"` key format (see `Serialization::GenerateObjectName` in
  `imgui_node_editor.cpp`) and the older bare-integer form. nlohmann/json
  is already a dep; no new externals.
- `ScriptEditorPanel::renderGraph` skips the template-default seed for
  nodes that already have a saved position, so the library's
  `CreateNode` → `UpdateNodeState` path wins and the user's drags
  survive. Nodes that aren't in the settings file (fresh template on a
  clean profile) still get seeded from `ScriptNodeDef::posX/posY`, so
  multi-node templates no longer stack at the origin on first launch.
- The save-callback path merges new ids into the persisted set instead
  of replacing it, because the library serializes only nodes that have
  already been referenced via `BeginNode` / `SetNodePosition`. A save
  fired at end-of-frame before the panel has rendered any nodes would
  otherwise write an empty `"nodes"` object and clear the set we just
  populated from disk.
- Manual test (Door Opens template, node:2 dragged from (220,0) to
  (223,-153), editor closed, relaunched, template re-picked): node
  reappears at the dragged position, all links reroute correctly, no
  crash on shutdown.

### 2026-04-20 Phase 9E-5 — ScriptGraphCompiler (graph → validated IR)

Closes the "Graph compilation to executable logic (beyond expression trees)"
item under Phase 9E. Visual scripting graphs now go through a dedicated
validation + lowering pass at load time, so broken graphs (unknown node
types, dangling connections, pin-type mismatches, pure-data cycles)
surface as a single clear error before any chain runs — instead of a
partial trace mid-dispatch.

- `engine/scripting/script_compiler.h/.cpp` add `ScriptGraphCompiler`,
  `CompiledScriptGraph`, `CompiledNode`, `CompiledInputPin`,
  `CompiledOutputPin`, `CompilationResult`, and `CompileDiagnostic`. The
  compiler is stateless and never throws — even a null-registry / empty
  graph input returns a usable result with an "empty graph" warning.
- Validation passes: node type resolution against the registry, unique
  node ids, connection endpoint resolution (source + target node and pin
  names by string lookup), pin kind match (exec↔exec, data↔data), pin
  data-type compatibility (ANY wildcard, same-type, and whitelisted
  widenings — INT→FLOAT, BOOL→INT/FLOAT, ENTITY→INT, COLOR↔VEC4, and
  all types → STRING, mirroring `ScriptValue` runtime coercions so the
  compile-time check never rejects a connection the interpreter would
  accept), input fan-in ≤ 1, pure-data cycle detection via iterative
  DFS (execution cycles and execution-output fan-out are intentionally
  permitted — loops, re-triggers, and `DoOnce.Then → Anim + Sound`
  templates depend on both), entry-point discovery (event nodes, OnStart,
  OnUpdate, and anything in the `Events` category so stub events like
  OnTriggerEnter / OnCollisionEnter still register as roots), and
  reachability classification that warns on orphaned impure nodes while
  ignoring pure library helpers.
- `ScriptingSystem::registerInstance` runs the compiler and refuses to
  activate instances that produce fatal errors, logging each diagnostic
  against the graph name. Warnings still activate so library-style
  graphs with no entry points don't get silently dropped.
- `CompiledScriptGraph` stores flat index-based wiring
  (`sourceNodeIndex` / `sourceOutputPinIndex` / `targetNodeIndices`) and
  `indexForNodeId()` so future codegen or bytecode back-ends can consume
  the IR without hashing node ids or pin names.
- Tests: 16 new cases in `tests/test_script_compiler.cpp` —
  every shipped gameplay template compiles clean, every error class
  exercised (unknown type, dangling connection, duplicate node id,
  duplicate input connection forged past `addConnection`'s editor-side
  dedupe, pin kind mismatch, pin data-type mismatch, pure-data cycle),
  entry-point discovery (OnUpdate), unreachable impure node warning,
  exec fan-out accepted, exec cycle accepted, full type-compatibility
  matrix, and resolved-wiring round-trip. Full suite: 2032 / 2032 pass.

### 2026-04-20 Phase 9E — Formula Node Editor panel (visual composition, drag-drop, live preview)

Closes the three remaining `Formula Node Editor` roadmap items under
Phase 9E in one panel inside the FormulaWorkbench:

- Visual formula composition UI (ImGui node editor canvas over
  `NodeGraph`, rendering every node's pins / links from the graph's
  own port layout — same `NodeEditorWidget` used by
  `ScriptEditorPanel`, separate `ed::EditorContext` so state cannot
  leak between the two canvases).
- Drag-and-drop from the `PhysicsTemplates` catalog into the graph
  (ImGui `BeginDragDropSource` → `FORMULA_TEMPLATE` payload →
  `AcceptDragDropPayload` on the canvas child). Click-to-load is the
  keyboard-friendly fallback.
- Output-node curve preview rendered via ImPlot under the canvas;
  samples the graph across a user-configurable sweep variable + range
  + sample count and plots the result every frame.

**Files.** `tools/formula_workbench/formula_node_editor_panel.{h,cpp}`
(panel + ImGui / ImPlot rendering) and `formula_node_editor_core.cpp`
(headless state: constructor, `initialize` / `shutdown`, `loadTemplate`,
`recomputePreview`, and the `sampleFormulaCurve()` / `findOutputNodeId()`
free helpers). Split is deliberate — tests link only `core.cpp` +
`vestige_engine` and exercise the full state machine without pulling
in ImGui / ImPlot / imgui-node-editor. `Workbench` owns one instance;
`View → Node Editor` toggles visibility; lifecycle hooked through new
`Workbench::initializeGui()` / `shutdownGui()` so `ed::DestroyEditor`
runs before `ImGui::DestroyContext` (same pattern as `ScriptEditorPanel`).

**Sampler guarantees.** `sampleFormulaCurve()` never throws — all
`ExpressionEvaluator` exceptions funnel into
`FormulaCurveSample::error`. Behaviours: empty graph / missing output
node / broken tree each set a descriptive error string; constant-only
graphs fan out to a flat line instead of a single point; auto-pick
selects the first variable referenced by the tree; unknown explicit
sweep variable silently falls back to auto-pick (so stale UI selection
from a previous template doesn't flash errors); unbound variables
default to 0.0f; `sampleCount` is clamped to `[2, 4096]`.

**Tests.** 13 new tests in `tests/test_formula_node_editor_panel.cpp`
covering the sampler behaviour matrix above plus the panel's state
transitions (load / unload / sweep-range update). Monotonicity check
on `ease_in_sine`, analytical-linearity check on `aerodynamic_drag`
swept on `vDotN`. Test-suite total: 2016 / 2016 (1 pre-existing skip).

`WORKBENCH_VERSION` bumped to `1.16.0`.

### 2026-04-20 Phase 9E-4 — gameplay templates menu in ScriptEditorPanel

Wires the 5 shipped gameplay templates into the Script Editor menu bar
so they're one click away from the canvas rather than buried behind a
C++ call. New `Templates` menu (between `File` and `View`) lists
Door Opens / Collectible Item / Damage Zone / Checkpoint /
Dialogue Trigger; hovering each item shows its one-line description,
clicking replaces the current graph with the template (sets `m_dirty`
and clears `m_currentPath` so the next save prompts for a path).

### 2026-04-20 Phase 9E-4 — pre-built gameplay script templates

Designer-side starter graphs for the five gameplay patterns called out
in the Phase 9E roadmap (door that opens, collectible item, damage
zone, checkpoint, dialogue trigger). New module
`engine/scripting/script_templates.{h,cpp}` exposes:

- `GameplayTemplate` enum (five values above).
- `buildGameplayTemplate(GameplayTemplate)` → fully-wired `ScriptGraph`
  whose `.name` matches the template so loaded instances survive
  round-trip through JSON.
- `gameplayTemplateDisplayName` / `gameplayTemplateDescription` for
  editor palette presentation.

All templates start from `OnTriggerEnter` — the stub event on the
EventBus side is already registered in the node registry with the
correct pin set, so the graphs are valid *now* and fire automatically
the moment trigger / collision events are wired through.

**Template wiring summary** (per-instance property defaults set via
`ScriptNodeDef::properties` so the graph is self-explanatory):

- `DOOR_OPENS` — `OnTriggerEnter` → `DoOnce` fan-outs to `PlayAnimation`
  ("DoorOpen", blend 0.2s) and `PlaySound`
  ("assets/sounds/door_open.ogg", vol 0.8).
- `COLLECTIBLE_ITEM` — `OnTriggerEnter` → `PlaySound`
  ("assets/sounds/pickup.ogg") → `SetVariable` (score ← 1) →
  `DestroyEntity` (self, via entity-input 0 fallback).
- `DAMAGE_ZONE` — `OnTriggerEnter` → `PublishEvent` ("damage",
  payload 10).
- `CHECKPOINT` — `OnTriggerEnter` → `DoOnce` → `SetVariable`
  ("lastCheckpoint" ← piped `otherEntity`) → `PrintToScreen`.
- `DIALOGUE_TRIGGER` — `OnTriggerEnter` → `DoOnce` → `PublishEvent`
  ("dialogue_started", "greeting") → `PrintToScreen`.

Tests: 8 in `tests/test_script_templates.cpp` — each of the 5 templates
validates and every connection's pin names resolve against the
populated `NodeTypeRegistry`; JSON round-trip preserves graph shape;
metadata coverage for all enum values; a sanity invariant that every
shipped template starts from `OnTriggerEnter`. Test-suite total:
2003 / 2003 (1 pre-existing skip).

### 2026-04-20 Phase 9E — CONDITIONAL node type (formula ternary round-trip)

Closes the last lossy conversion path in the Formula Workbench → node
graph round-trip. `ExprNodeType::CONDITIONAL` (ternary `if/then/else`)
now has a dedicated node-graph representation rather than silently
falling back to `literal(0)` with a warning.

**New API.** `NodeGraph::createConditionalNode()` builds an `If` node
with 3 typed float inputs (`Condition`, `Then`, `Else`) and a single
`Result` output, categorised as `INTERPOLATION` alongside lerp /
smoothstep.

**Bidirectional conversion.** `fromExpressionTree` now emits a real
conditional node with its three branch sub-trees wired up, and
`nodeToExpr` dispatches by `operation == "conditional"` before the
generic 1-input / 2-input branches so a 3-input node doesn't fall
through to the `literal(0)` fallback. The old `Logger::warning(...)`
path (AUDIT §M10 note) is deleted; `<core/logger.h>` include in
`node_graph.cpp` removed along with it.

Tests: 4 new in `tests/test_node_graph.cpp`
(`NodeGraph_Factory.CreateConditionalNode`,
`NodeGraph_ExprTree.FromExpressionTreeConditional`,
`RoundTripConditionalExpr`, `RoundTripNestedConditional`). Suite:
1995/1995 passing (1 pre-existing skipped). Unblocks PhysicsTemplates
with ternary saturation curves.

### 2026-04-20 Phase 9C closeout — editor UI layout + theme panel

The 6th (and last) Phase 9C UI/HUD sub-item. New editor panel
`engine/editor/panels/ui_layout_panel.{h,cpp}` registered under
`Window → UI Layout`.

**Two tabs:**

- **Element tree inspector.** Given a `UICanvas*`, shows each root
  element with visibility / interactivity flags + anchor tag, click
  to select; inspector below exposes the selected element's
  `position` / `size` (drag-float), `anchor` (combo), `visible` /
  `interactive` (checkbox). Edits propagate live to the rendered
  canvas.

- **Theme editor.** Full color-picker + size-drag surface over the
  active `UITheme`: backgrounds (bgBase / bgRaised / panelBg /
  panelBgHover / panelBgPressed), strokes/rules, text hierarchy,
  accent+ink, HUD, and component sizes (button / slider / checkbox /
  dropdown / keybind / crosshair / transition duration). "Reset to
  Vellum" / "Reset to Plumbline" buttons for quick-switch between
  the two shipped registers.

Supporting change: `UICanvas::getElementAt(size_t)` added (const +
non-const) so the panel can walk the element list without owning
the canvas.

**Out of scope for this panel (follow-ups):** drag-place widget
palette and JSON canvas serialisation. Both gated on factoring the
editor's ImGui viewport out of `editor.cpp` so the panel can capture
viewport mouse events without fighting the main viewport.

Tests: 5 new (`UILayoutPanel.*` defaults + toggle;
`UICanvasAccessor.*` null-when-empty, out-of-range returns null,
returns added elements in order, const overload). Suite: 1991/1991
passing.

**Phase 9C UI/HUD is now feature-complete across all 6 sub-items.**

### 2026-04-20 Phase 9B Step 12 — ClothComponent cutover to `unique_ptr<IClothSolverBackend>`

The last deferred item from the Phase 9B GPU compute cloth pipeline.
`ClothComponent` now owns its solver polymorphically — either
`ClothSimulator` (CPU XPBD) or `GpuClothSimulator` (GPU compute) —
selected at `initialize()` by `createClothSolverBackend()` per
`GPU_AUTO_SELECT_THRESHOLD` + `GpuClothSimulator::isSupported()`.

**Interface widening.** `IClothSolverBackend` now covers the full
mutator + accessor surface needed by `ClothComponent`,
`inspector_panel.cpp`, and `engine.cpp`:

- Live tuning: `setSubsteps`, `setParticleMass`, `setDamping`,
  `setStretchCompliance`, `setShearCompliance`, `setBendCompliance`.
- Wind: `setWind`, `setDragCoefficient`, `setWindQuality`,
  `getWindVelocity` / `getWindDirection` / `getWindStrength` /
  `getDragCoefficient` / `getWindQuality`.
- Pins / LRA: `pinParticle`, `unpinParticle`, `setPinPosition`,
  `isParticlePinned`, `getPinnedCount`, `captureRestPositions`,
  `rebuildLRA`.
- Diagnostics: `getConstraintCount`, `getConfig`.
- Colliders: `addSphereCollider` / `clearSphereColliders`,
  `addPlaneCollider` / `clearPlaneColliders`, `setGroundPlane` /
  `getGroundPlane`, `addCylinderCollider` / `clearCylinderColliders`,
  `addBoxCollider` / `clearBoxColliders`.

The nested `ClothSimulator::WindQuality` enum was promoted to a
top-level `ClothWindQuality` (declared in `cloth_solver_backend.h`)
so the interface can reference it without dragging in the full CPU
implementation. `ClothSimulator::WindQuality` stays as a
backwards-compat `using` alias.

**Backend coverage:**
- CPU (`ClothSimulator`): implements the full surface — no behaviour
  change; every method now carries `override`.
- GPU (`GpuClothSimulator`): supports sphere/plane/ground colliders
  and the full live-tuning surface. Cylinder/box/mesh colliders are
  CPU-only per the design doc; GPU backend logs a one-time warning
  and drops them so call sites can drive a single code path.
  `captureRestPositions` is a no-op on GPU (rest pose is implicit
  in the CPU position mirror).

**`ClothComponent` changes:**
- `m_simulator` is now `std::unique_ptr<IClothSolverBackend>`.
- `getSimulator()` returns `IClothSolverBackend&` — call sites using
  the old `ClothSimulator&` return type get the polymorphic view
  transparently (every method they called is now on the interface).
- New `setBackendPolicy(AUTO|FORCE_CPU|FORCE_GPU)` and
  `setShaderPath(const std::string&)` setters invoked before
  `initialize()` to override the auto-select or pin GPU for tests.

**Inspector panel** updated to use the new top-level
`ClothWindQuality` enum (was `ClothSimulator::WindQuality`).

Suite: 1986/1986 still passing — the interface widening preserves
every caller's semantics. Phase 9B GPU compute cloth pipeline is
now fully end-to-end.

### 2026-04-20 Phase 9C font swap — Inter Tight / Cormorant Garamond / JetBrains Mono

Asset-side change to back the typography pairing specified in the
`vestige-ui-hud-inworld` Claude Design hand-off.

Three new OFL fonts added under `assets/fonts/`:
- **`inter_tight.ttf`** (variable weight, 568 KB) — UI default,
  rasterises cleaner at small sizes through FreeType than Arimo did.
- **`cormorant_garamond.ttf`** (variable weight, 1.14 MB) — display
  face for the wordmark + modal titles (Vellum register).
- **`jetbrains_mono.ttf`** (variable weight, 183 KB) — mono face
  for captions / micro labels / key-caps / numerics.

`default.ttf` was removed from the engine — its two call sites
(`engine/core/engine.cpp` text renderer init, `engine/editor/editor.cpp`
ImGui font load) now load `inter_tight.ttf` directly. Arimo is
preserved as `assets/fonts/arimo.ttf` for backwards-compatibility
with any external consumer that referenced the old default by path.

`assets/fonts/OFL.txt` rewritten as a consolidated manifest carrying
per-font copyright headers (Arimo, Inter Tight, Cormorant Garamond,
JetBrains Mono) above the single shared OFL 1.1 body. Each font's
Reserved Font Name is called out separately so the OFL clause-3
restriction is unambiguous.

`ASSET_LICENSES.md` and `THIRD_PARTY_NOTICES.md` updated to list all
four fonts with attributions.

**Caveat:** `TextRenderer` is still single-font today — it loads
whichever TTF was passed to `initialize()` and renders everything
through that face. The `UITheme::fontDisplay` / `fontUI` / `fontMono`
logical names are forward-looking metadata. Multi-font support
(routing labels through one face, wordmark through another) is a
separate `TextRenderer` refactor not covered by this commit.

Suite: 1986/1986 still passing (no test depended on the old
`default.ttf` path).

### 2026-04-20 Phase 9C UI batch 4 — menu prefabs (Main / Pause / Settings)

Composes the Phase 9C widget set into the three menu canvases per
the `vestige-ui-hud-inworld` Claude Design layouts.

New module `engine/ui/menu_prefabs.{h,cpp}` with three factory
functions, each taking a fresh `UICanvas` + theme + text renderer
and populating the canvas with positioned widgets:

- `buildMainMenu` — top chrome rule, "VESTIGE" wordmark + 5-item
  button list (New Walkthrough / Continue / Templates / Settings /
  Quit) on the left, continue card on the right, footer with
  keyboard shortcut hints. Quit uses `UIButtonStyle::DANGER`.
- `buildPauseMenu` — tinted scrim, centred 720×760 modal panel with
  4 corner brackets in accent (drawn as 8 thin strips), "PAUSED"
  caption + "The walk is held." headline, 7 buttons (Resume primary,
  Quit-to-Desktop danger, others default), footer line with autosave
  + slot info.
- `buildSettingsMenu` — full-bleed modal (inset 120/80 px), header
  with title + ESC close ghost button, header rule, 300-px-wide
  sidebar with 5 categories (first one accent-highlighted), vertical
  rule separating sidebar from content area, footer with dirty
  indicator + Restore Defaults / Revert / Apply buttons.

**Settings is chrome-only by design.** Per-category controls are
per-game integration — the engine can't know which settings any
given game project exposes. The chrome guarantees every game's
settings menu shares the same framing + footer language.

Builders are safe to call without a `TextRenderer*` (the nullptr
passes through to text elements which skip the draw call). This
lets game projects construct prefabs at startup before the renderer
is wired.

Tests: 6 new (`MenuPrefabs.*` covering element-count bounds for each
prefab, Plumbline-register parity, double-build duplication,
nullptr-safety). Suite: 1986/1986 passing.

**Phase 9C UI/HUD: 5 of 6 done.** Only the editor visual UI layout
editor remains as a separate larger initiative.

### 2026-04-20 Phase 9C UI batch 3 — Claude Design Vellum theme + interactive widget set

Translates the `vestige-ui-hud-inworld` Claude Design hand-off into
native engine widgets. Two visual registers (Vellum primary,
Plumbline alternative) and the full interactive widget family
needed for the menu prefabs.

**`UITheme` widening** — palette now matches the design's Vellum
register: warm bone text on deep walnut-ink, burnished-brass accent.
New fields: `bgBase`, `bgRaised`, `panelStroke`, `panelStrokeStrong`,
`rule`, `ruleStrong`, `accentInk` (text drawn on accent fills).
Component sizing tokens added (`buttonHeight`, `sliderTrackHeight`,
`checkboxSize`, `dropdownHeight`, `keybindKeyMinWidth`, etc.) +
type sizes (display 88, H1 42, body 18, caption 14, etc.) + font
family logical names (`fontDisplay = "Cormorant Garamond"`,
`fontUI = "Inter Tight"`, `fontMono = "JetBrains Mono"` —
asset-side font swap is a follow-up; the engine still renders Arimo
until the OFL fonts ship). `UITheme::plumbline()` static returns the
alternative register with cooler near-black backgrounds and the same
component sizing.

**Five new widgets:**
- `UIButton` — `.btn` family. Variants: `DEFAULT`, `PRIMARY`, `GHOST`,
  `DANGER`. State enum (`NORMAL`/`HOVERED`/`PRESSED`/`DISABLED`)
  drives colour selection. Hover renders a 4 px brass tick on the
  left edge for `DEFAULT`/`DANGER` (matches the design's `.btn::before`).
  Optional `UIButtonShortcut` renders a key-cap on the right edge.
  `small` flag toggles `.btn--sm` height.
- `UISlider` — track + accent fill + 16×16 thumb with 2 px accent
  ring + right-aligned mono value readout. Optional formatter
  callback (defaults to `"N %"`). Optional tick marks across the
  track. `ratio()` accessor exposes the clamped fill fraction.
- `UICheckbox` — 20×20 box; accent-filled with a checkmark drawn in
  `accentInk` when checked, 1.5 px stroked when unchecked. Hover
  brightens the stroke. Inline label drawn 12 px to the right.
- `UIDropdown` — 40 px tall, mono caret indicator, hover/open states
  brighten the border. Open state draws a popup menu with the option
  list (selected option in accent). `currentLabel()` returns the
  display string for the active option.
- `UIKeybindRow` — label / key-cap / CLEAR layout. Listening state
  renders "PRESS KEY..." in accent on accent-bordered key-cap.

Stylistic decisions echo the design verbatim: the accent tick on the
left edge of menu buttons, dropdown caret as an ASCII arrow until
the engine font ships arrow glyphs, key-cap as a bordered mono
fragment, hover-brightened panel-stroke language across all widgets.

**Tests:** 13 new (`UIThemeRegisters.*` covering Vellum warm-bone
text invariant, Plumbline darker-background invariant, accent /
accentInk luma contrast, and shared component sizing across both
registers; `UIButton.*` covering defaults, small-flag height,
without-theme safety; `UISlider.*` for ratio clamping + degenerate
range; `UICheckbox.*` defaults; `UIDropdown.*` `currentLabel()`
out-of-range handling + closed defaults; `UIKeybindRow.*` defaults).
Plus one `UITheme.AccentDimIsDarkerShadeOfAccent` rewrite — old test
asserted dim was translucent (my earlier batch-1 interpretation);
new design uses dim as a darker opaque shade for pressed states, so
the assertion now compares luma instead of alpha. Suite: 1980/1980
passing.

**Still pending in Phase 9C UI/HUD (in-flight):** menu prefab
factories (Main / Pause / Settings) — widgets are in place; next
commit composes them into the three menu canvases per the design's
React layouts. Editor visual UI layout editor remains a separate
larger initiative.

### 2026-04-20 Phase 9C UI batch 2 — in-world UI

Ticks the 4th of 6 remaining Phase 9C UI/HUD sub-items. Two new
elements + one extracted helper.

`ui/ui_world_projection.{h,cpp}` — pure-CPU `projectWorldToScreen()`
helper. Takes a world point + combined view-projection matrix +
viewport size, returns a `WorldToScreenResult` with the top-left-origin
screen pixel coords + NDC depth + a `visible` flag (false when the
point is behind the camera or outside the [-1, 1] NDC clip box).
Extracted as a free function so the projection + frustum-cull logic
is testable without a GL context.

`ui/ui_world_label.{h,cpp}` — `UIWorldLabel`. Anchors to a
`worldPosition`, projects each frame, and draws via
`TextRenderer::renderText2D` at the resulting screen pixel.
`screenOffset` lifts the label above the anchor (e.g. above an
entity's head). The base UIElement's `position` / `anchor` fields
are intentionally ignored — world-space anchoring takes precedence.
Off-screen / behind-camera labels are silently skipped.

`ui/ui_interaction_prompt.{h,cpp}` — `UIInteractionPrompt` extends
`UIWorldLabel`. Two text fields (`keyLabel`, `actionVerb`) compose
into "Press [keyLabel] to actionVerb". Linear distance-based alpha
fade: full opacity at `fadeNear` (default 2.5 m), zero at `fadeFar`
(default 4.0 m). Camera distance is consulted before any projection
work so off-range prompts cost nothing.

Nameplate use case is handled by `UIWorldLabel` directly — game code
calls `nameplate.worldPosition = entity.getWorldPosition() + headOffset`
each frame.

Tests: 11 new (`UIWorldProjection.*` covering behind-camera cull,
centred-when-directly-ahead, off-screen cull, NDC depth bounds,
zero-viewport defensive case; `UIInteractionPrompt.*` covering text
composition, fade-at-bounds, linear midpoint, default interactivity).
Suite: 1967/1967 passing.

**Still pending in Phase 9C UI/HUD (2 of 6):** menu system (best
driven by Claude Design mockups for the visual look first) + editor
visual UI layout editor.

### 2026-04-19 Phase 9C UI batch 1 — theme + input routing + HUD widgets

Ticks 3 of the 6 remaining Phase 9C UI/HUD sub-items.

**UITheme** (`engine/ui/ui_theme.h`) — central style struct consulted by
in-game UI elements. Bg / text / accent palettes, HUD-specific crosshair
+ progress-bar colours, default text scale + crosshair / progress-bar
sizes. `UITheme::defaultTheme()` returns sane neutrals; game projects
override per-field via `UISystem::getTheme()` (mutable ref). Marketing-
facing visual lock-in is best driven by Claude Design mockups before
freezing the final palette.

**Input routing** — `UISystem::setModalCapture(bool)` for sticky modal
capture (pause menu, dialog), `updateMouseHit(cursor, w, h)` for
cursor-over-interactive-element capture. `wantsCaptureInput()` returns
the union — game input handlers consult it each frame and skip
movement / look / fire bindings when true. The pre-existing
`m_wantsCaptureInput` field stays for ABI continuity but the canonical
sources are now the modal flag + the cursor-hit cache.

**HUD widgets** — three `UIElement` subclasses:
- `UICrosshair` — centred plus pattern with configurable arm length,
  thickness, and centre gap. Always renders at viewport centre
  regardless of the base UIElement's anchor / position (matches FPS
  reticle conventions).
- `UIProgressBar` — horizontal bar with `value / maxValue` fill ratio
  (clamped to [0,1]); separate fill / empty colours; skips the fill
  draw call when ratio == 0.
- `UIFpsCounter` — smoothed FPS via exponential moving average (caller
  feeds `tick(dt)` each frame); drawn through `TextRenderer::renderText2D`
  with `"%.0f FPS"` formatting.

**Tests:** 12 new (`UITheme.*`, `UIProgressBar.*`, `UIFpsCounter.*`,
`UICrosshair.*`, `UISystemInput.*`). Suite: 1957/1957 passing.

**Still pending in Phase 9C UI/HUD:** in-world UI (floating text,
interaction prompts), menu system (main menu / pause / settings —
Claude Design candidate for visual mockups), editor visual UI layout
editor (multi-week initiative).

### 2026-04-19 Phase 9B GPU compute cloth pipeline — feature complete

Bundles Steps 7–11 of the Phase 9B GPU cloth migration (Steps 1–6
shipped earlier today). The XPBD cloth solver is now fully
implemented on the GPU as a parallel alternative to the existing
CPU `ClothSimulator`.

**Step 7 — collision (sphere + plane + ground).** New compute shader
`assets/shaders/cloth_collision.comp.glsl`. Per-particle thread loops
over sphere + plane collider arrays (passed as a UBO at
binding 3, std140 layout, capped at 32 spheres + 16 planes). Pushes
particles to `surface + collisionMargin` and zeros inward velocity.
New mutators: `addSphereCollider`, `clearSphereColliders`,
`addPlaneCollider`, `clearPlaneColliders`, `setGroundPlane`,
`setCollisionMargin`. UBO uploaded lazily when collider state changes.
Cylinder + box + mesh colliders deferred per the design doc.

**Step 8 — normals.** New compute shader
`assets/shaders/cloth_normals.comp.glsl`. Per-particle thread walks
the (up to) 6 grid-adjacent triangles, accumulates area-weighted
face normals, normalises. Atomic-free — each particle is the sole
writer of its own normal slot. Runs once per frame (not per substep)
since normals are for rendering, not physics. Render path still goes
through `ClothComponent`'s vertex buffer for now; the SSBO-direct
render path is bundled with the deferred `ClothComponent` cutover.

**Step 9 — pins + LRA tethers.** New compute shader
`assets/shaders/cloth_lra.comp.glsl` — unilateral tethers that
activate only when a free particle has drifted past its rest-pose
distance from its nearest pin. No graph colouring needed (each
thread writes only its own particle). New `GpuLraConstraint` type
+ `generateLraConstraints()` helper. Pin support on
`GpuClothSimulator`: `pinParticle` / `unpinParticle` /
`setPinPosition` / `isParticlePinned` / `getPinnedCount`,
`rebuildLRA()`. CPU position mirror's `w` channel is the source of
truth for pin state; positions SSBO is re-uploaded when pins change.

**Step 10 — auto CPU↔GPU select factory.** New module
`engine/physics/cloth_backend_factory.{h,cpp}` with
`chooseClothBackend()` (pure CPU, testable) and
`createClothSolverBackend()` (constructs the chosen backend). Three
policies: `AUTO`, `FORCE_CPU`, `FORCE_GPU`. Threshold:
`GPU_AUTO_SELECT_THRESHOLD = 1024` particles (≈ 32×32 grid). The
`ClothComponent` swap to `unique_ptr<IClothSolverBackend>` is
intentionally a follow-up commit — the factory is in place and
unit-tested so the cutover is a one-line change at the call site
plus broadening the `IClothSolverBackend` interface to cover the
mutator surface used by `inspector_panel`.

**Step 11 — sweep.**
- `tools/audit/audit_config.yaml` gains a new `shader.ssbo_vec3_array`
  rule that flags `vec3 \w+\[\]` in `*.comp.glsl` files. std430's
  array stride for `vec3` is 16 B on Mesa AMD (and is implementation-
  defined elsewhere); the GPU cloth pipeline uses `vec4` everywhere
  with `w` as padding / inverse mass. The audit rule guards against a
  follow-up commit silently reintroducing the pitfall.
- `ROADMAP.md` Phase 9B "GPU Compute Cloth Pipeline" item ticked,
  with deferred follow-ups documented inline (GPU self-collision,
  GPU mesh-collider, GPU tearing, `ClothComponent` cutover, Vulkan
  port, perf-acceptance gate).

**Test coverage delta across Steps 7–11**: 13 new tests
(`GpuClothSimulator.*` collider defaults / accept / reject / clear /
binding pin; `GpuClothSimulator.*` pin defaults / LRA binding;
`ClothConstraintGraph.*` LRA empty / tether-every-free-particle;
`ClothBackendFactory.*` AUTO / FORCE_CPU / FORCE_GPU / no-context
fallback / threshold pin / CPU-create-and-init). Suite: **1945/1945**
passing across the full engine (up from 1899 at Step 1 entry).

**What's still gated:** the GPU backend is implemented and
unit-tested but is not yet wired into `ClothComponent::m_simulator`.
The factory exists; the call-site swap and the broader
`IClothSolverBackend` interface widening are a follow-up because
they touch every `getSimulator()` caller (especially
`inspector_panel.cpp`). When that lands, the
`docs/phases/phase_09b_gpu_cloth_design.md` § 7 perf-acceptance gates
(100×100 ≥ 120 FPS on RX 6600, etc.) become the merge criteria.

### 2026-04-19 Phase 9B Step 6: cloth_dihedral.comp.glsl + dihedral constraints

Per-quad-pair angle-based bending lands on the GPU. Different math
from the skip-one *distance* bend (Step 5): a dihedral constraint
binds two adjacent triangles via their shared edge and constrains
the angle between their face normals to a rest angle (Müller et al.
2007 — same formulation the CPU `ClothSimulator::solveDihedralConstraint`
uses, so behaviour matches).

New compute shader `assets/shaders/cloth_dihedral.comp.glsl` —
`local_size_x = 32` (smaller workgroup than the distance shader to
match the larger per-thread register footprint of 4-particle
gradient computation). Reads the dihedral SSBO, computes face
normals for both triangles, the current/rest angle delta, the four
gradient vectors, and writes corrections to all four particles.

New types in `cloth_constraint_graph`:
- `GpuDihedralConstraint` — `uvec4 p` (wing0, wing1, edge0, edge1)
  + `vec4 params` (restAngle, compliance, padding) → 32 B std430.
- `generateDihedralConstraints()` — walks the triangle index buffer,
  hashes each edge `(min(v0,v1), max(v0,v1))` into an
  `unordered_map`, and emits one constraint per edge shared by
  exactly two triangles. Boundary and non-manifold edges are skipped.
- `colourDihedralConstraints()` — same greedy 64-bit-bitset algorithm
  as the distance variant, generalised to 4 endpoints. Within a
  colour no two dihedrals touch any of the same four particles.

`GpuClothSimulator` upgrades:
- New SSBO `BIND_DIHEDRALS = 5` (32 B per constraint).
- New `m_dihedralShader`, loaded alongside the others when shader
  path is set.
- `simulate()` substep loop gains a step 4 (dihedral solve) right
  after the distance solve; same per-colour structure but smaller
  workgroup count (32 vs 64).
- New accessors `getDihedralCount()`, `getDihedralColourCount()`,
  `getDihedralsSSBO()`.
- `destroyBuffers()` and `reset()` clean up the dihedral state.

For a 4×4 grid: 21 dihedral constraints (formula `3MN − M − N` for
M=N=3). For a flat grid every rest angle is 0 — the cloth's neutral
pose is "lay flat", and the constraint pushes back proportional to
how far folded the cloth deviates from that pose.

Tests: 6 new dihedral tests in `test_cloth_constraint_graph.cpp`
(analytical count formula, flat-grid rest angle = 0, single-triangle
yields no dihedrals, the load-bearing "no shared particle within
colour" invariant on a 6×6, partition contract, struct-size pin).
2 new `GpuClothSimulator.*` tests (binding-enum pin, default-state
zero accessors). Suite: 1927/1927 passing.

### 2026-04-19 Phase 9B Step 5: bend constraints (skip-one distance edges)

`generateGridConstraints()` extended with a `bendCompliance`
parameter and now also emits skip-one stretch edges along X and Z
(`(x,z)–(x+2,z)` and `(x,z)–(x,z+2)`). Bend edges share the same
XPBD distance-constraint shader as stretch/shear — only the rest
length and compliance differ — so they slot transparently into the
existing colour partitioning + multi-pass dispatch loop.

`GpuClothSimulator::buildAndUploadConstraints()` now passes
`config.bendCompliance` through. Cloth resists folding rather than
just pulling apart along the grid lines.

Per-interior-particle degree of the constraint graph rises from 8
(stretch+shear) to 12 (+ skip-one in 4 cardinal directions), so
greedy colouring's worst case rises from Δ+1=9 to 13. The
`ColouringIsConservativeForRegularGrid` cap was loosened from 12
to 16 colours to match (still flags any real algorithmic
regression).

Tests: 2 new bend-focused tests (`BendConstraintsHaveSkipOneRestLength`
verifying rest = 2·spacing, `NoBendConstraintsForGridSmallerThanThree`
guarding the 2×N edge case). Existing test counts updated.
Suite: 1919/1919 passing.

### 2026-04-19 Phase 9B Step 4: cloth_constraints + greedy graph colouring

XPBD distance-constraint solver lands on the GPU.

New compute shader `assets/shaders/cloth_constraints.comp.glsl` —
one thread per constraint within a colour group, computes the XPBD
position correction `Δp = -C / (w0 + w1 + α̃) · n` (with
`α̃ = compliance / dt²`), and writes both endpoints back to the
positions SSBO. Within a colour no two constraints share a particle,
so writes are race-free without atomics. Pinned-on-both-ends and
zero-length constraints are short-circuited.

New module `engine/physics/cloth_constraint_graph.{h,cpp}` —
pure-CPU helpers used at `initialize()` time:
- `generateGridConstraints()` builds stretch (W·H structural edges)
  and shear (down-right + down-left diagonals) constraints, mirroring
  the topology of the CPU `ClothSimulator`.
- `colourConstraints()` runs greedy graph colouring over those
  constraints, reorders them in place by colour, and returns
  per-colour `[offset, count]` slices. A 64-bit per-particle bitset
  tracks "colours seen so far"; the lowest unused bit becomes the
  constraint's colour. For a regular grid this lands at ~5 colours
  (well under the Δ+1 = 7 worst case).

`GpuClothSimulator` upgrades:
- New SSBO `BIND_CONSTRAINTS = 4` holds `GpuConstraint[]`
  (i0, i1, restLength, compliance — 16 B each, std430 friendly).
- `simulate()` now runs an XPBD substep loop (default 10 substeps,
  matches the CPU path). Each substep: wind dispatch → barrier →
  integrate → barrier → for each colour { constraint dispatch →
  barrier }. Damping is split across substeps so visual behaviour
  is comparable as substep count varies.
- `setSubsteps()` accessor (clamps to ≥ 1). `getConstraintCount()` /
  `getColourCount()` accessors for telemetry + tests.

The cutover from `ClothSimulator` to `GpuClothSimulator` inside
`ClothComponent` is still gated behind Step 10; until then this
backend is exercised by tests + manual instantiation only.

Tests: 8 new `ClothConstraintGraph.*` tests (counts, rest lengths,
edge cases, the load-bearing "no shared particle within colour"
invariant on an 8×8 grid, conservative colour-count sanity check on
16×16, and the offset/count partition contract); 3 new
`GpuClothSimulator.*` tests (constraint count is zero pre-init,
substep clamping, binding-enum pinning). Suite: 1917/1917 passing.

### 2026-04-19 Phase 9B Step 3: cloth_wind + cloth_integrate compute shaders

First real GPU work. Two compute shaders land:
- `assets/shaders/cloth_wind.comp.glsl` — applies gravity + uniform
  wind-drag force to per-particle velocities. `local_size_x = 64` to
  fit AMD wavefronts. Per-particle noise / per-triangle drag (the CPU
  path's FULL wind tier) is intentionally deferred.
- `assets/shaders/cloth_integrate.comp.glsl` — symplectic Euler with
  velocity damping. Snapshots `prev` then advances `pos += vel · dt`.
  Pinned particles (positions[i].w == 0) are skipped — the inverse-mass
  channel is reserved for Step 9 LRA / pin work; Step 3 leaves every
  particle's w at 1 (free).

`GpuClothSimulator::simulate()` now dispatches: bind velocities → wind
shader → `glMemoryBarrier` → bind positions/prev/velocities → integrate
shader → `glMemoryBarrier` → mark CPU mirror dirty. Free-fall cloth
visibly drops under gravity in the editor.

Loading: `setShaderPath()` must be called pre-`initialize()`. Without
a shader path the SSBOs still allocate but `simulate()` is a no-op
(CPU mirror returns the rest pose), so any caller that forgets to wire
up the shader directory degrades gracefully rather than crashing.

CPU readback: `getPositions()` / `getNormals()` are now lazy — each
calls `glGetNamedBufferSubData` and stages vec4→vec3 only when the
mirror is dirty. The dirty flag is set by `simulate()` and cleared by
the next reader. Per-frame readback while the renderer still uploads
through `ClothComponent`'s vertex buffer; Step 8 will switch the
renderer to read SSBOs directly and skip readback entirely on the hot
path.

`reset()` re-uploads the rest-pose grid into positions/prev and zeros
velocities. Mirror is left clean (it was never moved by simulate; only
mutated by readback).

`Shader::setUInt()` added (just `glUniform1ui`) — used by the cloth
shaders' `uniform uint u_particleCount`. Reusable for future GLSL
unsigned uniforms.

Tests: 2 new unit tests (`HasShadersDefaultsFalse`,
`ParameterSettersCompileAndAccept`); 1906/1906 passing. GPU dispatch
correctness is a visual-launch verification item per the
`tests/test_gpu_particle_system.cpp` precedent.

### 2026-04-19 Phase 9B Step 2: GpuClothSimulator skeleton

New backend `engine/physics/gpu_cloth_simulator.{h,cpp}` — the GPU
half of the IClothSolverBackend dual. Step 2 scope is buffer
plumbing only: SSBO allocation in `initialize()`, teardown in the
destructor, no-op `simulate()`, CPU mirror returned by `getPositions()`
/ `getNormals()`. The compute-shader dispatches land incrementally
in Steps 3–9 per the design doc.

Five SSBOs are allocated up-front using DSA (`glCreateBuffers` /
`glNamedBufferStorage`): positions, prev positions, velocities,
normals, indices. All particle buffers use `vec4` layout (xyz + w
padding / future inverse-mass channel) to dodge std430's vec3-array
padding pitfall — same workaround the GPU particle pipeline already
uses on Mesa AMD. Binding indices are pinned via a
`BufferBinding` enum (0/1/2/6/7) that pairs with the cloth_*.comp.glsl
contract from the design doc.

`isSupported()` is a no-context-safe probe: returns false if no GL
context is current, otherwise checks for GL ≥ 4.5 (DSA + compute +
SSBO). Callers can call it before `initialize()` to decide whether
to construct the GPU backend at all.

Tests: 5 new unit tests in `tests/test_gpu_cloth_simulator.cpp`
covering default state, polymorphic construction via
`unique_ptr<IClothSolverBackend>`, the no-context probe path,
SSBO-handle-zero-pre-init invariants, and a guard against
accidental SSBO-binding-index reordering. Suite: 1904/1904 passing
(no regressions; 6 cloth-backend tests now alongside the 80
existing cloth tests).

### 2026-04-19 Phase 9B Step 1: IClothSolverBackend interface

New header `engine/physics/cloth_solver_backend.h` declaring
`IClothSolverBackend` — the per-frame simulation contract that
both `ClothSimulator` (CPU XPBD) and the upcoming
`GpuClothSimulator` (Phase 9B GPU compute) will satisfy.

Scope is intentionally lean: only the lifecycle + readback methods
are virtual (`initialize`, `simulate`, `reset`, `isInitialized`,
`getParticleCount`, `getPositions`, `getNormals`, `getIndices`,
`getTexCoords`, `getGridWidth/Height`). Configuration mutators
(`setWind`, `addSphereCollider`, `pinParticle`, etc.) remain on
the concrete `ClothSimulator` type during the transitional phase
and will widen as the GPU backend matures — see
`docs/phases/phase_09b_gpu_cloth_design.md` § 4.

`ClothSimulator` now inherits from `IClothSolverBackend` and
marks the 11 methods `override`. No behavioural change.
`ClothComponent` keeps its concrete embedding (`ClothSimulator
m_simulator`) for now; the cutover to `unique_ptr<IClothSolverBackend>`
lands in a later step once `GpuClothSimulator` exists.

Tests: 4 new unit tests in `tests/test_cloth_solver_backend.cpp`
covering polymorphic construction, initialize-through-interface,
simulate-and-reset round-trip, and virtual-destructor safety.
Suite: 1899/1899 passing (no cloth regressions across 80 existing
cloth tests).

### 2026-04-19 Phase 9C: Navigation editor — visualisation + bake controls

New `NavigationPanel` editor panel
(`engine/editor/panels/navigation_panel.{h,cpp}`) drives the
Navigation domain system from the editor: exposes Recast build
parameters as ImGui `DragFloat`/`DragInt` widgets, fires
`NavigationSystem::bakeNavMesh()` on a button press, reports
last-bake polygon count and wall-clock time, and provides a
"Show polygon overlay" toggle that draws every navmesh polygon's
edges via the engine's `DebugDraw` line renderer (configurable
colour + Y-lift to avoid z-fighting).

Wiring:
- `Editor::setNavigationSystem()` accepts the live system pointer
  during engine init (mirrors `setFoliageManager` / `setTerrain` /
  `setProfiler`).
- `NavMeshBuilder::extractPolygonEdges()` walks Detour tiles via
  the public const `getTile()` overload, skipping
  `DT_POLYTYPE_OFFMESH_CONNECTION` polys, appending segment
  endpoints to a caller-supplied buffer.
- `engine.cpp` calls the extractor + `DebugDraw::line` in the
  existing per-frame debug-draw pass when the panel toggle is on.
- `Window` menu gets a new `Navigation` toggle next to `Terrain`.

Tests: 6 new unit tests in `tests/test_navigation_panel.cpp`
covering panel defaults, toggle behaviour, overlay parameter
sanity, and the `extractPolygonEdges()` empty-mesh + append
contracts. Suite: 1895/1895 passing.

Closes the **Editor: navmesh visualization and bake controls**
item under Phase 9C → AI & Navigation in `ROADMAP.md`. Patrol
path placement remains deferred to Phase 16 (AI behaviour trees).

### 2026-04-19 Phase 9B GPU compute cloth — design doc

New design document `docs/phases/phase_09b_gpu_cloth_design.md` for the
last-remaining Phase 9B sub-item: migrating the XPBD cloth solver
to a GPU compute pipeline (SSBO storage + 4 compute shaders +
red-black graph colouring + auto CPU↔GPU select). Implementation
gated on maintainer review per CLAUDE.md research-first rule;
covers algorithm, file layout, buffer layout, workgroup sizing,
testing strategy, perf acceptance criteria, risks, and explicit
out-of-scope items.

### 2026-04-19 tooling: CMake compatibility CI matrix

`.github/workflows/ci.yml` gains a separate `cmake-compat` job
exercising the engine's declared minimum (`3.20.6`) and the
latest upstream CMake on every push/PR via
`jwlawson/actions-setup-cmake@v2`. Release-only, build-and-test
(no audit), kept separate from `linux-build-test` so main-CI cost
is unchanged. Catches FetchContent / SOURCE_SUBDIR regressions
before downstream users report them. Closes the
`PRE_OPEN_SOURCE_AUDIT.md` §8 follow-up.

### 2026-04-19 tooling: pretool frugal-output Bash hook

Adds a `PreToolUse` hook (`tools/hook-pretool-bash-frugal.sh`) that
bounces known-noisy commands (`pytest` without `-q`, `cmake --build`
without a tail/redirect, `ctest -V`, `tools/audit/audit.py`) with a
one-line reminder pointing at `| tail -200` / `--quiet` / `> /tmp/
<name>.log`. Bypassed via a trailing `# frugal:ok` marker. Saves
~5–20 k context tokens per accidental verbose run.

`.claude/settings.json` — three read-only allowlist additions
(`gitleaks detect *`, `semgrep --config *`,
`clang-include-cleaner --disable-insert *`). Most observed traffic
was already covered by Claude Code's built-in allowlist or existing
cmake/ctest/cppcheck/clang-tidy entries.

### 2026-04-19 audit tool 2.14.0 — three detectors close out the 30-idea list

Ships the final three queued detectors from the 2026-04-19
"30 consolidated detector ideas" list. The list is now fully shipped.

- **`per_frame_heap_alloc`** (tier 4, MEDIUM in-loop / LOW otherwise)
  — idea **#18**. Flags heap allocations inside per-frame functions
  (`render` / `draw` / `update` / `tick`). Brace-balanced loop
  tracking; honours `// ALLOC-OK` reviewer markers and skips
  `static const` one-shot initialisers.
- **`dead_public_api`** (tier 4, LOW) — idea **#25**. Flags public
  class / free-function declarations with zero external callers via
  word-bounded full-corpus grep.
- **`token_shingle_similarity`** (tier 4, LOW) — idea **#28**. Jaccard
  similarity over hashed K-token windows; complements line-aligned
  `tier4_duplication` by catching reflowed near-duplicates.

Also in this commit:
- `lib/config.py` `DEFAULTS` dict split into per-section module-level
  blocks (`_DEFAULTS_PROJECT` / `_BUILD` / `_TIER4` / …) assembled
  at the bottom — adding a future detector default is now a
  localised edit.
- `lib/config.py` `Config.enabled_tiers` fallback fixed: was
  `[1..5]`, now matches `DEFAULTS["tiers"] = [1..6]`.

45 new unit tests; full audit suite now at 850 passing. Smoke run
against the engine: 63 per-frame allocs / 238 functions, 4 / 2398
dead public APIs, 5 similar pairs / 597 files — all real signal, no
FP flood.

### 2026-04-19 docs: sync ROADMAP / PHASE9E3_DESIGN / ARCHITECTURE §19

Pure documentation-sync pass (no code, no tests). Phases 9A / 9C /
9D had been shipping code without corresponding checkbox /
annotation updates in `ROADMAP.md`; Phase 9E-3's acceptance-criteria
checklist hadn't reflected what actually landed in commits `cffd755`
/ `e0c56c2`.

- **ROADMAP.md** — Phase 9A marked COMPLETE (10 sub-bullets ticked
  with file refs and noted renames); Phase 9C marked FOUNDATIONS
  SHIPPED (3 items ticked, 15 annotated "deferred to Phase 10" or
  "not yet"); Phase 9D marked COMPLETE (all 4 sub-sections ticked,
  game-template enum confirmed covering all 6 variants).
- **docs/phases/phase_09e3_design.md** §13 — 5 acceptance-criteria items
  ticked with commit refs (library integration, M9 / M10 / M11,
  L6); progress header added noting Steps 1–3 shipped, Step 4 WIP,
  12 remaining.
- **ARCHITECTURE.md §19** — new "Editor integration (Phase 9E-3)"
  subsection describing the `NodeEditorWidget` / `ScriptEditorPanel`
  split, current Step 4 scope, `CommandHistory` integration plan,
  and hot-reload contract.

### 2026-04-19 L41 follow-up: `-Werror` lock-in

Enables `-Werror` on the `vestige_engine` target now that the 2026-04-19
L41 sweep drove it to zero warnings under the full
`-Wformat=2 / -Wconversion / -Wsign-conversion / -Wshadow /
-Wnull-dereference / -Wdouble-promotion / -Wimplicit-fallthrough` set.
Future regressions now fail the build instead of silently accumulating.

Build clean, 1889/1889 tests pass. If a warning ever needs a justified
suppression in the future, the policy is a narrowly-scoped `#pragma`
at the call site — never a global flag removal.

### 2026-04-19 GI roadmap sync + SH-probe-grid unit tests

Reconciles `docs/research/gi_roadmap.md` with the actual engine state — SH
probe grid (2026-03-29) and radiosity baker (2026-03-30) landed
months ago but were still marked "Planned" in the roadmap. Next GI
step is now **SSGI** (Screen-Space Global Illumination), promoted
from MEDIUM to HIGH priority.

- `docs/research/gi_roadmap.md` — items 2 (SH grid) and 3 (radiosity) marked
  IMPLEMENTED with file pointers and dates; implementation-order
  list struck out the shipped items; item 4 (SSGI) flagged as the
  next priority.
- `tests/test_sh_probe_grid.cpp` — new unit-test file (6 tests, 1889
  total). Covers the pure-math statics that had no coverage:
  `projectCubemapToSH` (uniform-colour/zero/clamped-HDR cases) and
  `convolveRadianceToIrradiance` (Ramamoorthi-Hanrahan 2001 cosine
  coefficients, and the combined pipeline). GPU upload/bind paths
  remain covered by the live scene-renderer capture path (need a GL
  context).

### 2026-04-19 post-launch: gitleaks CI + pre-commit, Dependabot

Closes two of the four post-launch maintenance items in
`docs/PRE_OPEN_SOURCE_AUDIT.md`:

- `.github/workflows/ci.yml` — new `secret-scan` job runs
  `gitleaks/gitleaks-action@v2` against the full git history on every
  push and PR. Honours the committed `.gitleaks.toml` allowlist
  (rotated-and-scrubbed NVD key, documented in SECURITY.md).
- `.pre-commit-config.yaml` — added `gitleaks@v8.30.1` hook so
  contributors' `pre-commit install` catches staged secrets before
  they ever reach a remote.
- `.github/dependabot.yml` — new, weekly cadence on
  `github-actions` and `pip` (audit tool) ecosystems, max 5 open PRs
  per ecosystem, Monday 06:00 UTC. Tracks CI action CVEs without
  depending on a human to remember to bump.

Local sweep verified clean: 255 commits, ~11.75 MB, 0 leaks.

### 2026-04-19 audit tool 2.13.0 — three detectors + copyright-header backfill

Ships three new tier-4 detectors that were deferred from audit 2.12.0
(they need multi-line windows or cross-file grep logic). All three
produce **zero findings** against the current Vestige tree after a
small copyright-header backfill in this same commit. 801+ audit-tool
unit tests pass (+35 new, +4 extra during FP tightening).

- **`file_read_no_gcount`** (tier 4, medium) — flags `stream.read(buf,
  N)` calls with no `.gcount() / .good() / .fail() / .eof()` check in
  the next N-line window. Also excludes `.read(` tokens inside
  double-quoted string literals so embedded Python snippets (e.g.
  `sys.stdin.read()` in `tests/test_async_driver.cpp`) don't false
  fire.
- **`dead_shader`** (tier 4, low) — flags `.glsl` files whose basename
  (or stem) does not appear as a substring anywhere in the source
  corpus. Substring-not-regex is deliberate to avoid the 2026-04-19
  `ssr.frag.glsl` FP caused by runtime-constructed shader paths.
- **`missing_copyright_header`** (tier 4, low) — per-file check that
  the first 3 lines (shebang-adjusted) contain a `Copyright (c) YEAR
  NAME` line and an `SPDX-License-Identifier` line. Covers `//`, `#`,
  `--` comment tokens.

Copyright backfill for the five files the new detector caught:

- `app/CMakeLists.txt`, `engine/CMakeLists.txt`, `tests/CMakeLists.txt`
- `engine/utils/json_size_cap.h`, `engine/utils/json_size_cap.cpp`

### 2026-04-19 manual audit — L41 clean-warning-flag sweep + include-cleaner pass

Closes the last deferred item from the 2026-04-19 audit backlog (L41,
``-Wformat=2 -Wshadow -Wnull-dereference -Wconversion -Wsign-conversion``)
and does an engine-wide unused-include pass. All 1883 tests pass; engine
and full build compile with **zero warnings, zero errors** under the
hardened warning set.

#### L41 — warning-flag sweep

The flags were already in ``engine/CMakeLists.txt`` (added by a prior
audit commit) but had been producing 633 warnings — mostly third-party
cascade from vendored GLM headers and ``-Wmissing-field-initializers``
noise in the visual-scripting node tables. Root cause fixed in the
three highest-leverage places, then the remaining 148 in-project
``-Wsign-conversion`` warnings cleaned file-by-file.

- ``engine/CMakeLists.txt`` — promoted ``glm-header-only`` to SYSTEM
  via ``set_target_properties(glm-header-only PROPERTIES SYSTEM TRUE)``
  (CMake 3.25+). Earlier ``target_include_directories(vestige_engine
  SYSTEM ...)`` was no-op because the original ``-I`` from
  ``glm-header-only``'s ``INTERFACE_INCLUDE_DIRECTORIES`` still preceded
  any re-export. Removed 346 cascaded GLM warnings.
- ``engine/scripting/node_type_registry.h`` — added ``= {}``
  default-member-initializers to ``NodeTypeDescriptor::inputIndexByName``
  and ``outputIndexByName``. Removed 136 ``-Wmissing-field-initializers``
  warnings from the six ``*_nodes.cpp`` aggregate registration sites
  without touching every call site.
- ``engine/physics/ragdoll.cpp:491`` — default-initialized
  ``glm::vec3/vec4/quat`` out-params before ``glm::decompose`` so the
  compiler can prove definite-assignment even though the function always
  overwrites; silences ``-Wmaybe-uninitialized``.
- ``engine/editor/panels/texture_viewer_panel.cpp:608`` — ``PbrRole
  role`` initialised to ``ALBEDO`` before a non-pass-through
  out-parameter helper that may leave it untouched when no suffix
  matches.
- ``engine/audio/audio_engine.h`` — ``std::vector<bool>
  m_sourceInUse`` → ``std::vector<uint8_t>`` to sidestep the
  specialised-bitvector proxy-reference weirdness and the GCC 15
  libstdc++ ``-Warray-bounds`` false positive in ``stl_bvector.h``
  ``resize()``. Corresponding ``assign(MAX_SOURCES, 0u)`` in the cpp.
- 26 source files touched for 148 ``-Wsign-conversion`` fixes —
  ``size_t`` loop aliases in hot paths (``particle_emitter.cpp``, etc.)
  and ``static_cast<size_t>/GLuint/GLsizeiptr/GLenum`` at call sites
  elsewhere. Hot loops (particle kill/update/spawn) use a local
  ``const size_t u = static_cast<size_t>(i);`` alias to keep indexing
  readable.

#### Include-cleaner pass

Ran ``clang-include-cleaner --disable-insert`` across all 224
``engine/*.cpp`` files. 82 unused includes removed from 78 files; 14
flagged removals were reverted as false positives (``<glm/gtc/matrix_transform.hpp>``
providing unqualified ``glm::lookAt/perspective/translate`` calls not
visible to the checker, ``<ft2build.h>`` needed for the
``FT_FREETYPE_H`` macro in ``font.cpp``). Report preserved at
``.unused_includes_report.txt`` for reproducibility.

#### clang-side fix

- ``editor/panels/model_viewer_panel.cpp:670-671`` — explicit
  ``static_cast<float>`` on the ``(int) / 10.0f`` truncate-to-one-decimal
  expression. Silences clang ``-Wimplicit-int-float-conversion`` while
  keeping the intentional truncation semantics.

### 2026-04-19 manual audit — low-item close-out + research update

Finishes the remaining Low-severity items from the 2026-04-19 audit
backlog and folds in a GDC 2026 / SIGGRAPH 2025 shader-research survey.
All 1883 tests pass.

#### Dead code / small correctness (L11, L13, L23, L24, L25, L30, L31, L33, L35, L39, L40)

- `FileWatcher::m_onChanged` (and its dispatch branch in ``rescan()``)
  deleted — the setter had already gone in L5 so every `if (m_onChanged)`
  site was unreachable.
- ``engine.cpp:1471,1478`` — Jolt ``BoxShape* new`` results marked
  ``const`` (cppcheck ``constVariablePointer``).
- ``editor.cpp`` — ``tonemapNames`` / ``aaNames`` moved into their
  branch scope (dead outside ``BeginMenu``). Three ``ImGuiIO&`` locals
  that never mutate the returned reference converted to
  ``const ImGuiIO&``.
- ``command_history.cpp`` — dirty-tracking arithmetic was not
  closed-form correct: undo-then-execute-new could land
  ``m_version == m_savedVersion`` even though the saved state lived on
  the discarded redo branch. Added explicit ``m_savedVersionLost``
  update on redo-branch discard and tightened the trim off-by-one. Two
  new regression tests (``DirtyAfterUndoThenNewExecute``,
  ``DirtyAfterDeepUndoThenNewExecute``) cover both paths.
- ``memory_tracker.cpp::recordFree`` — added compare-exchange loop that
  clamps at zero instead of letting a double-free or
  free-without-alloc wrap both atomics to ``SIZE_MAX``. Two regression
  tests added.
- ``pure_nodes.cpp::MathDiv`` — div-by-zero warning was firing every
  frame when a node graph fed a persistent zero. Rate-limited to the
  first occurrence per ``nodeId`` via a mutex-guarded
  ``std::unordered_set``.
- ``markdown_render.cpp`` — dead ``if (cells.empty())`` branch removed;
  ``splitTableRow`` always returns at least one cell.
- ``workbench.cpp:2189`` — inner ``VariableMap vars`` that shadowed the
  outer loop variable was rebuilt every iteration of a 100-sample
  loop. Reuse the main curve's map.
- ``workbench.cpp:249`` — ``static char csvPath[256]`` bumped to
  ``[4096]`` (PATH_MAX). 256 silently truncated deeply-nested paths.

#### DRY refactors (L12, L13, L14)

- New ``engine/renderer/ibl_prefilter.h`` — extracted the mip×face
  prefilter loop shared by ``EnvironmentMap`` and ``LightProbe`` into
  ``runIblPrefilterLoop()``. ~35 lines of identical code collapsed to
  a single call site in each class.
- New ``engine/utils/deterministic_lcg_rng.h`` — ``DeterministicLcgRng``
  class replaces the byte-for-byte duplicated LCG
  (``state * 1664525 + 1013904223``) in ``ClothSimulator`` and
  ``EnvironmentForces``. Preserves the exact output sequence for both
  callers.
- New ``engine/renderer/scoped_forward_z.h`` — RAII helper that saves
  the current clip/depth state, switches to forward-Z
  (``GL_NEGATIVE_ONE_TO_ONE`` + ``GL_LESS`` + ``clearDepth(1.0)``),
  and restores on destruction. Replaces four manual save/switch/restore
  triples in ``renderer.cpp`` (light-probe capture, SH-grid capture,
  directional CSM shadow pass, point-shadow pass) so a thrown
  exception or early-return never leaves the reverse-Z pipeline in a
  corrupt state.

#### Shader hardening (L15-L20)

- Added local ``safeNormalize(v, fallback)`` to ``scene.vert.glsl`` and
  ``scene.frag.glsl`` (``vec3 = dot-and-inversesqrt`` guarded by a
  ``1e-12`` length-squared floor). Applied to the TBN basis
  (``scene.vert.glsl:161-163``), shadow-bias ``lightDir`` in point
  shadow sampling (``scene.frag.glsl:448``), and camera view direction
  (``scene.frag.glsl:989``). Per Rule 11 the epsilon carries a ``TODO:
  revisit via Formula Workbench once reference data is available``
  comment.
- Added ``safeClipDivide(clip)`` to ``motion_vectors_object.frag.glsl``
  so a vertex on the camera plane (``w ≈ 0``) can't produce NaN motion
  vectors that later leak through TAA bilinear sampling.
- ``scene.vert.glsl`` morph-target loop now iterates
  ``min(u_morphTargetCount, MAX_MORPH_TARGETS)`` so a stale/corrupt
  uniform can never index past the 8-element ``u_morphWeights`` array.
- ``particle_simulate.comp.glsl`` gradient / curve loops likewise
  capped at compile-time ``MAX_COLOR_STOPS - 1`` / ``MAX_CURVE_KEYS -
  1``.

#### Roadmap update — GDC 2026 / SIGGRAPH 2025 research survey

Added ``ROADMAP.md`` § "2026-04 Research Update" under Phase 13 listing
newly identified techniques (spatiotemporal blue noise, SSILVB,
two-level BVH compute RT, hybrid SSR → RT fallback, physical camera
post stack) and priority hints for existing roadmap items (volumetric
froxel fog, FSR 2.x, sparse virtual shadow maps, GPU-driven MDI,
radiance cascades). Cites primary sources for each.

#### Phase 24 — Structural / Architectural Physics (design doc)

Draft design document for the attachment-physics phase:
``docs/phases/phase_24_structural_physics_design.md``. Cross-referenced from
``ROADMAP.md``. Covers:

- XPBD cloth particle ↔ Jolt rigid body kinematic attachment (pattern
  used by Chaos Cloth, Obi Cloth, PhysX FleX).
- Tagged-union tether constraint (particle / rigid body / static
  anchor endpoints) with one-sided distance-max XPBD projection.
- Slider-ring authoring on top of the existing
  ``Jolt::SliderConstraint`` wrapper.
- Editor attachment panel + vertex-picker gizmo.
- Full Tabernacle structural rigging spec: 48 boards + 5 bars/side +
  21 curtains + 2 coverings + veil + screen + 60 outer pillars +
  linen walls + tent-pegs-and-cords.
- Formula Workbench entries for every new tuning coefficient.

Rationale added to ``ROADMAP.md``: Phase 24 must land alongside the
rendering-realism pass, because photoreal curtains floating in mid air
are *worse* than the current lower-fidelity floating curtains.

### 2026-04-19 manual audit — Batch 4 delegated sweep (L2-L10, L21, L22)

Mechanical cleanup sourced from the 2026-04-19 audit report. Delegated
to a subagent so the main thread stayed focused on structural work.
All 1878 tests pass.

#### Dead public API (L2-L7) — 6 methods deleted after cross-repo grep

- `ResourceManager::loadTextureAsync` / `getAsyncPendingCount` /
  `getModelCount` — zero callers anywhere (engine, tests, tools, app).
- `FileWatcher::setOnFileChanged` / `getTrackedFileCount` — zero
  callers. ``m_onChanged`` is now permanently default-constructed;
  the dispatch branch in ``rescan()`` is unreachable and flagged for
  a future follow-up removal.
- `Benchmark::runDriverCaptured` — superseded by the W1 async-worker
  path (workbench 1.10.0). Doc references in `async_driver.*` and
  `SELF_LEARNING_ROADMAP.md` kept as historical context.

#### Dead shaders (L8-L10) — 4 of 5 deleted

- Deleted: ``bloom_blur.frag.glsl``, ``bloom_bright.frag.glsl``,
  ``basic.vert.glsl``, ``basic.frag.glsl``.
- **Kept**: ``ssr.frag.glsl`` — the audit entry was wrong; it's
  loaded at ``engine/renderer/renderer.cpp:397``. Flagged in the
  audit-tool improvements doc as a FP risk for detector #26
  (dead-shader grep).

#### L21 — `const Entity*` sweep (14 sites)

Converted non-mutating ``Entity*`` locals to ``const Entity*`` across
``editor.cpp`` (10 sites) and ``engine.cpp`` (4 sites). ~16 other
sites (``EntityFactory::createXxx``/``scene->createEntity`` results)
were skipped — those pointers are mutated immediately after creation.

#### L22 — `static` (10 functions)

Marked the listed member functions that never touch ``this`` as
``static``: ``AudioAnalyzer::computeFFT``, ``Window::pollEvents``,
``Editor::setupTheme``, ``FoliageManager::worldToGrid``,
``BVH::findBestSplit`` (was ``const``, now ``static``),
``Shader::compileShader``, three ``unbind()`` variants (``Mesh``,
``MeshPool``, ``DynamicMesh``), ``GPUParticleSystem::nextPowerOf2``,
``GPUParticleSystem::drawIndirect``.

### Editor launcher — CLI, wrapper, .desktop

Makes the editor discoverable to downstream users of the engine: a
stable ``vestige-editor`` entry point, a proper ``--help``, and a
Linux desktop-menu integration.

- **`app/main.cpp`** — reworked CLI parser. New flags: ``--editor``
  (explicit), ``--play`` (start in first-person mode with editor UI
  hidden), ``--scene PATH`` (load a saved scene instead of the demo),
  ``--assets PATH`` (override the asset directory), and ``-h``/
  ``--help`` (prints a full usage summary with examples). Unknown
  arguments produce a helpful error and exit code 2. The existing
  ``--visual-test`` and ``--isolate-feature`` flags are preserved.
- **`engine/core/engine.h` / `engine.cpp`** — ``EngineConfig`` gained
  ``startupScene`` and ``startInPlayMode``. ``Engine::initialize``
  calls ``SceneSerializer::loadScene`` after the built-in scene is
  set up (so a failed load falls back to the demo without crashing);
  paths are resolved against CWD first, then ``<assets>/scenes/``.
  When ``startInPlayMode`` is set the editor is flipped to
  ``EditorMode::PLAY`` and the cursor is captured at startup.
- **`packaging/vestige-editor.sh`** — thin bash wrapper that ``exec``s
  the sibling ``vestige`` binary. Lets desktop launchers reference a
  stable, obviously-named entry point without us having to ship two
  distinct binaries.
- **`packaging/vestige-editor.desktop`** — standard XDG desktop entry.
  Categories ``Graphics;3DGraphics;Development;Game``, MIME type
  ``application/x-vestige-scene`` (reserved for future scene-file
  registration), icon name ``vestige``.
- **`app/CMakeLists.txt`** — new ``editor_launcher`` custom target
  copies the wrapper + ``.desktop`` into ``build/bin/`` every build,
  and a Linux-only ``install()`` block places them at
  ``${prefix}/bin/vestige-editor`` and
  ``${prefix}/share/applications/vestige-editor.desktop``.
- **`README.md`** — new "Launching the editor" section with CLI
  examples and a controls table. Fixes the stale ``./build/Vestige``
  path (actual: ``./build/bin/vestige``).

### 2026-04-19 manual audit — batch 4/5 deferred fixes

Close-out pass over the Medium-severity items deferred from batch 1/2/3
(commit `676ab34`). All 1878 tests pass; one GTest case added for
``safePow`` emission plus new EXPECT_* assertions folded into three
existing cases (``HelpersMatchEvaluatorPrecisely``,
``CodegenGlslEmitsSafeDivAndHelpers``, ``GlslPreludeDefinesAllFourHelpers``).

#### Medium severity (7)

- **`engine/utils/json_size_cap.h` + `.cpp` (new)** — shared
  ``JsonSizeCap::loadJsonWithSizeCap`` + ``loadTextFileWithSizeCap``
  helpers. Replaces the hand-rolled ``ifstream + json::parse`` pattern
  at every JSON/text loader site listed below. Default 256 MB cap
  matches obj_loader / gltf_loader / scene_serializer. **(AUDIT M17–M26.)**
- **`engine/formula/formula_library.cpp`,
  `engine/formula/formula_preset.cpp`,
  `engine/utils/material_library.cpp`,
  `engine/editor/recent_files.cpp`,
  `engine/editor/prefab_system.cpp`,
  `engine/animation/lip_sync.cpp`** — routed all six JSON/text loaders
  through the new helpers. RecentFiles uses a 1 MB cap (tiny file);
  LipSync keeps an inline 16 MB cap (Rhubarb tracks). **(AUDIT M17–M23.)**
- **`engine/formula/lut_loader.cpp`** — hard 64 M-sample
  (``MAX_LUT_SAMPLES = 256 MB``) ceiling above the pre-existing
  SIZE_MAX / streamsize overflow guards. A 2000³-axis header would
  otherwise authorise an 8 GB float allocation. **(AUDIT M24.)**
- **`engine/renderer/shader.cpp`** — ``loadFromFiles`` / ``loadCompute``
  now go through ``loadTextFileWithSizeCap`` with an 8 MB shader-source
  ceiling. **(AUDIT M26.)**
- **`engine/renderer/skybox.cpp::loadEquirectangular`** — 512 MB
  equirect on-disk cap before handing off to stb_image; a hostile HDR
  header would otherwise drive stbi into multi-GB allocations.
  **(AUDIT M26.)**
- **`engine/editor/widgets/animation_curve.cpp::fromJson`** — 65 536
  keyframe ceiling on the ``push_back`` loop. A malicious ``.scene``
  carrying a 10M-element curve array used to allocate gigabytes here.
  **(AUDIT M26.)**
- **`engine/renderer/text_renderer.{h,cpp}`** — batched glyph upload.
  Both ``renderText2D`` and ``renderText3D`` now build one vertex array
  for the whole string, issue one ``glNamedBufferSubData`` + one
  ``glDrawArrays``, and truncate strings above
  ``MAX_GLYPHS_PER_CALL = 1024`` (≈ 96 KB vertex data). Previously the
  loop issued one upload + one draw per glyph. **(AUDIT M29.)**

#### Medium — Formula Pipeline (1)

- **`engine/formula/safe_math.h`,
  `engine/formula/expression_eval.cpp`,
  `engine/formula/codegen_cpp.cpp`,
  `engine/formula/codegen_glsl.cpp`** — new
  ``Vestige::SafeMath::safePow(base, exp)`` + matching GLSL prelude
  definition. Integer exponents pass through unchanged (``pow(-2, 3)
  = -8``); fractional exponents on negative bases project to 0 instead
  of returning NaN. All three evaluation paths (tree-walking
  evaluator, C++ codegen, GLSL codegen) now route ``pow`` through the
  shared helper so LM-fitter R² / AIC / BIC scores no longer diverge
  from the runtime. 7 new GTest cases; ``CodegenCpp.EmitBinaryOps``
  and ``CodegenGlsl.GenerateFunction`` updated for the new emission.
  **(AUDIT M11; CLAUDE.md Rule 6.)**

#### High severity (1)

- **`engine/renderer/renderer.cpp` (bloom FBO + 2× capture FBOs),
  `engine/renderer/light_probe.cpp::generateIrradiance`** — added
  ``glCheckNamedFramebufferStatus`` with a placeholder colour
  attachment at creation time for each of the 4 FBOs that previously
  had no completeness verification. Matches the pattern already used
  in ``cascaded_shadow_map.cpp``, ``environment_map.cpp``,
  ``framebuffer.cpp``, ``water_fbo.cpp``, ``text_renderer.cpp``.
  **(AUDIT M15.)**

#### Low severity (4, safe subset)

- **`engine/editor/panels/welcome_panel.cpp`** — dropped unused
  ``#include "core/logger.h"``. **(AUDIT L36.)**
- **`engine/formula/formula_preset.cpp::loadFromJson`** — renamed local
  ``count`` → ``loaded`` so it no longer shadows the
  ``FormulaPresetLibrary::count()`` member. **(AUDIT L37.)**
- **`engine/editor/panels/inspector_panel.cpp`** — removed the dead
  ``before = cfg;`` assignment; the variable goes out of scope at the
  following ``ImGui::TreePop()``. **(AUDIT L38.)**
- **`engine/core/engine.cpp`** — explicit ``default: break;`` on the
  keyboard-event switch (L28), and ``const Exclusion exclusions[]``
  for the foliage exclusion table (L26).

#### Housekeeping

- **`.gitignore`** — ignore ``/audit_rule_quality.json`` (raw
  per-rule-hit dump emitted by ``tools/audit/`` into the repo root).

### 2026-04-19 manual audit — batch 1/2/3 fixes

29 files touched, +490 / −170. All 1878 tests pass. Findings report in
`docs/AUDIT_2026-04-19.md` (gitignored per `docs/AUDIT_[0-9]*.md`).

#### High severity (12)

- **`engine/renderer/renderer.cpp` (per-object motion-vector overlay):**
  switched `glDepthFunc(GL_LESS)` → `GL_GREATER` so the pass writes
  under the engine's reverse-Z convention. The motion FBO is cleared
  with `glClearDepth(0.0)` (= far in reverse-Z); under `GL_LESS` no
  fragment ever passed, leaving TAA on camera-only motion for all
  dynamic objects. Fixes the 2026-04-13 visual regression flagged in
  the source comment at line 938.
- **`engine/utils/gltf_loader.cpp::readFloatAccessor`:** added
  `accessor.count > SIZE_MAX / componentsPerElement` overflow check
  before `result.resize(...)` — a malicious glTF could otherwise size
  the output to a tiny vector and have the subsequent `memcpy` walk
  off the end.
- **`engine/utils/entity_serializer.cpp` (6 texture-slot sites):** new
  file-scope `sanitizeAssetPath` rejects absolute paths and `..`
  components in scene-JSON-sourced texture paths (`diffuseTexture`,
  `normalMap`, `heightMap`, `metallicRoughnessTexture`,
  `emissiveTexture`, `aoTexture`). Scene loading no longer trusts
  untrusted paths directly to `ResourceManager::loadTexture`.
- **`engine/editor/scene_serializer.cpp`:** new static helper
  `openAndParseSceneJson` with a 256 MB file-size cap (matches
  obj_loader / gltf_loader). Replaces 4 separate `json::parse(file)`
  call sites that previously had no ceiling — a 10 GB `.scene` would
  OOM-kill the process.
- **`tools/audit/web/app.py::/api/detect`:** added `_is_safe_path(root)`
  403 guard that every sibling endpoint was already enforcing. The
  endpoint could previously be used to probe arbitrary filesystem
  directories via the web UI.
- **`engine/renderer/shader.h` + `.cpp`:** all `set*` setters now take
  `std::string_view` (was `const std::string&`). The uniform cache is
  now `std::map<std::string, GLint, std::less<>>` (transparent) so
  `const char*` / string-literal callers cost zero heap allocations on
  cache hits. Was ~250 temporary `std::string` allocations per frame
  per `renderScene` call, most ≥16 chars and therefore past libstdc++
  SSO.
- **`engine/renderer/renderer.cpp::drawMesh` (morph path):**
  pre-cached the `u_morphWeights[0..7]` uniform names as
  `static const std::array<std::string, 8>` so we don't rebuild the
  indexed name via `std::to_string` + concat on every morph-targeted
  draw.
- **`engine/renderer/renderer.cpp::renderScene` (MDI material
  grouping):** `m_materialGroups` now clears each inner vector
  (preserving capacity) instead of clearing the outer map — was
  destroying every per-material vector's buffer and re-allocating on
  every frame's `push_back` chain.
- **`engine/environment/foliage_manager.{h,cpp}`:** added out-param
  overloads of `getAllChunks` and `getVisibleChunks` so the shadow
  pass (up to 4 cascades per frame) and main foliage render reuse
  scratch vectors (`Renderer::m_scratchFoliageChunks`,
  `Engine::m_scratchVisibleChunks`) instead of allocating a fresh
  `std::vector<const FoliageChunk*>` per call.
- **`engine/renderer/renderer.cpp::captureIrradiance`:** deleted the
  unused `std::vector<float> facePixels(faceSize²·3)` — allocation was
  never read or written; only `cubemapData` at line 2042 was the
  actual read target. Also promoted `faceSize * faceSize * 3` to
  `size_t` arithmetic for overflow safety.
- **`engine/utils/gltf_loader.cpp::loadGltf` (POSITION read):** removed
  the unreachable `if (!hasPositions) continue;` defensive check; every
  path that fails to populate positions already `continue`s earlier.
- **`engine/editor/entity_factory.cpp::createParticlePreset`:** removed
  the dead `std::string entityName = "Particle Emitter"` initializer —
  every `if`/`else if`/`else` branch overwrote it, making the literal
  suggest a fallback that never activated.

#### Medium severity (15)

- **`tools/formula_workbench/async_driver.cpp`:** narrowed the
  PID-reuse TOCTOU race by clearing `m_childPid` to -1 *before*
  `waitpid()`. Linux only frees the PID on `waitpid`, so the stale-pid
  window is now zero inside normal cancel/poll flows. Full pidfd-based
  fix deferred to a future glibc 2.36+ upgrade.
- **`tools/formula_workbench/async_driver.cpp::start`:** try/catch
  around `std::thread` construction — on OOM-throw the orphaned child
  is now reaped via `SIGKILL` + `waitpid`, and pipe fds are closed.
  Previously leaked both on a vanishingly rare but possible failure.
- **`tools/formula_workbench/pysr_parser.cpp`:** added
  `MAX_PARSE_DEPTH = 256` via RAII `DepthGuard` in
  `parseAdd` / `parseUnary` / `parsePrimary`. Closes a stack-overflow
  DoS on deeply nested expressions (same pattern as CVE-2026-33902
  ImageMagick FX parser, CVE-2026-40324 Hot Chocolate GraphQL parser).
- **`tools/formula_workbench/pysr_parser.cpp`:** swapped `std::strtof`
  for `std::from_chars` — the former is locale-aware and would misparse
  `"1.5"` as `1` under a German locale. `from_chars` is locale-free
  (C++17, libstdc++ 11+).
- **`tools/formula_workbench/fit_history.cpp::toHex64`:** format string
  `%016lx` + `unsigned long` cast silently truncated the high 32 bits
  of a `uint64_t` on Windows (LLP64 — `unsigned long` is 32-bit).
  Swapped to `%016llx` + `unsigned long long`.
- **`engine/editor/entity_actions.cpp` (align + distribute):** two
  use-after-move bugs — `entries.size()` was read *after*
  `std::move(entries)` on the preceding line, so "N entities" always
  logged as 0. Captured `size_t count = entries.size()` before the
  move.
- **`engine/animation/motion_database.cpp::getFrameInfo / getPose`:**
  added empty-database guards — `std::clamp(x, 0, size()-1)` is UB
  when the database is empty (hi < lo). Now returns a static empty
  `FrameInfo` / `SkeletonPose` in that case.
- **`engine/renderer/renderer.{h,cpp}`:** stored the
  `WindowResizeEvent` subscription token and unsubscribed it in
  `~Renderer`. Engine owns both `Renderer` and `EventBus`, and
  `~Renderer` runs first — a resize event published during teardown
  would previously call into a half-destroyed `Renderer`.
- **`engine/editor/tools/ruler_tool.h::isActive`:** now includes the
  `MEASURED` state. `processClick` still consumes clicks in `MEASURED`
  (restarts the measurement); callers that gated viewport-click
  routing on `isActive()` were double-routing those clicks.
- **`engine/utils/gltf_loader.cpp::resolveUri`:** path-prefix check now
  appends a separator before comparing, so `base=/assets/foo` no
  longer accepts `/assets/foo_evil/x.png`.
- **`engine/environment/terrain.cpp::loadHeightmap` / `loadSplatmap`:**
  added `file.gcount()` checks after `file.read(...)`. A truncated
  terrain file was previously leaving `m_heightData` / `m_splatData`
  with partial fresh + partial stale contents.
- **`tools/audit/web/app.py::/api/config` (GET):** extension gate now
  restricts to `.yaml` / `.yml` (mirroring the PUT sibling). Was
  previously able to read any file inside allowed roots.
- **`engine/core/first_person_controller.cpp::applyDeadzone`:** added
  `std::isfinite(v)` + `std::clamp(v, -1.0f, 1.0f)` on gamepad axis
  input. A faulty HID report / driver bug could produce NaN or
  out-of-range values that propagated into camera rotation.
- **`engine/renderer/foliage_renderer.cpp`:** hoisted the
  `m_visibleByType[typeId]` map lookup out of the per-instance loop.
  Thousands of `unordered_map::operator[]` hash probes per frame
  become tens.
- **`engine/renderer/renderer.h::m_frameArena`:** added `{}`
  value-initialization to silence the recurring cppcheck
  `uninitMemberVar` — the pmr arena overwrites this storage anyway,
  but cppcheck needed an explicit initializer to stop re-flagging it
  every audit run.

#### Low (4)

- **`VERSION`**: synced `0.1.4 → 0.1.5` to match CMakeLists.txt (drift
  introduced in commit `200d75f`; `scripts/check_changelog_pair.sh`
  expects these to match).
- **`engine/renderer/renderer.cpp`**: removed dead
  `setVec2("u_texelSize", ...)` call — the matching shader uniform
  was never declared in `motion_vectors.frag.glsl`, so the set was a
  silent no-op.
- **`app/main.cpp`**, **`tools/formula_workbench/main.cpp`**: added the
  standard `// Copyright (c) 2026 Anthony Schemel` + SPDX-License
  headers that every other `.cpp`/`.h` in the repo carries.
- **`engine/formula/node_graph.cpp`**: collapsed the redundant
  `else if (abs|sqrt|negate)` branch into the final `else` — both
  already assigned `MATH_ADVANCED` (clang-tidy
  `bugprone-branch-clone`).

### Documentation

- **`ROADMAP.md`**: 6 sections updated from the GDC 2026 /
  SIGGRAPH 2025 research pass. WishGI SH-fit lightmaps, Brixelizer SDF
  GI (primary RDNA2-feasible software-RT path), HypeHype + MegaLights
  stochastic lighting split, GPU-driven MDI + Hi-Z flagged as the
  highest-ROI OpenGL 4.5 item, Slang language unification added,
  partitioned TLAS annotated with the VK_KHR watch note, tonemapping
  policy (ACES 1.3 default, 2.0 opt-in), accessibility section
  expanded with 4 new items. References linked to slide PDFs.
- **`SECURITY.md`**: added CVE-2026-23213 (AMD amdgpu kernel SMU-reset
  flaw — RDNA2/RDNA3) and Mesa 26.0.x regression notes. New Linux
  support matrix: minimum kernel 6.9+, minimum Mesa 26.0.4.
- **`.claude/settings.json`**: added a read-only permission allowlist
  (15 entries — cmake/ctest/make/cppcheck/clang-tidy plus
  MCP filesystem read tools) to reduce per-turn prompts during audit
  sessions.

- **Profiler CSV logging (`--profile-log[=PATH]`) — meadow benchmark slice S6**
  New `engine/profiler/profile_log.{h,cpp}`: a throttled (~1 Hz,
  interval-averaged) CSV writer over the existing profiler getters
  (GPU passes, CPU scopes, frame time, VRAM). The `--profile-log` flag
  was previously parsed into `EngineConfig::profileLogPath` but had no
  consumer — the field was dead-wired. `Engine::initialize()` now
  resolves the bare-form sentinel to `vestige_profile_<unix_ts>.csv`,
  enables the profiler, and opens the log; the main loop samples after
  `endFrame`; `shutdown()` flushes the final partial interval. Row
  assembly is a pure `formatSampleRows()` (headless-unit-tested). Long
  CSV format `time_s,category,name,depth,ms,fps` per design §8.1.
  Unblocks profile-before-optimize for the weak/gamer-HW perf work.

- **Editor audio spectrum / waveform viewer (AX12)**
  The Audio panel's Debug tab now shows a live "mini audio-analyzer": a
  log-frequency dB spectrum, a min/max-envelope scrolling waveform, and a
  per-bus solo/select row (Music + procedural Sfx), plus a Freeze-waveform
  toggle and a clip indicator. Producers (streaming music, procedural synth)
  push a normalized copy of what they generate into a new per-bus AudioMixMonitor
  only while the tab is open (zero cost otherwise); the graph reflects the
  CPU-generated content mix (frequency balance + levels), not the post-
  spatialization speaker output. Solo mutes the other buses on the live output
  without affecting voice-eviction or occlusion. Reuses the in-repo radix-2 FFT
  (extracted to engine/audio/audio_spectrum) and the already-vendored ImPlot —
  no new dependency. Design: docs/phases/phase_10_audio_spectrum_viewer_design.md
  (5 cold-eyes loops).

- **Formula Workbench `audio` template category (procedural-audio bundle S1)**
  New `audio` category in the Formula Workbench template library (the 15th,
  joining physics/rendering/terrain/…): impact_loudness_gain (approach speed →
  linear loudness), impact_pitch_scale (→ pitch multiplier), and
  aggregate_event_rate (→ PhISEM grain rate). Audio numeric design now goes
  through the fit/validate/export pipeline like every other domain (Rule 6).
  Closes the category intent of [3D_E-0022]; ISO 9613-1 absorption + BS.1770
  K-weighting seeds remain Workbench-fitting follow-ups. Enabling slice for the
  procedural / material-aware audio bundle (AX4).

- **Audio loudness normalisation (EBU R128 / ITU-R BS.1770) — consistent perceived volume across sounds (AX9)**
  Phase 10 audio quick-wins bundle, final slice. Each decoded clip's
  integrated loudness (LUFS) is measured once at load via libebur128
  (MIT, new dependency) and trimmed toward a reference target so quiet
  clips aren't buried and loud ones don't blast you. Default on at −16
  LUFS (game norm); −23 LUFS (streamer/broadcast) is a selectable preset.
  Boost capped at +12 dB; digital silence (≤ −70 LUFS) is never amplified.
  Measured per-clip at the decode boundary (OpenAL exposes no master-bus
  PCM at runtime); streamed music is out of scope. Settings: Audio →
  Loudness normalisation toggle + Loudness level preset. New module
  engine/audio/audio_loudness.{h,cpp}; 11 new tests.

- **AX11 — audio device hot-swap (reopen without restart + HRTF auto-re-detect)**
  Plug in USB/Bluetooth headphones (or change the OS default output)
  mid-session and the engine reopens onto the new device via OpenAL Soft's
  ALC_SOFT_reopen_device + ALC_SOFT_system_events, keeping the context,
  sources and buffers alive — then re-evaluates HRTF so Auto mode
  re-detects headphones. Policy is a Settings → Audio "Device change"
  combo: Off (ignore), Notify (toast + confirm, default), Auto (switch
  silently). The OpenAL event callback runs on its own thread and only
  sets an atomic flag + stashes the device name under a mutex; the main
  thread's per-frame AudioSystem poll performs the actual reopen. Silently
  disables (logged once) on older OpenAL Soft lacking the extensions.
  Scope note: the ROADMAP bullet's "per-output device routing" (a distinct
  physical device per bus) is NOT included — OpenAL's single-context model
  can't route buses to separate devices without a multi-context
  rearchitecture; tracked as a follow-up.

- **World-space GI G1 — RSM flux attachment on the shadow maps**
  First slice of 3D_E-0021, the world-space dynamic GI (DDGI-lite,
  still in progress as a whole; design
  docs/phases/phase_13_worldspace_gi_design.md). The directional CSM
  and point-light shadow framebuffers gain an RGBA16F flux colour
  attachment; the mesh + foliage shadow shaders now write
  albedo·light-radiance·max(0,N·L) (point lights add distance
  attenuation) alongside depth, so off-screen / all-lights bounce can
  be scattered into the probe grid in G2. Nothing consumes the flux
  yet. CPU spec in engine/renderer/gi_probe_math.h, GPU↔CPU parity +
  FBO-completeness tests in tests/test_gi_probe_{gpu,math}.cpp. Terrain
  flux deferred to its own slice (terrain does not cast shadows yet).

- **Shader-standards lint gate (tools/shader_lint.py + ShaderLint ctest gates) enforcing the GLSL 4.50 target and ARB-suffixed draw-parameter built-ins**
  Static line-scan that fails the build on any shader off the engine's GL
  4.5 target — a stray #version 460 or suffixless gl_BaseInstance — at the
  cheapest stage, no GPU required. Documented in CODING_STANDARDS.md §21.

- **Dynamic global illumination (Phase 10 Rendering slice R4, Variant A — froxel near-field GI)**
  One bounce of dynamic direct light, cached in a froxel volume co-located
  with the volumetric fog grid and accumulated across frames with a
  reprojected, confidence-weighted EMA. The scene pass writes a 4th MRT
  attachment (albedo · direct-diffuse, opaque-only) as the injection source;
  a new compute pass (gi_inject.comp.glsl) splats it into a ping-pong GI cache
  reading the previous frame at the reprojected coord; the scene shader adds
  the cached indirect term on top of the baked SH-ambient floor. CPU math
  mirror in engine/renderer/gi_math.h pins the GLSL (Rule 7). Accessibility:
  dynamicGiEnabled master toggle + reduceMotionGi (freezes the cache, no
  temporal shimmer); settings.json round-trips both. GI inject measured well
  under its 0.4 ms budget on the RX 6600 (design §11.2/§11.6).

  Implementation notes (faithful refinements over the design prose): (1) the
  scene pass samples the GI *history* texture (the previous frame's completed
  cache) — the correct ping-pong read, since the inject runs after the scene
  pass; (2) dynamic GI is active only in TAA/SMAA modes, because the att3
  injection source + GI cache live on the non-MSAA scene FBO (the same
  constraint the R1/R2 motion + normal attachments carry). MSAA/None render to
  the multisample FBO and skip GI entirely (zero GPU cost, byte-identical to
  pre-R4).

- **Cl9: GPU cloth constraint-convergence accelerator (SOR over-relaxation)**
  The GPU cloth solver gains an opt-in convergence accelerator
  (IClothSolverBackend::setConvergenceMode / setSolverIterations). The
  coloured-parallel Gauss-Seidel sweep under-converged a stiff pinned drape
  (~43% Hausdorff vs the CPU); running N outer iterations per substep with the
  distance correction over-relaxed by omega=1.8 (mode SOR) brings it to ~3% at
  16 iterations, closing the CPU<->GPU drape parity gap. Default (1 iteration /
  mode None) is bit-for-bit unchanged. The previously SKIP-gated
  Cl1_StiffDrapeParity test is flipped to a strict EXPECT_LT(haus, 0.05*diag).
  WORKAROUND/DEFERRAL: the ClothConvergenceMode::Chebyshev enum value currently
  routes through the SOR path — the true Chebyshev iterate-blend (Wang 2015)
  was not built because SOR sufficed for the parity gate; it needs the exact
  form from Wang Algorithm 1. omega=1.8 is a single empirical constant with a
  TODO to fit omega(gridDim, compliance) via the Formula Workbench.

- **Streaming music player (W8 part 2/2) — per-scene dynamic music** (W8 (part 2/2))
  AudioMusicPlayer (engine/audio/audio_music_player.{h,cpp}) streams one stb_vorbis-fed OpenAL voice per MusicLayer with an 8-buffer ring, slewed per-layer gain folded through the Music bus + ducking, and the existing planStreamTick / advanceMusicLayer / MusicStingerQueue primitives — finally giving the dead streaming-music state machines a consumer. MusicSystem (engine/systems/music_system.{h,cpp}) is the ISystem wrapper (default Update phase) gameplay pushes intensity/silence at. Scene files gain an optional `music` block (scene format_version 1 -> 2, backwards-compatible; v1 loads with no music) wired at engine start-up + all three editor open paths. Workaround logged per project rule 5: three numbers/behaviours in the approved design doc were reconciled at implementation time (buffer ring 3 -> 8 since three 4096-frame buffers = 0.256s < the 0.30s keep-ahead target; update() tops the ring up to the keep-ahead target per tick rather than one chunk; headless playback advances the consume counter by dt x sampleRate) — flagged inline as [design-reconcile 2026-06-04] and in the design doc ## Status.

- **CPU↔GPU cloth solver parity test harness (Cl1)** (Cl1)
  tests/test_cloth_cpu_gpu_parity.cpp drives the pure-CPU ClothSimulator and the GPU-compute GpuClothSimulator from an identical ClothConfig and compares them against the design doc's 5%-of-diagonal Hausdorff bound (CLAUDE.md Rule 7). A free-fall core-solver parity test passes; a stiff-drape test is skip-gated pending the GPU constraint-convergence accelerator (Cl9), asserting the structural invariants that hold today (pins clamped, state finite, cloth sagged) and reporting the measured divergence. CPU-only feature gaps tracked as Cl10.

- **GPU cloth FULL-tier wind: per-particle FBM + per-triangle turbulence with per-tier gating (Sh4b)** (Sh4)
  The GPU cloth backend now matches the CPU's three-tier wind ladder (SIMPLE = no force, APPROXIMATE = gust-folded uniform per-triangle drag, FULL = per-particle FBM perturbation + per-triangle turbulence). Gust state + FBM/turbulence precompute were extracted into a shared ClothWindModel that both backends own, so a given seed produces identical wind on CPU and GPU. New shader cloth_wind_fbm.comp.glsl; cloth_wind_drag.comp.glsl gains turbulence scaling + gust-folded wind velocity. Unblocks the Cl1 cloth parity harness.

- **GPU per-triangle cloth wind drag (Sh4a)**
  The APPROXIMATE wind tier's per-triangle aerodynamic drag now runs on the\n  GPU cloth backend via a colour-grouped compute dispatch (atomics-free,\n  deterministic across runs). New cloth_wind_drag.comp.glsl +\n  colourTriangleConstraints; cloth_wind.comp.glsl is now gravity-only. FULL\n  tier (turbulence/FBM) and per-tier gating land in Sh4b. Full suite green.

- **Land engine/utils/result.h — Result<T,E> vocabulary type (CE3)**
  `Vestige::Result<T,E>` aliases `std::expected` on C++23 toolchains and\n  the vendored `tl::expected` v1.3.1 (CC0) on the C++17 baseline.\n  `makeUnexpected()` and `Unexpected` aliases exposed. 10 tests added.\n  CODING_STANDARDS §11 updated; phase_11a_design §9 updated. CLAUDE.md Rule 8\n  sharpened: latest dependency version is always required; older pin needs a\n  documented breaking-change reason.

- **Performance-regression gate (`tools/perf_gate.py`) — meadow benchmark guard-rail (3D_E-0030)**
  Compares a profiler CSV (`--profile-log`) to a committed baseline JSON and
  reports OK/WARN/FAIL/IMPROVED/MISSING/SKIPPED/INCONCLUSIVE per metric, exiting
  non-zero when a gated metric regressed. Reduces each metric's ~1 Hz series by
  dropping the warm-up interval and taking the median; ordered classification
  MISSING→INCONCLUSIVE→SKIPPED→compare; exit codes 0 pass / 1 regression /
  2 inconclusive-data / 3 config-error; `--strict-warn`, `--update-baseline`,
  `--selftest`. Pure Python stdlib, no engine changes. The live gate runs on real
  GPU hardware (CI is GPU-less/llvmpipe); on CI only the comparator self-test runs
  over `tests/fixtures/perf_gate/`. New ctest gates `PerfGateSelftest` +
  `PerfGateCatchesRegression` (WILL_FAIL). Design:
  docs/phases/phase_10_perf_regression_gate_design.md (cold-eyes 5 loops).

### Changed

- ****Tree LOD transitions are now a dithered screen-door dissolve** instead of an alpha blend — trees no longer ghost-fade or pop as they switch detail levels, and the ground shadow dissolves in lockstep at both tier boundaries. Leaf-cutout edges are softened via coverage-preservation (holds canopy density at distance) plus alpha-to-coverage anti-aliasing in MSAA 4× (3D_E-0033, T9/T10).**

- **Meadow now renders realistic artist trees via a revived TreeRenderer (3D_E-0033 T2/T3)**
  Replaced the low-poly Kenney tree props with real game-ready LOLIPOP CC-BY
  trees. TreeRenderer builds a runtime species table (6 field + 3 hero
  species) from the gameready glTFs, drawing per-material LOD0 + mid (LOD2)
  meshes plus yaw-billboard far cards, with a 3-bucket distance LOD and two
  crossfade bands, foliage-style wind sway, CSM shadow-receive, and
  directional light. The meadow builder places field + hero trees through
  FoliageManager::placeTree, and the tree draw now has its own
  beginPass("Tree") GPU-timer. Node transforms are applied via a per-draw
  u_nodeMatrix uniform rather than vertex flattening (the Mesh API discards
  CPU vertices) — same result, full ResourceManager texture sharing.
  Remaining trees slices: T4 shadow-caster, T5 pond reflection, T6
  flowers/lilies cleanup, T7 quality tier + perf gate + CC-BY attribution.

- **Ts20 follow-ups: pin gust RNG seed, remove two self-testing test stubs (Ts20-DE1/DE2, AC4, BE1)**
  Add `EnvironmentForces::setGustRngSeed(uint32_t)` and call it explicitly in
  `WindVelocityAfterGusting` / `GustStateTransitions`; calm periods validly yield
  speed=0 so lower bound stays EXPECT_GE. Remove `AttenuationFormulaMathReference`
  (no SUT call) and `LuminanceWhite` / `LuminancePureGreenIsBrightest` from
  test_hdr_pipeline.cpp (canonical parity in test_bloom.cpp); file emptied and
  deleted.

### Fixed

- **ARCHITECTURE.md source-tree diagram named the pre-rename repo root**
  The tree diagram still labelled the repo root `3D_Engine/` after the
  directory was renamed to `Vestige/`. Swept the rest of the rename
  fallout at the same time: a dead `core.hooksPath` in `.git/config`
  pointing at the retired `/mnt/Storage` drive, stale absolute paths in
  `.claude/settings.local.json`, and the desktop launcher's `Exec`/`Path`.
  Archived audit reports and run logs keep the old path deliberately —
  they are historical records.

- ****Windows (msvc-wine) local-CI false-failed on `PerfGateSelftest`.** The Wine emulator mangles host-Python ctest exit codes (a passing test prints OK but reports non-zero); the PerfGate Python tests added by 3D_E-0030 are now excluded from the Wine ctest stage like the pre-existing `LocalizationAudit`/`ShaderLint` tests.**

- ****Maple and pine tree leaf clusters rendered near-black up close.** Their foliage atlases are tagged `BLEND` (only fir is `MASK`), so they fell through to the one-sided bark lighting path and went dark once normal-mapped. All non-OPAQUE tree materials now use two-sided cutout leaf lighting and cast leaf-shaped (not solid-block) shadows (3D_E-0033).**

- **Build: ship the X11 GLFW backend so the Linux release artifact builds**
  The external-deps refactor bumped GLFW to 3.4, which enables a Wayland
  backend by default — requiring wayland-scanner at configure time, a tool
  the CI/release runners don't reliably provide. A clean build (release.yml,
  and ci.yml on a cold _deps cache) failed with "Failed to find
  wayland-scanner", silently breaking the Linux tarball + AppImage tester
  artifacts while the Windows zip still shipped. Set GLFW_BUILD_WAYLAND OFF /
  GLFW_BUILD_X11 ON, restoring the pre-3.4 X11-only behaviour (universal on
  Linux via XWayland). Native Wayland can be re-enabled later by flipping the
  flag and installing wayland-scanner in CI.

- **Trees (3D_E-0033 T2 fix): distant impostors, birch canopy, and LOD pop-in**
  First-light on-hardware review of the new tree renderer caught three
  issues. Distant trees showed as upside-down triplets because the LOLIPOP
  LOD3 "billboard" is a 3-D cloud of leaf cards with UVs baked into a 3×3
  view-atlas, not a flat card — the code drew a synthetic quad textured
  with the whole atlas. Fixed by rendering the impostor glTF as a third
  instanced mesh tier (honours the baked UVs, view-independent), forcing an
  order-independent alpha-cutout since its atlas material is BLEND; the
  separate tree_billboard.* shaders + synthetic quad are removed. Birch was
  dropped: every LOLIPOP birch variant maps its leaf cards across the whole
  bark+leaf atlas, so its canopy rendered as bark (a third maple takes its
  field slot). LOD distances retuned (billboard 90→180 m, max 200→350 m) so
  the solid mid mesh holds far out and impostors only appear under horizon
  fog — no visible pop-in. 0 GL errors, all tests green.

- **Meadow pond is now a physically-correct contained body of water — fills the basin to a level surface with a natural contour shoreline instead of a floating flat square.**
  The water level is solved to sit below the basin's lowest rim (contained,
  never on a slope) and the sheet is sized to the true flood radius so its
  straight edges fall on dry ground and are hidden by depth occlusion. The mud
  waterline and grass edge now follow the curved shoreline. A MIN_DEPTH clamp can
  override containment only in a degenerate mis-authored basin (does not occur for
  the shipped meadow).

- **Windows (MSVC) build + full test suite restored, with a permanent Windows CI job**
  The Windows target had not been built since v0.1.3-preview and had accumulated
  MSVC incompatibilities (localtime_r, M_PI, a move-only type copied in a vector,
  POSIX getpid/unistd, Jolt /MT-vs-/MD link mismatch, missing /utf-8) plus runtime
  bugs (config-dir redirect, atomic-write, physics FP tolerance). All fixed; a
  Windows MSVC build+test job now gates every push so it cannot silently rot again.

- **App now locates its assets next to the executable (runs from any directory)**
  The engine resolved assets relative to the current working directory,
  so a packaged build only ran if launched from its own folder. It now
  resolves the asset root in order: --assets, $VESTIGE_ASSETS,
  &lt;exe-dir&gt;/assets, &lt;exe-dir&gt;/../share/vestige/assets, then
  &lt;cwd&gt;/assets — so the AppImage / tarball / zip run from anywhere.
  New engine/utils/asset_locator.{h,cpp} with a GL-free search-order unit
  test (tests/test_asset_locator.cpp). A clear fatal message replaces the
  silent shader-load failure when no asset root is found. (Native
  folder-picker fallback to follow.)

- **Scene vertex shader restored to GLSL 4.50 (was accidentally 4.60), fixing CI shader-compile failure on GL 4.5 / software renderers**
  scene.vert.glsl declared #version 460 and used the 4.60-core
  gl_BaseInstance builtin, so it compiled only on GL 4.6 cards and broke
  under CI's Mesa llvmpipe (GLSL 4.50 max). Now uses 450 + the
  ARB-suffixed gl_BaseInstanceARB from the already-enabled
  GL_ARB_shader_draw_parameters extension (identical runtime value).

- **GPU cloth damping now matches the CPU per-substep convention (Cl1)** (Cl1)
  The GPU cloth backend divided ClothConfig::damping by the substep count, treating it as a per-frame coefficient, while the CPU ClothSimulator applies it per substep as documented. The GPU therefore damped roughly `substeps`x less, so an identical cloth diverged by metres between backends in a 2-second free-fall. The GPU now applies damping per substep and clamps it exactly as the CPU does. Found by the new CPU/GPU cloth parity harness.

### Security

- **glTF asset sandbox: reject absolute/rooted buffer & image URIs cross-platform**
  The glTF path-traversal sandbox recognised absolute paths only via POSIX
  semantics, so on Windows an absolute URI like "/etc/passwd" was treated as a
  relative sub-path and resolved INSIDE the asset directory, escaping the sandbox
  and allowing reads of arbitrary files. PathSandbox now rejects native-absolute,
  POSIX-rooted ("/"), UNC ("\\") and drive-prefixed ("C:") URIs on every platform
  before joining. Affected Windows builds only; caught while restoring the Windows
  build (no Windows release shipped with the bug).

- **Bump bundled FreeType VER-2-13-3 → VER-2-14-3**
  Closes the previously accepted-risk CVE-2026-23865 (fixed upstream in 2.14.2); CVE-2025-27363 stays covered. Rule-8 currency sweep surfaced during Phase 10 Localization work. No caller changes — font.cpp's FreeType C-API usage (FT_Init_FreeType / FT_New_Face / FT_Set_Pixel_Sizes / FT_Load_Char) is stable across 2.13→2.14; build + 62 text/font/utf8 tests green. SECURITY.md and tools/audit/audit_config.yaml version pins updated in lockstep.

## [0.1.5] - 2026-04-18

### Fixed — completes 2026-04-16 strict-aliasing sweep

One actionable finding from the 2026-04-18 full audit (5,149 raw
findings, 1 actionable = 0.02% post-triage). Closes out the morph-
target sites that were missed in engine 0.1.4 (commit `1f6fd24`).

- **`engine/utils/gltf_loader.cpp` (lines 770, 790, 810): strict-
  aliasing UB in morph-target delta loading.** The 0.1.4 sweep fixed
  the matching pattern in `nav_mesh_builder.cpp` but left three
  identical sites in the glTF morph-target POSITION/NORMAL/TANGENT
  loops unpatched. glTF `byteStride` is not required to preserve
  4-byte alignment, and `reinterpret_cast<const float*>` on an
  `unsigned char*` is a strict-aliasing violation regardless of
  alignment — `-O2` is free to reorder or elide the loads. Replaced
  each cast with `float fp[3]; std::memcpy(fp, data + stride*i,
  sizeof(fp));` — same AMD64 codegen, portable under strict-aliasing.
  cppcheck: `invalidPointerCast` (portability) × 3.

### Tooling

- **`.gitleaksignore`**: added `docs/AUTOMATED_AUDIT_REPORT_*` so
  gitleaks stops re-emitting 3,500+ false-positive `generic-api-key`
  hits on every audit. The hits are our own audit tool's JSON
  `results` sidecars — rule IDs and short hashes tripping the
  generic-API-key regex. No real secrets in repo.

## [0.1.4] - 2026-04-17

### Fixed — cppcheck audit cycle

Eight actionable cppcheck findings from the 2026-04-16 audit run (1
portability bug, 7 performance hits) against a noise baseline of ~300
raw findings. Triage kept local per `AUDIT_STANDARDS.md`.

- **`engine/navigation/nav_mesh_builder.cpp`: strict-aliasing UB in
  scene-geometry collection.** `reinterpret_cast<const float*>` on a
  `uint8_t*` VBO buffer violated the strict-aliasing rule; `-O2` is
  free to reorder or elide such loads, so the UB was latent rather
  than visibly buggy. Switched to `std::memcpy` into a local
  `float[3]` — the standard-blessed way to reinterpret bytes as a
  different trivially-copyable type. Compiles to the same load on
  AMD64; portable under strict-aliasing. cppcheck:
  `invalidPointerCast` (portability).

- **`engine/formula/lut_generator.cpp`: redundant map lookup in
  default-variable insertion.** `vars.find(name) == end()` followed
  by `vars[name] = default` is now `vars.try_emplace(name, default)`
  — one traversal instead of two. cppcheck: `stlFindInsert`.

- **`engine/formula/node_graph.cpp`: redundant set probe in
  cycle-detection frontier.** `visited.count(target) == 0` followed
  by `visited.insert(target)` is now
  `if (visited.insert(target).second)` — `insert` returns
  `{iter, inserted}`, so a single call replaces the count-then-insert
  pair. cppcheck: `stlFindInsert`.

- **`engine/utils/cube_loader.cpp` + `tests/test_color_grading.cpp`:
  `line.find(x) == 0` → `line.rfind(x, 0) == 0`.** The
  `rfind(x, 0)` overload only searches at position 0 so it
  short-circuits as soon as the prefix matches or fails; the
  `find(x) == 0` form scans the whole string before reporting the
  position. C++17-compatible equivalent of `starts_with()` (which is
  C++20). Seven call sites updated. cppcheck: `stlIfStrFind`.

## [0.1.3] - 2026-04-15

### Changed — launch-prep: `VESTIGE_FETCH_ASSETS` default → OFF

- **Default changed** in `external/CMakeLists.txt`: fresh clones no
  longer attempt to pull the `milnet01/VestigeAssets` CC0 asset pack.
  The sibling repo stays private until ~v1.0.0 pending a final
  redistributability audit of every 4K texture and `.blend.zip`
  archive. The engine's demo scene renders correctly against the
  in-engine 2K CC0 set shipped in `assets/` (Poly Haven plank /
  brick / red_brick, glTF sample models, Arimo font) — no asset
  download is required. Maintainers with access to the private
  sibling repo can opt in with `-DVESTIGE_FETCH_ASSETS=ON`.

- Public docs updated to reflect the new default and the
  private-assets-repo status: `README.md`, `ASSET_LICENSES.md`,
  `SECURITY.md`, `THIRD_PARTY_NOTICES.md`, `ROADMAP.md`. CI comments
  in `.github/workflows/ci.yml` rewritten: the `-DVESTIGE_FETCH_ASSETS=OFF`
  flag is now an explicit default-match (testing the fresh-public-clone
  path), not a temporary stopgap.

- Launch-sweep script (`scripts/final_launch_sweep.sh`) end-of-run
  message updated: no "remove the flag" step, single-repo flip only.

When VestigeAssets later goes public the flip is a single commit
that sets the default back to `ON`, drops the explicit flag from
CI, and re-links the sibling repo in `README.md`.

### Changed — launch-prep: Timer → `std::chrono::steady_clock`

- **`engine/core/timer.cpp` no longer depends on GLFW.** Switched the
  time source from `glfwGetTime()` to `std::chrono::steady_clock` via a
  private `elapsedSecondsSince(origin)` helper. Public API is unchanged
  — callers still see the same `update()` / `getDeltaTime()` /
  `getFps()` / `getElapsedTime()` semantics. The only observable
  behavioural difference is `getElapsedTime()`'s epoch: previously
  "seconds since GLFW init", now "seconds since Timer construction".
  The sole non-test caller (wind animation in `engine::render`) only
  uses rate-of-change, so the epoch shift is invisible.

- **`tests/test_timer.cpp` is now a pure unit test.** Removed
  `glfwInit()` / `glfwTerminate()` from `SetUp`/`TearDown`. Added two
  new tests: `ElapsedTimeAdvancesWithWallClock` (verifies monotonic
  advance across a 10 ms `sleep_for`) and `FrameRateCapRoundTrip`
  (verifies the uncapped/capped/uncapped setter round-trip).

- **Root cause for the test-suite flakiness surfaced by
  `scripts/final_launch_sweep.sh`.** `glfwInit()` pulled in
  libfontconfig / libglib global caches, which LeakSanitizer flagged
  as an 88-byte leak at process exit under parallel `ctest -j nproc`.
  The test logic itself always passed, but the LSan leak tripped the
  harness's exit code — giving flaky 1-3 test failures across
  back-to-back sweep runs, which in turn cascaded into launch-sweep
  "regressions" (`tests_failed` contributes to the audit HIGH count).
  Removing the GLFW init removes the whole libglib/libfontconfig
  lifecycle from `vestige_tests` (it was the only test that called
  `glfwInit`). Five consecutive parallel runs now pass 100%.

## [0.1.2] - 2026-04-13

### Fixed — §H18 + §H19 divergent SH grid radiosity bake

Post-audit follow-up. User reported every textured surface looked
like an emissive light after the §H14 SH basis correction landed;
bisection via the new `--isolate-feature` CLI flag localised it to
the IBL diffuse path, specifically the SH probe-grid contribution.
Two real bugs, neither addressed by §H14 / §M14:

- **§H19 SH grid irradiance was missing the /π conversion** — the
  *real* cause. `evaluateSHGridIrradiance` returns Ramamoorthi-Hanrahan
  irradiance E (`∫ L(ω) cos(θ) dω`); the diffuse-IBL formula at the
  call site is `kD * irradiance * albedo`, which assumes the
  *pre-divided* value E/π that LearnOpenGL's pre-filtered irradiance
  cubemap stores (PI is multiplied in during the convolution, then
  implicitly divided back out via `(1/nrSamples) * PI`). Without the
  /π division, the SH grid path produced a diffuse contribution
  π × the correct value, so the radiosity transfer factor became
  `π × albedo`. For any albedo ≥ 1/π ≈ 0.318 — i.e. all common
  materials — that's > 1, and the multi-bounce bake series diverged
  instead of converging. Observed energy growth ~1.7× per bounce
  matched `π × scene-average-albedo ≈ π × 0.54` exactly. Fix: divide
  the SH evaluation result by π so it matches the cubemap convention.
  Bake now converges geometrically (Tabernacle scene: 5.47 → 6.16 →
  6.49, deltas 0.69 → 0.33).

- **§H18 skybox vertex shader was Z-convention-blind** — masked the
  §H19 bug below the surface. The shader hard-coded
  `gl_Position.z = 0`, which is the far plane in reverse-Z (main
  render path) but the *middle* of the depth buffer in forward-Z
  (capture passes used by `captureLightProbe` and `captureSHGrid`).
  Without this fix, the §M14 workaround had to gate the skybox out
  of capture passes entirely, leaving the SH probe-grid bake without
  any sky direct contribution and forcing it to feed off pure
  inter-geometry bounce — the exact configuration where §H19's
  missing /π factor blew up. The shader now reads `u_skyboxFarDepth`
  and emits `z = u_skyboxFarDepth * w`, so z/w = u_skyboxFarDepth
  after the perspective divide. The renderer sets the uniform per
  pass: 0 for reverse-Z main render, 0.99999 for forward-Z capture
  (close-but-not-equal-to-1.0 so GL_LESS still passes against the
  cleared far buffer). The §M14 `&& !geometryOnly` gate is removed
  since the skybox now draws correctly in both Z conventions. Sky
  direct light is back in the SH grid bake.

- **Diagnostic CLI flag `--isolate-feature=NAME`** retained for
  future regression bisection. Recognised values: `motion-overlay`,
  `bloom`, `ssao`, `ibl`, `ibl-diffuse`, `ibl-specular`, `sh-grid`.
  Each disables one specific renderer feature so a `--visual-test`
  run's frame reports can be diff-mechanically compared against a
  baseline to identify the offending subsystem. Used to find
  §H18+§H19 in 5 short visual-test passes — without it the bisection
  would have required either reverting commits or interactive shader
  editing.

## [0.1.1] - 2026-04-13

### Fixed — §H17 SystemRegistry destruction lifetime

Post-audit follow-up to the 0.1.0 audit cycle. The §H16 fix
(gated `SaveSettings` during `ed::DestroyEditor`) closed one
shutdown SEGV but a second, independent SEGV remained, surfacing as
ASan "SEGV on unknown address (PC == address)" + nested-bug abort
immediately after the "Engine shutdown complete" log line.

- **§H17 SystemRegistry destruction lifetime**: root cause was
  structural, not the §H16 ImGui-node-editor race:
  `SystemRegistry::shutdownAll()` called each system's `shutdown()`
  but left the `unique_ptr<ISystem>` entries in the vector. The
  systems' destructors therefore ran during `~Engine` member
  cleanup — *after* `m_renderer.reset()` and `m_window.reset()` had
  already destroyed the renderer and torn down the GL context — so
  any system dtor that touched a cached Renderer*/Window* or freed a
  GL handle dereferenced freed memory or called a dead driver
  function pointer. New `SystemRegistry::clear()` destroys the
  systems in reverse registration order; `Engine::shutdown()` calls
  it immediately after `shutdownAll()` so destruction happens while
  shared infrastructure is still alive. Closes the §H16
  runtime-verification deferral — §H16 (ed::DestroyEditor
  SaveSettings race) was correct as far as it went; §H17 was the
  second, independent shutdown path that masked the §H16 fix's
  success. Six new unit tests in `tests/test_system_registry.cpp`
  pin the contract: destructors run in reverse order inside
  `clear()`, the registry empties, `clear()` is idempotent, and the
  canonical `shutdownAll()` → `clear()` sequence produces the
  expected eight-event log.

## [0.1.0] - 2026-04-13

Initial changelog entry. Prior history captured in `ROADMAP.md` Phase
notes and `docs/PHASE*.md` design documents.

Subsystems in place as of this release:
- Core (engine/window/input/event-bus/system-registry)
- Renderer (OpenGL 4.5 PBR forward, IBL, TAA, SSAO, bloom, shadows, SH probe grid)
- Animation (skeleton, IK, morph, motion matching, lip sync)
- Physics (rigid body, constraints, character controller, cloth)
- Scripting (Phase 9E visual scripting, 60+ node types)
- Formula (template library, Levenberg-Marquardt curve fitter, codegen)
- Editor (ImGui dock-based; Phase 9E-3 node editor panel in progress)
- Scene / Resource / Navigation / Profiler / UI / Audio

### Security — audit cycle
- Flask web UI of the audit tool hardened against path-traversal and shell-injection (affects local-dev setups that ran the web UI only; no public deployment). Details in `tools/audit/CHANGELOG.md` v2.0.1–2.0.6.
- **Formula codegen injection hardened** (AUDIT.md §H11). `ExprNode::variable/binaryOp/unaryOp` factories + `fromJson` now validate identifiers against `[A-Za-z_][A-Za-z0-9_]*` and operators against an allowlist. Codegen (C++ + GLSL) throws on unknown op instead of raw-splicing. A crafted preset JSON like `{"var": "x); system(\"rm -rf /\"); float y("}` is now rejected at load time, well before any generated header is compiled.

### Fixed — audit cycle

**Scripting (§H5–§H9, §M5–§M8)**
- **§H5 UB `&ref == 0` guards**: `Engine& m_engine` → `Engine*`. `reinterpret_cast<uintptr_t>(&m_engine) == 0` was undefined behavior that `-O2` could fold to false, crashing release builds on paths that rely on the guard.
- **§H6 Blackboard `fromJson` cap bypass**: `fromJson` now routes through `set()`, enforcing `MAX_KEYS = 1024` and `MAX_STRING_BYTES = 256`.
- **§H7/§H8 pure-node memoization opt-out**: `NodeTypeDescriptor::memoizable` flag; `GetVariable`, `FindEntityByName`, `HasVariable` are marked non-memoizable so loop bodies see fresh reads after `SetVariable`. `WhileLoop.Condition` now works — previously froze at its first value.
- **§H9 latent-action generation token**: `ScriptInstance::generation()` bumps on every `initialize()`; Timeline onTick lambdas capture and validate, dropping stale callbacks across the editor test-play cycle instead of dereferencing nodeIds from a rebuilt graph.
- **§M5** `ScriptGraph::addConnection` now `clampString`s pin names (matches the on-disk load path).
- **§M6** `isPathTraversalSafe` rejects absolute paths, tilde paths, and empty strings, not just `..` components.
- **§M7** `subscribeEventNodes` warns on unknown `eventTypeName` (known-not-yet-wired types exempted), surfacing typos that used to produce silent non-firing nodes.
- **§M8** Quat JSON order documented as `[w, x, y, z]` on both serializer and deserializer.

**Formula pipeline (§H12, §H13, §M9, §M10, §M12)**
- **§H12 Evaluator↔codegen safe-math parity**: new `engine/formula/safe_math.h` centralises `safeDiv`, `safeSqrt`, `safeLog`. Evaluator, C++ codegen, and GLSL codegen (via a prelude) all share the same semantics, so the LM fitter's coefficients no longer validate against one set of math and ship a different one.
- **§H13 curve-fitter non-finite residuals** (already landed in `d007349`): LM bails on NaN/Inf initial residuals with an explanatory message; rejects non-finite trial steps; accumulators are `double`.
- **§H14 SH basis constant** (already landed in `553277d`): `assets/shaders/scene.frag.glsl:553` changed from `c3 = 0.743125` to `c1 = 0.429043` on the L_22·(x²−y²) band-2 term (Ramamoorthi-Hanrahan Eq. 13). Removes a ~1.73× over-weight that tilted chromatic response on indoor ambient bakes.
- **§M9** `NodeGraph::fromJson` throws on duplicate node IDs; `m_nextNodeId` is recomputed as `max(id)+1` regardless of the serialised counter.
- **§M10** `fromExpressionTree` CONDITIONAL now logs a warning on the import-time logic loss (collapse to `literal(0)` with orphaned branch sub-trees). Root-cause fix tracked in ROADMAP.md §Phase 9E "Deferred".
- **§M12** `ExprNode::toJson` guards against null children so malformed in-memory trees emit a null placeholder instead of crashing the save path.

**Renderer + shaders (§H15, §M13–§M18, §L4, §L5)**
- **§H15 per-object motion vectors**: new overlay pass after the full-screen camera-motion pass. New shaders `motion_vectors_object.{vert,frag}.glsl` take per-draw `u_model` / `u_prevModel` matrices; Renderer tracks `m_prevWorldMatrices` keyed by entity id. TAA reprojection on dynamic / animated objects now reproduces their real motion instead of ghosting. TAA motion vector FBO gained a depth attachment so the overlay depth-tests against its own geometry.
- **§M13** BRDF LUT left column (NdotV=0) clamped to 1e-4 at entry so the LUT is Fresnel-peaked, not black. Fixes dark rim on rough dielectrics under IBL.
- **§M14** Skybox pass explicitly gated on `!geometryOnly` + hardening comment. Light-probe / SH-grid capture paths use forward-Z; skybox's `gl_FragDepth = 0` would have passed GL_LESS if the gate ever went away.
- **§M15** Bloom bright-extraction epsilon raised to 1e-2 and output clamped to `vec3(256.0)`. Saturated-hue pixels no longer amplify up to 10000× into the blur chain.
- **§M16/§M18** SSR and contact-shadow normals use four-tap central differences with gradient-disagreement rejection. No more silhouette halos at depth discontinuities.
- **§M17** Point-shadow slope-scaled bias scaled by `farPlane` so the same shader behaves correctly at Tabernacle-scale (~5m) and outdoor-scale (~100m) farPlanes — no more Peter-Panning indoors.
- **§L4** SH probe grid 3D-sampler fallbacks (units 17–23) rebound after both `captureLightProbe` and `captureSHGrid`. Prevents stale 3D texture reads on subsequent captures.
- **§L5** TAA final resolve `max(result, 0.0)` — cheap NaN clamp before history accumulation.

**Editor (§H16, §M1–§M4)**
- **§H16** imgui-node-editor shutdown SEGV root-caused. `NodeEditorWidget` routes `Config::SaveSettings`/`LoadSettings` through free-function callbacks gated on an `m_isShuttingDown` flag so `ed::DestroyEditor` no longer runs a save that dereferences freed ImGui state. Canvas layout persistence re-enabled at `~/.config/vestige/NodeEditor.json`.
- **§M1** `ScriptEditorPanel::makePinId` widened from 16-bit to 32-bit nodeId and 31-bit pinIndex. Eliminates collisions on generated/procedural graphs. Static-asserts 64-bit uintptr_t.
- **§M2** `ScriptEditorPanel::open(path)` preserves the existing graph on load failure (matches the header contract).
- **§M3** `NodeTypeDescriptor::inputIndexByName`/`outputIndexByName` populated at `registerNode` time; editor renders connections in O(1) instead of linear scans per frame.
- **§M4** Unknown pin names → skip connection + `Logger::warning` instead of silent "draw to pin 0".

**Misc (§L1–§L9 tail)**
- **§L1** `ScriptingSystem::initialize/shutdown` idempotency contract documented on the header.
- **§L2** Formula Workbench file-dialog `popen` now reads full output (was truncated at 512 bytes).
- **§L3** Curve fitter RMSE accumulators already moved to `double` in §H13 — noted in the CHANGELOG for audit completeness.
- **§L8** `NodeEditor.json` added to `.gitignore` (runtime layout artifact).
- **§L9** Audit tool `--keep-snapshots N` flag; `docs/trend_snapshot_*.json` gitignored.

### Added — infrastructure
- **§I1** GitHub Actions CI (`.github/workflows/ci.yml`): Linux Debug+Release matrix, build + ctest under xvfb, separate audit-tool Tier 1 job.
- **§I2** `.clang-format` at repo root mirroring CODING_STANDARDS.md §3 (Allman braces, 4-space indent, 120-column limit, pointer-left alignment). Not a hard gate — opportunistic enforcement.
- **§I3** Repo-level `VERSION` (0.1.0) + this `CHANGELOG.md` (already in place).
- **§I4** `.pre-commit-config.yaml` + `scripts/check_changelog_pair.sh`. Local git hook that fails commits touching `tools/audit/`, `tools/formula_workbench/`, or `engine/` without also touching the respective `CHANGELOG.md` (and `VERSION` if present). Bypassable with `--no-verify` for trivial fixes.

### Deferred to ROADMAP
Three known gaps documented in ROADMAP.md:
- Per-object motion vectors via MRT (eliminates the overlay pass; enables skinned/morphed motion) — Phase 10 rendering enhancements.
- `NodeGraph` CONDITIONAL node type (preserves `ExprNode` conditional round-trip) — Phase 9E visual scripting.
- imgui-node-editor shutdown SEGV visual confirmation — Phase 9E-3 step-4 acceptance (code-level race is closed; needs one editor launch to verify).
