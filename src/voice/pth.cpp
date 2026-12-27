#include "voice/pth.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <unordered_map>

// A .pth file is an uncompressed zip. Inside is data.pkl, a list of instructions for Python that can ask it to run
// anything at all, and one file of plain numbers per tensor. This walks the instructions without Python: names are
// only ever compared with the few a voice needs, and any other name ends the reading.
namespace {
const char* const DAMAGED = "This voice file is damaged or incomplete. Try copying or downloading it again.";
const char* const NOT_A_VOICE = "This file isn't a voice this app can read. Pick the .pth file of an RVC or HSVC voice.";
constexpr uint64_t MOST_PICKLE = 16 << 20, MOST_NUMBERS = 256 << 20, MOST_READ = 4ull << 30;
[[noreturn]] void fail(std::string why) { throw LoadError{std::move(why)}; }
void need(bool ok) { if (!ok) fail(DAMAGED); }

uint64_t le(const char* p, int n) {
    uint64_t v = 0;
    for (int i = 0; i < n; ++i) v |= uint64_t(uint8_t(p[i])) << (8 * i);
    return v;
}

uint32_t crc32(const std::string& s) {
    static const auto table = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; ++i) { uint32_t c = i; for (int k = 0; k < 8; ++k) c = c >> 1 ^ (c & 1 ? 0xEDB88320u : 0); t[i] = c; }
        return t;
    }();
    uint32_t c = ~0u;
    for (const char b : s) c = table[(c ^ uint8_t(b)) & 255] ^ c >> 8;
    return ~c;
}

// ---- the zip ----
class Zip {
public:
    explicit Zip(const std::filesystem::path& p) : f_(p, std::ios::binary | std::ios::ate) {
        if (!f_) fail("This voice file can't be opened. Is its drive plugged in?");
        const auto end = f_.tellg();
        if (end < 0) fail(NOT_A_VOICE);
        size_ = uint64_t(end);
        const std::string head = read(0, std::min<uint64_t>(size_, 4));
        if (head == std::string("\x80\x02\x8a\x0a", 4))
            fail("This voice file is in an old format. Open it in a recent Applio or RVC, save it again, then load the new file.");
        if (head != "PK\3\4") fail(NOT_A_VOICE);
        list();
    }
    bool has(const std::string& name) const { return files_.contains(name); }
    uint64_t size(const std::string& name) const { const auto i = files_.find(name); need(i != files_.end()); return i->second.size; }
    std::string file(const std::string& name) {
        const uint64_t n = size(name);
        const File& e = files_.at(name);
        need((total_ += n) <= MOST_READ);
        const std::string h = read(e.at, 30);
        need(h.starts_with("PK\3\4"));
        std::string s = read(add(e.at, 30 + le(&h[26], 2) + le(&h[28], 2)), n);
        need(crc32(s) == e.crc);
        return s;
    }
private:
    struct File { uint64_t at, size; uint32_t crc; };
    static uint64_t add(uint64_t a, uint64_t b) { need(a <= UINT64_MAX - b); return a + b; }
    std::string read(uint64_t at, uint64_t n) {
        need(at <= size_ && n <= size_ - at);
        std::string s(size_t(n), '\0');
        f_.seekg(std::streamoff(at));
        need(bool(f_.read(s.data(), std::streamsize(n))) || n == 0);
        return s;
    }
    void list() {
        need(size_ >= 22);
        const uint64_t from = size_ - std::min<uint64_t>(size_, 22 + 65535);
        const std::string tail = read(from, size_ - from);
        const size_t e = tail.rfind("PK\5\6");
        need(e != std::string::npos && e + 22 <= tail.size());
        uint64_t count = le(&tail[e + 10], 2), bytes = le(&tail[e + 12], 4), at = le(&tail[e + 16], 4);
        if (count == 0xffff || bytes == 0xffffffff || at == 0xffffffff) {      // zip64
            need(e >= 20 && tail.compare(e - 20, 4, "PK\6\7") == 0);
            const std::string big = read(le(&tail[e - 12], 8), 56);
            need(big.starts_with("PK\6\6"));
            count = le(&big[32], 8); bytes = le(&big[40], 8); at = le(&big[48], 8);
        }
        need(bytes <= 64 << 20);
        const std::string index = read(at, bytes);
        size_t i = 0;
        for (uint64_t k = 0; k < count; ++k) {
            need(i + 46 <= index.size() && index.compare(i, 4, "PK\1\2") == 0);
            const uint64_t way = le(&index[i + 10], 2), name = le(&index[i + 28], 2), extra = le(&index[i + 30], 2), note = le(&index[i + 32], 2);
            uint64_t packed = le(&index[i + 20], 4), full = le(&index[i + 24], 4), pos = le(&index[i + 42], 4);
            need(i + 46 + name + extra + note <= index.size());
            for (size_t x = i + 46 + name, stop = x + extra; x + 4 <= stop;) {
                const uint64_t id = le(&index[x], 2), n = le(&index[x + 2], 2);
                need(x + 4 + n <= stop);
                if (id == 1) {
                    size_t y = x + 4;
                    for (uint64_t* v : {&full, &packed, &pos}) if (*v == 0xffffffff) { need(y + 8 <= x + 4 + n); *v = le(&index[y], 8); y += 8; }
                }
                x += 4 + n;
            }
            std::string s = index.substr(i + 46, name);
            if (const size_t slash = s.find('/'); slash != std::string::npos) s.erase(0, slash + 1);     // the outer folder
            need(way == 0 && packed == full);
            files_[s] = {pos, full, uint32_t(le(&index[i + 16], 4))};
            i += 46 + name + extra + note;
        }
    }
    std::ifstream f_;
    uint64_t size_ = 0, total_ = 0;
    std::map<std::string, File> files_;
};

