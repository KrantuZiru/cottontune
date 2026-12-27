// Runs one voice model through ONNX Runtime, on the graphics card.
#pragma once
#include <filesystem>
#include <memory>
#include <variant>
#include <vector>
#include "voice/pth.h"
#include "voice/stage.h"

class VoiceModel : public Converter {
public:
    // chunk_ms is 80, 160 or 320. The folder holds the libraries, ContentVec and the model outlines.
    static std::variant<std::unique_ptr<VoiceModel>, LoadError> open(const VoiceFile&, const std::filesystem::path& voice_folder,
                                                                     int chunk_ms, bool on_card = true);
    ~VoiceModel() override;
    // 1 s of past sound and the new chunk at 16 kHz, with a pitch for every 10 ms (0 = not singing). Returns the
    // chunk in the new voice, with 40 ms before it for joining, at rate(). May throw std::runtime_error.
    std::vector<float> convert(const std::vector<float>& audio_16k, const std::vector<float>& pitch_hz) override;
    // The same with the randomness handed in, for tests
    std::vector<float> convert(const std::vector<float>& audio_16k, const std::vector<float>& pitch_hz,
                               std::vector<float>& noise, std::vector<float>& hiss);
    int rate() const override;
private:
    struct Impl;
    explicit VoiceModel(std::unique_ptr<Impl>);
    std::unique_ptr<Impl> d_;
};

// For VoiceStage::choose: reads the file and starts its model, or says why not
VoiceStage::Loader voice_from(std::filesystem::path pth, std::filesystem::path voice_folder);
