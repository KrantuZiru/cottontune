// Real devices through WASAPI shared mode. Never touches defaults, volumes or other programs' sound.
#include <windows.h>
#include <initguid.h>
#include <audioclient.h>
#include <avrt.h>
#include <functiondiscoverykeys_devpkey.h>
#include <ksmedia.h>
#include <mmdeviceapi.h>
#include <atomic>
#include <future>
#include <mutex>
#include <thread>
#include "audio/backend.h"
#include "audio/com.h"
#include "audio/cushion.h"
#include "audio/programs.h"

std::string audio_error(HRESULT hr) {
    switch (hr) {
        case AUDCLNT_E_DEVICE_IN_USE: return "another program has taken it for itself";
        case AUDCLNT_E_DEVICE_INVALIDATED: return "it was unplugged";
        case AUDCLNT_E_UNSUPPORTED_FORMAT: return "its sound format is not supported";
        case AUDCLNT_E_SERVICE_NOT_RUNNING: return "the Windows audio service is not running";
        case E_ACCESSDENIED: return "Windows is blocking it (check Settings > Privacy > Microphone)";
    }
    char t[64];
    std::snprintf(t, sizeof t, "Windows error 0x%08lX", static_cast<unsigned long>(hr));
    return t;
}

namespace {
std::wstring wide(const std::string& s) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(size_t(n), 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}
bool is_float(const WAVEFORMATEX* f) {
    if (f->wBitsPerSample != 32) return false;
    if (f->wFormatTag == WAVE_FORMAT_IEEE_FLOAT) return true;
    return f->wFormatTag == WAVE_FORMAT_EXTENSIBLE &&
           IsEqualGUID(reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(f)->SubFormat, KSDATAFORMAT_SUBTYPE_IEEE_FLOAT);
}

class WasapiStream : public Stream {
public:
    WasapiStream(std::string id, bool output, std::function<void(const Stream&)> ready, InputCallback in, OutputCallback out)
        : id_(std::move(id)), output_(output), ready_(std::move(ready)), in_(std::move(in)), out_(std::move(out)) {
        quit_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        wake_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        auto opened = opened_.get_future();
        thread_ = std::thread([this] { run(); });
        result_ = opened.get();
    }
    ~WasapiStream() override {
        SetEvent(quit_);
        thread_.join();
        CloseHandle(quit_);
        CloseHandle(wake_);
    }
    HRESULT result() const { return result_; }
    bool alive() const override { return alive_.load(); }
    float delay_ms() const override { return delay_.load(); }

private:
    HRESULT open(IMMDevice* dev) {
        HRESULT hr = dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, client_.put_void());
        if (FAILED(hr)) return hr;
        WAVEFORMATEX* f = nullptr;
        if (FAILED(hr = client_->GetMixFormat(&f))) return hr;
        std::unique_ptr<WAVEFORMATEX, decltype(&CoTaskMemFree)> free_format(f, CoTaskMemFree);
        if (!is_float(f)) return AUDCLNT_E_UNSUPPORTED_FORMAT;
        rate = int(f->nSamplesPerSec);
        channels = f->nChannels;

