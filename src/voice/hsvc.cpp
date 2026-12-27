#include "voice/hsvc.h"
#include "voice/hsvc_parts.h"
#include "voice/card.h"
#include <algorithm>
#include <cmath>
#include <random>
#include <stdexcept>
#include "dsp/resample.h"
#include "voice/hsvc_hear.h"
#include "voice/hsvc_sing.h"

namespace {
namespace fs = std::filesystem;
using Floats = std::vector<float>;
constexpr int WORDS_PAST = 200, PITCH_PAST = 100;          // 10 ms steps, as in tools/make_hsvc.py
constexpr int SPARE = 1;                                   // a step more, for changing the rate
constexpr int WIDE = 768;
}

struct HsvcVoice::Impl {
    int chunk = 0, ahead = 0;
    std::map<std::string, Tensor> weights;                 // ONNX Runtime reads these in place, so they outlive the sessions
    std::unique_ptr<Card> card;
    Ort::MemoryInfo memory = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
    Ort::Session words{nullptr}, pitch{nullptr}, network{nullptr};
    Floats speaker, protos;
    std::vector<std::string> names_in, names_out;
    std::vector<std::vector<int64_t>> sizes;               // of what the network remembers
    std::vector<Floats> nothing;
    std::vector<Ort::Value> remembered;
    HsvcSinger singer;
    LoudnessFollower loudness_follower;
    std::vector<Loud> loud;                                // of the steps before the chunk, as loud as the network wants them
    std::mt19937 random{std::random_device{}()};
    Resampler to16{48000, 16000};

    Ort::Value floats(Floats& v, const std::vector<int64_t>& shape) { return Ort::Value::CreateTensor<float>(memory, v.data(), v.size(), shape.data(), shape.size()); }
    void forget() {
        remembered.clear();
        for (size_t i = 0; i < sizes.size(); ++i) remembered.push_back(floats(nothing[i], sizes[i]));
        singer.restart();
    }
    // One answer from a listener: `count` numbers at least
    Ort::Value ask(Ort::Session& s, const char* out, const Floats& audio, int steps, size_t count) {
        Floats a(audio.end() - steps * 160, audio.end());
        const char* in = "audio";
        Ort::Value x = floats(a, {1, int64_t(a.size())});
        auto y = s.Run(Ort::RunOptions{nullptr}, &in, &x, 1, &out, 1);
        if (y[0].GetTensorTypeAndShapeInfo().GetElementCount() < count) throw std::runtime_error("A listener gave an unexpected answer.");
        return std::move(y[0]);
    }
    Floats run(Floats& content, Floats& prosody, Floats& source) {
        std::vector<Ort::Value> in;
        in.push_back(floats(content, {1, chunk, WIDE}));
        in.push_back(floats(prosody, {1, chunk, HsvcSinger::PROSODY}));
        in.push_back(floats(source, {1, HsvcSinger::SOURCES, HsvcSinger::BANDS, 2 * chunk}));
        in.push_back(floats(speaker, {1, 256}));
        in.push_back(floats(protos, {1, 16, 256}));
        for (Ort::Value& v : remembered) in.push_back(std::move(v));
        std::vector<const char*> a, b;
        for (const auto& n : names_in) a.push_back(n.c_str());
        for (const auto& n : names_out) b.push_back(n.c_str());
        auto out = network.Run(Ort::RunOptions{nullptr}, a.data(), in.data(), in.size(), b.data(), b.size());
        const size_t n = size_t(HsvcSinger::FILTERS * HsvcSinger::FILTER_BANDS * 2 * chunk);
        if (out[0].GetTensorTypeAndShapeInfo().GetElementCount() != n) throw std::runtime_error("The voice model gave an unexpected answer.");
        const float* y = out[0].GetTensorData<float>();
        Floats r(y, y + n);
        remembered.clear();
        for (size_t i = 1; i < out.size(); ++i) remembered.push_back(std::move(out[i]));
        return r;
    }
};

