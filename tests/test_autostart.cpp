#include <windows.h>
#include "app/view.h"
#include "model_rig.h"

namespace {
struct Key {                                     // a corner of the registry of our own, never the real list
    std::wstring name = L"Software\\CottontuneTest-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetCurrentThreadId());
    ~Key() { RegDeleteTreeW(HKEY_CURRENT_USER, name.c_str()); }
    AutoStart start(const std::wstring& command = L"\"C:\\My apps\\Cottontune.exe\" --startup") const { return {command, name}; }
    std::wstring value() const {
        wchar_t b[300]{};
        DWORD n = sizeof b;
        return RegGetValueW(HKEY_CURRENT_USER, (name + L"\\Run").c_str(), L"Cottontune", RRF_RT_REG_SZ, nullptr, b, &n) ? L"" : b;
    }
    void task_manager(BYTE first) const {        // 2 = allowed, 3 = switched off
        const BYTE b[12] = {first};
        RegSetKeyValueW(HKEY_CURRENT_USER, (name + L"\\Explorer\\StartupApproved\\Run").c_str(), L"Cottontune", REG_BINARY, b, sizeof b);
    }
};
Check* box(View& v) {
    for (auto& c : v.controls()) if (auto* x = dynamic_cast<Check*>(c.get()); x && x->text == "Start with Windows") return x;
    return nullptr;
}
}

TEST(start_with_windows_on_and_off) {
    Key k;
    const AutoStart a = k.start();
    CHECK(!a.on());
    CHECK(a.set(true) && a.on());
    CHECK(k.value() == a.command);
    CHECK(a.set(false) && !a.on() && k.value().empty());
    CHECK(a.set(false));                         // off already is fine
}
TEST(task_manager_can_switch_it_off) {
    Key k;
    const AutoStart a = k.start();
    a.set(true);
    k.task_manager(2);
    CHECK(a.on());
    k.task_manager(3);
    CHECK(!a.on());
    CHECK(a.set(true) && a.on());                // ticked again in the app
}
TEST(a_moved_app_is_not_on) {                    // Windows would start the one in the old place
    Key k;
    k.start(L"\"D:\\Old\\Cottontune.exe\" --startup").set(true);
    CHECK(!k.start().on());
    CHECK(k.start().set(true) && k.start().on());
}
TEST(start_with_windows_box) {
    Key k;
    AppRig r;
    r.app->set_panel(Panel::options);
    {
        View v(*r.app);
        CHECK(box(v) && !box(v)->enabled);       // simulated devices and tests: nothing to start
    }
    r.app->use_autostart(k.start());
    View v(*r.app);
    Check* c = box(v);
    CHECK(c && c->enabled && !c->on);
    if (!c) return;
    v.mouse_down(c->box.x + 5, c->box.y + 11);
    v.mouse_up(c->box.x + 5, c->box.y + 11);
    v.sync();
    CHECK(c->on && k.start().on());
    k.task_manager(3);
    r.run(3);                                    // it is looked at again now and then
    v.sync();
    CHECK(!c->on);
}
TEST(devices_that_come_late_are_found) {         // right after signing in, Windows' sound may not be ready, and says nothing later
    Temp t;
    {
        Settings s;
        s.on = true;
        save(t.dir, s);
    }
    auto* f = new FakeBackend;
    f->add({"mic", "Acme Mic", 48000, 1}, false);
    f->add({"cable", "CABLE Input (VB-Audio Virtual Cable)", 48000, 2}, true);
    f->feed("mic", sine(440, 1, -12));
    f->blank_lists(8);
    Engine e{std::unique_ptr<Backend>(f)};
    AppModel m(e, t.dir);
    CHECK(m.mic_id().empty());
    for (int i = 0; i < 300; ++i) { f->run(0.033); m.tick(); }
    CHECK(m.mic_id() == "mic" && m.cable_id() == "cable");
    const Vec out = left(f->heard("cable"));
    CHECK_OP(out.size(), >, 48000);
    if (out.size() > 48000) CHECK_OP(level_db(Vec(out.end() - 24000, out.end())), >, -30);
}

TEST(start_with_windows_moves_to_the_new_name) {
    for (const wchar_t* name : {L"Krantu Voice", L"Cottontone"}) for (BYTE state : {BYTE(2), BYTE(3)}) {      // allowed, and switched off in Task Manager
        Key k;
        const std::wstring run = k.name + L"\\Run", old = L"\"C:\\My apps\\Krantu Voice.exe\" --startup";
        RegSetKeyValueW(HKEY_CURRENT_USER, run.c_str(), name, REG_SZ, old.c_str(), DWORD((old.size() + 1) * 2));
        RegSetKeyValueW(HKEY_CURRENT_USER, (k.name + L"\\Explorer\\StartupApproved\\Run").c_str(), name, REG_BINARY, &state, 1);
        k.start().bring_along();
        CHECK(k.start().on() == (state == 2));
        CHECK(RegGetValueW(HKEY_CURRENT_USER, run.c_str(), name, RRF_RT_ANY, nullptr, nullptr, nullptr) == ERROR_FILE_NOT_FOUND);
        k.start().set(false);
        k.start().bring_along();                             // nothing left to bring
        CHECK(!k.start().on());
    }
}
