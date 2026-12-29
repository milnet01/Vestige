# Living NPCs: how people in a game can notice, remember, feel and react, cheaply

**Purpose:** choose one design for people who react to what happens and to how
the player behaves, light enough for 60 frames a second, and say what a first
test must prove. Roadmap: 3D_E-1842 (this research), 3D_E-1843 (the test street).

**Date:** 2026-12-29. Facts about other games and patents are as read that day.

**Marks:** *maker* = the developers' own talk, paper or slides. *study* = a
paper that tested players. *other* = press, wiki or players. *ours* = our own
reasoning, not a source.

## Recommendation

One small mind per person, in five steps. Each step is plain data and one
simple method.

| Step | What it does | Method |
|---|---|---|
| Notice | An event (a crash, a theft, a kindness) is sent once to the people near enough to see or hear it | Events, not each person searching every frame |
| Remember | A short note: who did what to whom, where, how strong, seen or told | A fixed list of 32 notes of 16 bytes; weak ones fade and are replaced |
| Feel | A mood that jumps with an event and drifts back to the person's normal | Two numbers: pleased or upset, calm or excited |
| Choose | Each possible reaction gets a score from personality, mood and memory; one of the best is picked | Utility scoring with a priority level and a weighted random pick |
| Show | Look, turn, face, posture, a line of speech, walk away | A small set of clips and faces, and lines picked by matching rules |

A chosen reaction runs as a small state machine. News passes when two people
talk: a note is copied, weaker, marked "told".

No planner, no language model and no visual script is needed for this.

## Why this design

- **Players only value what they can see.** "Anything in the Game Model that
  doesn't copy into the Player Model is worthless" (Tynan Sylvester, RimWorld,
  [maker][sim-dream]). The team of the tower-building game Project Highrise
  removed hidden needs such as hunger, because it was hard to tell why people acted ([maker][zubek]). So every number we
  store must change something visible.
- **It works on players.** A student team added feelings and relationships to
  Skyrim's people with a mod. Against the normal game, players found them less
  predictable, easier to understand and more enjoyable, all with p < 0.01
  (Guimarães, Santos and Jhala, *Prom Week meets Skyrim*, study).
- **Personality must change choices, not only looks.** The Sims 3 gives each
  Sim up to 5 traits from about 80. A trait adds a want of its own, and also
  changes how the Sim walks, waits and looks around ([maker][sims3]).
- **Taking only the best score looks mechanical.** A weighted random pick among
  the good ones avoids it ([maker][utility]). A priority level keeps
  danger above small talk ([maker][dual]).
- **The rule matcher for speech is proven and cheap.** Valve's took under a
  microsecond to find a line among about fifty rules ([maker][ruskin]).

Behaviour trees (3D_E-S0661) are easier to foresee but harder to bend by
personality. Planners (GOAP, HTN) earn their cost only when people must
chain many steps. Move to one if the test street shows that need.

## What other games do