HsvcVoice::HsvcVoice(std::unique_ptr<Impl> d) : d_(std::move(d)) {}
HsvcVoice::~HsvcVoice() = default;
Floats HsvcVoice::convert(const Floats&, const Floats&) { throw std::runtime_error("This voice can't sing that way."); }
std::optional<Converter::Flow> HsvcVoice::flow() const {
    return Flow{d_->chunk * 10, d_->ahead * 10, (WORDS_PAST + SPARE) * 10, HsvcSinger::DELAY / 48.0};
}

std::variant<std::unique_ptr<HsvcVoice>, LoadError> HsvcVoice::open(const VoiceFile& f, const fs::path& folder, int chunk_ms, bool hears_further, bool on_card) {
    try {
        if (!fs::is_directory(folder)) refuse(std::string("The voice folder is missing.") + REINSTALL);
        switch (hsvc_parts(folder)) {
            case HsvcParts::none: refuse("This is an HSVC voice. This copy of the app only has the parts for RVC voices. Get the newest voice-changer download from the GitHub page.");
            case HsvcParts::missing: refuse("This is an HSVC voice, and those need some more parts. Press Add HSVC parts.");
            case HsvcParts::ready: break;
        }
        auto card = std::make_unique<Card>(folder, on_card);             // first: it loads ONNX Runtime, which the rest needs
        auto d = std::make_unique<Impl>();
        d->card = std::move(card);
        d->chunk = chunk_ms >= 240 ? 32 : chunk_ms / 10;
        d->ahead = hears_further ? 4 : 2;
        d->weights = numbers_for(folder / "hsvc_sing.txt", f);
        const auto first = [&](const char* name, size_t n) {               // of the voices in the file
            const auto i = f.weights.find(name);
            if (i == f.weights.end() || i->second.shape.size() != 2 || i->second.shape[1] != int64_t(n) || i->second.data.size() < n) refuse(std::string("Part of this voice is missing (") + name + "). The file may be damaged.");
            Floats v(i->second.data.begin(), i->second.data.begin() + long(n));
            if (!std::all_of(v.begin(), v.end(), [](float x) { return std::isfinite(x); })) refuse("This voice file is damaged: some of its numbers are broken.");
            return v;
        };
        d->speaker = first("timbre_bank.global_emb.weight", 256);
        d->protos = first("timbre_bank.proto_values.weight", 16 * 256);
        std::map<std::string, Tensor> none;
        const auto outline = [&](const char* name, int steps) { return folder / (std::string("hsvc_") + name + "_" + std::to_string(steps * 10) + ".onnx"); };
        d->words = start(*d->card, outline("words", WORDS_PAST + d->chunk + d->ahead), none);
        d->pitch = start(*d->card, outline("pitch", PITCH_PAST + d->chunk + d->ahead), none);
        d->network = start(*d->card, outline("sing", d->chunk), d->weights);
        Ort::AllocatorWithDefaultOptions a;
        for (size_t i = 0; i < d->network.GetInputCount(); ++i) {
            d->names_in.emplace_back(d->network.GetInputNameAllocated(i, a).get());
            if (i < 5) continue;                           // the rest is what it remembers
            d->sizes.push_back(d->network.GetInputTypeInfo(i).GetTensorTypeAndShapeInfo().GetShape());
            size_t n = 1;
            for (const int64_t k : d->sizes.back()) n *= size_t(k);
            d->nothing.emplace_back(n);
        }
        for (size_t i = 0; i < d->network.GetOutputCount(); ++i) d->names_out.emplace_back(d->network.GetOutputNameAllocated(i, a).get());
        if (d->names_out.size() != d->sizes.size() + 1) refuse(std::string("The voice folder is damaged.") + REINSTALL);
        d->forget();
        return std::unique_ptr<HsvcVoice>(new HsvcVoice(std::move(d)));
    }
    catch (const LoadError& e) { return e; }
    catch (const std::exception& e) { return LoadError{std::string("The voice couldn't be started: ") + e.what()}; }
}

