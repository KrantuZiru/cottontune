#include "voice/model.h"
#include "voice/card.h"
#include "voice/hsvc.h"
#include <algorithm>
#include <cmath>
#include <random>
#include <stdexcept>

namespace {
namespace fs = std::filesystem;
using Floats = std::vector<float>;
constexpr int PAST = 100, EXTRA = 4;       // 10 ms steps, as in tools/make_templates.py
int64_t coarse(float hz) {                 // the pitch steps the model was trained with
    if (hz <= 0) return 1;
    const auto mel = [](double x) { return 1127 * std::log1p(x / 700); };
    return std::llround(std::clamp((mel(hz) - mel(50)) * 254 / (mel(1100) - mel(50)) + 1, 1.0, 255.0));
}
}

struct VoiceModel::Impl {
    int rate, steps, chunk, width;         // width: numbers per step that ContentVec hands over
    bool uses_pitch;
    std::map<std::string, Tensor> weights; // ONNX Runtime reads these in place, so they outlive the sessions
    Floats speaker;
    std::unique_ptr<Card> card;
    Ort::MemoryInfo memory = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
    Ort::Session listener{nullptr}, singer{nullptr};
    std::mt19937 random{std::random_device{}()};

    Ort::Value floats(Floats& v, std::initializer_list<int64_t> shape) { return Ort::Value::CreateTensor<float>(memory, v.data(), v.size(), shape.begin(), shape.size()); }
};

VoiceModel::VoiceModel(std::unique_ptr<Impl> d) : d_(std::move(d)) {}
VoiceModel::~VoiceModel() = default;
int VoiceModel::rate() const { return d_->rate; }

std::variant<std::unique_ptr<VoiceModel>, LoadError> VoiceModel::open(const VoiceFile& f, const fs::path& folder, int chunk_ms, bool on_card) {
    try {
        if (!fs::is_directory(folder)) refuse(std::string("The voice folder is missing.") + REINSTALL);
        const std::string kind = "v" + std::to_string(f.version), name = kind + "_" + std::to_string(f.rate) + (f.uses_pitch ? "_pitch" : "_plain");
        const std::string end = "_" + std::to_string(chunk_ms) + ".onnx";
        auto card = std::make_unique<Card>(folder, on_card);             // first: it loads ONNX Runtime, which the rest needs
        auto d = std::make_unique<Impl>();
        d->card = std::move(card);
        d->rate = f.rate;
        d->chunk = chunk_ms / 10;
        d->steps = PAST + d->chunk;
        d->width = f.version == 1 ? 256 : 768;
        d->uses_pitch = f.uses_pitch;
        if (!fs::exists(folder / (name + ".txt")) && fs::exists(folder / "v2_40000_pitch.txt"))
            refuse("This voice makes sound at " + std::to_string(f.rate) + " Hz, which this app has no model for (version " + std::to_string(f.version) + ").");
        d->weights = numbers_for(folder / (name + ".txt"), f);
        const auto g = f.weights.find("emb_g.weight");
        if (g == f.weights.end() || g->second.shape.size() != 2 || g->second.shape[1] != 256 || g->second.data.size() < 256) refuse("Part of this voice is missing (emb_g.weight). The file may be damaged.");
        d->speaker.assign(g->second.data.begin(), g->second.data.begin() + 256);
        std::map<std::string, Tensor> none;
        d->listener = start(*d->card, folder / ("listen_" + kind + end), none);
        d->singer = start(*d->card, folder / (name + end), d->weights);
        return std::unique_ptr<VoiceModel>(new VoiceModel(std::move(d)));
    }
    catch (const LoadError& e) { return e; }
    catch (const std::exception& e) { return LoadError{std::string("The voice couldn't be started: ") + e.what()}; }
}

Floats VoiceModel::convert(const Floats& audio, const Floats& hz) {
    std::normal_distribution<float> normal;
    Floats noise(size_t(192 * d_->steps)), hiss(size_t((d_->chunk + EXTRA) * d_->rate / 100));
    for (float& x : noise) x = normal(d_->random);
    for (float& x : hiss) x = normal(d_->random);
    return convert(audio, hz, noise, hiss);
}

Floats VoiceModel::convert(const Floats& audio, const Floats& hz, Floats& noise, Floats& hiss) {
    Impl& d = *d_;
    const int T = d.steps;
    if (audio.size() != size_t(T) * 160 || hz.size() != size_t(T) || noise.size() != size_t(T) * 192 || hiss.size() != size_t((d.chunk + EXTRA) * d.rate / 100))
        throw std::runtime_error("wrong amount of sound for this model");
    Floats heard = audio, pitchf = hz;
    heard.resize(heard.size() + 80);
    const char *in1[] = {"audio"}, *out1[] = {"phone"}, *out2[] = {"audio"};
    Ort::Value a = d.floats(heard, {1, int64_t(heard.size())});
    const auto h = d.listener.Run(Ort::RunOptions{nullptr}, in1, &a, 1, out1, 1);
    if (h[0].GetTensorTypeAndShapeInfo().GetElementCount() != size_t(T / 2 * d.width)) throw std::runtime_error("ContentVec gave an unexpected answer");
    const float* p = h[0].GetTensorData<float>();
    Floats phone(size_t(T * d.width));
    for (int i = 0; i < T; ++i) std::copy_n(p + i / 2 * d.width, d.width, &phone[size_t(i * d.width)]);
    std::vector<int64_t> pitch(hz.size());
    std::transform(hz.begin(), hz.end(), pitch.begin(), coarse);

    std::vector<const char*> names = {"phone", "noise", "speaker"};
    std::vector<Ort::Value> in;
    in.push_back(d.floats(phone, {1, T, d.width}));
    in.push_back(d.floats(noise, {1, 192, T}));
    in.push_back(d.floats(d.speaker, {1, 256, 1}));
    if (d.uses_pitch) {
        names.insert(names.end(), {"pitch", "pitchf", "hiss"});
        const int64_t shape[] = {1, T};
        in.push_back(Ort::Value::CreateTensor<int64_t>(d.memory, pitch.data(), pitch.size(), shape, 2));
        in.push_back(d.floats(pitchf, {1, T}));
        in.push_back(d.floats(hiss, {1, int64_t(hiss.size()), 1}));
    }
    const auto y = d.singer.Run(Ort::RunOptions{nullptr}, names.data(), in.data(), in.size(), out2, 1);
    const float* s = y[0].GetTensorData<float>();
    return Floats(s, s + y[0].GetTensorTypeAndShapeInfo().GetElementCount());
}

VoiceStage::Loader voice_from(fs::path pth, fs::path folder) {
    return [pth = std::move(pth), folder = std::move(folder)](VoiceStage::Cut cut) -> std::unique_ptr<Converter> {
        const auto check = [](auto& made) { if (const auto* e = std::get_if<LoadError>(&made)) throw std::runtime_error(e->text); };
        auto file = read_pth(pth);
        check(file);
        const VoiceFile& f = std::get<VoiceFile>(file);
        if (f.hsvc) {
            auto voice = HsvcVoice::open(f, folder, cut.chunk_ms, cut.ahead_ms > 0);
            check(voice);
            return std::move(std::get<0>(voice));
        }
        auto voice = VoiceModel::open(f, folder, cut.model_ms);
        check(voice);
        return std::move(std::get<0>(voice));
    };
}
