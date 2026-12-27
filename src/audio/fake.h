// Simulated devices for tests. Time only moves inside run(), much faster than real time.
#pragma once
#include <map>
#include "audio/backend.h"

class FakeBackend : public Backend {
public:
    FakeBackend();
    ~FakeBackend() override;
    void add(Device, bool output, double clock_ppm = 0, int period = 480);
    void remove(const std::string& id);
    void reset(const std::string& id);                       // like sleep/wake or a changed Windows setting
    void feed(const std::string& id, std::vector<float> mono);  // repeats
    std::vector<float> heard(const std::string& id);         // stereo, the last 30 s; clears it
    int times_opened(const std::string& id);
    void refuse(const std::string& id, bool on);             // opening fails
    void stall(const std::string& id, double ms);            // goes quiet, then hands over the backlog at once
    void gap(const std::string& id, int times);              // Windows reports missing sound
    void blank_lists(int times);                             // the next few device lists come back empty
    void add_program(Program, std::vector<float> mono);      // plays it over and over; empty for silence
    void close_program(const std::string& id);
    void run(double seconds);

    std::vector<Device> devices(bool output) override;
    std::unique_ptr<Stream> open_input(const std::string&, std::function<void(const Stream&)>, InputCallback, std::string&) override;
    std::unique_ptr<Stream> open_output(const std::string&, std::function<void(const Stream&)>, OutputCallback, std::string&) override;
    std::vector<Program> programs() override;
    std::unique_ptr<Stream> open_program(const std::string&, std::function<void(const Stream&)>, InputCallback, std::string&) override;
    bool take_changed() override;
    void attach(std::function<void()>) override;
    void detach() override;
    double now_ms() override;
private:
    struct Dev; struct FakeStream;
    std::unique_ptr<Stream> open(const std::string&, bool, std::function<void(const Stream&)>, InputCallback, OutputCallback, std::string&);
    std::map<std::string, std::shared_ptr<Dev>> devs_;
    std::vector<std::string> order_;
    std::vector<Program> programs_;
    std::vector<FakeStream*> streams_;
    std::function<void()> service_;
    double now_ = 0, next_service_ = 0;
    bool changed_ = false;
    int blank_ = 0;
};
