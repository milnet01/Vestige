<!-- ants-spec-format: 1 -->
# 3D_E-1843 — Give people a memory, a personality and reactions

**Status:** accepted (2026-12-30).
**Kind:** implement.
**Source:** ROADMAP 3D_E-1843 (user request 2026-12-29).

**Layman:** People in a scene see what happens, remember it and tell each
other, and each kind of person reacts in its own way, tried out on one market street.

## 1. Goal

A character with a Mind component notices a *deed* (a stall knocked over, a
stall set right again), remembers who did it, tells others, and shows a
reaction that fits its personality. The memory fades, and a good deed softens
it. A game maker sets this up in the editor without code. The market street
shows it with about 20 people of five kinds, at 60 frames a second.

## 2. Problem

The walking is done: `CrowdSystem` leads every character with a
`NavAgentComponent` over the navmesh. But:

1. Nobody notices anything. `CollisionEvent` says that two objects met, not
   that a stall was knocked over, nor by whom.
2. Nobody remembers, feels or chooses: no such type exists in `engine/`.
3. People can only walk and stand. `models/bonedry_biped.glb` has the clips
   `idle`, `walk`, `run` and four `strafe_*` ones, no gesture and no face,
   and it has a tail.
4. A standing character cannot be turned: `MotionMatchingComponent::carry`
   turns it only the way it goes.
5. Scripts do not run in scenes (`ScriptingSystem::onSceneLoad` only logs), and
   there are no saved games. Neither may be relied on.

## 3. Scope decisions (agreed with the user)

- **Shape: notice, remember, feel, choose, show.** Agreed with the user,
  2026-12-29 (ROADMAP 3D_E-1842). The method is the one
  [the research](../research/living_npcs_research.md) recommends; its reasons
  and sources are not repeated here.
- **Done when:** ROADMAP 3D_E-1843. The user judges whether it feels alive.
- **Mechanisms** below are the author's choices. The three that are the
  user's are in § 16; building starts with the recommendation given there.
- **Two changes from the research.** A memory note has no place of its own: it
  names the thing or person the deed was done to, and that has a place. And
  the pose clips and faces of its step 2 are left out until there is a figure
  that has them (§ 4.6).

## 4. Design

### 4.1 Parts

| Part | Where | Role |
|---|---|---|
| `Memory`, `PeopleLibrary`, scoring | `engine/mind/` (new) | Plain data and functions. No scene, no engine |
| `MindComponent` | `engine/mind/` | One person's personality, notes, mood and present reaction |
| `DeedTriggerComponent` | `engine/mind/` | On a thing: raises a deed when it falls over or is set upright |
| `DeedEvent` | `engine/core/system_events.h` | Says on the `EventBus` that a deed was done |
| `MindSystem` | `engine/systems/mind_system.{h,cpp}` | Runs all of it, only while the scene plays (`ScenePlaybackGate`) |
| `people.json` | asset root, beside `captions.json` | Personalities, deeds and reactions of the game |
| `PeoplePanel` | `engine/editor/panels/` | Edits that file; shows why a person did something |

None of these names was in use: a search of `engine/`, `app/`, `tests/`,
`tools/` and `assets/` for the class, event and file names found nothing
(2026-12-30).

**Order.** `MindSystem` is registered in `Engine::initialize` just before
`CrowdSystem`, in the same phase (`UpdatePhase::Update`). So in one frame a
mind decides, `CrowdSystem` finds the step, and `MotionMatchingSystem` takes it.

### 4.2 Data

```cpp
/// Who did something, or to whom: an entity id, or one of these.
namespace MindRef
{
constexpr std::uint32_t NOBODY = 0;            // or not known
constexpr std::uint32_t PLAYER = 0xFFFFFFFEu;  // the player has no entity
}

enum class NoteSource : std::uint8_t { SEEN, HEARD, TOLD };

struct MemoryNote                // 16 bytes
{
    std::uint32_t doer;
    std::uint32_t whom;          // the thing or person it was done to
    std::uint32_t when;          // tenths of a second of play, as of strength
    std::uint16_t deed;          // index in PeopleLibrary; saved by name
    std::uint8_t strength;       // 0 to 255, at the time in "when"; 0 to 1 in formulas
    std::uint8_t sourceAndHops;  // NoteSource, and how often it was passed on
};

struct DeedEvent : public Event
{
    std::string deed;            // a name from people.json
    std::uint32_t doer = MindRef::NOBODY;
    std::uint32_t whom = MindRef::NOBODY;
    glm::vec3 position{0.0f};
};
```

