#include "audio/fake.h"
#include <algorithm>
#include <random>
#include <utility>

struct FakeBackend::Dev {
    Device info;
    bool output;
    double ppm;
    int period;
    bool refuse = false;
    int opened = 0;
    std::vector<float> feed, heard;
    size_t at = 0;
};

struct FakeBackend::FakeStream : Stream {
    FakeBackend* owner;
    std::shared_ptr<Dev> dev;
    InputCallback in;
    OutputCallback out;
    bool ok = true;
    double due = 0;        // steady clock, ms
    double late = 0;       // jitter on top
    std::minstd_rand rng{7};
    std::vector<float> buf;
    bool alive() const override { return ok; }
    float delay_ms() const override { return float(period * 1000.0 / rate) * (dev->output ? 2 : 1); }
    ~FakeStream() override { std::erase(owner->streams_, this); }
    double when() const { return due + late; }
    void fire() {
        buf.assign(size_t(period * channels), 0.0f);
        if (dev->output) {
            out(buf.data(), period);
            for (int i = 0; i < period; ++i) {
                dev->heard.push_back(buf[size_t(i * channels)]);
                dev->heard.push_back(buf[size_t(i * channels + (channels > 1))]);
            }
            const size_t keep = size_t(rate) * 60;
            if (dev->heard.size() > 2 * keep) dev->heard.erase(dev->heard.begin(), dev->heard.end() - long(keep));
        } else {
            for (int i = 0; i < period; ++i) {
                const float s = dev->feed.empty() ? 0.0f : dev->feed[dev->at++ % dev->feed.size()];
                for (int c = 0; c < channels; ++c) buf[size_t(i * channels + c)] = s;
            }
            in(buf.data(), period);
        }
        due += period * 1000.0 / (rate * (1 + dev->ppm * 1e-6));
        late = double(rng() % 1500) / 1000;   // up to 1.5 ms late, like a busy PC
    }
};

FakeBackend::FakeBackend() = default;
FakeBackend::~FakeBackend() = default;

void FakeBackend::add(Device d, bool output, double ppm, int period) {
    auto dev = std::make_shared<Dev>();
    dev->info = d; dev->output = output; dev->ppm = ppm; dev->period = period;
    if (auto it = devs_.find(d.id); it != devs_.end()) dev->feed = it->second->feed;
    if (std::find(order_.begin(), order_.end(), d.id) == order_.end()) order_.push_back(d.id);
    devs_[d.id] = dev;
    changed_ = true;
}
void FakeBackend::remove(const std::string& id) {
    reset(id);
    std::erase(order_, id);
    changed_ = true;
}
void FakeBackend::reset(const std::string& id) { for (auto* s : streams_) if (s->dev->info.id == id) s->ok = false; }
void FakeBackend::feed(const std::string& id, std::vector<float> v) { devs_.at(id)->feed = std::move(v); devs_.at(id)->at = 0; }
std::vector<float> FakeBackend::heard(const std::string& id) { return std::exchange(devs_.at(id)->heard, {}); }
int FakeBackend::times_opened(const std::string& id) { return devs_.at(id)->opened; }
void FakeBackend::refuse(const std::string& id, bool on) { devs_.at(id)->refuse = on; }

void FakeBackend::stall(const std::string& id, double ms) { for (auto* s : streams_) if (s->dev->info.id == id) s->late += ms; }
void FakeBackend::gap(const std::string& id, int times) { for (auto* s : streams_) if (s->dev->info.id == id) s->gaps += times; }
void FakeBackend::blank_lists(int times) { blank_ = times; }

void FakeBackend::run(double seconds) {
    const double end = now_ + seconds * 1000;
    for (;;) {
        FakeStream* first = nullptr;
        for (auto* s : streams_) if (s->ok && (!first || s->when() < first->when())) first = s;
        if (service_ && (!first || next_service_ <= first->when())) {
            if (next_service_ > end) break;
            now_ = std::max(now_, next_service_);
            next_service_ += 20;
            service_();
        } else if (first) {
            if (first->when() > end) break;
            now_ = std::max(now_, first->when());
            first->fire();
        } else break;
    }
    now_ = end;
}

std::vector<Device> FakeBackend::devices(bool output) {
    std::vector<Device> r;
    if (blank_ > 0) { --blank_; return r; }
    for (auto& id : order_) if (devs_[id]->output == output) r.push_back(devs_[id]->info);
    return r;
}

std::unique_ptr<Stream> FakeBackend::open(const std::string& id, bool output, std::function<void(const Stream&)> ready,
                                          InputCallback in, OutputCallback out, std::string& error) {
    if (std::find(order_.begin(), order_.end(), id) == order_.end()) { error = "not connected"; return nullptr; }
    auto dev = devs_.at(id);
    if (dev->refuse || dev->output != output) { error = "refused"; return nullptr; }
    auto s = std::make_unique<FakeStream>();
    s->owner = this; s->dev = dev; s->in = std::move(in); s->out = std::move(out);
    s->rate = dev->info.rate; s->channels = dev->info.channels; s->period = dev->period;
    s->due = now_ + s->period * 1000.0 / s->rate;
    ++dev->opened;
    ready(*s);
    streams_.push_back(s.get());
    return s;
}
std::unique_ptr<Stream> FakeBackend::open_input(const std::string& id, std::function<void(const Stream&)> r, InputCallback cb, std::string& e) {
    return open(id, false, std::move(r), std::move(cb), {}, e);
}
std::unique_ptr<Stream> FakeBackend::open_output(const std::string& id, std::function<void(const Stream&)> r, OutputCallback cb, std::string& e) {
    return open(id, true, std::move(r), {}, std::move(cb), e);
}
void FakeBackend::add_program(Program p, std::vector<float> v) {
    auto dev = std::make_shared<Dev>();
    dev->info = {"program " + p.id, p.name, 48000, 2};
    dev->output = false; dev->ppm = 0; dev->period = 480; dev->feed = std::move(v);
    devs_[dev->info.id] = dev;
    if (!p.id.empty()) programs_.push_back(std::move(p));
}
void FakeBackend::close_program(const std::string& id) {
    reset("program " + id);
    std::erase_if(programs_, [&](auto& p) { return p.id == id; });
}
std::vector<Program> FakeBackend::programs() { return programs_; }
std::unique_ptr<Stream> FakeBackend::open_program(const std::string& id, std::function<void(const Stream&)> r, InputCallback cb, std::string& e) {
    const std::string dev = "program " + id;
    if (!devs_.contains(dev)) { e = "not running"; return nullptr; }
    order_.push_back(dev);                                   // only while opening: it is not a device
    auto s = open(dev, false, std::move(r), std::move(cb), {}, e);
    order_.pop_back();
    return s;
}
bool FakeBackend::take_changed() { return std::exchange(changed_, false); }
void FakeBackend::attach(std::function<void()> s) { service_ = std::move(s); next_service_ = now_; }
void FakeBackend::detach() { service_ = nullptr; }
double FakeBackend::now_ms() { return now_; }
