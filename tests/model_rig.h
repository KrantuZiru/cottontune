// The whole app without a window, on simulated devices. Settings survive relaunch().
#pragma once
#include <fstream>
#include <memory>
#include "app/model.h"
#include "audio/fake.h"
#include "check.h"
#include "fake_voice.h"
#include "signals.h"
#include "temp.h"

struct AppRig {
    Temp temp;
    FakeBackend* fake = nullptr;
    std::unique_ptr<Engine> engine;
    std::unique_ptr<AppModel> app;
    bool with_cable = true;
    std::shared_ptr<VoiceKnobs> knobs = std::make_shared<VoiceKnobs>();
    std::filesystem::path voice_folder = temp.dir / "voice";
    PartAdder::Source parts{[](auto&, auto&, auto&) { throw LoadError{"The tests don't use the internet."}; }, {}, 1};

    explicit AppRig(bool cable = true) : with_cable(cable) {
        std::filesystem::create_directories(voice_folder);
        for (const char* f : {"onnxruntime.dll", "contentvec.bin"}) std::ofstream(voice_folder / f) << "x";
        relaunch();
        app->set_guide(false);                                          // as if the app had been used before
    }
    ~AppRig() { knobs->hold = knobs->stuck = false; app.reset(); engine.reset(); }
    void relaunch() {
        app.reset();
        engine.reset();
        fake = new FakeBackend;
        fake->add({"mic", "Acme Mic", 48000, 1}, false);
        fake->add({"cam", "Webcam Mic", 48000, 2}, false);
        fake->add({"co", "CABLE Output (VB-Audio Virtual Cable)", 48000, 2}, false);
        fake->add({"tv", "TV", 48000, 2}, true);
        fake->add({"phones", "Acme Headset", 48000, 2}, true);
        fake->add({"c16", "CABLE In 16ch (VB-Audio Virtual Cable)", 48000, 2}, true);
        if (with_cable) fake->add({"cable", "CABLE Input (VB-Audio Virtual Cable)", 48000, 2}, true);
        fake->feed("mic", sine(440, 1, -12));
        fake->feed("cam", sine(330, 1, -12));
        engine = std::make_unique<Engine>(std::unique_ptr<Backend>(fake));
        app = std::make_unique<AppModel>(*engine, temp.dir, voice_folder, [c = knobs](std::filesystem::path pth, std::filesystem::path) {
            return [c, pth](VoiceStage::Cut ms) -> std::unique_ptr<Converter> {
                if (!std::filesystem::exists(pth)) throw std::runtime_error("This voice file can't be opened. Is its drive plugged in?");
                return loads(c)(ms);
            };
        }, parts);
    }
    void run(double s) { for (double t = 0; t < s; t += 0.033) { fake->run(0.033); app->tick(); } }
    void sing(double s) {                                               // slowly enough for the voice to keep up
        for (int i = 0; i < int(s * 100); ++i) {
            fake->run(0.01);
            if (i % 3 == 0) app->tick();
            engine->voice().settle();
        }
        app->tick();
    }
    Vec cable() { return left(fake->heard("cable")); }                  // all of it since the last look
    std::filesystem::path pth(const std::string& name) {
        const auto p = temp.dir / std::filesystem::path(std::u8string(name.begin(), name.end()));
        std::ofstream(p) << "a voice";
        return p;
    }
    bool ready() { return wait_for(engine->voice(), VoiceStage::ready); }
    Vec tail(const char* id, float s) {
        const Vec v = left(fake->heard(id));
        return Vec(v.end() - long(std::min<size_t>(v.size(), size_t(s * SR))), v.end());
    }
    bool says(const std::string& t) const { return app->message().find(t) != std::string::npos; }
};