`MindComponent` has one authored field, `std::string personality`. The rest is
of the moment: up to `MAX_NOTES = 32` notes in a fixed array, the mood
(*pleasure* and *excitement*, each -1 to 1), the present reaction, and its own
`DeterministicLcgRng`. `clone()` copies the personality only.

**A personality** is five sliders from -1 to 1, 0 being ordinary: *courage,
temper, warmth, curiosity, talkativeness*. It also has a usual mood and a
*pace* (0.5 to 1.5), so that kinds differ even when nothing happens.

**A deed** has: *goodness* (-1 to 1), *startle* (0 to 1), how far it is seen
and heard (metres), and a *half-life* (seconds).

Their entries in `people.json`; `mood` is the usual pleasure and excitement:

```json
{"name": "timid", "courage": -0.9, "temper": -0.5, "warmth": 0.2,
 "curiosity": -0.3, "talkativeness": -0.2, "mood": [0.0, 0.0], "pace": 1.1}

{"name": "stall_knocked_over", "goodness": -0.6, "startle": 0.6,
 "seen": 20.0, "heard": 12.0, "halfLife": 300.0}
```

### 4.3 Notice and remember

1. A `DeedEvent` is put to each person within reach but the doer. Reach and facing are
   judged at that moment: within sight distance and 100° to either side of
   where the person faces it may be seen; within hearing distance it is heard.
2. Each witness takes it in after its own delay of 0.2 to 0.4 s. Only then is
   the line of sight tested, by one `PhysicsWorld::rayCast` that only the
   `STATIC` layer stops, from eye height to 0.1 m short of a point 0.1 m above the
   position, so that the ground it was done on does not hide it. At most
   `MAX_RAYS_PER_FRAME = 16` are cast in a frame; the rest wait a frame.
   Neither the thing it was done to blocks it, nor a person's own body or mesh,
   the witness's included. A person here is an entity with a `Mind`, `NavAgent` or
   `MotionMatching` component, and all below it.
3. Seen: a note of full strength that names the doer. Only heard: half the
   strength, doer `NOBODY`. Neither: nothing.
4. At most `MAX_PENDING = 512` deeds-to-witnesses wait at once; past that the
   newest is dropped, with one log line for each Play.

**Fading.** The strength now is
`strength * exp2(-(now - when) / halfLife)`. For a bad deed the half-life is
multiplied by `exp2(-warmth)`: kind people forgive sooner, hard ones later. A
note below 8 of 255 is forgotten.

**The list never grows past 32.** A deed with the same name, doer and whom as
a note replaces it if it is at least as strong now; a second-hand one never
replaces a first-hand one. When the list is full the weakest note now gives
way, or the new one is dropped if it is weaker still.

### 4.4 Feel

A new note moves the mood once: pleasure by
`0.5 * goodness * strength`, excitement by `startle * (1 - courage) / 2`
(told news: no startle). Both drift back to the personality's usual mood with
a half-life of 30 s. Excitement also quickens the walk, up to 30 %.

**Opinion** of somebody is never stored. It is the sum over the notes that
name them as doer of `goodness * strength now`, kept within -1 to 1. So fading
and good deeds change it with no further rule.

### 4.5 Choose

People take turns: a person thinks every 0.2 s within 20 m of the camera, every
1 s within 60 m, else every 3 s, and at once when it has taken a deed in. At
most `MAX_THINKERS_PER_FRAME = 16` think in a frame, in a fixed round; those
left over come first in the next.

A reaction is one entry of `people.json`:

