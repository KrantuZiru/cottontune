#include "audio/programs.h"
#include <windows.h>
#include <initguid.h>
#include <audioclient.h>
#include <audiopolicy.h>
#include <mmdeviceapi.h>
#include <tlhelp32.h>
#include <future>
#include <map>
#include <thread>
#include "audio/com.h"

namespace {
// From audioclientactivationparams.h, which this compiler's headers don't have
struct LoopbackParams { int type; DWORD process; int mode; };       // type 1 = process loopback
enum { WITH_CHILDREN = 0, ALL_BUT = 1 };
constexpr wchar_t LOOPBACK_DEVICE[] = L"VAD\\Process_Loopback";
using ActivateAsync = HRESULT(WINAPI*)(LPCWSTR, REFIID, PROPVARIANT*, IActivateAudioInterfaceCompletionHandler*, IActivateAudioInterfaceAsyncOperation**);

// Windows calls this when the sound is ready to open. It may outlive a caller that gave up waiting.
class Ready : public IActivateAudioInterfaceCompletionHandler, public IAgileObject {
public:
    const HANDLE done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs_; }
    ULONG STDMETHODCALLTYPE Release() override { const ULONG n = --refs_; if (!n) delete this; return n; }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
        if (id == __uuidof(IUnknown) || id == __uuidof(IActivateAudioInterfaceCompletionHandler)) *out = static_cast<IActivateAudioInterfaceCompletionHandler*>(this);
        else if (id == __uuidof(IAgileObject)) *out = static_cast<IAgileObject*>(this);
        else { *out = nullptr; return E_NOINTERFACE; }
        AddRef();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE ActivateCompleted(IActivateAudioInterfaceAsyncOperation*) override { SetEvent(done); return S_OK; }
private:
    virtual ~Ready() { CloseHandle(done); }
    std::atomic<ULONG> refs_{1};
};

class ProgramStream : public Stream {
public:
    ProgramStream(DWORD process, std::function<void(const Stream&)> ready, InputCallback in)
        : process_(process), ready_(std::move(ready)), in_(std::move(in)) {
        quit_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        wake_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        auto opened = opened_.get_future();
        thread_ = std::thread([this] { run(); });
        result_ = opened.get();
    }
    ~ProgramStream() override {
        SetEvent(quit_);
        thread_.join();
        CloseHandle(quit_);
        CloseHandle(wake_);
    }
    HRESULT result() const { return result_; }
    bool alive() const override { return alive_.load(); }
    float delay_ms() const override { return 0; }

private:
    HRESULT open() {
        const HMODULE lib = LoadLibraryExW(L"mmdevapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        const auto activate = lib ? reinterpret_cast<ActivateAsync>(reinterpret_cast<void*>(GetProcAddress(lib, "ActivateAudioInterfaceAsync"))) : nullptr;
        if (!activate) return E_NOTIMPL;
        LoopbackParams params{1, process_ ? process_ : GetCurrentProcessId(), process_ ? WITH_CHILDREN : ALL_BUT};
        PROPVARIANT v{};
        v.vt = VT_BLOB;
        v.blob.cbSize = sizeof params;
        v.blob.pBlobData = reinterpret_cast<BYTE*>(&params);
        Com<Ready> ready;
        *ready.put() = new Ready;
        Com<IActivateAudioInterfaceAsyncOperation> op;
        HRESULT hr = activate(LOOPBACK_DEVICE, __uuidof(IAudioClient), &v, ready.get(), op.put()), opened = E_FAIL;
        if (FAILED(hr)) return hr;
        if (WaitForSingleObject(ready->done, 3000) != WAIT_OBJECT_0) return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
        Com<IUnknown> made;
        if (FAILED(hr = op->GetActivateResult(&opened, made.put())) || FAILED(hr = opened)) return hr;
        if (FAILED(hr = made->QueryInterface(__uuidof(IAudioClient), client_.put_void()))) return hr;

        WAVEFORMATEX f{};                          // Windows converts to whatever is asked for
        f.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
        f.nChannels = 2;
        f.nSamplesPerSec = 48000;
        f.wBitsPerSample = 32;
        f.nBlockAlign = 8;
        f.nAvgBytesPerSec = 48000 * 8;
        if (FAILED(hr = client_->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK, 2'000'000, 0, &f, nullptr))) return hr;
        if (FAILED(hr = client_->SetEventHandle(wake_))) return hr;
        if (FAILED(hr = client_->GetService(__uuidof(IAudioCaptureClient), capture_.put_void()))) return hr;
        ready_(*this);
        return client_->Start();
    }
    HRESULT read() {
        for (;;) {
            UINT32 n = 0;
            HRESULT hr = capture_->GetNextPacketSize(&n);
            if (FAILED(hr) || !n) return hr;
            BYTE* b;
            DWORD flags = 0;
            if (FAILED(hr = capture_->GetBuffer(&b, &n, &flags, nullptr, nullptr))) return hr;
            if (!(flags & AUDCLNT_BUFFERFLAGS_SILENT)) in_(reinterpret_cast<const float*>(b), int(n));     // silence is of no use here
            if (FAILED(hr = capture_->ReleaseBuffer(n))) return hr;
        }
    }
    void run() {
        ComThread com;
        HRESULT hr = open();
        alive_ = SUCCEEDED(hr);
        opened_.set_value(hr);
        if (SUCCEEDED(hr)) {
            const HANDLE program = process_ ? OpenProcess(SYNCHRONIZE, FALSE, process_) : nullptr;       // tells when it closes
            const HANDLE all[] = {quit_, wake_, program};
            for (;;) {
                const DWORD w = WaitForMultipleObjects(program ? 3 : 2, all, FALSE, INFINITE);
                if (w == WAIT_OBJECT_0) break;
                if (w != WAIT_OBJECT_0 + 1 || FAILED(read())) { alive_ = false; break; }
            }
            if (program) CloseHandle(program);
            client_->Stop();
        }
        capture_.reset();
        client_.reset();
    }

