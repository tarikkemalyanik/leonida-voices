<sub>⚠️ Leonida Voices does not encourage piracy. Do not download or share pirated copies of GTA VI: buy your own copy of the game legally and play the mod with it.</sub>


https://github.com/user-attachments/assets/503cafac-4d9c-48d4-8ca0-73c75803760f


<p align="center">
  <img src="docs/images/banner.png" alt="Leonida Voices — talk to any NPC in GTA VI with your voice" width="100%">
</p>

<p align="center">
  <a href="https://github.com/ssyst3mfr/leonida-voices/releases/latest"><img src="https://img.shields.io/github/v/release/ssyst3mfr/leonida-voices?label=release&color=f4f4f4&style=flat-square&labelColor=0a0a0a" alt="Release"></a>
  <img src="https://img.shields.io/badge/actions-177-f4f4f4?style=flat-square&labelColor=0a0a0a" alt="177 actions">
  <img src="https://img.shields.io/badge/GTA%20VI-story%20mode%20%C2%B7%20offline-2b2b2b?style=flat-square&labelColor=0a0a0a" alt="GTA VI">
  <img src="https://img.shields.io/badge/runtime-VODKA%20%2B%20ViceHook-2b2b2b?style=flat-square&labelColor=0a0a0a" alt="VODKA + ViceHook">
  <img src="https://img.shields.io/badge/AI-Gemini%20%C2%B7%20Groq-2b2b2b?style=flat-square&labelColor=0a0a0a" alt="Gemini, Groq">
  <a href="THIRD-PARTY.md"><img src="https://img.shields.io/badge/license-GPL--3.0-2b2b2b?style=flat-square&labelColor=0a0a0a" alt="GPL-3.0"></a>
</p>

<p align="center">
  <b>English</b> &nbsp;·&nbsp; <a href="README.fr.md">Français</a>
</p>

**Leonida Voices** is a GTA VI mod that lets you **talk to any NPC with your own microphone**. Hold a key, say
anything, and the person in front of you **answers out loud with their own voice and accent** — then **really does
what they agreed to**: follow you, steal a car, drive you to your waypoint, dance, pay you, fight, run away…

Every NPC has a personality, a mood, a memory of what you said and how much they trust or fear you. Ask nicely, pay
them, threaten them or lie to them: it depends on who they are.

> **v1.3.1** fixes a freeze in French when a controller binding includes Y / Triangle. [Changelog](CHANGELOG.md).

<p align="center"><img src="docs/images/conversations.png" alt="Example conversations and the actions NPCs do" width="100%"></p>

## Contents

