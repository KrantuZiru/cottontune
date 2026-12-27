// Sound devices, real or simulated.
#pragma once
#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

struct Device {
    std::string id, name;   // UTF-8
    int rate = 48000, channels = 2;
    bool operator==(const Device&) const = default;
};

struct Program {            // one that is playing sound now
    std::string id, name;
    bool operator==(const Program&) const = default;
};

// An open device. Closing (destroying) it waits until its callback has finished.
class Stream {
public:
    virtual ~Stream() = default;
    virtual bool alive() const = 0;       // false once Windows has taken the device away
    virtual float delay_ms() const = 0;   // delay this device adds
    int rate = 48000, channels = 2, period = 480;
    std::atomic<int> gaps{0};             // times Windows ran out of sound for it, or lost some of it
};

using InputCallback = std::function<void(const float* interleaved, int frames)>;
using OutputCallback = std::function<void(float* interleaved, int frames)>;

class Backend {
public:
    virtual ~Backend() = default;
    virtual std::vector<Device> devices(bool output) = 0;   // connected devices only; opens nothing
    // `ready` runs before the first callback, with rate, channels and period filled in.
    virtual std::unique_ptr<Stream> open_input(const std::string& id, std::function<void(const Stream&)> ready,
                                               InputCallback, std::string& error) = 0;
    virtual std::unique_ptr<Stream> open_output(const std::string& id, std::function<void(const Stream&)> ready,
                                                OutputCallback, std::string& error) = 0;
    virtual std::vector<Program> programs() = 0;            // without this app
    // What one program plays, wherever it plays it; id "" is every program but this one. Always 48 kHz. Changes
    // nothing about how it sounds. alive() turns false when the program closes.
    virtual std::unique_ptr<Stream> open_program(const std::string& id, std::function<void(const Stream&)> ready,
                                                 InputCallback, std::string& error) = 0;
    virtual bool take_changed() = 0;      // true once after devices were added or removed
    // Calls `service` about every 20 ms until detach(). Never on an audio thread.
    virtual void attach(std::function<void()> service) = 0;
    virtual void detach() = 0;
    virtual double now_ms() = 0;           // a steady clock; called on audio threads
};

std::unique_ptr<Backend> wasapi_backend();