        // A short period if the device offers one (Windows 10 and later), else the normal one. The smallest for a
        // mic. An output needs room for its cushion.
        bool small = false;
        Com<IAudioClient3> c3;
        if (SUCCEEDED(client_->QueryInterface(__uuidof(IAudioClient3), c3.put_void()))) {
            UINT32 normal = 0, unit = 0, least = 0, most = 0;
            if (SUCCEEDED(c3->GetSharedModeEnginePeriod(f, &normal, &unit, &least, &most)) &&
                (!output_ || (least = UINT32(pick_period(int(least), int(unit), int(most), rate)))) &&
                SUCCEEDED(c3->InitializeSharedAudioStream(AUDCLNT_STREAMFLAGS_EVENTCALLBACK, least, f, nullptr))) {
                period = int(least);
                small = true;
            }
        }
        if (!small) {
            c3.reset();   // a client that failed to initialise cannot be reused
            if (FAILED(hr = dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, client_.put_void()))) return hr;
            if (FAILED(hr = client_->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, 0, 0, f, nullptr))) return hr;
            REFERENCE_TIME p = 0, m = 0;
            if (FAILED(hr = client_->GetDevicePeriod(&p, &m))) return hr;
            period = int(double(p) * rate / 1e7 + 0.5);
        }
        if (FAILED(hr = client_->GetBufferSize(&size_))) return hr;
        if (FAILED(hr = client_->SetEventHandle(wake_))) return hr;
        hr = output_ ? client_->GetService(__uuidof(IAudioRenderClient), render_.put_void())
                     : client_->GetService(__uuidof(IAudioCaptureClient), capture_.put_void());
        if (FAILED(hr)) return hr;
        cushion_ = Cushion(period, rate, int(size_));
        delay_ = float(output_ ? cushion_.hold() : period) * 1000 / float(rate);
        ready_(*this);
        if (output_) {                            // start with silence so the first period is on time
            BYTE* b;
            if (FAILED(hr = render_->GetBuffer(UINT32(cushion_.hold()), &b))) return hr;
            if (FAILED(hr = render_->ReleaseBuffer(UINT32(cushion_.hold()), AUDCLNT_BUFFERFLAGS_SILENT))) return hr;
        }
        return client_->Start();
    }

    HRESULT write() {
        UINT32 waiting = 0;
        HRESULT hr = client_->GetCurrentPadding(&waiting);
        if (FAILED(hr)) return hr;
        const UINT32 n = UINT32(cushion_.refill(int(waiting)));
        if (cushion_.ran_out() != gaps) {         // nothing was left: a gap, or as good as one
            gaps = cushion_.ran_out();
            delay_ = float(cushion_.hold()) * 1000 / float(rate);
        }
        if (!n) return hr;
        BYTE* b;
        if (FAILED(hr = render_->GetBuffer(n, &b))) return hr;
        out_(reinterpret_cast<float*>(b), int(n));
        return render_->ReleaseBuffer(n, 0);
    }
    HRESULT read() {
        for (;;) {
            UINT32 n = 0;
            HRESULT hr = capture_->GetNextPacketSize(&n);
            if (FAILED(hr) || !n) return hr;
            BYTE* b;
            DWORD flags = 0;
            if (FAILED(hr = capture_->GetBuffer(&b, &n, &flags, nullptr, nullptr))) return hr;
            if ((flags & AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY) && heard_) ++gaps;      // some sound was lost
            heard_ = true;                        // the very first packet is always marked
            if (flags & AUDCLNT_BUFFERFLAGS_SILENT) {
                static const float zeros[4096]{};
                for (UINT32 left = n; left;) {
                    const UINT32 k = std::min<UINT32>(left, UINT32(4096 / channels));
                    in_(zeros, int(k));
                    left -= k;
                }
            } else in_(reinterpret_cast<const float*>(b), int(n));
            if (FAILED(hr = capture_->ReleaseBuffer(n))) return hr;
        }
    }

    void run() {
        ComThread com;
        {
            Com<IMMDeviceEnumerator> all;
            Com<IMMDevice> dev;
            HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), all.put_void());
            if (SUCCEEDED(hr)) hr = all->GetDevice(wide(id_).c_str(), dev.put());
            if (SUCCEEDED(hr)) hr = open(dev.get());
            alive_ = SUCCEEDED(hr);
            opened_.set_value(hr);
            if (SUCCEEDED(hr)) {
                DWORD task = 0;
                const HANDLE pro = AvSetMmThreadCharacteristicsW(L"Pro Audio", &task);
                const HANDLE both[] = {quit_, wake_};
                int silent = 0;                   // seconds without a sign of life
                for (;;) {
                    const DWORD w = WaitForMultipleObjects(2, both, FALSE, 1000);
                    if (w == WAIT_OBJECT_0) break;
                    if (w == WAIT_TIMEOUT) {      // asleep, or gone: asking for the padding tells which
                        UINT32 x;
                        hr = client_->GetCurrentPadding(&x);
                        if (++silent >= 3) hr = AUDCLNT_E_DEVICE_INVALIDATED;    // stuck after sleep: open it again
                    } else { silent = 0; hr = output_ ? write() : read(); }
                    if (FAILED(hr)) { alive_ = false; break; }
                }
                client_->Stop();
                if (pro) AvRevertMmThreadCharacteristics(pro);
            }
            render_.reset();
            capture_.reset();
            client_.reset();
        }
    }

    std::string id_;
    bool output_;
    std::function<void(const Stream&)> ready_;
    InputCallback in_;
    OutputCallback out_;
    HANDLE quit_, wake_;
    std::promise<HRESULT> opened_;
    HRESULT result_ = E_FAIL;
    std::atomic<bool> alive_{false};
    std::atomic<float> delay_{0};
    Com<IAudioClient> client_;
    Com<IAudioRenderClient> render_;
    Com<IAudioCaptureClient> capture_;
    UINT32 size_ = 0;
    Cushion cushion_;
    bool heard_ = false;
    std::thread thread_;
};