    DWORD process_;                                // 0 = all but this app
    std::function<void(const Stream&)> ready_;
    InputCallback in_;
    HANDLE quit_, wake_;
    std::promise<HRESULT> opened_;
    HRESULT result_ = E_FAIL;
    std::atomic<bool> alive_{false};
    Com<IAudioClient> client_;
    Com<IAudioCaptureClient> capture_;
    std::thread thread_;
};

struct Process { DWORD parent; std::wstring exe; };
std::map<DWORD, Process> processes() {
    std::map<DWORD, Process> r;
    const HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (s == INVALID_HANDLE_VALUE) return r;
    PROCESSENTRY32W e{};
    e.dwSize = sizeof e;
    for (BOOL ok = Process32FirstW(s, &e); ok; ok = Process32NextW(s, &e)) r[e.th32ProcessID] = {e.th32ParentProcessID, e.szExeFile};
    CloseHandle(s);
    return r;
}
// Browsers and Discord play sound from a helper. The program people know is the first one with the same name.
DWORD whole_program(const std::map<DWORD, Process>& all, DWORD id) {
    for (int i = 0; i < 16; ++i) {
        const auto me = all.find(id);
        if (me == all.end()) break;
        const auto up = all.find(me->second.parent);
        if (up == all.end() || up->first == id || up->second.exe != me->second.exe) break;
        id = up->first;
    }
    return id;
}
std::string program_name(DWORD id, const std::wstring& exe) {
    std::wstring name;
    if (const HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, id)) {
        wchar_t path[1024];
        DWORD n = 1024, none = 0;
        if (QueryFullProcessImageNameW(p, 0, path, &n))
            if (const DWORD size = GetFileVersionInfoSizeW(path, &none)) {
                std::vector<BYTE> info(size);
                struct { WORD language, page; }* lang = nullptr;
                wchar_t* text = nullptr;
                UINT len = 0;
                if (GetFileVersionInfoW(path, 0, size, info.data()) &&
                    VerQueryValueW(info.data(), L"\\VarFileInfo\\Translation", reinterpret_cast<void**>(&lang), &len) && len >= sizeof *lang) {
                    wchar_t key[64];
                    swprintf(key, 64, L"\\StringFileInfo\\%04x%04x\\FileDescription", lang->language, lang->page);
                    if (VerQueryValueW(info.data(), key, reinterpret_cast<void**>(&text), &len) && text && len > 1) name = text;
                }
            }
        CloseHandle(p);
    }
    if (name.find_first_not_of(L' ') == std::wstring::npos) name = exe.substr(0, exe.rfind(L'.'));
    return utf8(name.c_str());
}
}

std::vector<Program> programs_playing() {
    ComThread com;
    std::vector<Program> r;
    Com<IMMDeviceEnumerator> all;
    Com<IMMDeviceCollection> list;
    UINT outputs = 0;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), all.put_void())) ||
        FAILED(all->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, list.put())) || FAILED(list->GetCount(&outputs))) return r;
    const auto running = processes();
    for (UINT i = 0; i < outputs; ++i) {
        Com<IMMDevice> d;
        Com<IAudioSessionManager2> manager;
        Com<IAudioSessionEnumerator> sessions;
        int n = 0;
        if (FAILED(list->Item(i, d.put())) || FAILED(d->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, manager.put_void())) ||
            FAILED(manager->GetSessionEnumerator(sessions.put())) || FAILED(sessions->GetCount(&n))) continue;
        for (int k = 0; k < n; ++k) {
            Com<IAudioSessionControl> c;
            Com<IAudioSessionControl2> c2;
            AudioSessionState state;
            DWORD id = 0;
            if (FAILED(sessions->GetSession(k, c.put())) || FAILED(c->GetState(&state)) || state != AudioSessionStateActive ||
                FAILED(c->QueryInterface(__uuidof(IAudioSessionControl2), c2.put_void())) || c2->IsSystemSoundsSession() == S_OK ||
                FAILED(c2->GetProcessId(&id)) || !id || id == GetCurrentProcessId() || !running.contains(id)) continue;
            id = whole_program(running, id);
            const std::string key = std::to_string(id);
            if (std::none_of(r.begin(), r.end(), [&](auto& p) { return p.id == key; })) r.push_back({key, program_name(id, running.at(id).exe)});
        }
    }
    return r;
}

std::unique_ptr<Stream> open_program_sound(const std::string& id, std::function<void(const Stream&)> ready, InputCallback in, std::string& error) {
    auto s = std::make_unique<ProgramStream>(DWORD(std::strtoul(id.c_str(), nullptr, 10)), std::move(ready), std::move(in));
    if (SUCCEEDED(s->result())) return s;
    error = s->result() == E_NOTIMPL ? "this needs a newer Windows" : audio_error(s->result());
    return nullptr;
}