// ---- the instructions ----
struct Value {
    enum Kind { none, number, text, list, dict, name, storage, tensor, mark } kind = none;
    double num = 0;
    int64_t whole = 0;
    std::string str;                       // text, or the name's label
    std::vector<int> items;                // list; dict as key, value, key, value; tensor as storage, sizes, steps
};

class Pickle {
public:
    explicit Pickle(const std::string& s) : s_(s) { run(); }
    const Value& at(int i) const { return v_[size_t(i)]; }
    const Value& top() const { return at(result_); }
    const Value* find(const Value& d, const std::string& key) const {
        const Value* r = nullptr;
        if (d.kind == Value::dict)
            for (size_t i = 0; i + 1 < d.items.size(); i += 2) if (at(d.items[i]).kind == Value::text && at(d.items[i]).str == key) r = &at(d.items[i + 1]);
        return r;
    }
private:
    const char* take(uint64_t n) { need(n <= s_.size() - i_); const char* p = s_.data() + i_; i_ += size_t(n); return p; }
    uint64_t uint(int n) { return le(take(uint64_t(n)), n); }
    std::string line() {
        const size_t e = s_.find('\n', i_);
        need(e != std::string::npos);
        std::string r = s_.substr(i_, e - i_);
        i_ = e + 1;
        return r;
    }
    int make(Value v) { v_.push_back(std::move(v)); return int(v_.size()) - 1; }
    void push(Value v) { stack_.push_back(make(std::move(v))); }
    void push_int(int64_t n) { Value v; v.kind = Value::number; v.whole = n; v.num = double(n); push(std::move(v)); }
    void push_text(std::string t) { Value v; v.kind = Value::text; v.str = std::move(t); push(std::move(v)); }
    int pop() { need(!stack_.empty()); const int i = stack_.back(); stack_.pop_back(); need(at(i).kind != Value::mark); return i; }
    std::vector<int> pop_to_mark() {
        size_t k = stack_.size();
        while (k > 0 && at(stack_[k - 1]).kind != Value::mark) --k;
        need(k > 0);
        std::vector<int> r(stack_.begin() + long(k), stack_.end());
        stack_.resize(k - 1);
        return r;
    }
    void push_list(std::vector<int> items) { Value v; v.kind = Value::list; v.items = std::move(items); push(std::move(v)); }
    void extend(Value::Kind kind, const std::vector<int>& items) {
        need(!stack_.empty());
        Value& v = v_[size_t(stack_.back())];
        need(v.kind == kind && (kind != Value::dict || items.size() % 2 == 0));
        v.items.insert(v.items.end(), items.begin(), items.end());
    }
    void push_name(const std::string& where, const std::string& what) {
        const std::string label = where + "." + what;
        if (label != "collections.OrderedDict" && label != "torch._utils._rebuild_tensor_v2" && !(where == "torch" && what.ends_with("Storage")))
            fail("This file asks to run \"" + label.substr(0, 80) + "\", which a voice never needs. It was not opened, and nothing in it ran.");
        Value v; v.kind = Value::name; v.str = label; push(std::move(v));
    }
    int64_t whole(int i) const { need(at(i).kind == Value::number); return at(i).whole; }

