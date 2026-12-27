// Runs one HSVC voice. It remembers what it sang, so its chunks need no joining.
#pragma once
#include <filesystem>
#include <memory>
#include <variant>
#include <vector>
#include "voice/pth.h"
#include "voice/stage.h"

class HsvcVoice : public Converter {
public:
    static std::variant<std::unique_ptr<HsvcVoice>, LoadError> open(const VoiceFile&, const std::filesystem::path& voice_folder,
                                                                    int chunk_ms, bool hears_further, bool on_card = true);
    ~HsvcVoice() override;
    std::optional<Flow> flow() const override;
    std::vector<float> sing(const std::vector<float>& audio_48k, const std::vector<Step>&, bool afresh) override;
    int rate() const override { return 48000; }
    std::vector<float> convert(const std::vector<float>&, const std::vector<float>&) override;     // not for this kind
    // The network alone, for tests: [steps][768], and what HsvcSinger::begin gives
    std::vector<float> filters(std::vector<float>& content, std::vector<float>& prosody, std::vector<float>& source);
private:
    struct Impl;
    explicit HsvcVoice(std::unique_ptr<Impl>);
    std::unique_ptr<Impl> d_;
};
