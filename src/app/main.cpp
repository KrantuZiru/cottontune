// Cottontune. Options: --data <folder>, --fake (simulated devices), --log <file> (delay and dropouts),
// --startup (minimised; how Windows starts it),
// --voice-folder <folder> (what changing the voice needs; normally "voice" next to the app),
// --shot <file.bmp> [--scale 150] [--old] [--segoe] [--panel 0..9] [--guide] [--sound <name>] [--wide] [--voice <file.pth>] [--range] (draws the window to a picture and exits).
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <array>
#include "app/window.h"
#include "audio/fake.h"

namespace {
std::filesystem::path app_data() {
    PWSTR p = nullptr;
    std::filesystem::path r = std::filesystem::temp_directory_path();
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &p))) r = p;
    CoTaskMemFree(p);
    return r;
}
std::filesystem::path the_app() {
    std::wstring p(32768, 0);
    p.resize(GetModuleFileNameW(nullptr, p.data(), DWORD(p.size())));
    return p;
}
std::unique_ptr<FakeBackend> pretend() {
    auto f = std::make_unique<FakeBackend>();
    f->add({"m1", "Headset Microphone (ACME Wireless Headset)", 48000, 1}, false);
    f->add({"m2", "Microphone (ACME Webcam)", 48000, 2}, false);
    f->add({"o1", "Headset Earphone (ACME Wireless Headset)", 48000, 2}, true);
    f->add({"o2", "CABLE Input (VB-Audio Virtual Cable)", 48000, 2}, true);
    std::vector<float> v;                             // a short tune: steady, a little flat, then with vibrato
    double at = 0;
    for (auto [midi, wave] : {std::pair{55.0, 0.05}, {57.15, 0.08}, {59.0, 0.3}, {60.02, 0.03}, {60.02, 0.03}}) {
        for (int i = 0; i < 72000; ++i) {
            at += 440 * std::exp2((midi + wave * std::sin(i * 0.00072) - 69) / 12) / 48000;
            v.push_back(i < 4000 && midi != 60.02 ? 0 : 0.2f * float(std::sin(6.28318530718 * at) + 0.4 * std::sin(12.5663706144 * at)));
        }
    }
    f->feed("m1", v);
    std::vector<float> song;                          // A minor, F, C, G
    for (auto chord : {std::array{57, 60, 64}, {53, 57, 60}, {48, 52, 55}, {55, 59, 62}})
        for (int i = 0; i < 96000; ++i) {
            double s = 0;
            for (int n : chord) for (int h = 1; h < 4; ++h) s += std::sin(6.28318530718 * h * 440 * std::exp2((n - 69) / 12.0) * i / 48000) / h;
            song.push_back(0.08f * float(s));
        }
    f->add_program({"1", "Spotify"}, song);
    f->add_program({"2", "Discord"}, {});
    return f;
}
}

int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    int n = 0;
    LPWSTR* a = CommandLineToArgvW(GetCommandLineW(), &n);
    std::filesystem::path folder, voice_folder = the_app().parent_path() / "voice", voice, shot, log;
    std::wstring sound;
    bool fake = false, old_look = false, segoe = false, guide = false, wide = false, startup = false, range = false;
    float scale = 1;
    int panel = 0;
    for (int i = 1; i < n; ++i) {
        const std::wstring s = a[i];
        if (s == L"--data" && i + 1 < n) folder = a[++i];
        else if (s == L"--shot" && i + 1 < n) shot = a[++i];
        else if (s == L"--voice-folder" && i + 1 < n) voice_folder = a[++i];
        else if (s == L"--voice" && i + 1 < n) voice = a[++i];
        else if (s == L"--log" && i + 1 < n) log = a[++i];
        else if (s == L"--scale" && i + 1 < n) scale = float(_wtoi(a[++i])) / 100;
        else if (s == L"--fake") fake = true;
        else if (s == L"--startup") startup = true;
        else if (s == L"--old") old_look = true;
        else if (s == L"--segoe") segoe = true;
        else if (s == L"--panel" && i + 1 < n) panel = std::clamp(_wtoi(a[++i]), 0, 9);
        else if (s == L"--guide") guide = true;
        else if (s == L"--sound" && i + 1 < n) sound = a[++i];
        else if (s == L"--wide") wide = true;
        else if (s == L"--range") range = true;
    }
    LocalFree(a);

    if (!shot.empty()) {                     // never touches real devices or settings
        folder = std::filesystem::temp_directory_path() / ("cottontune-shot-" + std::to_string(GetCurrentProcessId()));
        bool ok = false;
        {
            auto backend = pretend();
            FakeBackend* f = backend.get();
            Engine engine(std::move(backend));
            AppModel model(engine, folder, voice_folder);
            model.set_look(old_look, segoe);
            model.set_panel(Panel(panel));
            model.set_guide(guide);
            model.use_autostart({L"a picture", L"Software\\CottontunePicture"});      // only looked for, never there
            if (!sound.empty()) model.choose_sound(narrow(sound));
            model.set_on(true);
            model.set_monitor(true);
            if (!voice.empty()) model.load_voice(voice);
            model.set_voice_range(range);
            for (int i = 0; i < 300 && model.voice_state() == VoiceStage::loading; ++i) Sleep(100);
            model.look_for_programs();
            model.listen_to_song();
            for (int i = 0; i < 1120; ++i) { f->run(0.033); model.tick(); }     // the song is known, the tune has been sung
            View view(model);
            if (wide) view.arrange(1000);
            ok = save_picture(view, scale, shot);
        }
        std::error_code e;
        std::filesystem::remove_all(folder, e);
        return ok ? 0 : 1;
    }

    SingleInstance only(fake ? L"CottontunePretending" : L"KrantuVoiceRunning");       // the app's old name, so that never both run
    if (!only.first()) {
        HWND h = startup || fake ? nullptr : FindWindowW(WINDOW_CLASS, nullptr);
        for (const wchar_t* old : {L"CottontoneWindow", L"KrantuVoiceWindow"}) if (!h && !startup && !fake) h = FindWindowW(old, nullptr);
        if (h) {
            ShowWindow(h, SW_RESTORE);
            SetForegroundWindow(h);
        }
        return 0;
    }
    if (folder.empty()) {
        folder = app_data() / "Cottontune";
        for (const char* old : {"Cottontone", "KrantuVoice"}) bring_along(app_data() / old, folder);      // the newest name first
    }
    Engine engine(fake ? std::unique_ptr<Backend>(pretend()) : wasapi_backend());
    AppModel model(engine, folder, voice_folder);
    play_chimes = !fake;
    if (!fake) {
        const AutoStart start{L"\"" + the_app().wstring() + L"\" --startup"};
        start.bring_along();
        model.use_autostart(start);
    }
    const int result = run_window(model, log, startup);
    engine.stop();                           // fades out first, so closing the app doesn't click
    Sleep(100);
    return result;
}
