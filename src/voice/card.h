// ONNX Runtime and the graphics card, for every kind of voice.
#pragma once
#include <windows.h>
#include <d3d12.h>
#define ORT_API_MANUAL_INIT
#include "onnxruntime_cxx_api.h"
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include "voice/pth.h"

inline const char* const REINSTALL = " Put the app's voice folder back next to Cottontune.exe.";
[[noreturn]] void refuse(std::string why);                 // throws a LoadError

template <class T> struct Com {            // releases a Windows object when done with it
    T* p = nullptr;
    Com() = default;
    Com(const Com&) = delete;
    Com& operator=(const Com&) = delete;
    ~Com() { if (p) p->Release(); }
    void** out() { return reinterpret_cast<void**>(&p); }
};

class Card {
public:
    Card(const std::filesystem::path& voice_folder, bool use_it);           // without it everything runs on the processor
    Ort::Env& env() const;
    Ort::SessionOptions options() const;
private:
    bool on_;
    Com<ID3D12Device> device_;
    Com<ID3D12CommandQueue> queue_;
    Com<IUnknown> dml_;
};

// The numbers an outline asks for, by its names. The first line of `list` says how such a voice is built
std::map<std::string, Tensor> numbers_for(const std::filesystem::path& list, const VoiceFile&);
// Starts an outline with them. They must outlive the session
Ort::Session start(const Card&, const std::filesystem::path& outline, std::map<std::string, Tensor>& numbers);
