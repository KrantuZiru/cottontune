// Adds what HSVC voices need, in the background: fetches the public files, checks them, and has the parts made from them.
#pragma once
#include <atomic>
#include <mutex>
#include <thread>
#include "voice/hsvc_parts.h"

struct PublicFile { std::string name, part, url, sha256; uint64_t size = 0; };
std::string sha256(const std::filesystem::path&);                // "" = can't be read

class PartAdder {
public:
    // Adds the rest of the file to what is there already. so_far(bytes there now) = false: stop. Throws a LoadError
    using Fetch = std::function<void(const PublicFile&, const std::filesystem::path& to, const std::function<bool(uint64_t)>& so_far)>;
    struct Source { Fetch fetch; std::vector<PublicFile> files; int pause_ms = 2000; };           // between tries

    PartAdder(std::filesystem::path voice_folder, Source);
    ~PartAdder() { stop(); if (thread_.joinable()) thread_.join(); }
    PartAdder(const PartAdder&) = delete;
    PartAdder& operator=(const PartAdder&) = delete;

    void start();                                               // or carries on, after a stop or a problem
    void stop() { stop_ = true; }                               // keeps what has been fetched
    bool busy() const { return busy_; }
    std::string text() const;                                   // how far it is
    std::string error() const { std::lock_guard g(lock_); return error_; }

private:
    void run();
    void fetch(const PublicFile&, const std::filesystem::path& to);

    std::filesystem::path folder_;
    Source source_;
    std::thread thread_;
    std::atomic<bool> stop_{false}, busy_{false}, building_{false};
    std::atomic<uint64_t> done_{0}, all_{0};
    mutable std::mutex lock_;
    std::string error_;
};

PartAdder::Source the_internet();                               // Hugging Face, where HSVC itself gets them from
