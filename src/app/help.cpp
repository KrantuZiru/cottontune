#include "app/help.h"

std::string help_text() {
    return R"(GETTING STARTED

Open Settings, then Options, and press Set-up guide. It goes through everything in four steps: your microphone, its level, your other programs and your headset.

After that, press TURN ON and pick a sound.

The tabs along the top hold everything else. The two bars at the very top always show your mic's level and what others hear. The number beside them is how late others hear you.


PICKING A SOUND

The Sounds tab has 100 sounds. The first row of groups imitates styles of music: Hip-hop, Pop hits, Rock & metal, Dance and Retro. The second row goes by effect. Each sound says what it does.

A style changes how you sound, not how you sing: the rest is in how you perform it. While a new voice is on, sounds that make you bigger or smaller lose that part.

Adjust changes the sound you picked. It opens with three sliders, and has every effect on its own under Clean-up, Effects and Special. Save as keeps your version under Mine.

Harmonies need the song's key. Press Choose key when the app asks for it.

MY REAL VOICE sends your plain voice, without effects or a new voice.

Cottontune only sends sound to CABLE. It never changes your Windows devices, volumes, Peace or Voicemod.


DISCORD

User Settings > Voice & Video > Input Device: CABLE Output.
Turn off Noise Suppression (Krisp), Echo Cancellation and Automatic Gain Control. They treat singing, echo and reverb as noise and cut them out.


VRCHAT

Settings > Audio > Microphone: CABLE Output. Turn off Noise Suppression there too.


AUDACITY

Audio Setup > Recording Device: CABLE Output. Choose 2 (Stereo) to record reverb and layers in full width.


HEARING YOURSELF

Press HEAR MYSELF and wear headphones. Through speakers, your voice goes back into the mic and can howl.

You hear yourself slightly late. Autotune adds about 32 ms, because it has to hear a note before it can correct it. If that puts you off, tick Low delay (no autotune). Only your own ears change. Others still get the full sound.

Wireless headsets add their own delay, which this app can't see or shorten. For singing, plug the headset in by USB or 3.5 mm.

Peace's EQ for your headset also colours what you hear of yourself, but not what others hear.


SEEING YOUR PITCH

Open the Pitch and key tab. The left box is the note you're singing, before autotune corrects it. The right box is the note others hear, after autotune or in the new voice. The needle shows if you're a little high (sharp) or low (flat). The graph shows your last 8 seconds, with the tuned note as a white line. For your own voice, green is within 10 cents of a note, yellow within 25, red further off. 100 cents is one step on a piano.


AUTOTUNE AND KEY

If you know the song's key, choose it. Autotune then only aims for notes that belong to the song, and harmonies become possible.

If you don't, let the app find it: play the song on this PC, choose the program it plays in, and press Listen to song. After 20 to 30 seconds it says what it heard, and Use this key sets it. It can be wrong, most often with rap, songs that change key, or people talking over the music. If the notes sound wrong, set Key back to "Don't know" or search the web for the song's name and "key". C major and A minor use the same notes, so mixing up a pair like that does no harm.

It listens only after you press the button, and never saves or sends the sound.

With "Don't know", autotune goes to the nearest note, and Tune stays gentle. Sounds made for strong tuning, such as Hard tune, Trap or Hyperpop, keep their full effect.


CHANGING YOUR VOICE

Open Voices, press Load voice and pick an RVC or HSVC voice file (.pth), such as one made in Applio or HSVC. The app sees by itself which kind it is. It takes a few seconds to load, and stays in the Voice list. The file is used where it is, so keep it there. Choose My own voice to go back.

Pitch has two ways to work. Choose one at the right of the Pitch row:

Range is best for talking. Set the lowest and highest notes for the new voice, and the app keeps it there. Your ups and downs stay, and if you talk higher or lower for a few seconds, it slowly moves with you. "now" shows how many piano keys the new voice is above yours. E3 to G4 suits most women's voices, and G2 to B3 most men's.

Fixed is best for songs. The new voice always stays the same distance from yours, so it keeps to the music. Range would drift out of tune with it. If your voice is low and the new one is high, try +12. For the other way round, try -12. In songs, use +12, 0 or -12 to stay in the key. Each voice remembers its own Pitch.

Speed: others hear you later than usual, because the app has to hear a piece of your voice before it can change it. Quick waits the least, and Delay shows how much. If the new voice has gaps while a game is running, try Balanced, then Steady. Changing Speed loads the voice again.

Smoother words: the new voice hears a little further ahead, so words start and end better. It adds about 60 ms of delay to an RVC voice, but none on Steady, and 20 ms to an HSVC voice.

Ignore noises: key presses, clicks and desk bumps can be as loud as soft singing, and the new voice would turn them into odd sounds. With this ticked, only singing and speech get through. Whispers don't, so untick it to whisper. A noise while you sing can still be heard.

Your real voice is only sent when you choose My own voice or press MY REAL VOICE. While a voice is loading, or if it stops working, others hear silence.

Hear myself plays the new voice. With Low delay (no autotune) you hear your own voice instead, and others still hear the new one.

HSVC voices need some more parts. If Voices shows Add HSVC parts, press it once: the app downloads 560 MB from huggingface.co and puts the parts together itself, which needs about 1.1 GB of room at first. You can keep singing meanwhile. If you stop it or your internet drops, press it again and it carries on. RVC voices don't need this.

HSVC is the newer kind. It keeps the tune better, but others hear you a little later than with an RVC voice: about 50 ms on Quick and 70 ms on Balanced. It also needs about 2 GB of the graphics card's memory instead of 1.3.

It works with RVC version 1 and 2 voices, and with HSVC voices at 48 kHz. Both need a graphics card. Only use voices of people who are fine with it.


KEEPING NOISE OUT

There are two gates under Adjust, Clean-up. Noise gate works on your mic, before the effects. Output gate works at the very end, and sends full silence once you stop and the echo and reverb have faded.

If others still hear your room, raise Output gate a little at a time. If it cuts off quiet notes, lower it. MY REAL VOICE skips both.


SHORTCUT KEYS

Tick Shortcut keys under Settings, Options. Ctrl+Alt+M then mutes and unmutes, and Ctrl+Alt+B turns My real voice on and off, also while you're in a game or this window is minimised. You hear a short sound: falling for muted, rising for heard again, low for your real voice, high for the effects. Others don't hear it.

While the box is ticked, other programs can't use those two combinations. Games that run as administrator may block them.


STARTING WITH WINDOWS

Tick Start with Windows under Settings, Options. The app then opens minimised when you sign in, and carries on as you left it: if it was on when you closed it, your microphone is on and others can hear you through CABLE Output. Mute and Hear myself always start off. You can also switch it off in Task Manager, under Startup apps.

If you move the app to another folder, tick the box again.


WHEN YOU CLOSE THE APP

CABLE Output is silent while Cottontune is closed. Choose your real microphone again in Discord, VRChat and other programs, or leave the app open with MY REAL VOICE on to send your plain voice.


IF SOMETHING IS WRONG

Others hear nothing: check that the app is on and not muted, that the Out bar at the top moves, and that the other program uses CABLE Output.
Your voice cuts in and out: under Adjust, Clean-up, lower the Noise gate and the Output gate, or untick them.
Others hear you twice: another program is also using your real microphone.
You hear yourself twice: turn off "Listen to this device" for the mic in Windows sound settings.
)";
}