    void rebuild() {                       // what the two known names stand for
        const Value args = at(pop()), what = at(pop());
        need(args.kind == Value::list && what.kind == Value::name);
        Value r;
        if (what.str == "collections.OrderedDict") { need(args.items.empty()); r.kind = Value::dict; }
        else {
            need(what.str == "torch._utils._rebuild_tensor_v2" && args.items.size() >= 4);
            const Value &size = at(args.items[2]), &step = at(args.items[3]);
            need(at(args.items[0]).kind == Value::storage && size.kind == Value::list && step.kind == Value::list && size.items.size() == step.items.size());
            r.kind = Value::tensor;
            r.whole = whole(args.items[1]);
            r.items = {args.items[0]};
            for (const Value* l : {&size, &step}) for (int i : l->items) { whole(i); r.items.push_back(i); }
        }
        push(std::move(r));
    }
    void storage() {
        const Value t = at(pop());
        need(t.kind == Value::list && t.items.size() == 5 && at(t.items[0]).str == "storage" && at(t.items[1]).kind == Value::name && at(t.items[2]).kind == Value::text);
        Value v; v.kind = Value::storage; v.str = at(t.items[2]).str; v.items = {t.items[1]}; v.whole = whole(t.items[4]);
        push(std::move(v));
    }

    void run() {
        std::unordered_map<uint64_t, int> memo;
        const auto keep = [&](uint64_t k) { need(!stack_.empty()); memo[k] = stack_.back(); };
        const auto recall = [&](uint64_t k) { const auto i = memo.find(k); need(i != memo.end()); stack_.push_back(i->second); };
        for (;;) {
            const uint8_t op = uint8_t(*take(1));
            switch (op) {
            case 0x80: take(1); break;                                     // PROTO
            case 0x95: take(8); break;                                     // FRAME
            case '.': result_ = pop(); return;
            case '(': { Value v; v.kind = Value::mark; push(std::move(v)); break; }
            case 'N': push({}); break;
            case 0x88: push_int(1); break;
            case 0x89: push_int(0); break;
            case 'J': push_int(int32_t(uint32_t(uint(4)))); break;
            case 'K': push_int(int64_t(uint(1))); break;
            case 'M': push_int(int64_t(uint(2))); break;
            case 0x8a: {                                                   // LONG1
                const int n = int(uint(1));
                need(n <= 8);
                uint64_t u = uint(n);
                if (n > 0 && n < 8 && u >> (8 * n - 1) & 1) u |= ~0ull << (8 * n);
                push_int(int64_t(u));
                break;
            }
            case 'G': {
                uint64_t u = 0;
                for (int k = 0; k < 8; ++k) u = u << 8 | uint(1);
                Value v; v.kind = Value::number; v.num = std::bit_cast<double>(u);
                v.whole = std::abs(v.num) < 1e15 ? int64_t(v.num) : 0;
                push(std::move(v));
                break;
            }
            case 'X': { const uint64_t n = uint(4); push_text({take(n), size_t(n)}); break; }
            case 0x8c: { const uint64_t n = uint(1); push_text({take(n), size_t(n)}); break; }
            case 'q': keep(uint(1)); break;
            case 'r': keep(uint(4)); break;
            case 0x94: keep(memo.size()); break;
            case 'h': recall(uint(1)); break;
            case 'j': recall(uint(4)); break;
            case ')': case ']': push_list({}); break;
            case '}': { Value v; v.kind = Value::dict; push(std::move(v)); break; }
            case 't': push_list(pop_to_mark()); break;
            case 0x85: { const int a = pop(); push_list({a}); break; }
            case 0x86: { const int b = pop(), a = pop(); push_list({a, b}); break; }
            case 0x87: { const int c = pop(), b = pop(), a = pop(); push_list({a, b, c}); break; }
            case 'a': { const int a = pop(); extend(Value::list, {a}); break; }
            case 'e': extend(Value::list, pop_to_mark()); break;
            case 's': { const int b = pop(), a = pop(); extend(Value::dict, {a, b}); break; }
            case 'u': extend(Value::dict, pop_to_mark()); break;
            case 'c': { const std::string where = line(), what = line(); push_name(where, what); break; }
            case 0x93: { const int b = pop(), a = pop(); push_name(at(a).str, at(b).str); break; }
            case 'Q': storage(); break;
            case 'R': rebuild(); break;
            case 'b': pop(); need(!stack_.empty() && at(stack_.back()).kind == Value::dict); break;    // notes on a dictionary: not needed
            default: fail(NOT_A_VOICE);
            }
        }
    }
    const std::string& s_;
    size_t i_ = 0;
    std::vector<Value> v_;
    std::vector<int> stack_;
    int result_ = 0;
};

