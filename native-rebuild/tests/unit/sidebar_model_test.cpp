#include "core/sidebar/sidebar_model.h"
#include <cctype>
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

    ok &= Expect(EntryName(R"(C:\Apps\Code.exe)") == "Code", "strip .exe");
    ok &= Expect(EntryName(R"(C:\Users\Test\Desktop\WeChat.lnk)") == "WeChat", "strip .lnk");
    ok &= Expect(EntryName(R"(D:\Projects\Notes)") == "Notes", "keep folder name");

    Preferences prefs{};
    ok &= Expect(Valid(prefs, LowerKey), "defaults valid");

    ok &= Expect(AddPaths(prefs, {R"(C:\Apps\One.exe)", R"(c:\apps\one.exe)", R"(D:\Tools\Two.lnk)"}, LowerKey) == Change::Changed, "add dedup");
    ok &= Expect(prefs.items.size() == 2, "two unique items");
    ok &= Expect(MoveItem(prefs, 0, 1) == Change::Changed, "move item");
    ok &= Expect(EntryName(prefs.items[0]) == "Two", "moved to front");

    prefs.material = Material::Acrylic;
    prefs.panelWidth = 360;
    prefs.topMargin = 64;
    prefs.bottomMargin = 120;
    prefs.leftMargin = 12;
    prefs.triggerDelayMs = 160;
    prefs.showNames = false;

    std::string encoded;
    ok &= Expect(Encode(prefs, encoded), "encode");

    Preferences decoded{};
    ok &= Expect(Decode(encoded, decoded, LowerKey), "decode");
    ok &= Expect(decoded.material == Material::Acrylic, "roundtrip material");
    ok &= Expect(decoded.panelWidth == 360 && decoded.triggerDelayMs == 160 && !decoded.showNames, "roundtrip fields");
    ok &= Expect(decoded.items.size() == 2 && decoded.items[0] == prefs.items[0], "roundtrip items");

    ok &= Expect(RemovePath(decoded, R"(D:\Tools\Two.lnk)", LowerKey) == Change::Changed, "remove item");
    ok &= Expect(decoded.items.size() == 1, "one left after remove");
    ok &= Expect(ClearItems(decoded) == Change::Changed && decoded.items.empty(), "clear items");

    return ok ? 0 : 1;
}
