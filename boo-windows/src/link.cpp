#include "link.h"
#include <winhttp.h>
#include <algorithm>
#include <atomic>
#include <deque>
#include <mutex>

bool Pairing::read(const std::string &code, Pairing &out) {
    size_t hash = code.find('#');
    if (hash == std::string::npos) return false;
    std::string key = code.substr(hash + 1);
    if (key.size() < 20 || key.size() > 200) return false;
    for (char c : key) if (!isalnum(static_cast<unsigned char>(c)) && c != '-' && c != '_') return false;
    for (char c : code.substr(0, hash)) if (c <= ' ' || c > '~') return false;
    std::wstring address(code.begin(), code.begin() + ptrdiff_t(hash));
    if (address.find(L"://") == std::wstring::npos) address = L"https://" + address;
    wchar_t host[256];
    URL_COMPONENTS u{};
    u.dwStructSize = sizeof u;
    u.lpszHostName = host;
    u.dwHostNameLength = 256;
    u.dwUrlPathLength = DWORD(-1);
    if (!WinHttpCrackUrl(address.c_str(), DWORD(address.size()), 0, &u) || !u.dwHostNameLength) return false;
    out = {std::wstring(host, u.dwHostNameLength), u.nPort, u.nScheme == INTERNET_SCHEME_HTTPS, key};
    // Without encryption the key could be read on the way, so only on this very computer.
    return out.secure || out.host == L"127.0.0.1" || out.host == L"localhost";
}

namespace {
enum : unsigned { requestSent = 1, headersHere = 2, readDone = 4, writeDone = 8, failed = 16 };

/// Everything WinHTTP may still touch after we stop caring. Freed once its last handle is really closed.
struct Call {
    HANDLE signal = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    HANDLE allClosed = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    std::atomic<unsigned> flags{0};
    std::atomic<int> open{0};
    std::atomic<DWORD> got{0};
    std::atomic<int> kind{0};
    char buffer[8192];
    std::string writing;
    HINTERNET session = nullptr, connection = nullptr, request = nullptr, socket = nullptr;

    void keep(HINTERNET &where, HINTERNET h) { where = h; if (h) open++; }
    ~Call() { CloseHandle(signal); CloseHandle(allClosed); }
};

void CALLBACK onStatus(HINTERNET, DWORD_PTR context, DWORD status, LPVOID info, DWORD) {
    auto *c = reinterpret_cast<Call *>(context);
    if (!c) return;
    unsigned flag = 0;
    switch (status) {
    case WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE: flag = requestSent; break;
    case WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE: flag = headersHere; break;
    case WINHTTP_CALLBACK_STATUS_WRITE_COMPLETE: flag = writeDone; break;
    case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR: flag = failed; break;
    case WINHTTP_CALLBACK_STATUS_READ_COMPLETE: {
        auto *s = static_cast<WINHTTP_WEB_SOCKET_STATUS *>(info);
        c->got = s->dwBytesTransferred;
        c->kind = int(s->eBufferType);
        flag = readDone;
        break;
    }
    case WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING:
        if (--c->open == 0) SetEvent(c->allClosed);          // `c` may be gone right after this
        return;
    default: return;
    }
    c->flags |= flag;
    SetEvent(c->signal);
}
}

struct Link::Worker {
    HWND receiver;
    UINT message;
    Pairing pairing;
    std::string device;
    unsigned ticket;
    HANDLE stop = CreateEventW(nullptr, TRUE, FALSE, nullptr), wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    std::mutex guard;
    std::deque<std::string> outgoing;
    bool isOpen = false, wantsCheck = false;

    ~Worker() { CloseHandle(stop); CloseHandle(wake); }

    void post(Event e, std::string s = {}) {
        auto *copy = new std::string(std::move(s));
        if (!PostMessageW(receiver, message, WPARAM(e) + 16 * WPARAM(ticket), reinterpret_cast<LPARAM>(copy))) delete copy;
    }