// ---- the numbers ----
float half(uint16_t h) {
    const int e = h >> 10 & 31, m = h & 1023;
    const float v = e == 31 ? (m ? NAN : INFINITY) : e ? std::ldexp(float(m + 1024), e - 25) : std::ldexp(float(m), -24);
    return h >> 15 ? -v : v;
}
int width(const std::string& type) {
    if (type == "torch.FloatStorage") return 4;
    if (type == "torch.HalfStorage" || type == "torch.BFloat16Storage") return 2;
    if (type == "torch.DoubleStorage" || type == "torch.LongStorage") return 8;
    fail("This voice stores its numbers in a way this app doesn't know (" + type.substr(0, 60) + ").");
}
float value(const std::string& type, const char* p) {
    if (type == "torch.HalfStorage") { static const auto t = [] { std::vector<float> v(65536); for (int i = 0; i < 65536; ++i) v[size_t(i)] = half(uint16_t(i)); return v; }(); return t[size_t(le(p, 2))]; }
    if (type == "torch.FloatStorage") return std::bit_cast<float>(uint32_t(le(p, 4)));
    if (type == "torch.BFloat16Storage") return std::bit_cast<float>(uint32_t(le(p, 2) << 16));
    if (type == "torch.DoubleStorage") return float(std::bit_cast<double>(le(p, 8)));
    return float(int64_t(le(p, 8)));
}

Tensor tensor(const Pickle& k, const Value& t, Zip& zip, uint64_t& total) {
    const Value& st = k.at(t.items[0]);
    const std::string& type = k.at(st.items[0]).str;
    const uint64_t w = uint64_t(width(type));
    const size_t dims = (t.items.size() - 1) / 2;
    need(dims <= 8 && st.whole >= 0 && t.whole >= 0 && uint64_t(st.whole) <= MOST_NUMBERS);
    const uint64_t stored = uint64_t(st.whole);
    Tensor r;
    std::vector<int64_t> step;
    uint64_t count = 1, last = uint64_t(t.whole);
    for (size_t i = 0; i < dims; ++i) {
        const int64_t n = k.at(t.items[1 + i]).whole, by = k.at(t.items[1 + dims + i]).whole;
        need(n >= 0 && by >= 0 && uint64_t(n) <= MOST_NUMBERS && uint64_t(by) <= MOST_NUMBERS);
        r.shape.push_back(n);
        step.push_back(by);
        count *= uint64_t(n);
        need(count <= stored);                             // also stops one number from being repeated for ever
        if (n > 0) last += uint64_t(n - 1) * uint64_t(by);
        need(last <= MOST_NUMBERS);
    }
    need((count == 0 || last < stored) && (total += count) <= MOST_NUMBERS);
    const std::string name = "data/" + st.str;
    need(zip.size(name) == stored * w);
    if (count == 0) return r;
    const std::string raw = zip.file(name);
    r.data.reserve(size_t(count));
    std::vector<int64_t> at(dims, 0);
    uint64_t pos = uint64_t(t.whole);
    for (uint64_t i = 0; i < count; ++i) {
        r.data.push_back(value(type, &raw[size_t(pos * w)]));
        for (size_t d = dims; d-- > 0;) {
            pos += uint64_t(step[d]);
            if (++at[d] < r.shape[d]) break;
            pos -= uint64_t(step[d]) * uint64_t(r.shape[d]);
            at[d] = 0;
        }
    }
    return r;
}

std::string written(const Pickle& k, const Value& v, int deep = 0) {
    if (v.kind == Value::text) return v.str;
    if (v.kind == Value::number) return std::to_string(v.whole);
    need(v.kind == Value::list && deep < 3 && v.items.size() <= 32);
    std::string s = "[";
    for (int i : v.items) s += (s.size() > 1 ? "," : "") + written(k, k.at(i), deep + 1);
    return s + "]";
}

