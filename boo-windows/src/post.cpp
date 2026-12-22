#include "post.h"
#include "profile.h"
#include <cstdio>
#include <objbase.h>
#include <wincrypt.h>

std::string utf8(const std::wstring &s) {
    int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0, nullptr, nullptr);
    std::string out(size_t(n), 0);
    WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), out.data(), n, nullptr, nullptr);
    return out;
}
std::wstring wide(const std::string &s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring out(size_t(n), 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), out.data(), n);
    return out;
}

std::string Post::newId() {
    GUID g{};
    if (FAILED(CoCreateGuid(&g))) return {};
    char s[40];
    snprintf(s, sizeof s, "%08lx%04x%04x%02x%02x%02x%02x%02x%02x%02x%02x", static_cast<unsigned long>(g.Data1), g.Data2, g.Data3, g.Data4[0], g.Data4[1],
             g.Data4[2], g.Data4[3], g.Data4[4], g.Data4[5], g.Data4[6], g.Data4[7]);
    return s;
}

// Encrypted by Windows for this account. Copied to another computer it can't be read, which is right:
// two computers must never share a device id.
void Post::save() const {
    auto dir = Profile::folder();
    if (dir.empty()) return;
    std::string plain = box.saved();
    DATA_BLOB in{DWORD(plain.size()), reinterpret_cast<BYTE *>(plain.data())}, out{};
    if (!CryptProtectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return;
    CreateDirectoryW(dir.c_str(), nullptr);
    auto path = dir + L"\\messages.dat", fresh = path + L".new";
    if (FILE *f = _wfopen(fresh.c_str(), L"wb")) {
        bool ok = fwrite(out.pbData, 1, out.cbData, f) == out.cbData;
        if (fclose(f) == 0 && ok) MoveFileExW(fresh.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
    }
    LocalFree(out.pbData);
}

void Post::load() {
    std::string data;
    if (FILE *f = _wfopen((Profile::folder() + L"\\messages.dat").c_str(), L"rb")) {
        char buffer[4096];
        while (size_t n = fread(buffer, 1, sizeof buffer, f)) data.append(buffer, n);
        fclose(f);
    }
    DATA_BLOB in{DWORD(data.size()), reinterpret_cast<BYTE *>(data.data())}, out{};
    if (data.empty() || !CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return;
    box.restore(std::string(reinterpret_cast<char *>(out.pbData), out.cbData));
    LocalFree(out.pbData);
}

void Post::start(HWND window, UINT m) {
    receiver = window;
    message = m;
    load();
    if (box.device.empty()) box.device = newId();
    box.transmit = [this](const std::string &s) { link.send(s); };
    box.changed = [this] { save(); };
    connect();
}

void Post::connect() {
    link.stop();
    ticket++;                                          // anything the old line still says is ignored
    Pairing p;
    state_ = State::alone;
    if (box.code.empty() || !Pairing::read(box.code, p)) return;
    state_ = State::connecting;
    link.start(receiver, message, p, box.device, ticket);
}

bool Post::pair(std::string code) {
    while (!code.empty() && isspace(static_cast<unsigned char>(code.back()))) code.pop_back();
    while (!code.empty() && isspace(static_cast<unsigned char>(code.front()))) code.erase(0, 1);
    Pairing p;
    if (!code.empty() && !Pairing::read(code, p)) return false;
    if (code == box.code) return true;
    box.code = code;
    box.forget();                                      // and saves
    connect();
    return true;
}

void Post::handle(WPARAM w, LPARAM l) {
    std::unique_ptr<std::string> text(reinterpret_cast<std::string *>(l));
    if (w / 16 != ticket) return;
    switch (w % 16) {
    case Link::connected: state_ = State::online; break;
    case Link::disconnected: state_ = State::connecting; break;
    case Link::wrongKey: state_ = State::refused; break;
    case Link::text: box.receive(*text); break;
    }
}

const wchar_t *Post::describe() const {
    switch (state_) {
    case State::alone: return L"Not paired yet";
    case State::connecting: return L"Offline. It\u2019ll go as soon as Boo connects.";
    case State::online: return L"Connected";
    case State::refused: break;
    }
    return L"The pairing code isn\u2019t accepted";
}
