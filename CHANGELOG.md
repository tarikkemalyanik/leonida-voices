# Changelog

All notable changes to Leonida Voices. Versions follow [semantic versioning](https://semver.org/).

## [Unreleased]

### Added

- Turkish: `language=tr` in `LeonidaVoices.ini`, or **NPC language** in F3 (← → cycles English → French → Turkish).
  The menu, help, notifications and contacts are translated, NPCs answer in spoken street-style Turkish, Gemini
  gets a Turkish hint for your voice, and the local service transcribes Turkish with Whisper. Turkish accent voices
  are made with `tr-TR` and kept in a new `[voices_tr]` section. The local voice engine (Qwen3-TTS) has no Turkish,
  so Turkish falls back to Gemini voices and says so. English and French are unchanged.

## [1.3.1] — 2026-12-16

### Fixed

- Fixed a freeze in French when formatting a controller binding containing Y / Triangle, alone or in a combination. Thanks to @bruno32600 for [#3](https://github.com/ssyst3mfr/leonida-voices/issues/3).

## [1.3.0] — 2026-12-15

### Added

- Configure Xbox and PlayStation controls in F3. D-pad down opens the menu. Hold right to talk.
  Navigate with the D-pad or left stick. Thanks to AmirBasy for [#2](https://github.com/ssyst3mfr/leonida-voices/issues/2).
- Optional native subtitles and facial animation driven by the generated voice on game build 1.0.2.1.
  Thanks to heavy-chassis for the [engine notes](https://github.com/ssyst3mfr/leonida-voices/issues/1)
  and to SixNG for the animation decoder. The local pose cache stays on the player's PC.
- Optional 60-second XApu diagnostics. Voice playback still uses XAudio2 and X3DAudio.

### Changed

- NPCs usually answer in one short sentence and can develop a story on request. Conversation gestures
  vary across nearby NPCs and resume after paired actions.
- Choosing Groq with a configured key activates local voices. The service waits for voice warm-up
  and tries the other configured provider sooner after a failed request.

### Fixed

- A damaged response could show an unreadable-reply warning even while the NPC spoke. Keep a complete
  spoken line, discard incomplete actions and retry unusable responses before speech starts.
- Lip sync no longer starts a second audible game line. The animation follows voice intensity.
- Controller input no longer arrives twice through keyboard events.

### Updating

Close the game and local voice service, then replace the files in the mods folder. For a separate local
service folder, update server.py and fastloop.py there too. Keep existing settings, memories and voices.

## [1.2.0] — 2026-12-14

Built with what [SixNG](https://github.com/holdmysocks/SixNG) reads from the game files (animation names, relationship
groups, native calls in the game's own scripts).

### Changed

- **NPCs talk with their hands**: while speaking they play the game's own conversation gestures (390 clips), picked by
  mood, instead of switching between unrelated scenarios (squats, gym machines, browsing shelves...) at every line.
- **Gestures fixed**: nod and shake head no longer use sitting animations, laugh and shrug are real body gestures
  (they were face-only), wave is a real greeting, hug is the game's warm embrace (it was a selfie pose).
- **Dances**: hip-hop, sexy, awkward and slow dances added; the style the player names (twerk, salsa, techno, rock,
  hip-hop, robot...) is the one played, even when the AI picks a generic dance.
- **Police**: called officers ignore stray events (no more shooting at everyone), arrest an unarmed suspect instead of
  shooting, and only fight an armed one; they patrol once the suspect is down.
- **New black and white look**: subtitles are a centred dark card with the speaker's name in spaced capitals and
  shadowed text, fading in and out. Notifications (money, weapons, police...) are cards stacked at the top right that
  slide in and show the time left. The "talking to" and "thinking" banners and the menu use the same black and white theme.
- **Arrests**: "arrest him" now really arrests a person: the officer (or guard) runs over, the suspect raises their
  hands, then gets handcuffed. The game's arrest task only works on the player (its own scripts only use it that way).
- **Long actions no longer hold up the others**: the police visit, arrests, outfit changes and a few timed actions run
  on their own, so money, weapons and other orders given meanwhile happen right away.
- **Faster actions with Groq**: the action starts as soon as the reply arrives, while the voice is still being made.
- **Relationship groups**: GTA VI's own groups (COP, CIV, GEN_POP, CITY_URBAN, tourists, homeless, the REL_GANG_*
  gangs, guards, bouncers...) are recognised, so the AI knows who is a gang member, a tourist or security, and
  "join the gang" only works with real gangs.

## [1.1.3] — 2026-12-14

### Fixed

- **Calling the police twice**: a second NPC could not call while the first patrol was still on the scene. A new call
  works as soon as the previous patrol has arrived.
- **"Shoot everyone"**: the NPC no longer locks onto people 40+ m away that the game won't let them fight; they search
  within 30 m and drop a target they can't engage after two tries.
- **"Plant a bomb on a car"** now blows the car up instead of sabotaging the engine.
- **Photos**: when the game refuses the camera animation, three phone/camera fallbacks are tried.
- Made-up action names `look_at`, `look`, `stare_at`, `bomb_car`, `plant_bomb`, `bring_car` now map to real actions.

## [1.1.2] — 2026-12-14

### Changed

- **Calling the police** no longer gives *you* a wanted level. A patrol of two officers really comes to the scene (in a
  police car if one was seen around, otherwise on foot) and deals with the person reported, or patrols the area, then
  leaves.

### Fixed

- **"Shoot everyone"**: once their target was down (dying on the ground, not yet counted as dead by the game) the NPC
  kept aiming at the body. They now move on to the next person, and go looking for someone when nobody is in range.
- **Cops, soldiers and guards told to fight** aimed at their own colleagues and stood still: the game won't let them
  fight their own group. They now skip them, and prefer people they can see.
- A target the NPC can't fight for 12 seconds is skipped.
- **Change outfit**, **contacts** and **backup** NPCs could appear invisible: the game creates them hidden. They are now
  made visible.

## [1.1.1] — 2026-12-14

### Fixed

- **An NPC agreed to fight someone but did nothing.** The pose they took while talking (a game scenario) kept the fight
  order from starting. It is now stopped before the fight, and a fist fight is no longer given up while they are still
  closing in.
- **"Go on, hit him"** without saying who again: the NPC now goes for the last person you pointed out, instead of doing
  nothing.
- After you paid an NPC for something, they kept saying "you already paid" and could do unrelated things. Once the paid
  job is started, it is no longer brought up.

### Docs

- The menu is in **English** by default: **F3 → NPC language** switches the menu and the NPCs to French (and back).
- Troubleshooting: why the local voices can take a few minutes to load on the first start.

## [1.1.0] — 2026-12-14

The big "living NPCs" update: NPCs now move their lips, remember you, know what is going on around them, and can do
**177 actions** (up from about 100). Many ideas and methods come from [ViceNET](https://github.com/trevaun23/ViceNET)
(MIT) — thank you to its authors.

> This update was written and checked outside the game (build, real AI replies for every new action). It has not been
> played in game yet: if an action misbehaves, open an issue with the lines of `LeonidaVoices.log` around that moment.

### New

- **Type instead of talking.** Press **T**: a text box opens, **← →** picks who you talk to, **Enter** sends. The key can
  be changed in **F3 → Type-to-talk key**.
- **Lips move.** While the AI voice plays, the NPC says one of their own game lines at volume 0, so the game animates the
  mouth and face. A facial animation is used when the game refuses.
- **Quiet around you.** Passers-by stop their own chatter while you talk (never story characters). Option in **F3**.
- **Memories and a bio.** On your first words an NPC makes up who they are (age, job, a line of story) and keeps it. They
  write down what matters (your name, a promise, a deal, an insult).
- **Contacts.** NPCs who like you can give you their number. **F3 → Contacts**: pick one and they come to you, with the
  same model, voice, memories and relationship — even after you restart the game.
- **Aware of the world.** Weather (and whether it is really raining), indoors or not, your health, who around is armed and
  what people are doing, and recent events nearby: gunshots, deaths, explosions, crashes, cops.
- **Spontaneous reactions.** Someone you talked to reacts on their own when something happens; companions bring things up
  by themselves. Option in **F3**.
- **Face-to-face animations** with you or someone nearby: hug, side hug, kiss, handshake, slap, headbutt, chest bump,
  stare-down, flip off. **Gestures**: wave, laugh, shrug, nod, thumbs up, heart hands, "call me", calm down…
- **Fist fights** stop when one of them is down to half health, and both remember who won.
- **Debts.** Lend you money, borrow from you, get paid back, put it on your tab, demand payment by a deadline (miss it
  and they come for you), forgive the debt, shake you down.
- **Relationships.** Casual fling, dating, engagement, marriage, open relationship, break-up, divorce, confessing,
  exposing or forgiving an affair, nicknames for you.
- **Their own car.** They go get the car you saw them drive (brought to the road if it is far), follow you in it, give
  someone a ride, leave in it, switch seats, step out for a few minutes, change destination on the way.
- **Errands and group.** Pass a message to someone, hand an item or money to someone, use what is nearby (vending
  machine, bench…), group formation (line, file, V, circle), pace, combat style, send backup home, let you join their gang.
- **Drinks.** NPCs get tipsy, drunk or wasted as they drink — it shows in how they talk and sound — and sober up over time.
- **Change outfit**, take off a hat or glasses.
- **Better hearing.** The names of the people around are given to Whisper as a hint, so it writes them right.

### Changed

- The AI reply can carry a memory note and a bio; replies can be a little longer (no more cut-off replies).
- Several actions in one reply are cleaned up: duplicates are dropped, and an item given to someone else is not also
  given to you.
- A crash guard around game calls: a refused call is logged and skipped instead of closing the game.
- New black and white images on the GitHub page.

### Fixed

- A hug or a handshake could be cut short when the NPC was also asked to follow you.

### Known limits

- "Put on" a hat or glasses is only remembered (the game gives no simple way to put one back).
- Joining a gang works with real gang NPCs only, and lasts for the session.
- A changed outfit is picked by the game.
- Drunk NPCs talk drunk but do not walk drunk.

## [1.0.0] — 2026-12-14

First release: talk to any NPC with your microphone (English or French), voices with accents (local Qwen3-TTS, Gemini
or Windows), Gemini and Groq with free keys, about 100 actions and 60 animations, trust, fear and short memory, the F3
menu, one-command install.

[1.1.3]: https://github.com/ssyst3mfr/leonida-voices/releases/tag/v1.1.3
[1.1.2]: https://github.com/ssyst3mfr/leonida-voices/releases/tag/v1.1.2
[1.1.1]: https://github.com/ssyst3mfr/leonida-voices/releases/tag/v1.1.1
[1.1.0]: https://github.com/ssyst3mfr/leonida-voices/releases/tag/v1.1.0
[1.0.0]: https://github.com/ssyst3mfr/leonida-voices/releases/tag/v1.0.0
[1.3.1]: https://github.com/ssyst3mfr/leonida-voices/releases/tag/v1.3.1
[1.3.0]: https://github.com/ssyst3mfr/leonida-voices/releases/tag/v1.3.0