```json
{
  "name": "scold",
  "when": "deed",
  "deeds": ["stall_knocked_over"],
  "priority": 2,
  "base": 0.0,
  "weights": {"temper": 1.0, "courage": 0.3, "opinion": -0.3},
  "opinion": [-1.0, 1.0],
  "move": "stop",
  "look": "doer",
  "pace": 1.0,
  "seconds": [3.0, 5.0],
  "sign": "!",
  "lines": ["people.scold.1", "people.scold.2"]
}
```

- `when`: `deed` (it saw or heard one; being told does not count), `meeting`
  (the player is within 4 m and in view, and its opinion of the player is at
  least 0.1 either way), or `telling` and `listening` (§ 4.7).
- **Score** = `base` plus each weight times its input. Inputs: the five sliders,
  `pleasure`, `excitement`, and `opinion`. An entry whose `opinion` range does
  not hold is left out.
- **Who and where**, for `look`, `move` and `opinion`:

  | `when` | `doer` | `place` | `opinion` of |
  |---|---|---|---|
  | `deed` | who did it; the place, if not known | where it was done | who did it; 0 if not known |
  | `meeting` | the player | where the player is | the player |
  | `telling`, `listening` | the other speaker | the thing or person the deed was done to | who did the deed told of |

- **Pick:** the highest priority with a score of 0.1 or more; there, those with
  at least 0.7 of the best score, drawn by chance in proportion to score.
- Of several deeds taken in before its turn, a person reacts to the one whose
  reaction has the highest priority; at equal priority to the later one. A deed no
  reaction fits comes last. It remembers them all.
- A running reaction gives way only to one of equal or higher priority. The
  same meeting reaction waits 20 s before it comes again.
- `MindSystem::setSeed()` starts everybody's turns and chance afresh, each person's
  from that seed and its place in the scene's order.

### 4.6 Show

What today's figure can honestly show is walking, standing, turning its body
and head, pace, and words. It cannot flinch, point, wave, cross its arms or
make a face. `people.json` therefore has no clip field; one can be added later
without breaking old files.

| Field | Values | Carried out by |
|---|---|---|
| `move` | `none` (goes on), `stop`, `away` (about 8 m off, then turns to look), `come` (to 2 m from the place) | `NavAgentComponent::walkTo` and `stop` |
| `look` | `none`, `doer`, `place` | `face()` below, and the head by IK |
| `pace` | 0.5 to 2.5, times the pace that personality and mood give | `hurry` below |
| `sign`, `lines` | a short mark; string-table keys, one picked | § 4.8 |

Small additions to three components, none of them saved or cloned:

```cpp
// NavAgentComponent, read by CrowdSystem
bool roundsPaused = false;  // its rounds wait; walkTo() still works
float hurry = 1.0f;         // times maxSpeed

// MotionMatchingComponent, for one frame like carry()
/// Turns a character that stands to a world direction (x, z), at most 180
/// degrees a second. One that walks faces its way, as before.
void face(const glm::vec2& worldDirection);

// IKComponent in LOOK_AT mode
std::optional<glm::vec3> lookAt;  // in the world; goes before its own target
float lookWeight = 0.0f;          // goes before its own weight while lookAt is set
```

Turning the entity's transform instead would be lost: `MotionMatchingSystem`
writes its own heading in the same frame.

- **Head:** where the character has an `IKComponent` in `LOOK_AT` mode, the
  system sets `lookAt`, eases `lookWeight` in and out over 0.3 s, then clears
  `lookAt`. The target and weight a scene saves stay as they are. It adds
  no such component by itself. The street gives each person one of weight 0 on
  the joint `head`, limited to 70°.
- **At the end** of the reaction `roundsPaused` is cleared, `hurry` returns to
  what personality and mood give, and the rounds go on.
- A character that is limp, paused, switched off or without a Nav Agent
  notices and remembers but makes no move.

### 4.7 Tell, and meet

When a person thinks, has no reaction running and is not on its 20 s rest from
talking, it looks for somebody within 2.5 m who is free too and lacks one of
its notes. The note must have a strength now of at least 77 of 255, a known
doer, and fewer than 2 hops. The chance is `(1 + talkativeness) / 2`. Then both
stop and face each other for 3 s, the teller with a `telling` reaction and the
other with `listening`. Their entries' `move` and `seconds` are not used, and
without a fitting entry the news passes all the same. If neither is interrupted,
the listener gets the note at 0.6 of its strength, marked `TOLD`, with one hop more.

