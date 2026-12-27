#include "voice/card.h"
#include <dxgi1_4.h>
#include "dml_provider_factory.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <mutex>

namespace {
namespace fs = std::filesystem;
constexpr GUID DML_DEVICE_ID = {0x6dbd6437, 0x96fd, 0x423f, {0xa9, 0x8c, 0xae, 0x5e, 0x7c, 0x2a, 0x57, 0x3f}};
template <class F> F function(HMODULE lib, const char* name) { return reinterpret_cast<F>(reinterpret_cast<void*>(GetProcAddress(lib, name))); }

// ONNX Runtime and DirectML, from the voice folder only. Loaded when the first voice is, and kept.
struct Libraries {
    HMODULE dml = nullptr, ort = nullptr;
    std::unique_ptr<Ort::Env> env;
};
Libraries& libraries(const fs::path& folder) {
    static std::mutex lock;
    static Libraries l;
    std::lock_guard g(lock);
    if (l.env) return l;
    const auto load = [&](const wchar_t* name) {
        const fs::path p = fs::absolute(folder) / name;
        const UINT old = SetErrorMode(SEM_FAILCRITICALERRORS);
        const HMODULE m = LoadLibraryExW(p.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        SetErrorMode(old);
        if (!m) refuse("The voice folder is missing or damaged: " + p.filename().string() + " didn't load." + REINSTALL);
        return m;
    };
    l.dml = load(L"DirectML.dll");         // first, so that ONNX Runtime finds this one and not Windows' older one
    l.ort = load(L"onnxruntime.dll");
    const auto base = function<const OrtApiBase*(ORT_API_CALL*)()>(l.ort, "OrtGetApiBase");
    const OrtApi* api = base ? base()->GetApi(ORT_API_VERSION) : nullptr;
    if (!api) refuse(std::string("The voice folder holds another version of onnxruntime.dll.") + REINSTALL);
    Ort::InitApi(api);
    auto env = std::make_unique<Ort::Env>(ORT_LOGGING_LEVEL_FATAL, "voice");
    env->DisableTelemetryEvents();
    l.env = std::move(env);
    return l;
}

// Conv weights are stored as a direction and a length per row, which training needs and singing doesn't
Tensor joined(const Tensor& g, const Tensor& v) {
    Tensor r = v;
    const size_t rows = v.shape.empty() ? 0 : size_t(v.shape[0]);
    if (!rows || g.data.size() != rows || v.data.size() % rows) refuse("This voice file is damaged: its weights don't fit together.");
    const size_t n = v.data.size() / rows;
    for (size_t i = 0; i < rows; ++i) {
        double sum = 0;
        for (size_t k = 0; k < n; ++k) sum += double(v.data[i * n + k]) * v.data[i * n + k];
        const float s = sum > 0 ? float(g.data[i] / std::sqrt(sum)) : 0;
        for (size_t k = 0; k < n; ++k) r.data[i * n + k] *= s;
    }
    return r;
}
}

void refuse(std::string s) { throw LoadError{std::move(s)}; }

Card::Card(const fs::path& folder, bool use_it) : on_(use_it) {
    const Libraries& l = libraries(folder);
    if (!on_) return;
    const auto failed = [](const char* what) { refuse(std::string("Your graphics card couldn't start the voice changer (") + what + "). A newer graphics driver may help."); };
    const HMODULE dxgi = LoadLibraryExW(L"dxgi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32), d3d = LoadLibraryExW(L"d3d12.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    const auto make_factory = dxgi ? function<HRESULT(WINAPI*)(REFIID, void**)>(dxgi, "CreateDXGIFactory1") : nullptr;
    const auto make_device = d3d ? function<PFN_D3D12_CREATE_DEVICE>(d3d, "D3D12CreateDevice") : nullptr;
    const auto make_dml = function<HRESULT(WINAPI*)(ID3D12Device*, DML_CREATE_DEVICE_FLAGS, REFIID, void**)>(l.dml, "DMLCreateDevice");
    if (!make_factory || !make_device || !make_dml) failed("DirectX 12 is missing");
    Com<IDXGIFactory1> factory;
    if (FAILED(make_factory(__uuidof(IDXGIFactory1), factory.out()))) failed("no graphics card found");
    size_t most = 0;
    for (UINT i = 0;; ++i) {           // the card with the most memory of its own
        Com<IDXGIAdapter1> a;
        DXGI_ADAPTER_DESC1 d{};
        if (factory.p->EnumAdapters1(i, &a.p) != S_OK) break;
        a.p->GetDesc1(&d);
        if (d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE || d.DedicatedVideoMemory <= most) continue;
        Com<ID3D12Device> tried;
        if (FAILED(make_device(a.p, D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), tried.out()))) continue;
        std::swap(tried.p, device_.p);
        most = d.DedicatedVideoMemory;
    }
    if (!device_.p) failed("no suitable graphics card found");
    D3D12_COMMAND_QUEUE_DESC q{};
    q.Type = D3D12_COMMAND_LIST_TYPE_COMPUTE;
    q.Priority = D3D12_COMMAND_QUEUE_PRIORITY_HIGH;    // a game draws at normal priority; sound can't wait for it
    if (FAILED(device_.p->CreateCommandQueue(&q, __uuidof(ID3D12CommandQueue), queue_.out()))) failed("no queue");
    if (FAILED(make_dml(device_.p, DML_CREATE_DEVICE_FLAG_NONE, DML_DEVICE_ID, dml_.out()))) failed("DirectML didn't start");
}

Ort::Env& Card::env() const { return *libraries({}).env; }

Ort::SessionOptions Card::options() const {
    Ort::SessionOptions o;
    o.AddConfigEntry("session.intra_op.allow_spinning", "0");
    o.SetIntraOpNumThreads(on_ ? 1 : 4);
    if (!on_) return o;
    const OrtDmlApi* api = nullptr;
    Ort::ThrowOnError(Ort::GetApi().GetExecutionProviderApi("DML", ORT_API_VERSION, reinterpret_cast<const void**>(&api)));
    o.DisableMemPattern();
    o.SetExecutionMode(ORT_SEQUENTIAL);
    Ort::ThrowOnError(api->SessionOptionsAppendExecutionProvider_DML1(o, reinterpret_cast<IDMLDevice*>(dml_.p), queue_.p));
    return o;
}

std::map<std::string, Tensor> numbers_for(const fs::path& list, const VoiceFile& f) {
    std::map<std::string, Tensor> weights;
    std::ifstream in(list);
    std::string line;
    if (!std::getline(in, line)) {
        refuse(std::string("The voice folder is missing or damaged: ") + list.filename().string() + " isn't there." + REINSTALL);
    }
    if (line != f.build) refuse("This voice's model is built differently from the usual ones, so this app can't use it.");
    const auto part = [&](const std::string& n) { const auto i = f.weights.find(n); return i == f.weights.end() ? nullptr : &i->second; };
    while (std::getline(in, line)) {
        const size_t space = line.find(' ');
        const std::string name = line.substr(0, space), key = name.substr(2);          // without the outline's "n."
        Tensor t;
        if (const Tensor* whole = part(key)) t = *whole;
        else {
            const std::string base = key.substr(0, key.rfind('.')) + ".parametrizations.weight.original";
            const Tensor *g = part(key + "_g"), *v = part(key + "_v");
            if (!g || !v) { g = part(base + "0"); v = part(base + "1"); }
            if (!g || !v) refuse("Part of this voice is missing (" + key + "). The file may be damaged.");
            t = joined(*g, *v);
        }
        std::string shape;
        for (int64_t n : t.shape) shape += (shape.empty() ? "" : ",") + std::to_string(n);
        if (shape != line.substr(space + 1)) refuse("This voice's model is built differently from the usual ones, so this app can't use it.");
        if (!std::all_of(t.data.begin(), t.data.end(), [](float x) { return std::isfinite(x); })) refuse("This voice file is damaged: some of its numbers are broken.");
        weights[name] = std::move(t);
    }
    return weights;
}

Ort::Session start(const Card& card, const fs::path& outline, std::map<std::string, Tensor>& numbers) {
    static const auto memory = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
    Ort::SessionOptions o = card.options();
    std::vector<std::string> names;
    std::vector<Ort::Value> values;
    for (auto& [n, t] : numbers) {
        names.push_back(n);
        values.push_back(Ort::Value::CreateTensor<float>(memory, t.data.data(), t.data.size(), t.shape.data(), t.shape.size()));
    }
    if (!names.empty()) o.AddExternalInitializers(names, values);
    return Ort::Session(card.env(), outline.c_str(), o);
}
