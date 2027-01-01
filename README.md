# Cottontune

A live voice changer for Discord, VRChat, Audacity or anything else that takes a microphone. Talk or sing in another voice with an RVC or HSVC voice file, or pick one of 100 one-click sounds, from autotune to monster. For Windows.

![The main window](screenshot.png)

Pick a mic, pick a sound, sing. The app adds the effects and sends the result to [VB-CABLE](https://vb-audio.com/Cable/). Other programs then use **CABLE Output** as their microphone.

- **Voices** changes your voice into another one with an RVC or HSVC voice file (`.pth`), live. Each voice keeps its own pitch, and your real voice is never sent while one is chosen, except with **My real voice**. Only use voices of people who are fine with it.
- **100 sounds** on the first tab. Five groups imitate styles of music at the press of a button: Hip-hop, Pop hits, Rock & metal, Dance and Retro. The others go by effect: Sing, Autotune, Space, Layers, Fun and Talk.
- **A set-up guide** takes you through the microphone, its level, your other programs and your headset the first time.
- **Adjust** changes the sound you picked, with three sliders (Polish, Tune, Space) or every effect on its own, in tabs. Your own versions are kept under **Mine**.
- **Pitch and key** shows the note you're singing, how far off it is and how steady, before tuning and after it, with a graph of the last 8 seconds. **Listen to song** hears a song playing on your PC and tells you its key, so autotune can keep to the right notes.
- **Hear myself** plays exactly what others hear into your headset.
- **My real voice** sends your plain voice for normal talking, and **Mute** sends silence.
- **Two noise gates**: one on your mic, and one at the end that sends full silence once you stop and the echo has faded.
- **Any size:** drag the window's edges and everything in it grows or shrinks to fit.
- **Start with Windows** and **Shortcut keys** (Ctrl+Alt+M mutes, Ctrl+Alt+B is My real voice, also inside a game) are off until you tick them under **Settings**, **Options**.
- It tells you when you sing while muted, or when your mic gives no sound at all. It remembers your microphones in order and switches when one is unplugged.

It doesn't change Windows devices or volumes, or touch other audio programs. The app only goes online if you press **Add HSVC parts**, to download them, and never sends your voice or settings over the internet. Microsoft's DirectML, which changing your voice uses, may send Microsoft usage information, according to its licence. Settings are kept in `%APPDATA%\Cottontune`. **Start with Windows** adds one entry to your own list of start-up apps, and takes it away again.

## Download

Get it from the **[newest release](https://github.com/KrantuZiru/cottontune/releases/latest)**, under **Assets**:

| Download | For |
|---|---|
| `Cottontune-…-small.zip` | Singing and talking with all 100 sounds. Start with this one if you're not sure. |
| `Cottontune-…-voice-changer.zip` | The same, plus changing your voice with an RVC or HSVC voice file of your own. Much bigger, and needs a graphics card. |

1. Unpack the whole zip, then open `Cottontune.exe`. Windows may warn you, because the app isn't signed: click **More info**, then **Run anyway**.
2. Follow the guide. It also helps you get VB-CABLE.
3. In Discord or VRChat, choose **CABLE Output** as the microphone and turn off noise suppression, which cuts out singing and reverb.

**Help** in the app has the details for each program.

### Adding HSVC voices

RVC voices work right away. HSVC voices, the newer kind, need 750 MB of extra parts, which the app makes for you:

1. Use the **voice-changer** download, version 1.3.0 or newer.
2. Open **Voices** and press **Add HSVC parts**. The app downloads two files (560 MB in all) from [Applio's page on Hugging Face](https://huggingface.co/IAHispano/Applio), checks them and puts the parts together. This needs about 1.1 GB of free room for a moment. You can keep using the app.
3. When it says it's done, press **Load voice** and pick your HSVC voice (`.pth`).

If you stop it or your internet drops, press the button again and it carries on. You only do this once: when you get a newer version, copy `hsvc_words.bin` and `hsvc_pitch.bin` from the old `voice` folder to the new one.

If the app can't download them, get these two files in your browser, put them in the `voice` folder next to `Cottontune.exe` without renaming them, and press **Add HSVC parts**. You can delete them afterwards.

- [`rmvpe.pt`](https://huggingface.co/IAHispano/Applio/resolve/fa013c74c160d5d9964da9b128b0485f3312a105/Resources/predictors/rmvpe.pt) (181 MB)
- [`pytorch_model.bin`](https://huggingface.co/IAHispano/Applio/resolve/fa013c74c160d5d9964da9b128b0485f3312a105/Resources/embedders/spin-v2/pytorch_model.bin) (378 MB)

## Good to know

- Use headphones with **Hear myself**. Speakers feed back into the mic.
- Autotune adds 32 ms, because it has to hear a note before it can correct it. **Low delay (no autotune)** skips that in your own ears only.
- Wireless headsets add their own delay, which the app can't see or shorten.
- With no key chosen, autotune goes to the nearest note and stays gentle. Harmonies need a key.
- **Listen to song** listens to one program for 20 to 30 seconds, only after you press it, and saves nothing. The key can be wrong, and is never set without you.
- Changing your voice needs a graphics card and about 1.3 GB of its memory. It adds a delay of about 140 ms on **Quick** and 230 ms on **Balanced**, for about 180 and 270 ms in all. These figures come from tests without sound devices. An HSVC voice needs about 2 GB, and adds about 190 ms on **Quick** and 310 ms on **Balanced**, for about 230 and 350 ms in all. HSVC voices have not been tried with real devices yet, and neither kind has been measured with a game running.
- The app reads only the numbers in a `.pth` file. It never runs anything in it.

## Measured

With an earlier version, on a real PC on 2026-12-26: a 16-minute session with autotune on, a wireless headset and VB-CABLE. The app works these delays out from its own buffers and what Windows reports. They leave out the headset's wireless delay.

| | Measured | Target |
|---|---|---|
| Delay to other programs | 71-73 ms; 55 ms before the app kept more sound ready at the cable, which stops gaps | 50 ms, missed |
| Delay in **Hear myself** | 85-87 ms | |
| Short dropouts | 6 in the first 21 minutes, most of them only in the headset | 0, missed |

The app now keeps the extra sound a busy headset turns out to need, instead of giving it back too soon. That is tested on simulated devices only so far.

Finding a song's key is tested on 192 made-up songs it wasn't adjusted for. It got the right notes in 191 and named the exact key in 152. The rest were mostly the relative key (such as C major for A minor), which has the same notes. Listening to a real program works, but the guesses have not been checked against real songs with a known key yet.

Sleep and wake: after a 6-second sleep the voice came back by itself. A longer sleep has not been tried, and **Low delay** has not been measured on real devices.

Drawing the window took about 6% of one processor core while you sing, on simulated devices. That was before the window was simplified, with everything in it showing. It draws 30 pictures a second, never more than 60, and none while minimised.

## Art

<img src="art/kanata10.png" width="330" alt="A white and blue robot character with a visor and long ears, waving. Signed Kanata10.">

Drawn by **Kanata10**, and shown in the app under **About**. The drawing belongs to the artist. Please ask them before you use it anywhere else.

## Build

Only if you want to change the app. Needs [w64devkit](https://github.com/skeeto/w64devkit) in `..\_toolchain\w64devkit`, next to this folder. Changing the voice also needs the `voice` folder next to the app (ONNX Runtime, DirectML and the model outlines). It isn't in this repository. `tools/make_templates.py` makes the outlines for RVC voices, `tools/make_hsvc.py` the parts for HSVC voices, and `tools/make_hsvc_recipe.py` the list that lets the app make the large HSVC parts itself. Without the folder, everything else still works.

```
.\build.ps1          # makes Cottontune.exe
.\build.ps1 -Test    # and runs the tests, on simulated devices
.\make_shortcut.ps1  # adds it to the Start Menu
.\make_release.ps1 1.3.0  # packs the downloads (needs Visual Studio 2022 for its redistributable files)
```

`build\tests.exe --soak 60` runs an hour of sound with every effect on.

The licences of the parts it builds on are in [docs/licences.md](docs/licences.md).