    /// Waits for one of `wanted`. False when it failed, took too long, or we're stopping.
    bool waitFor(Call &c, unsigned wanted, DWORD timeout) {
        ULONGLONG until = GetTickCount64() + timeout;
        while (true) {
            if (c.flags & failed) return false;
            if (c.flags & wanted) { c.flags &= ~wanted; return true; }
            ULONGLONG t = GetTickCount64();
            HANDLE both[] = {stop, c.signal};
            if (t >= until || WaitForMultipleObjects(2, both, FALSE, DWORD(until - t)) != WAIT_OBJECT_0 + 1) return false;
        }
    }

    enum class End { lost, wrongKey, replaced };

    bool open(Call &c, End &end) {
        c.keep(c.session, WinHttpOpen(L"Boo", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, WINHTTP_FLAG_ASYNC));
        if (!c.session) return false;
        DWORD_PTR context = reinterpret_cast<DWORD_PTR>(&c);
        WinHttpSetOption(c.session, WINHTTP_OPTION_CONTEXT_VALUE, &context, sizeof context);
        WinHttpSetStatusCallback(c.session, onStatus, WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_FLAG_HANDLES, 0);
        WinHttpSetTimeouts(c.session, 15000, 15000, 30000, 0);           // 0: silence on an open line is normal
        c.keep(c.connection, WinHttpConnect(c.session, pairing.host.c_str(), pairing.port, 0));
        if (!c.connection) return false;
        c.keep(c.request, WinHttpOpenRequest(c.connection, L"GET", L"/v1/connect", nullptr, nullptr, nullptr, pairing.secure ? WINHTTP_FLAG_SECURE : 0));
        if (!c.request) return false;
        // The key must not follow a redirect to somewhere else.
        DWORD never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
        WinHttpSetOption(c.request, WINHTTP_OPTION_REDIRECT_POLICY, &never, sizeof never);
        // Never offer the Windows login to a server that asks for one.
        DWORD off = WINHTTP_DISABLE_AUTHENTICATION;
        WinHttpSetOption(c.request, WINHTTP_OPTION_DISABLE_FEATURE, &off, sizeof off);
        if (!WinHttpSetOption(c.request, WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, nullptr, 0)) return false;
        std::string plain = "Authorization: Bearer " + pairing.key + "\r\nX-Boo-Device: " + device;
        std::wstring headers(plain.begin(), plain.end());
        if (!WinHttpSendRequest(c.request, headers.c_str(), DWORD(-1), nullptr, 0, 0, context) || !waitFor(c, requestSent, 40000)) return false;
        if (!WinHttpReceiveResponse(c.request, nullptr) || !waitFor(c, headersHere, 30000)) return false;
        DWORD status = 0, size = sizeof status;
        WinHttpQueryHeaders(c.request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &size, nullptr);
        if (status == 401) end = End::wrongKey;
        if (status != 101) return false;
        c.keep(c.socket, WinHttpWebSocketCompleteUpgrade(c.request, context));
        return c.socket != nullptr;
    }