| Game | What it does | What to learn |
|---|---|---|
| Red Dead Redemption 2 | One button to greet or antagonise; the camp hears what you did elsewhere ([maker, relayed][rdr2]). How it is built, and how long people remember: not published | Reactions fit the kind of person. The volume of written and recorded lines is a large part of it |
| Grand Theft Auto 6 (out since 2026-11-19) | People notice being watched or followed, and turn round when you eavesdrop ([maker][gta6]). Long memory in each passer-by: only fan sites claim it | One critic found that everyone notices you too much ([other](https://www.thejimquisition.com/post/grand-theft-auto-vi-a-vulgar-display-of-power-review)). Being ignored is a reaction too |
| Watch Dogs: Legion | People remember for good; memories pass to friends and enemies ([maker][legion]) | News follows relationships. Each line was recorded 20 times, which was costly |
| Shadow of Mordor | Enemies remember you and rise in rank | Patented: see Patents |
| Kingdom Come: Deliverance 2 | 2,400 people kept in the world, three levels of detail, at most 70 at full detail ([maker][kcd]) | The first game spent more than 10 ms a frame on its people and had to move that off the main thread |
| Oblivion | People chased their own goals and broke quests, for example by killing a merchant ([maker, relayed][radiant]) | Protect people the story needs |
| Dwarf Fortress | Eight short-term and eight long-term memories each; repeats merge and the strongest stays ([other][df]) | A short list is enough |
| Cyberpunk 2077 | At launch a whole crowd crouched in the same pose ([other][cp]) | Vary the reaction and the delay |

## Cost

**Memory** (*ours*): 32 notes of 16 bytes are 512 bytes a person. Mood,
personality and relations fit in as much again. So 500 people need about half
a megabyte. Hitman: Absolution's whole crowd agent took about 256 bytes
([maker][hitman]).

**Time budget** (*ours*, to be measured in the test street):

| Work | Budget |
|---|---|
| All thinking for 20 people, each frame | 0.1 ms |
| All thinking for 500 people, each frame, with turns taken | 0.5 ms |
| Any single frame, with an event everyone sees | 1.0 ms |

People take turns: nearby ones think about five times a second, far ones every
few seconds. An event wakes its witnesses at once, spread over the next 0.2 to
0.4 seconds, which is also how fast real people react ([maker][react]).

**Drawing is the real cost, not thinking.** Vestige draws each moving figure on
its own, once more for each shadow pass. The only figure we have is an old
estimate of 0.15 ms each (`docs/phases/phase_07a_design.md`), so about 3 ms
for 20 people; never measured for a crowd. Hitman: Absolution also spent at
least as much time on moving its figures as on their choices ([maker][hitman]). Measure 20 figures before writing any
of the mind.

**Placement:** the mind runs on the CPU: it branches, and handles few items.
Figures are already posed and drawn by the existing renderer.

## What Vestige has and lacks

| Need | Today |
|---|---|
| Events, sight checks by ray, worker threads | In use |
| Faces, eye movement, lip sync, voices in space, captions, translated text | In use |
| Walk and run by motion matching | In use, along a set route |
| Path finding | Finds a path, but nothing walks it, and nobody steps round anybody |
| Events a person cares about (theft, damage, noise, kindness) | Missing |
| Memory, mood, personality, choosing | Missing |
| Gestures, postures, fearful or angry clips | Missing: the one full figure we may ship freely has only idle, walk, run and side steps |
| A figure with both a body and a moving face | Missing |
| Choosing a spoken or written line | Missing |
| Saved games that keep what people remember | Missing: only scenes are saved |

The visual scripting system and its blackboards are not connected to running
scenes, so this must not depend on them.

## Patents

An engineering reading, not legal advice. Expiry dates are Google's estimates.

**Warner Bros., US 10,926,179 (the "Nemesis" patent), active, to about August 2036.**
Claim 1, read in the patent itself, needs all of these together:

1. a player's figure, and a first computer character that automatically
   *opposes* it;
2. an event between those two;
3. because of it, a change to the stored values of a *second* character, which
   also automatically *opposes* the player;
4. an output that shows the change.

It needs no ranks and no forts, so it is wider than its fame suggests. **A
street of ordinary people is outside it, because nobody in it is made to
oppose the player.** A guard you fought whose tale makes *another hostile
guard* fight you differently, with the game showing it, may be inside it. So:

- the test street has no hostile characters;
- before enemies share news about the player, a patent lawyer must look at it.

Two later Warner patents (US 11,660,540 and US 12,201,908) and one pending
application cover near variants, one of them about ranked factions.

**Take-Two** holds patents on route finding over a road network (US 11,071,916,
US 11,684,855) and on one way of building movement from animation blocks (US
11,620,781). Vestige's navigation mesh is not a road network. Check them before building traffic
or a block-based animation system.

A short search found no granted patent on rumours between characters or on
choosing by score. Characters with rumours and relationships were published
before the Warner filing of March 2015 (Dwarf Fortress and Prom Week, among others).

## The first test: a market street (3D_E-1843)

1. **Measure 20 walking figures.** If they do not hold 60 frames a second with
   room to spare, fix the drawing first.
2. **Give them bodies to act with:** paths they walk, people who step aside,
   and about ten clips (startled, step back, shout, point, shrug, wave, bow the head,
   cross the arms, talk, listen) plus five faces.
3. **Give them minds:** five kinds of person, one event (a stall knocked over).
4. **Let them tell each other,** and let a kindness soften them later.
5. **Show the reasons:** an editor panel that lists, for the chosen person, the
   notes, the mood and the scores behind the last choice.

Speech starts as short written lines above the head, which the caption system
can translate. Recorded voices come later, since they cost the most.

**It passes when** it holds 60 frames a second on the development machine;
tests show different reactions to one event by personality, a note told on, and
a note fading; and the user, watching without the panel, can tell the five
kinds of people apart.

**Kept out:** crime and law, daily routines, crowds of hundreds, hostile
characters, and language models. A language model could one day vary spoken lines,
as an option, but it would never decide what a person does.

## Does it need a spec?

Yes, one, before step 3: the format of a memory note, the way events are named and
the place where personalities are stored end up in saved games and in users'
scenes, and are hard to change afterwards. Steps 1 and 2 need none.

## Not known

- How Red Dead Redemption 2 and Grand Theft Auto 6 store memories.
- What scoring costs for each person: no source gives it. The test street measures it.
- Whether the Warner patents have European relatives: Google lists none, and
  the European register could not be read.
- Activision's US 11,679,330 (improved computer characters): its claims were not read.

## Sources

Two talks were read as slides: Kasper Fauerby, *Crowds in Hitman: Absolution*
(GDC Europe 2012), and Petr Smrček, *Supporting thousands of NPCs in Kingdom
Come: Deliverance* (GDC 2026).

[sim-dream]: https://tynansylvester.com/2013/06/the-simulation-dream/
[zubek]: http://www.gameaipro.com/GameAIPro3/GameAIPro3_Chapter34_1000_NPCs_at_60_FPS.pdf
[sims3]: https://media.gdcvault.com/gdc10/slides/Evans_Richard_ModelingIndividualPersonalitiesInTheSims3.pdf
[utility]: http://www.gameaipro.com/GameAIPro/GameAIPro_Chapter09_An_Introduction_to_Utility_Theory.pdf
[dual]: http://www.gameaipro.com/GameAIPro2/GameAIPro2_Chapter03_Dual-Utility_Reasoning.pdf
[ruskin]: https://cdn.fastly.steamstatic.com/apps/valve/2012/GDC2012_Ruskin_Elan_DynamicDialog.pdf
[rdr2]: https://gamingbolt.com/red-dead-redemption-2s-npc-interactions-are-a-huge-leap-forward-says-rockstar
[gta6]: https://www.bestbuy.com/gamers/gamers-articles/pcmcat1791490206931
[legion]: https://www.gamedeveloper.com/design/how-watch-dogs-legion-s-play-as-anyone-simulation-works
[kcd]: https://gdcvault.com/play/1035718/Supporting-Thousands-of-NPCs-in
[radiant]: https://www.escapistmagazine.com/oblivion-npcs-brought-their-world-to-life-then-they-nearly-killed-it/
[df]: https://dwarffortresswiki.org/index.php/Memory_(thought)
[cp]: https://www.benchmark.pl/cyberpunk-2077-w-grze-brakuje-sporo-obiecanych-elementow-7264978625053249a
[hitman]: https://media.gdcvault.com/gdceurope2012/Presentations/Programming/Kasper_Fauerby_Programming_CrowdsInHitman.pdf
[react]: http://www.gameaipro.com/GameAIProOnlineEdition2021/GameAIProOnlineEdition2021_Chapter11_You_had_me_at_AAAAHHH_On_the_importance_of_reactions_in_game_AI.pdf
