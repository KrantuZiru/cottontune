#include "app/part_adder.h"
#include <windows.h>
#include <bcrypt.h>
#include <winhttp.h>
#include <fstream>
#include "app/ui_kit.h"

namespace fs = std::filesystem;

std::string sha256(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    BCRYPT_HASH_HANDLE h = nullptr;
    if (!f || BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &h, nullptr, 0, nullptr, 0, 0) < 0) return "";
    std::vector<char> piece(1 << 20);
    while (f.read(piece.data(), std::streamsize(piece.size())), f.gcount() > 0) BCryptHashData(h, reinterpret_cast<UCHAR*>(piece.data()), ULONG(f.gcount()), 0);
    UCHAR sum[32] = {};
    const bool ok = BCryptFinishHash(h, sum, sizeof sum, 0) >= 0;
    BCryptDestroyHash(h);
    std::string s;
    for (const UCHAR c : sum) { s += "0123456789abcdef"[c >> 4]; s += "0123456789abcdef"[c & 15]; }
    return ok ? s : "";
}

namespace {
uint64_t size_of(const fs::path& p) { std::error_code e; const auto n = fs::file_size(p, e); return e ? 0 : n; }

void download(const PublicFile& file, const fs::path& to, const std::function<bool(uint64_t)>& so_far) {
    struct Net { HINTERNET h; ~Net() { if (h) WinHttpCloseHandle(h); } };
    const auto need = [](bool ok) { if (!ok) throw LoadError{"Hugging Face can't be reached. Check your internet."}; };
    const std::wstring url = widen(file.url);
    URL_COMPONENTS u{};
    u.dwStructSize = sizeof u;
    u.dwHostNameLength = u.dwUrlPathLength = DWORD(-1);
    need(WinHttpCrackUrl(url.c_str(), 0, 0, &u));
    const std::wstring host(u.lpszHostName, u.dwHostNameLength);
    const Net session{WinHttpOpen(L"Cottontune", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0)};
    need(session.h && WinHttpSetTimeouts(session.h, 10000, 10000, 10000, 10000));
    const Net site{WinHttpConnect(session.h, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0)};
    need(site.h);
    const Net ask{WinHttpOpenRequest(site.h, L"GET", u.lpszUrlPath, nullptr, nullptr, nullptr, WINHTTP_FLAG_SECURE)};
    need(ask.h);
    uint64_t have = size_of(to);
    if (have) need(WinHttpAddRequestHeaders(ask.h, (L"Range: bytes=" + std::to_wstring(have) + L"-").c_str(), DWORD(-1), WINHTTP_ADDREQ_FLAG_ADD));
    need(WinHttpSendRequest(ask.h, nullptr, 0, nullptr, 0, 0, 0) && WinHttpReceiveResponse(ask.h, nullptr));
    DWORD status = 0, n = sizeof status;
    need(WinHttpQueryHeaders(ask.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &n, nullptr));
    if (status == 200) have = 0;                               // all of it again
    else if (status != 206) throw LoadError{"Hugging Face didn't give the file (error " + std::to_string(status) + "). Try again later."};
    std::ofstream out(to, std::ios::binary | (have ? std::ios::app : std::ios::trunc));
    std::vector<char> piece(1 << 18);
    for (;;) {
        DWORD got = 0;
        if (!WinHttpReadData(ask.h, piece.data(), DWORD(piece.size()), &got)) throw LoadError{"The connection broke."};
        if (got == 0) return;
        if (!out.write(piece.data(), got) || !out.flush()) throw LoadError{"The download can't be saved. Is the disk full, or the folder protected?"};
        if (!so_far(have += got)) return;
        if (have > file.size) return;                          // not what was asked for; the check says so
    }
}
}

PartAdder::Source the_internet() {
    const std::string from = "https://huggingface.co/IAHispano/Applio/resolve/fa013c74c160d5d9964da9b128b0485f3312a105/Resources/";
    return {download, {
        {"rmvpe.pt", "hsvc_pitch", from + "predictors/rmvpe.pt", "6d62215f4306e3ca278246188607209f09af3dc77ed4232efdd069798c4ec193", 181184272},
        {"pytorch_model.bin", "hsvc_words", from + "embedders/spin-v2/pytorch_model.bin", "9a9ac0be326057b17607a988be497793817f8274e987cf691a1b61192510f823", 378356791}}};
}

PartAdder::PartAdder(fs::path folder, Source s) : folder_(std::move(folder)), source_(std::move(s)) {
    for (const auto& f : source_.files) all_ += f.size;
}
std::string PartAdder::text() const {
    if (building_) return "Checking and putting the parts together... This takes a few seconds.";
    return "Downloading: " + std::to_string(done_ / 1000000) + " of " + std::to_string((all_ + 500000) / 1000000) + " MB. You can keep using the app.";
}
void PartAdder::start() {
    if (busy_) return;
    if (thread_.joinable()) thread_.join();
    { std::lock_guard g(lock_); error_.clear(); }
    done_ = 0;
    stop_ = false;
    busy_ = true;
    thread_ = std::thread([this] {
        try { run(); }
        catch (const LoadError& e) { std::lock_guard g(lock_); error_ = e.text; }
        catch (const std::exception&) { std::lock_guard g(lock_); error_ = "The HSVC parts couldn't be added. Try again."; }
        building_ = false;
        busy_ = false;
    });
}
void PartAdder::fetch(const PublicFile& f, const fs::path& to) {
    const uint64_t before = done_;
    for (int tries = 0;;) {
        const uint64_t had = size_of(to);
        if (had == f.size) return;
        try {
            source_.fetch(f, to, [&](uint64_t n) { done_ = before + n; return !stop_; });
            if (stop_ || size_of(to) >= f.size) return;
            throw LoadError{"The download ended too soon."};
        } catch (const LoadError& e) {
            if (stop_) return;
            tries = size_of(to) > had ? 1 : tries + 1;         // as long as it gets further, it goes on
            if (tries >= 3) throw LoadError{e.text + " Press the button to carry on where it stopped."};
        }
        for (int ms = 0; ms < source_.pause_ms && !stop_; ms += 50) Sleep(50);
    }
}
void PartAdder::run() {
    std::error_code e;
    uint64_t room = 0, largest = 0;                            // how much more the disk must hold
    for (const auto& f : source_.files) if (!has_part(folder_, f.part)) {
        room += part_size(folder_, f.part);
        if (!fs::exists(folder_ / f.name, e)) largest = std::max(largest, f.size - std::min(f.size, size_of(folder_ / (f.name + ".part"))));
    }
    room += largest;
    if (const auto s = fs::space(folder_, e); !e && s.available < room + room / 20)
        throw LoadError{"The app's disk needs " + std::to_string(room / 1000000 + 50) + " MB free for this. Make some room, then press the button again."};
    for (const auto& f : source_.files) {
        const uint64_t before = done_;
        if (!has_part(folder_, f.part)) {
            const fs::path by_hand = folder_ / f.name, own = folder_ / (f.name + ".part");
            const bool given = fs::exists(by_hand, e);
            building_ = false;
            if (!given) fetch(f, own);
            if (stop_) return;
            building_ = true;
            if (sha256(given ? by_hand : own) != f.sha256) {
                if (given) throw LoadError{"The " + f.name + " in the voice folder isn't the right one. Take it out, then press the button again."};
                fs::remove(own, e);
                throw LoadError{"The download arrived damaged. Press the button to try again."};
            }
            build_hsvc_part(folder_, f.part, given ? by_hand : own, [&] { return !stop_; });
            if (stop_) return;
            if (!given) fs::remove(own, e);
        }
        done_ = before + f.size;
    }
}
