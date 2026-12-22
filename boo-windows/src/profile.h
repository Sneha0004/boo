// Lets a second Boo run beside the usual one, with its own settings: Boo.exe --profile Test
#pragma once
#include <string>

namespace Profile {
inline std::wstring name;                              // empty: the usual Boo
/// "Boo", or "Boo Test". Names the settings folder, the startup entry and the hidden window.
inline std::wstring title() { return name.empty() ? L"Boo" : L"Boo " + name; }
std::wstring folder();
}