So a neighbour who saw nothing already has a bad opinion when the player walks
up, and the `meeting` reaction shows it.

### 4.8 Words, signs and captions

- A line and its sign hang above the head as a `UIWorldLabel` in
  `UISystem::getWorldCanvas()`, from a fixed pool of 8; the nearest to the camera
  get them. The label has a dark backing already; `MindSystem` sets its
  `scale` from the size the player chose for subtitles (`subtitleScaleFactorOf`).
- A line spoken within 15 m of the camera also goes to the `SubtitleQueue` as
  `Dialogue`, with the person's name and its direction, also when it is behind
  the player. At most one a second, highest priority first, then nearest;
  the queue would otherwise throw out lines nobody has read.
- **Nothing rests on sound or colour alone.** The words are the speech; there is
  no recorded voice. Each reaction differs in movement or words. Clothes colour
  matches the kind of person but is never the only sign of it.
- Lines are looked up with `tr()` and are in every table in
  `assets/localization/`.

### 4.9 Making it without code

- **A person:** add a *Mind* component and pick a personality from a list. The
  Inspector says when it lacks a Nav Agent, a Motion Matching component, or an
  IK that turns the head.
- **A deed from a thing:** add a *Deed Trigger* component, with two deed names
  (either may be empty):

  | Field | Raised when |
  |---|---|
  | `onTipped` | It leans 45° or more from how it stood when Play began, for 0.3 s |
  | `onRighted` | After that, it leans less than 15° for 1 s |

  Neither is judged while the player holds it. It needs a dynamic
  `RigidBody`. **The doer is the player** when, in the last 3 s, the player held
  it (`InteractionSystem::getGrabSystem`) or something the player held or let go
  of in that time hit it (`CollisionEvent`). Otherwise it is `NOBODY`.
- **A deed from a script:** an action node *Raise Deed* (deed, doer, to whom),
  in `registerActionNodeTypes`. It works wherever scripts run; scenes do not run
  them yet, so nothing here depends on it.
- **People panel** (Window menu), three lists: personalities, deeds,
  reactions. *Save* writes the file with `AtomicWrite::writeFile`; *Revert*
  reads it again. If the last read refused the file or left anything out, the
  first *Save* after it keeps the old one beside it as `people.json.old`. An edit
  during Play leaves each note its deed, matched by name; notes of a deed that
  is gone go. Undo does not cover the panel, as the file belongs to the game and
  not to the scene. During Play a *Do it now* button raises the chosen deed on
  the selected object. For the selected person it lists the notes, the mood, and
  each score behind the last choice.

### 4.10 What is saved

| Where | What |
|---|---|
| Scene file | `"Mind": {"personality": "timid"}` and `"DeedTrigger": {"onTipped": "...", "onRighted": "..."}`. Nothing of the moment |
| `people.json` | `{"version": 1, "personalities": [], "deeds": [], "reactions": []}`, entries as in § 4.2 and § 4.5, by name |
| Saved game | The block below, once saved games exist |

Stop puts the scene back from `PlaySnapshot`, which holds only what a scene file
does. So all memories go, and each Play starts fresh. An unknown personality
name acts as an ordinary person and is kept when the scene is saved.

**The saved-game block is fixed here; its code is built with saved games**,
since nothing would call it before:

```json
{"version": 1, "seconds": 812.4, "people": [
  {"who": [["Person 3", 0]], "mood": [-0.2, 0.1], "random": 12345,
   "notes": [{"deed": "stall_knocked_over", "doer": "player",
              "whom": [["Goods stand", 0]], "when": 7312,
              "strength": 200, "how": "seen", "hops": 0}]}]}
```

Entity ids change on every load. An entity is therefore named by its path from
the scene root: for each step its name and which one of that name it is among
its siblings. `doer` and `whom` are a path, `"player"` or `null`. A note whose deed
is no longer known, or whose doer cannot be found, is dropped. A running
reaction is not saved.