// Windows calls this when devices come and go. Default-device changes are ignored on purpose.
class Watcher : public IMMNotificationClient {
public:
    std::atomic<bool> changed{false};
    ULONG STDMETHODCALLTYPE AddRef() override { return 2; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }     // lives as long as the backend
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
        if (id == __uuidof(IUnknown) || id == __uuidof(IMMNotificationClient)) { *out = this; return S_OK; }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR, DWORD) override { changed = true; return S_OK; }
    HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override { changed = true; return S_OK; }
    HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR) override { changed = true; return S_OK; }
    HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow, ERole, LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override { return S_OK; }
};

class WasapiBackend : public Backend {
public:
    ~WasapiBackend() override { detach(); }

    std::vector<Device> devices(bool output) override {
        ComThread com;
        std::vector<Device> r;
        Com<IMMDeviceEnumerator> all;
        Com<IMMDeviceCollection> list;
        UINT n = 0;
        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), all.put_void())) ||
            FAILED(all->EnumAudioEndpoints(output ? eRender : eCapture, DEVICE_STATE_ACTIVE, list.put())) || FAILED(list->GetCount(&n))) return r;
        for (UINT i = 0; i < n; ++i) {
            Com<IMMDevice> d;
            Com<IPropertyStore> props;
            LPWSTR id = nullptr;
            if (FAILED(list->Item(i, d.put())) || FAILED(d->GetId(&id))) continue;
            Device dev;
            dev.id = utf8(id);
            CoTaskMemFree(id);
            if (SUCCEEDED(d->OpenPropertyStore(STGM_READ, props.put()))) {
                PROPVARIANT v;
                PropVariantInit(&v);
                if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &v)) && v.vt == VT_LPWSTR) dev.name = utf8(v.pwszVal);
                PropVariantClear(&v);
                if (SUCCEEDED(props->GetValue(PKEY_AudioEngine_DeviceFormat, &v)) && v.vt == VT_BLOB && v.blob.cbSize >= sizeof(PCMWAVEFORMAT)) {
                    const auto* f = reinterpret_cast<const WAVEFORMATEX*>(v.blob.pBlobData);
                    dev.rate = int(f->nSamplesPerSec);
                    dev.channels = f->nChannels;
                }
                PropVariantClear(&v);
            }
            r.push_back(std::move(dev));
        }
        return r;
    }

    std::unique_ptr<Stream> open_input(const std::string& id, std::function<void(const Stream&)> ready, InputCallback cb, std::string& error) override {
        return open(std::make_unique<WasapiStream>(id, false, std::move(ready), std::move(cb), nullptr), error);
    }
    std::unique_ptr<Stream> open_output(const std::string& id, std::function<void(const Stream&)> ready, OutputCallback cb, std::string& error) override {
        return open(std::make_unique<WasapiStream>(id, true, std::move(ready), nullptr, std::move(cb)), error);
    }
    std::vector<Program> programs() override { return programs_playing(); }
    std::unique_ptr<Stream> open_program(const std::string& id, std::function<void(const Stream&)> ready, InputCallback cb, std::string& error) override {
        return open_program_sound(id, std::move(ready), std::move(cb), error);
    }
    bool take_changed() override { return watcher_.changed.exchange(false); }

    void attach(std::function<void()> service) override {
        detach();
        quit_ = false;
        thread_ = std::thread([this, service = std::move(service)] {
            ComThread com;
            Com<IMMDeviceEnumerator> all;
            const bool ok = SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), all.put_void()));
            if (ok) all->RegisterEndpointNotificationCallback(&watcher_);
            while (!quit_) { service(); Sleep(20); }
            if (ok) all->UnregisterEndpointNotificationCallback(&watcher_);
        });
    }
    void detach() override { quit_ = true; if (thread_.joinable()) thread_.join(); }
    double now_ms() override {
        static const double per_ms = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return double(f.QuadPart) / 1000; }();
        LARGE_INTEGER t;
        QueryPerformanceCounter(&t);
        return double(t.QuadPart) / per_ms;
    }

private:
    static std::unique_ptr<Stream> open(std::unique_ptr<WasapiStream> s, std::string& error) {
        if (SUCCEEDED(s->result())) return s;
        error = audio_error(s->result());
        return nullptr;
    }
    Watcher watcher_;
    std::atomic<bool> quit_{false};
    std::thread thread_;
};
}

std::unique_ptr<Backend> wasapi_backend() { return std::make_unique<WasapiBackend>(); }