Floats HsvcVoice::filters(Floats& content, Floats& prosody, Floats& source) { return d_->run(content, prosody, source); }

Floats HsvcVoice::sing(const Floats& audio, const std::vector<Step>& steps, bool afresh) {
    Impl& d = *d_;
    const int T = d.chunk, before = WORDS_PAST + SPARE, all = before + T + d.ahead;
    if (audio.size() != size_t(all) * 480 || steps.size() != size_t(T)) throw std::runtime_error("wrong amount of sound for this model");
    Floats low;
    d.to16.clear();
    d.to16.push(audio.data(), audio.size(), low);

    // What is sung, how high and how loud
    const int hear = PITCH_PAST + T + d.ahead;
    const Ort::Value salience = d.ask(d.pitch, "salience", low, hear, size_t(hear * 360));
    Heard heard = pitch_from(salience.GetTensorData<float>(), hear);
    std::vector<Loud> now;
    if (afresh) {
        d.forget();
        d.loud.clear();
        for (int i = before - PITCH_PAST; i < before; ++i) d.loud.push_back(loudness(audio, i));
    }
    for (int i = before; i < all; ++i) now.push_back(loudness(audio, i));
    Floats sung(size_t(T) + size_t(d.ahead));
    for (size_t i = 0; i < size_t(T); ++i) if (heard.sure[PITCH_PAST + i] >= 0.3f) sung[i] = heard.hz[PITCH_PAST + i];
    const float gain = d.loudness_follower.next(now, sung);
    const auto louder = [&](Loud& l) { l = {std::clamp(l.all + gain, -100.0f, 0.0f), std::clamp(l.high + gain, -100.0f, 0.0f)}; };
    if (afresh) std::for_each(d.loud.begin(), d.loud.end(), louder);
    std::for_each(now.begin(), now.end(), louder);
    std::vector<Loud> whole = d.loud;
    whole.insert(whole.end(), now.begin(), now.end());
    clean(heard, whole);
    d.loud.assign(whole.end() - PITCH_PAST - d.ahead, whole.end() - d.ahead);

    // How high the new voice should be. For autotune the app has already chosen a note, unless it misheard the octave
    Floats hz(static_cast<size_t>(T)), sure(static_cast<size_t>(T));
    for (size_t i = 0; i < size_t(T); ++i) {
        const Step& s = steps[i];
        const float h = heard.hz[PITCH_PAST + i];
        const bool keep = s.exact && s.hz > 0 && h > 0 && std::abs(std::log2(h / s.hz)) < 0.25f;
        hz[i] = (keep ? s.hz : h) * s.times;
        sure[i] = heard.sure[PITCH_PAST + i];
    }

    // The words come every 20 ms; training saw them about this much late
    const Ort::Value said = d.ask(d.words, "content", low, WORDS_PAST + T + d.ahead, size_t((WORDS_PAST + T) / 2 * WIDE));
    const float* c = said.GetTensorData<float>();
    Floats content(size_t(T * WIDE));
    for (int i = 0; i < T; ++i) {
        const float at = float(WORDS_PAST + i) / 2 - 0.75f, r = at - std::floor(at);
        const float* a = c + int(at) * WIDE;
        for (int k = 0; k < WIDE; ++k) content[size_t(i * WIDE + k)] = a[k] * (1 - r) + a[k + WIDE] * r;
    }

    std::normal_distribution<float> normal;
    Floats noise(size_t(T) * 480);
    for (float& x : noise) x = normal(d.random);
    HsvcSinger::Input in = d.singer.begin(hz, sure, {whole.begin() + PITCH_PAST, whole.begin() + PITCH_PAST + T}, noise);
    return d.singer.finish(d.run(content, in.prosody, in.source).data());
}