### 4.11 The market street

`buildStreetDemo` gives person *i* the *i* mod 5th personality, which matches the
clothes it wears already. Beside *Stall 3*, out of the way of the rounds, stands a *Goods
stand*: a 0.4 × 1.3 × 0.4 m box of 15 kg that the player can pick up and throw.
Knocking it over raises `stall_knocked_over`; setting it upright raises
`stall_set_right`.

| Deed | Goodness | Startle | Seen, heard (m) | Half-life (s) |
|---|---|---|---|---|
| `stall_knocked_over` | -0.6 | 0.6 | 20, 12 | 300 |
| `stall_set_right` | 0.7 | 0 | 20, 0 | 300 |

| Kind | Courage | Temper | Warmth | Curiosity | Talk | Pace | When the stand falls |
|---|---|---|---|---|---|---|---|
| Timid | -0.9 | -0.5 | 0.2 | -0.3 | -0.2 | 1.1 | `back_off`: hurries away, then looks back |
| Proud | 0.7 | 0.9 | -0.5 | 0 | 0.5 | 0.85 | `scold`: stops, faces the player, tells them off |
| Kind | 0.3 | -0.6 | 0.9 | 0.1 | 0.3 | 0.95 | `care`: comes and asks if all are well |
| Curious | 0.2 | 0 | 0.1 | 0.9 | 0.6 | 1.0 | `look`: comes to see, asks what happened |
| Unmoved | 0.4 | -0.5 | -0.1 | -0.9 | -0.6 | 0.9 | `ignore`: a glance, and walks on |

| Reaction | Base | Weights |
|---|---|---|
| `back_off` | 0 | courage -1, excitement 0.3 |
| `scold` | 0 | temper 1, courage 0.3, opinion -0.3 |
| `care` | 0 | warmth 1, courage 0.2, temper -0.3 |
| `look` | 0 | curiosity 1 |
| `ignore` | 0.25 | curiosity -0.5, temper -0.3 |

The usual mood of all five is 0 and 0. Reactions to a deed have priority 2, the
others 1.

Besides these the file has `nod` (for the good deed), `wary` (meeting, opinion
-1 to -0.1: `away`, then watches the player), `greet` (meeting, opinion 0.1 to 1),
`gossip` (telling) and `hear_out` (listening).

**Numbers.** Every coefficient in § 4 is a hand-picked starting value: there is no
reference data to fit in the Formula Workbench. Those in C++ carry
`TODO: revisit via Formula Workbench`; the tables above live in `people.json`.

### 4.12 Slices

Each builds, passes its tests and can be merged alone.

| Slice | Delivers | Invariants |
|---|---|---|
| 1. Mind core | Notes, fading, mood, opinion, scoring; `people.json` and its reader. No engine | INV-1 to INV-4, INV-12, INV-15 |
| 2. Notice | `MindComponent`, `DeedEvent`, `MindSystem` with turns and rays; scene file, Inspector | INV-5, INV-8 to INV-11 |
| 3. Move and look | `roundsPaused`, `hurry`, `face()`, head; reactions carried out | INV-14 |
| 4. Words | Labels, captions, lines in every language | INV-13 |
| 5. The deed | `DeedTriggerComponent`, *Raise Deed*, the stand and the five kinds in the street; first timing | INV-16 |
| 6. Tell and meet | Telling, meeting, softening | INV-6, INV-7 |
| 7. People panel | Editing, *Do it now*, the reasons view; final timing, and the user watches | INV-17 |

## 5. Invariants

- **INV-1** — A `MemoryNote` is 16 bytes and a person never holds more than 32;
  a stronger 33rd replaces the weakest, a weaker one is dropped.
  *Test:* `tests/test_mind_memory.cpp`, with 32 notes of different ages, so that
  the weakest now is not the one stored weakest.
  *Breaks when:* the list grows, or stored strength is compared unfaded.
- **INV-2** — The same deed by the same doer to the same thing keeps one note,
  and told news never replaces what the person saw.
  *Test:* `tests/test_mind_memory.cpp`.
  *Breaks when:* a repeat adds a note, or a stronger told one overwrites a seen one.