    End talk(Call &c) {
        constexpr ULONGLONG quiet = 50000, patience = 20000;
        std::string incoming;
        bool writing = false, pinged = false;
        ULONGLONG lastHeard = GetTickCount64(), pingedAt = 0;
        auto listen = [&] {
            return WinHttpWebSocketReceive(c.socket, c.buffer, sizeof c.buffer, nullptr, nullptr) == NO_ERROR;
        };
        if (!listen()) return End::lost;
        while (true) {
            ULONGLONG t = GetTickCount64(), due = pinged ? pingedAt + patience : lastHeard + quiet;
            if (t >= due) {
                if (pinged) return End::lost;                            // nobody there any more
                std::lock_guard lock(guard);
                outgoing.push_front("ping");
                pinged = true;
                pingedAt = t;
                due = t + patience;
            }
            if (!writing) {
                std::lock_guard lock(guard);
                if (!outgoing.empty()) {
                    c.writing = std::move(outgoing.front());
                    outgoing.pop_front();
                    writing = true;
                }
                if (writing && WinHttpWebSocketSend(c.socket, WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE, c.writing.data(), DWORD(c.writing.size())) != NO_ERROR)
                    return End::lost;
            }
            HANDLE all[] = {stop, wake, c.signal};
            DWORD which = WaitForMultipleObjects(3, all, FALSE, DWORD(due - t));
            if (which == WAIT_OBJECT_0) return End::lost;
            if (which == WAIT_OBJECT_0 + 1) {
                std::lock_guard lock(guard);
                if (wantsCheck && !pinged) lastHeard = 0;                // ask right away
                wantsCheck = false;
            }
            unsigned happened = c.flags.exchange(0);
            if (happened & writeDone) writing = false;
            if (happened & readDone) {
                lastHeard = GetTickCount64();
                pinged = false;
                int kind = c.kind;
                if (kind == WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE) {
                    USHORT code = 0;
                    char reason[128];
                    DWORD used = 0;
                    WinHttpWebSocketQueryCloseStatus(c.socket, &code, reason, sizeof reason, &used);
                    return code == 4000 ? End::replaced : End::lost;
                }
                incoming.append(c.buffer, c.got);
                if (incoming.size() > 4u << 20) return End::lost;
                if (kind == WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE) {
                    if (incoming != "pong") post(text, incoming);
                    incoming.clear();
                }
                if (!listen()) return End::lost;
            }
            if (happened & failed) return End::lost;
        }
    }

    End converse(bool &worked) {
        auto *c = new Call;
        End end = End::lost;
        if (open(*c, end)) {
            { std::lock_guard lock(guard); outgoing.clear(); isOpen = true; wantsCheck = false; }
            worked = true;
            post(connected);
            end = talk(*c);
            { std::lock_guard lock(guard); isOpen = false; }
            post(disconnected);
        }
        for (HINTERNET h : {c->socket, c->request, c->connection, c->session}) if (h) WinHttpCloseHandle(h);
        // WinHTTP may be using the buffers until it says otherwise. If it never does, a small leak beats a crash.
        if (!c->session || WaitForSingleObject(c->allClosed, 10000) == WAIT_OBJECT_0) delete c;
        return end;
    }

    void run() {
        DWORD delay = 0;
        while (true) {
            bool worked = false;
            End end = converse(worked);
            if (end == End::wrongKey) post(wrongKey);
            delay = end != End::lost ? 300000 : worked || !delay ? 2000 : std::min<DWORD>(delay * 2, 300000);
            HANDLE both[] = {stop, wake};
            DWORD jitter = GetTickCount() % (delay / 4);                 // so two computers don't retry in step
            if (WaitForMultipleObjects(2, both, FALSE, delay + jitter) == WAIT_OBJECT_0) return;
        }
    }
};

void Link::start(HWND receiver, UINT message, const Pairing &pairing, const std::string &device, unsigned ticket) {
    stop();
    worker = std::make_shared<Worker>();
    worker->receiver = receiver;
    worker->message = message;
    worker->pairing = pairing;
    worker->device = device;
    worker->ticket = ticket;
    thread = CreateThread(nullptr, 256 * 1024, [](void *p) -> DWORD {
        std::unique_ptr<std::shared_ptr<Worker>> self(static_cast<std::shared_ptr<Worker> *>(p));
        (*self)->run();
        return 0;
    }, new std::shared_ptr<Worker>(worker), STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
}

void Link::stop() {
    if (!worker) return;
    SetEvent(worker->stop);
    WaitForSingleObject(thread, 3000);                 // it keeps its own share of the worker if it needs longer
    CloseHandle(thread);
    thread = nullptr;
    worker.reset();
}

void Link::send(const std::string &s) {
    if (!worker) return;
    std::lock_guard lock(worker->guard);
    if (!worker->isOpen) return;
    worker->outgoing.push_back(s);
    SetEvent(worker->wake);
}

void Link::check() {
    if (!worker) return;
    std::lock_guard lock(worker->guard);
    worker->wantsCheck = true;
    SetEvent(worker->wake);
}
