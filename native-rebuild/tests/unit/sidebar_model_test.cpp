#include "core/sidebar/sidebar_model.h"
#include <iostream>
#include <string>

namespace {

std::string LowerKey(std::string_view input) {
    std::string out(input);
    for (char& ch : out) {
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    }
    return out;
}

bool Expect(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << "\n";
        return false;
    }
    return true;
}

}  // namespace

int main() {
    using namespace lume::sidebar;
    bool ok = true;
    auto check = [&](bool cond, const char* msg) {
        if (!Expect(cond, msg)) ok = false;
    };

    check(EntryName(R"(C:\Apps\Code.exe)") == "Code", "strip .exe");
    check(EntryName(R"(C:\Users\Test\Desktop\WeChat.lnk)") == "WeChat", "strip .lnk");
    check(EntryName(R"(D:\Projects\Notes)") == "Notes", "keep folder name");

    Preferences prefs{};
    check(Valid(prefs, LowerKey), "defaults valid");

    check(AddPaths(prefs, {R"(C:\Apps\One.exe)", R"(c:\apps\one.exe)", R"(D:\Tools\Two.lnk)"}, LowerKey) == Change::Changed, "add dedup");
    check(prefs.items.size() == 2, "two unique items");
    check(MoveItem(prefs, 0, 1) == Change::Changed, "move item");
    check(EntryName(prefs.items[0]) == "Two", "moved to front");

    prefs.material = Material::Acrylic;
    prefs.panelWidth = 360;
    prefs.topMargin = 64;
    prefs.bottomMargin = 120;
    prefs.leftMargin = 12;
    prefs.triggerDelayMs = 160;
    prefs.showNames = false;

    std::string encoded;
    check(Encode(prefs, encoded), "encode");

    Preferences decoded{};
    check(Decode(encoded, decoded, LowerKey), "decode");
    check(decoded.material == Material::Acrylic, "roundtrip material");
    check(decoded.panelWidth == 360 && decoded.triggerDelayMs == 160 && !decoded.showNames, "roundtrip fields");
    check(decoded.items.size() == 2 && decoded.items[0] == prefs.items[0], "roundtrip items");

    check(RemovePath(decoded, R"(D:\Tools\Two.lnk)", LowerKey) == Change::Changed, "remove item");
    check(decoded.items.size() == 1, "one left after remove");
    check(ClearItems(decoded) == Change::Changed && decoded.items.empty(), "clear items");

    return ok ? 0 : 1;
}