- **INV-3** — A note has half its strength after one half-life, and is gone when
  below 8 of 255; warmth shortens that time for bad deeds only.
  *Test:* `tests/test_mind_memory.cpp`, for warmth -1, 0 and 1.
  *Breaks when:* fading runs per frame, is left out, or warmth touches good deeds.
- **INV-4** — With the shipped `people.json`, the five kinds each pick the reaction
  § 4.11 names for `stall_knocked_over`, for 100 different seeds.
  *Test:* `tests/test_people_library.cpp`.
  *Breaks when:* a slider, weight or the pick rule changes so that two agree.
- **INV-5** — A person with a wall between it and the deed gets no note of who did
  it; the same person without the wall does.
  *Test:* `tests/test_mind_system.cpp`, in sight distance, facing it, with and
  without the wall, and with people whose mesh or body is a fixed box.
  *Breaks when:* the ray is left out, or other people or the thing itself block it.
- **INV-6** — News told is weaker (0.6), marked `TOLD`, and stops after 2 hops; an
  interrupted talk passes nothing on.
  *Test:* `tests/test_mind_system.cpp`, a row of four people of whom one saw it.
  *Breaks when:* hops are not counted: the fourth would know.
- **INV-7** — A person who was only told is wary when the player first comes near;
  after it sees `stall_set_right` done by the player it no longer is.
  *Test:* `tests/test_mind_system.cpp`, with a control person told nothing.
  *Breaks when:* opinion ignores told notes, or good deeds.
- **INV-8** — In no frame do more than 16 people think or more than 16 rays go out,
  with 200 people who all witness one deed; all of them have taken it in within
  1 s at 60 frames a second.
  *Test:* `tests/test_mind_system.cpp`, by the system's counters.
  *Breaks when:* a deed wakes everybody in one frame, or some never get a turn.
- **INV-9** — After its first second of Play, `MindSystem::update` allocates nothing
  on the heap in frames with no new line of speech and no deed raised.
  *Test:* `tests/test_mind_system.cpp`, with `AllocationCounter`.
  *Breaks when:* scoring or gathering builds a container or a string.
- **INV-10** — Once the figures' clips are ready (a worker thread prepares them), two
  runs of one scene from the same `setSeed()`, with the same fixed time step and
  the same deeds, give the same list of who reacted how in which frame.
  *Test:* `tests/test_mind_system.cpp`; a third run with another `setSeed()` differs.
  *Breaks when:* chance comes from a clock, an address or an entity id.
- **INV-11** — A scene saved during Play holds only the personality of a mind, and
  leaving Play leaves no note, mood or pause behind.
  *Test:* `tests/test_scene_component_serializers.cpp` and `tests/test_mind_system.cpp`
  with a `PlaySnapshot`.
  *Breaks when:* a field of the moment is written or cloned.
- **INV-12** — `people.json` is untrusted input: over 1 MiB it is refused; past 64
  personalities, 64 deeds, 256 reactions or 8 lines a reaction the rest is
  left out, broken entries counted in; numbers out of range are limited; a
  number that is none keeps its default. A `version` that is no number, or above
  1, refuses the file. A broken entry (no name, a name already
  taken, or an unknown word for `when`, `move` or `look`) is skipped. Each is
  logged, a list of texts or deed names with one line however many are bad, and
  the good entries work.
  *Test:* `tests/test_people_library.cpp`, one bad file for each.
  *Breaks when:* a value is used unchecked, or one bad entry drops the file.
- **INV-13** — Each shipped reaction to a deed or a meeting has a move, a look or
  a line, each line key is in every language table, and a line spoken behind
  the player within 15 m reaches the `SubtitleQueue`.
  *Test:* `tests/test_people_library.cpp` and `tests/test_mind_system.cpp`.
  *Breaks when:* a reaction shows nothing, or a language lacks a line.
