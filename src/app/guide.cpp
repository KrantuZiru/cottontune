#include "app/guide.h"

GuidePage guide_page(int step, bool on, bool has_cable) {
    switch (step) {
        case guide_mic:
            return {"Pick your microphone",
                    on ? "Say something. If the bar moves when you talk, you picked the right one."
                       : "Choose it here, then press TURN ON. If the bar moves when you talk, you picked the right one."};
        case guide_level:
            return {"Set how loud you are",
                    "Press the button, then sing for five seconds, as loud as you usually do. The app does the rest."};
        case guide_programs:
            return has_cable
                ? GuidePage{"Tell your other programs",
                            "In Discord, VRChat or any other program, choose CABLE Output as the microphone.\n\n"
                            "Turn off noise suppression there too, because it cuts out singing and echo.\n\n"
                            "Discord: User Settings > Voice & Video > Input Device\nVRChat: Settings > Audio > Microphone"}
                : GuidePage{"Install VB-CABLE",
                            "Other programs hear you through VB-CABLE, a free add-on that isn't on this PC yet.\n\n"
                            "Download it from its page, unpack it, and run the setup as administrator. Restart your PC if it asks. "
                            "Your real microphone keeps working as before."};
        default:
            return {"Hear yourself",
                    "Put on headphones, choose them here and press HEAR MYSELF. You hear exactly what others hear, a moment late.\n\n"
                    "Then press Done, pick a sound and sing."};
    }
}