VoiceFile read(const std::filesystem::path& path) {
    Zip zip(path);
    if (!zip.has("data.pkl")) fail(NOT_A_VOICE);
    need(zip.size("data.pkl") <= MOST_PICKLE);
    if (zip.has("byteorder")) need(zip.size("byteorder") <= 16 && zip.file("byteorder") == "little");
    const std::string script = zip.file("data.pkl");
    const Pickle k(script);
    const Value& top = k.top();
    const Value *weight = k.find(top, "weight"), *config = k.find(top, "config");
    if (!weight && k.find(top, "model"))
        fail("This is a file from training, not a finished voice. Pick the voice's own .pth, usually named with its epoch, such as \"Name_200e.pth\".");
    const auto text = [&](const char* key, const char* other) { const Value* v = k.find(top, key); return v && v->kind == Value::text ? v->str : std::string(other); };
    if (!weight || weight->kind != Value::dict || !config) fail(NOT_A_VOICE);
    const auto take_weights = [&](VoiceFile& f, const char* people) {
        uint64_t total = 0;
        for (size_t i = 0; i + 1 < weight->items.size(); i += 2) {
            const Value &name = k.at(weight->items[i]), &t = k.at(weight->items[i + 1]);
            need(name.kind == Value::text && t.kind == Value::tensor);
            f.weights[name.str] = tensor(k, t, zip, total);
        }
        if (const auto g = f.weights.find(people); g != f.weights.end() && !g->second.shape.empty()) f.speakers = int(g->second.shape[0]);
    };
    if (text("architecture", "") == "hsvc") {
        if (config->kind != Value::dict) fail(NOT_A_VOICE);
        if (const std::string s = text("embedder_model", "spin-v2"); s != "spin-v2")
            fail("This HSVC voice was trained with \"" + s.substr(0, 60) + "\". Only HSVC voices trained with SpIn v2 work here.");
        VoiceFile f;
        f.hsvc = true;
        std::map<std::string, std::string> parts;
        for (size_t i = 0; i + 1 < config->items.size(); i += 2) {
            const Value &name = k.at(config->items[i]), &v = k.at(config->items[i + 1]);
            need(name.kind == Value::text);
            if (name.str == "embedder_model" || name.str == "num_speakers") continue;
            char number[40];
            std::snprintf(number, sizeof number, "%g", v.num);
            parts[name.str] = v.kind == Value::number ? number : written(k, v);
            if (name.str == "sample_rate") f.rate = int(std::clamp<int64_t>(v.whole, 0, 1 << 20));
        }
        if (f.rate != 48000) fail("This HSVC voice makes sound at " + std::to_string(f.rate) + " Hz. Only those at 48000 Hz work here.");
        for (const auto& [name, v] : parts) f.build += (f.build.empty() ? "" : " ") + name + "=" + v;
        take_weights(f, "timbre_bank.global_emb.weight");
        return f;
    }
    if (config->kind != Value::list || config->items.size() != 18) fail(NOT_A_VOICE);
    if (const std::string s = text("vocoder", "HiFi-GAN"); s != "HiFi-GAN")
        fail("This voice uses the \"" + s.substr(0, 60) + "\" vocoder. Only HiFi-GAN voices work here.");
    if (const std::string s = text("embedder_model", "contentvec"); s != "contentvec" && s != "contentvec_base" && s != "hubert_base")
        fail("This voice was trained with \"" + s.substr(0, 60) + "\". Only voices trained with ContentVec work here.");

    VoiceFile f;
    const std::string version = text("version", "v1");
    if (version != "v1" && version != "v2") fail("This voice is version \"" + version.substr(0, 20) + "\". Only versions 1 and 2 work here.");
    f.version = version == "v2" ? 2 : 1;
    if (const Value* v = k.find(top, "f0")) f.uses_pitch = v->kind != Value::number || v->whole != 0;
    f.rate = int(std::clamp<int64_t>(k.at(config->items[17]).whole, 0, 1 << 20));
    for (size_t i = 2; i < 18; ++i)                        // the rest only matters for training
        if (i != 8 && i != 15) f.build += (f.build.empty() ? "" : " ") + written(k, k.at(config->items[i]));
    take_weights(f, "emb_g.weight");
    return f;
}
}

std::variant<VoiceFile, LoadError> read_pth(const std::filesystem::path& path) {
    try { return read(path); }
    catch (const LoadError& e) { return e; }
    catch (const std::exception&) { return LoadError{DAMAGED}; }      // such as a file that asks for more memory than there is
}

std::map<std::string, Tensor> read_numbers(const std::filesystem::path& path) {
    Zip zip(path);
    need(zip.has("data.pkl") && zip.size("data.pkl") <= MOST_PICKLE);
    if (zip.has("byteorder")) need(zip.size("byteorder") <= 16 && zip.file("byteorder") == "little");
    const std::string script = zip.file("data.pkl");
    const Pickle k(script);
    const Value& top = k.top();
    need(top.kind == Value::dict);
    std::map<std::string, Tensor> r;
    uint64_t total = 0;
    for (size_t i = 0; i + 1 < top.items.size(); i += 2) {
        const Value &name = k.at(top.items[i]), &t = k.at(top.items[i + 1]);
        if (name.kind == Value::text && t.kind == Value::tensor) r[name.str] = tensor(k, t, zip, total);
    }
    return r;
}