- **INV-14** — After any reaction, also one cut short or whose goal has no way, the
  person goes on with its rounds at its own pace, and its `IKComponent` has the
  target and weight it had before.
  *Test:* `tests/test_mind_system.cpp`, for each `move` and with a blocked goal.
  *Breaks when:* `roundsPaused` or `hurry` is not put back, or a look is written
  to a saved field.
- **INV-15** — A reaction can only look, move as § 4.6 lists, and speak; an entry with
  any other `move` is skipped.
  *Test:* `tests/test_people_library.cpp`, with `"move": "attack"`.
  *Breaks when:* an unknown move is let through (§ 14).
- **INV-16** — One fall raises one deed. Its doer is the player if a crate the player
  threw caused it, and `NOBODY` if something else did; picking the stand up and
  setting it down upright raises `onRighted`.
  *Test:* `tests/test_deed_trigger.cpp`, through the real `GrabSystem`.
  *Breaks when:* rocking raises it again, or any hit counts as the player's.
- **INV-17** — What the panel saves reads back equal, a failed write leaves the
  old file and says so, and a file that was not read whole is kept as
  `people.json.old`.
  *Test:* `tests/test_people_panel.cpp`, with `forceNextWriteFailure`, and with
  two saves after a file not read whole.
  *Breaks when:* a field is not written, or the file is opened in place.

## 6. Failure modes

- **No `people.json`, or an unreadable one:** everybody is ordinary, no deed is
  known and nobody reacts. People walk as today. One log line.
- **A deed name nobody defined:** ignored, one log line for each name.
- **No way to a goal** (`NO_WAY`, `TOO_FAR`): `away` tries 60° to either side,
  then stops and looks; `come` stops and looks.
- **The doer or the thing is gone:** the note stays; looking falls back to the
  place of the deed.
- **The stand cannot be set upright by hand.** The grab holds it by one point,
  so it should hang and land on its foot, but this is not tried yet. If INV-16's
  last part fails in slice 5, the good deed becomes *put back within 1 m of
  where it stood*, and this section changes with it.
- **People walk through the fallen stand:** the navmesh does not follow it. The
  place beside the stall keeps that rare.

## 7. Tests

| File in `tests/` | Locks |
|---|---|
| `test_mind_memory.cpp`, no engine | INV-1, INV-2, INV-3 |
| `test_people_library.cpp`, no engine | INV-4, INV-12, INV-13 (moves and tables), INV-15 |
| `test_mind_system.cpp`, on `CharacterTest` | INV-5, INV-6, INV-7, INV-8, INV-9, INV-10, INV-11 (after Stop), INV-13 (captions), INV-14 |
| `test_scene_component_serializers.cpp`, exists | INV-11 (the file) |
| `test_deed_trigger.cpp`, on `CharacterTest` | INV-16 |
| `test_people_panel.cpp` | INV-17 |

Each test is seen to fail with the guarded rule removed. New components also join
`test_component_clone.cpp`, `test_add_component.cpp` and
`test_inspector_typed_limits.cpp`.

**Timing, by hand, slices 5 and 7.** On the development machine, quiet, with a
Release build, the run `CLAUDE.md` § Performance gives, with
`--street-demo` added. In a fly-through the engine raises `stall_knocked_over`
once, 8 s in, so that the worst frame is in the reading. A test prints the mean
and slowest `MindSystem::update` for 20 and 200 people; it asserts no time, as
test machines differ.

**The user watches** the street without the panel and says whether the five kinds
can be told apart.

## 8. Alternatives considered (and rejected)

- **Behaviour trees, planners, a language model:** the research says why not.
- **Personality sliders on each person:** twenty people would need twenty edits to
  change one kind, and reactions need a shared list anyway.
- **Reactions in the scene file:** each scene would have its own copy.
- **A stored relation for each pair of people:** one more thing to save and keep
  true. The notes give the same answer.
- **Every person looks for events each frame:** costs the same when nothing
  happens as when something does.
- **Reactions as scripts:** scenes do not run scripts.
- **Memory in the scene file:** a scene saved in Play would keep one test run.

## 9. Out of scope

- Figures of people, gesture clips and faces — part of 3D_E-1843, after this.
- Crime and guards — 3D_E-S0948. Factions — 3D_E-S0947. Daily routines —
  3D_E-S0946. Crowds that come and go — 3D_E-S0945.