- [What it can do](#what-it-can-do)
- [Requirements](#requirements)
- [Installation](#installation)
- [Get your free API keys](#get-your-free-api-keys)
- [Local voices (recommended)](#local-voices-recommended)
- [First conversation](#first-conversation)
- [The F3 menu](#the-f3-menu)
- [Tips and limits](#tips-and-limits)
- [Troubleshooting](#troubleshooting)
- [Privacy](#privacy)
- [Build from source](#build-from-source)
- [Changelog](CHANGELOG.md)
- [Credits](#credits)

## What it can do

**Talk naturally.** Push-to-talk (**B** on the keyboard, **D-pad →** on a gamepad by default), speak in **English, French or Turkish**. The NPC in front of you (up to
about 9 m) listens, turns to you and answers. Subtitles show what you said and what they answer. Rather type? Press
**T**: a text box opens, **← →** picks who you talk to, **Enter** sends.

**Keyboard or gamepad.** Xbox and PlayStation gamepads work everywhere: **D-pad ↓** opens the menu,
the D-pad or left stick moves in it, **A / Cross** selects, **B / Circle** goes back, **X / Square** clears. Hold
**D-pad →** to talk. Every key and button can be changed at the bottom of the menu. Under VODKA every gamepad works;
under another loader, PlayStation pads need Steam or DS4Windows (they then show up as Xbox pads).

**Real voices with accents.** Each NPC gets a voice that fits them — Haitian, Cuban, Latino, Jamaican, Southern,
New York, British, Brazilian, Russian, Italian, West African, French Caribbean, Quebec… — chosen from who they
are (their model in the game). Their voice carries their mood: angry, scared, flirty, drunk, whispering. Voices are
placed **in 3D**: farther away is quieter, left is left. **Their lips move** with the generated voice.
The mod animates faces without starting a second line of dialogue. Nearby pedestrians quiet down during
conversations, except for story characters.

**They act, not only talk.** **177 actions** and **60 animations** the AI can trigger, up to **3 at once**
("follow me and shoot everyone" = follow + fight all):

<p align="center"><img src="docs/images/features.png" alt="177 actions in 9 families" width="100%"></p>

| | Examples |
|---|---|
| **Moving** | follow, stay, come here, go to a place or your waypoint, guide you, hide, flee, patrol, lookout |
| **Cars** | get in, steal a car, carjack, pick you up, drive you anywhere (waypoint or district), race, chase, ram, drive-by, burnout, fix, wash, sabotage, blow it up |
| **Fighting** | attack someone, fist fight, shoot everyone around, defend you, bodyguard, attack the cops, intimidate, stop |
| **Money & items** | give you money, take your money (real cash in your wallet), rob, pickpocket, give / take a weapon, give ammo, heal you |
| **Police** | call the police on someone (a patrol really comes and deals with them — no wanted level for you), add or clear your wanted level, arrest |
| **Face to face** | hug, side hug, kiss, handshake, slap, headbutt, chest bump, stare-down, flip off — with you or someone nearby |
| **Gestures** | wave, laugh, shrug, nod, shake head, thumbs up, peace sign, heart hands, "call me", calm down, sit on a bench, show their gun, warning shots |
| **Relationship** | give you their number (or someone else's), casual fling, dating, engagement, marriage, open relationship, break-up, divorce, confessing or forgiving an affair |
| **Debts** | lend you money, borrow from you, pay you back, put it on your tab, demand payment by a deadline (or they come for you), forgive the debt, shake you down |
| **Their own car** | go get their car (the one you saw them drive, brought to the road), follow you in it, drive someone somewhere, leave in it, switch seats, step out for a few minutes, change destination on the way |
| **Errands & group** | pass a message to someone, fetch someone, hand an item or money to someone, use what's nearby (vending machine, bench…), give you a nickname, change outfit, group formation (line, file, V, circle) and pace, combat style, call backup and send it home, let you join their gang |
| **Drinks** | they get tipsy, drunk or wasted as they drink (and it shows in how they talk and sound), and sober up over time |
| **Animations** | dance (several styles), twerk, cheer, smoke, take a photo, push-ups, stretch, sit, lean, sleep, cry… |

**Personalities and memory.** Each NPC has a role, traits, a wallet, trust and fear that change as you talk. On your
first words they make up who they are (age, job, a line of story) and stick to it. They keep **memories** of what
matters (your name, a promise, a deal, an insult) and the last lines of your conversation. Story characters you meet
are remembered between sessions.

**Contacts.** Someone who likes you can give you their number. They go in **F3 → Contacts** with their name, voice,
memories and relationship (contact, dating, married, ex): pick them and they come to you, even after you restart the
game. Fist fights stop when one of them is down to half health, and both remember who won.

**Aware of the world.** NPCs know the weather (and whether it is really raining), if they are indoors, if you are hurt,
who around is armed and what people are doing, and what just happened nearby: gunshots, deaths, explosions, crashes, the
cops. Someone you talked to reacts on their own when something happens, and companions bring things up by themselves.

**Choose how obedient they are.** *Easy*: they agree to (almost) everything. *Normal*: convince them — money,
threats, charm and lies work on the right person. *Hard*: they refuse most things.

**Alive while you talk.** NPCs face you and switch between standing poses that match their mood while they listen
and think.

<p align="center"><img src="docs/images/how-it-works.png" alt="How a line works: you, Whisper, Gemini or Groq, Qwen3-TTS, the game" width="100%"></p>

## Requirements

| | Needed |
|---|---|
| **Game** | Your own legal copy of **GTA VI** (PC), story mode, offline |
| **Runtime** | [VODKA](https://github.com/skuza-oss/vodka) (or another runtime that loads [ViceHook](https://github.com/ACDevkit/vicehook)) |
| **System** | Windows 10 or 11, 64-bit, a **microphone** |
| **AI** | A free **Gemini** key and/or a free **Groq** key ([how to get them](#get-your-free-api-keys)) |
| **Local voices** *(recommended)* | An **NVIDIA** graphics card (RTX 20 series or newer, ~5 GB of free video memory while you play, a recent driver), **~10 GB** of free disk space |

Without an NVIDIA card the mod still works with the **Gemini** or **Windows** voices.

## Installation

**Upgrading.** Close the game and local voice service before replacing files. Keep your INI and NPC memories.
If you installed the service elsewhere, also copy the new `server.py` and `fastloop.py` to the folder specified by
`[local] home` in your INI. Keep existing models and voices.

1. Download **`LeonidaVoices-v1.3.1.zip`** from the [latest release](https://github.com/ssyst3mfr/leonida-voices/releases/latest).
2. Close the game.
3. Open the zip and copy **the contents of its `mods` folder** into the `mods` folder next to `vodka.exe`
   (create it if it does not exist). If you already have a `ViceHook.dll` from another mod, you can keep yours.
4. *(Recommended)* Install the local voices: see [Local voices](#local-voices-recommended).
5. Start the game, load your save, press **F3** and add your key(s).

> **Menu language.** The F3 menu and the NPCs are in **English** by default. To play in **French** or **Turkish**: **F3** →
> **NPC language** → **← →** (English → French → Turkish). This one setting switches both the menu and what the NPCs say.
> You can also set `language=en`, `fr` or `tr` under `[general]` in `LeonidaVoices.ini`. Turkish uses Gemini voices:
> the local voice engine (Qwen3-TTS) has no Turkish, so with **Local (PC)** selected the mod falls back to Gemini voices.

```
vodka\
└─ mods\
   ├─ ViceHook.dll
   ├─ LeonidaVoices.asi
   └─ LeonidaVoices\
      ├─ anims.tsv, scenarios.tsv, districts.tsv
      └─ service\          (local voices: install.bat, server.py…)
```

The mod creates `mods\LeonidaVoices.ini` (your settings) and `mods\LeonidaVoices.log` (what it does) the first time.

#### Full install with one command (mod + local voices)

Close the game, open **PowerShell**, change the first line to the folder that contains `vodka.exe`, then paste the
whole block and press Enter. It downloads the latest release, copies it into `mods` (your settings are kept), installs
the local voices (10 to 30 minutes, ~10 GB) and sets **Voice engine** to **Local (PC)**. No NVIDIA card? Set
`$voices = $false`. Short of space on `C:`? Put another folder in `$voicesDir`.

```powershell
& {
    $vodka  = "C:\vodka"   # folder that contains vodka.exe
    $voices = $true        # $false = skip the local voices (no NVIDIA card)
    $voicesDir = ""        # empty = inside mods; or another drive, e.g. "E:\LeonidaVoices" (~10 GB)

    $ErrorActionPreference = "Stop"
    $ProgressPreference = "SilentlyContinue"
    if (-not (Test-Path "$vodka\vodka.exe")) { Write-Warning "vodka.exe not found in $vodka : fix the first line."; return }
    if (Get-Process vodka -ErrorAction SilentlyContinue) { Write-Warning "Close the game first."; return }
    [Net.ServicePointManager]::SecurityProtocol = "Tls12"

    # 1. the mod
    $rel = Invoke-RestMethod "https://api.github.com/repos/ssyst3mfr/leonida-voices/releases/latest"
    $zip = $rel.assets | Where-Object { $_.name -like "*.zip" } | Select-Object -First 1
    $tmp = Join-Path $env:TEMP "LeonidaVoices-setup"
    if (Test-Path $tmp) { Remove-Item $tmp -Recurse -Force }
    New-Item -ItemType Directory $tmp | Out-Null
    Write-Host "Downloading Leonida Voices $($rel.tag_name)..." -ForegroundColor Cyan
    Invoke-WebRequest $zip.browser_download_url -OutFile "$tmp\mod.zip" -UseBasicParsing
    Expand-Archive "$tmp\mod.zip" "$tmp\x"
    $src = (Get-ChildItem "$tmp\x" -Recurse -Directory -Filter mods | Select-Object -First 1).FullName
    $dst = Join-Path $vodka "mods"
    New-Item -ItemType Directory $dst -Force | Out-Null
    if (Test-Path "$dst\ViceHook.dll") { Remove-Item "$src\ViceHook.dll" }   # keep the ViceHook you already have
    Copy-Item "$src\*" $dst -Recurse -Force
    Remove-Item $tmp -Recurse -Force
    Write-Host "Mod installed in $dst" -ForegroundColor Green

    # 2. the local voices (Whisper + Qwen3-TTS on your NVIDIA card)
    if ($voices) {
        $svc = "$dst\LeonidaVoices\service"
        $args2 = @("-ExecutionPolicy", "Bypass", "-NoProfile", "-File", "$svc\install.ps1")
        if ($voicesDir) { $args2 += @("-Dest", $voicesDir) }
        Write-Host "Installing the local voices (10 to 30 min, ~10 GB)..." -ForegroundColor Cyan
        & powershell @args2
        if ($LASTEXITCODE) { Write-Warning "Local voices: install failed (see above). The mod works without them."; return }
        # the mod uses the local voices, and finds them if they are on another drive
        Add-Type -Namespace LV -Name Ini -MemberDefinition '[DllImport("kernel32.dll", CharSet = CharSet.Unicode)] public static extern bool WritePrivateProfileString(string s, string k, string v, string f);'
        [LV.Ini]::WritePrivateProfileString("voice", "engine", "local", "$dst\LeonidaVoices.ini") | Out-Null
        if ($voicesDir) { [LV.Ini]::WritePrivateProfileString("local", "home", $voicesDir, "$dst\LeonidaVoices.ini") | Out-Null }
    }
    Write-Host "Done. Start the game, press F3, paste your Gemini and/or Groq key, then hold B near someone." -ForegroundColor Green
}
```

Then start the game, press **F3** and paste your key(s): see the next section. Run the same command again to update.

## Get your free API keys

The AI that makes the NPCs think runs online. Both services have a **free tier**, no credit card needed. You need
at least one key; with both, the mod switches to the other when one hits its limit.

### Gemini (Google)

1. Go to **[aistudio.google.com/apikey](https://aistudio.google.com/apikey)** and sign in with a Google account.
2. Click **Create API key**, then **copy** it.
3. In game: **F3** → **Gemini key** → **Enter**. The mod pastes the key from your clipboard.

Gemini can also **hear** you and **speak** for the NPCs on its own (no local voices needed), and it creates the
accent voices the local voices copy (once, see below).

### Groq

1. Go to **[console.groq.com/keys](https://console.groq.com/keys)** and sign in.
2. Click **Create API Key**, give it any name, then **copy** it (it starts with `gsk_`).
3. In game: **F3** → **Groq key** → **Enter**.

Groq answers very fast (about half a second) and refuses less. It only reads text, so it needs the
[local voices](#local-voices-recommended) (they turn your voice into text on your PC).

### Which one answers first?

**F3** → **AI priority**: *Gemini → Groq* or *Groq → Gemini*. When the first one hits its free limit or fails, the
next one answers, and the first is tried again a minute later.

Your keys are **encrypted with your Windows account** (Windows DPAPI) inside `LeonidaVoices.ini`: copying that file to
another PC does not reveal them. To remove a key, select it in **F3** and press **Delete**.

## Local voices (recommended)

With the local voices, your graphics card does the listening and the speaking: **Whisper** turns your voice into
text, **Qwen3-TTS** speaks each NPC's line with their accent. Only the text goes to Gemini or Groq. It is faster,
it has no daily voice limit, and it is required for Groq.

**Install (once, ~10 GB, 10 to 30 minutes):**

1. Open `vodka\mods\LeonidaVoices\service` and double-click **`install.bat`**.
   It installs [uv](https://docs.astral.sh/uv/), Python 3.12, PyTorch for NVIDIA cards and the voice packages into
   that folder. Nothing is installed elsewhere on your PC.
2. Start the game. **F3** → **Voice engine** → **Local (PC)**.
3. The first start downloads Whisper and Qwen3-TTS (~4 GB) — the menu line **Local service** shows *loading
   models…*, then *ready*.
4. **Accent voices**: with a **Gemini key**, the mod designs one voice per accent, age and gender with Gemini (once,
   a few at a time), and the local service copies them. **F3** → **Accent voices ready** → **Enter** prepares the
   common ones now. Until an accent is ready, the NPC uses the closest ready voice, or a backup voice (Piper).

Short of space on `C:`? Install it on another drive: open PowerShell in the `service` folder and run
`powershell -ExecutionPolicy Bypass -File install.ps1 -Dest E:\LeonidaVoices`, then add this to
`mods\LeonidaVoices.ini`:

```ini
[local]
home=E:\LeonidaVoices
```

The mod starts the service by itself when the game starts and the service closes when the game closes. It sets the
graphics card priority of the voices to real time so they stay fast while the game uses the card.

## First conversation

1. Walk up to someone (a few metres).
2. **Hold B**, say *"Hey, what's your name?"*, **release B**.
3. They turn to you and answer. Keep talking: *"Follow me."* — *"Get in the car and drive me to my waypoint."* —
   *"I'll give you 50 dollars to dance."*
4. Talking to someone else? Just look at them and hold B again.

Ideas: ask them to **steal a car and drive you somewhere**, **defend you**, **attack someone** next to them,
**rob** someone, **call their friends**, **dance**, **give you their gun**, **call the police**, **hide**…
Several things at once work: *"Follow me and shoot anyone who attacks us."*

## The F3 menu

<p align="center"><img src="docs/images/menu.png" alt="The F3 menu" width="60%"></p>

**↑ ↓** move · **← →** change · **Enter** select · **Delete** clear a key · **F3** close.
On a gamepad: **D-pad / left stick** move and change · **A / Cross** select · **X / Square** clear · **B / Circle**
close · **D-pad ↓** opens it.

The menu is in **English** by default; **NPC language** cycles it (and the NPCs) through **English**, **French** and **Turkish**.

| Section | Setting | What it does |
|---|---|---|
| | **Mod enabled** | Turns the mod on or off |
| **Artificial intelligence** | **AI priority** | Gemini → Groq or Groq → Gemini |
| | **Model** | The Gemini model (Flash-Lite is the fastest and has the most free requests) |
| | **Gemini key / Groq key** | **Enter** pastes your key from the clipboard, **Delete** removes it |
| **Audio** | **Microphone / Voice output** | Which devices to use |
| | **Test the mic** | Records 3 s and plays it back, with a level meter |
| **NPC voices** | **Voice engine** | **Local (PC)** (recommended) · **Gemini** (accents, small daily limit) · **Windows** (offline, basic) |
| | **Local service** | Its state; **Enter** checks it again |
| | **Accent voices ready** | How many accent voices exist; **Enter** creates the common ones |
| | **Listen to an accent** | Plays a sample of each accent |
| **NPCs** | **NPC language** | English, French or Turkish (also the menu's language) |
| | **NPC compliance** | Easy · Normal · Hard |
| **Display & sound** | **Subtitles · Voices in 3D space · Voice volume** | |
| | **Mute game voices around** | Passers-by go quiet while you talk |
| | **Spontaneous reactions** | NPCs react to what happens; companions bring things up |
| **Contacts** | *(one line per contact)* | **Enter**: they come to you · **Delete**: forget them |
| **Data** | **Forget conversations** | Clears what NPCs remember of this session |
| | **Usage** | Tokens used and their estimated cost if you were on a paid plan |
| **Controls** | **Menu (keyboard) · Push-to-talk (keyboard) · Type to the NPC (keyboard)** | **Enter**, then press the new key (**Esc** cancels). **F3**, **B** and **T** by default |
| | **Menu (gamepad) · Push-to-talk (gamepad)** | **A / Cross**, then press the button or combination (3 buttons at most); **X / Square** removes it. **D-pad ↓** and **D-pad →** by default |

### In-game lip sync and subtitles

In **F3**, **Lip sync (game engine)** builds facial animation from the AI voice level.
The mod reads poses from your own `audio.rpf` and creates a private `LeonidaVoices-lips.bin` cache.
Keep this cache on your PC. Facial animation starts no game dialogue.
If needed, disable this option or set `game_lips=0` under `[general]`. Conversation gestures remain active.

For native subtitles, select **Subtitle style → Game** and enable subtitles in the game settings.
Both features are experimental on 1.0.2.1. Voices still play through XAudio2.

## Tips and limits

- **Free limits.** Free tiers have per-minute and per-day limits (they change; see your Google AI Studio and Groq
  dashboards). With both keys, the mod moves to the other when one is used up. On Groq, each line uses about 1,200
  tokens.
- **Gemini voices** (voice engine *Gemini*) have a very small free daily limit: after it, NPCs fall back to the
  Windows voices. Use **Local (PC)**.
- **Speed.** With local voices, the first words come about 1 to 2 seconds after you release the key.
- **Animations.** GTA VI only lets mods play "scenario" animations. If the game has an animation only for women
  (or only for men), the NPC does the closest one.
- **Lips.** If the game won't play an NPC's own lines (some characters), the mod falls back to a facial animation.
- **Contacts** come back with the same model, voice and memories, but the game may dress them differently.
- **Not everything is perfect.** "Put on" a hat is only remembered, gangs you join only last for the session, a changed
  outfit is picked by the game, and drunk NPCs talk drunk but do not walk drunk.
- **Single-player only.** Play offline.

## Troubleshooting

| Problem | Fix |
|---|---|
| Nothing happens when I hold B (or D-pad →) | Check that **Mod enabled** is on, that the right **Microphone** is chosen (**Test the mic**), and look at `mods\LeonidaVoices.log` |
| "Add your API key in the menu (F3)" | Add a key: see [Get your free API keys](#get-your-free-api-keys) |
| "Groq needs the Local (PC) voices" | Install the [local voices](#local-voices-recommended) and pick **Voice engine** → **Local (PC)** |
| "AI: HTTP 400/403" | Paste your key again (**F3** → key → **Enter**) — copy it again from the website first |
| "AI: HTTP 429" | Free limit reached: add the other key, change **AI priority**, or wait |
| Local service: *not installed* | Run `mods\LeonidaVoices\service\install.bat`, or set `[local] home=` if you installed it elsewhere |
| Local service stays on *loading models…* for minutes | The first start after turning on the PC can take 3 to 5 minutes while Windows reads (and Windows Defender scans) the ~4 GB of voice libraries; the next starts are faster. Adding the voices folder to the Defender exclusions (Windows Security → Virus & threat protection → Manage settings → Exclusions) can speed it up |
| Local service: *error* | Read `service.log` in the service folder. Check your NVIDIA driver is recent and that the card has ~5 GB free |
| Robotic voice | Voice engine is on *Windows*, or that accent voice is not ready yet (**Accent voices ready** → **Enter**, needs a Gemini key) |
| The NPC agrees but does nothing | Send the lines of `LeonidaVoices.log` around that moment in an issue |

## Privacy

- With **local voices**, your voice never leaves your PC: only the **text** of what you said and a short description
  of the scene (time, place, who the NPC is) are sent to Gemini or Groq.
- With the **Gemini** voice engine, your recorded line is sent to Gemini.
- No image of your game is ever sent. Nothing is sent anywhere else. No telemetry.
- Your keys stay on your PC, encrypted with your Windows account.

## Build from source

You need **Visual Studio 2022** (or the Build Tools) with *Desktop development with C++*.

```bat
git clone https://github.com/ssyst3mfr/leonida-voices
cd leonida-voices
build.bat
```

It makes `build\LeonidaVoices.asi`. Everything it needs is in the repository (`third_party\vicehook` holds the
ViceHook SDK headers; the import library is made from `ViceHook.def`).

| Folder | What is inside |
|---|---|
| `src/` | The mod: `voices.cpp` (main loop, menu, NPCs), `actions.inc`, `living.inc`, `more.inc` (what NPCs do), `world.inc` (what they see around them), `persona.h` (the AI's instructions and the list of actions), `llm.h` (Gemini requests), `audio.h` (microphone, 3D voices), `local*.inc` (talks to the local service) |
| `service/` | The local voice service (`server.py`: Whisper, Qwen3-TTS, Groq) and its installer |
| `data/` | Animation labels, scenario names, district points |
| `tools/` | `gen_ids.py` (native ids), `gen_peds.py` (NPC profiles), test programs, `make_readme_images.py` + `readme-images/` (the images of this page, HTML rendered by Chrome) |

## Credits

Leonida Voices is made by **syst3m**, with the help of these projects — thank you.

| Project | By | Licence | Used for |
|---|---|---|---|
| SixNG | SixNG | GPL-3.0-only | Animation decoder adapted from `crates/sixng-core/src/anim.rs` |
| [ViceHook](https://github.com/0x000NULL/vicehook) · [`larp-support`](https://github.com/ACDevkit/vicehook) | Ethan Aldrich (0x000NULL) · ACDevkit | MIT | Script hook, `.asi` loader, natives, overlay menu, keys |
| [Kerosene](https://github.com/ACDevkit/Kerosene) | ACDevkit & contributors | MIT | Player cash, weapons, the 1,424 labelled animations, GTA VI combat settings, weather names |
| [ViceNET](https://github.com/trevaun23/ViceNET) | trevaun23 & contributors (paired-anim catalog: RageMC) | MIT | Ideas and methods: lip sync with silent game lines, muting nearby chatter, paired animations and gestures, memories and contacts, world events, fist fights to half health, the native crash guard, and its other actions (debts, romance, own car, errands, nicknames, formation, drunkness, combat style, outfit change) |
| [ScriptHook VI](https://github.com/modpapi/scripthook-vi) NativeDB | modpapi & contributors | CC BY 4.0 | GTA VI native names and ids |
| [ai-npcs](https://github.com/AvixWinner/ai-npcs) | AvixWinner | GPL-3.0 | Scenario names and Leonida district points (data files) |
| [Menyoo DX12](https://github.com/joeplenty/menyoo-dx12) | joeplenty | — | The game's model names, used to give each NPC a profile |
| [SixNG](https://github.com/holdmysocks/SixNG) | holdmysocks | GPL-3.0 | Research tool (not shipped): the game's talk gestures, real gesture names, relationship groups and how the game's own scripts arrest and handcuff |
| [Whisper](https://huggingface.co/openai/whisper-large-v3-turbo) | OpenAI | MIT | Your voice to text, on your PC |
| [Qwen3-TTS](https://github.com/Qwen/Qwen3-TTS) | Alibaba Qwen team | Apache-2.0 | NPC voices, on your PC |
| [faster-qwen3-tts](https://github.com/andimarafioti/faster-qwen3-tts) | Andrés Marafioti | MIT | Fast Qwen3-TTS |
| [Piper](https://github.com/OHF-voice/piper1-gpl) · [voices](https://huggingface.co/rhasspy/piper-voices) | Open Home Foundation / Rhasspy | GPL-3.0 · per voice | Backup voices |
| [PyTorch](https://pytorch.org) · [Transformers](https://github.com/huggingface/transformers) · [FastAPI](https://github.com/fastapi/fastapi) · [uv](https://docs.astral.sh/uv/) | their authors | BSD · Apache-2.0 · MIT | The local service |
| [Gemini API](https://ai.google.dev/) · [Groq](https://groq.com/) | Google · Groq | their terms | NPC brains (your own keys) |
| [VODKA](https://github.com/skuza-oss/vodka) | skuza | — | The runtime the mod is made and tested on |

- Inspiration: *Scam With Your Friends*, for the idea of doing the voice locally and sending only text to the AI.
- Microsoft XAudio2, X3DAudio, WinHTTP, DPAPI, SAPI · fonts Bahnschrift, Segoe UI and Consolas (Windows, not redistributed).
- Made with the help of [Claude Code](https://claude.com/claude-code) (Anthropic).

Full licences and details: [THIRD-PARTY.md](THIRD-PARTY.md).

---

<sub>Leonida Voices is a free, fan-made, non-commercial, single-player mod. It contains no game code, data or assets.
GTA VI is a trademark of Rockstar Games / Take-Two Interactive; this project is not affiliated with or endorsed by
them. Use mods offline only, at your own risk. Original code under [MIT](LICENSE), combined module under [GPL-3.0](THIRD-PARTY.md).</sub>
