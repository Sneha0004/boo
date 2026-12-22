#include "mailbox.h"
#include "json.h"
#include <algorithm>

template <class T> static bool has(const std::vector<T> &v, const T &x) { return std::find(v.begin(), v.end(), x) != v.end(); }

void Mailbox::transmitMessage(const Message &m) {
    transmit("{\"type\":\"message\",\"id\":" + Json::quote(m.id) + ",\"text\":" + Json::quote(m.text) + "}");
}

void Mailbox::send(const std::string &id, const std::string &text) {
    outbox.push_back({id, text, "", 0});
    changed();
    transmitMessage(outbox.back());
}

void Mailbox::markRead(const std::string &id) {
    inbox.erase(std::remove_if(inbox.begin(), inbox.end(), [&](auto &m) { return m.id == id; }), inbox.end());
    if (!has(read, id)) read.push_back(id);
    changed();
    transmit("{\"type\":\"seen\",\"id\":" + Json::quote(id) + "}");
}

void Mailbox::forget() {
    inbox.clear();
    outbox.clear();
    awaiting.clear();
    read.clear();
    changed();
}

void Mailbox::arrived(const Json &m) {
    Message in{m["id"].text, m["text"].text, m["animation"].text, m["at"].number};
    if (in.id.empty() || has(read, in.id)) return;
    for (auto &known : inbox) if (known.id == in.id) return;
    inbox.push_back(std::move(in));
}

void Mailbox::hello(const Json &j) {
    // Anything we read that the server still thinks is waiting didn't get through. The rest is done.
    std::vector<std::string> waiting;
    for (auto &m : j["messages"].items) waiting.push_back(m["id"].text);
    read.erase(std::remove_if(read.begin(), read.end(), [&](auto &id) { return !has(waiting, id); }), read.end());
    for (auto &id : read) transmit("{\"type\":\"seen\",\"id\":" + Json::quote(id) + "}");
    // Read on another computer in the meantime.
    inbox.erase(std::remove_if(inbox.begin(), inbox.end(), [&](auto &m) { return !has(waiting, m.id); }), inbox.end());
    for (auto &m : j["messages"].items) arrived(m);

    int count = 0;
    for (auto &s : j["seen"].items) {
        auto it = std::find(awaiting.begin(), awaiting.end(), s.text);
        if (it != awaiting.end()) { awaiting.erase(it); count++; }
        // Read before we even heard that the server had it.
        auto sent = std::find_if(outbox.begin(), outbox.end(), [&](auto &m) { return m.id == s.text; });
        if (sent != outbox.end()) { outbox.erase(sent); count++; }
    }
    for (auto &m : outbox) transmitMessage(m);
    changed();
    if (count) wasRead(count);
}

void Mailbox::receive(const std::string &source) {
    Json j;
    if (!Json::parse(source, j)) return;
    const std::string &type = j["type"].text, &id = j["id"].text;
    auto sent = std::find_if(outbox.begin(), outbox.end(), [&](auto &m) { return m.id == id; });
    if (type == "hello") hello(j);
    else if (type == "message") arrived(j["message"]);
    else if (type == "sent" && sent != outbox.end()) {
        outbox.erase(sent);
        awaiting.push_back(id);
        if (awaiting.size() > 100) awaiting.erase(awaiting.begin());
        changed();
    } else if (type == "seen") {
        auto it = std::find(awaiting.begin(), awaiting.end(), id);
        if (it != awaiting.end()) { awaiting.erase(it); changed(); wasRead(1); }
        inbox.erase(std::remove_if(inbox.begin(), inbox.end(), [&](auto &m) { return m.id == id; }), inbox.end());
    } else if (type == "error" && sent != outbox.end()) {
        outbox.erase(sent);                            // trying again would only be refused again
        changed();
        refused(j["error"].text);
    }
}

std::string Mailbox::saved() const {
    auto list = [](const std::vector<std::string> &v) {
        std::string s = "[";
        for (auto &x : v) s += (s.size() > 1 ? "," : "") + Json::quote(x);
        return s + "]";
    };
    std::string s = "{\"code\":" + Json::quote(code) + ",\"device\":" + Json::quote(device) + ",\"awaiting\":" + list(awaiting) +
                    ",\"read\":" + list(read) + ",\"outbox\":[";
    for (auto &m : outbox) s += (&m == outbox.data() ? "" : ",") + ("{\"id\":" + Json::quote(m.id)) + ",\"text\":" + Json::quote(m.text) + "}";
    return s + "]}";
}

void Mailbox::restore(const std::string &source) {
    Json j;
    if (!Json::parse(source, j)) return;
    code = j["code"].text;
    device = j["device"].text;
    for (auto &x : j["awaiting"].items) awaiting.push_back(x.text);
    for (auto &x : j["read"].items) read.push_back(x.text);
    for (auto &m : j["outbox"].items) outbox.push_back({m["id"].text, m["text"].text, "", 0});
}