- Hearing round corners — 3D_E-S0665. Sight here is a simple cone and one ray
  (3D_E-S0664 has the full one).
- Recorded voices, saved games, and a script node that fires when somebody
  reacts — deferred; not yet queued.

## 10. What checks this

| Rule | What catches a breach |
|------|----------------------|
| INV-1, INV-2, INV-3 | `tests/test_mind_memory.cpp` |
| INV-4, INV-12, INV-15 | `tests/test_people_library.cpp` |
| INV-5 to INV-10, INV-14 | `tests/test_mind_system.cpp` |
| INV-11 | `tests/test_scene_component_serializers.cpp`, `tests/test_mind_system.cpp` |
| INV-13 | **`Partial:`** `tests/test_people_library.cpp`, `tests/test_mind_system.cpp`. **Nothing** checks that the words are easy to read or well translated |
| INV-16 | `tests/test_deed_trigger.cpp` |
| INV-17 | `tests/test_people_panel.cpp` |
| § 4.10 saved-game block | **nothing** — no code until saved games exist |
| § 13 times | **nothing** automatic — the timed run in § 7 |
| § 14 | **`Partial:`** INV-15. **Nothing** stops later code from adding hostile characters |

## 11. Cross-doc impact

`CHANGELOG.md` with each slice; `README.md` (the street demo); `ARCHITECTURE.md`
and `docs/engine/systems/spec.md` (the new system); `docs/engine/navigation/spec.md`
and `docs/engine/animation/spec.md` (§ 4.6's additions).

## 12. Cold-eyes loop log

Rows live in `../reviews/3D_E-1843-living-people-loop-log.md`.

## 13. Resource cost

**Placement: CPU, main thread.** The work branches and has few items, which
`CODING_STANDARDS.md` § 17 puts on the CPU. No GPU version, no second
implementation. Figures are posed and drawn as today.

**Memory:** under 1 KiB for each person, 512 bytes of it notes; fixed size, freed
with the component. The caps are `MAX_NOTES`, `MAX_PENDING` and INV-12's.

**Time for `MindSystem::update`**, to be measured (§ 7):

| People | Mean a frame | Slowest frame, with a deed all see |
|---|---|---|
| 20 | 0.1 ms | 1.0 ms |
| 200 | 0.25 ms | 1.0 ms |

Two hundred people near the camera want about 17 turns a frame and get at most
16, so they think a little less often instead of costing more. Past 200 the
turns only get rarer. `CrowdSystem` and drawing are not in these figures. If 20
people miss 0.1 ms, find the cause before slice 6. No new dependency.

## 14. Patents

The design stays inside what [the research](../research/living_npcs_research.md)
§ Patents calls safe. That is an engineering reading, not legal advice.

- **Nobody opposes the player.** Reactions are looking, moving and speaking
  (INV-15); wariness is moving away. The "Nemesis" patent (US 10,926,179)
  needs characters that automatically oppose the player.
- **Before a hostile character uses `MindComponent` or told news, a patent lawyer
  looks at it.** `mind_component.h` says so in its header comment.
- People find their way over a navmesh, not a road network, and no movement is
  built from animation blocks, which the Take-Two patents named there cover.

## 15. Migration / compatibility

Two new component names in scene files; the format version stays. An older
engine skips them with the warning it gives for any unknown component. Old
scenes load unchanged. `people.json` with a `version` above 1 is refused, with a
log line.

## 16. Open questions

All three are the user's. Building starts with the recommendation.

1. **Build now with the stand-in creature, or wait for human figures with
   gestures?** *Recommended: now.* Walking, turning and words are enough to test
   the idea, and better figures need no change to it. Until then the scene
   shows no gestures or faces.
2. **How forgiving are people?** *Recommended:* a bad deed fades to half in 5
   minutes, sooner for kind people; one good deed in view is enough to end
   the wariness. One number in `people.json`.
3. **Are these the right five kinds: timid, proud, kind, curious, unmoved?**
   *Recommended: yes.* They differ most in what can be seen without gestures.
