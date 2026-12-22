// What was sent, what arrived and what has been read. Knows nothing about Windows or networks.
// Survives lost connections and restarts: everything unfinished is kept, and tried again.
#pragma once
#include <deque>
#include <functional>
#include <string>
#include <vector>

struct Message {
    std::string id, text, animation;
    double at = 0;                                     // milliseconds since 1970
};

class Mailbox {
public:
    std::string code, device;                          // the pairing code, and this copy's own id
    std::deque<Message> inbox;                         // not read yet, oldest first

    std::function<void(const std::string &)> transmit = [](auto &) {};
    std::function<void()> changed = [] {};             // worth saving
    std::function<void(int)> wasRead = [](int) {};     // this many of ours were read
    std::function<void(const std::string &)> refused = [](auto &) {};

    void send(const std::string &id, const std::string &text);
    void markRead(const std::string &id);
    void receive(const std::string &json);             // one message from the server
    void forget();                                     // paired with someone else, or nobody
    size_t unsent() const { return outbox.size(); }

    std::string saved() const;
    void restore(const std::string &json);

private:
    std::vector<Message> outbox;                       // the server hasn't confirmed these
    std::vector<std::string> awaiting;                 // the server has these, nobody has read them yet
    std::vector<std::string> read;                     // we read these; the server may not know yet
    void hello(const struct Json &);
    void arrived(const struct Json &);
    void transmitMessage(const Message &);
};
