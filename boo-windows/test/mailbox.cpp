// Messages must survive every way a connection can fail: nothing lost, nothing shown twice.
#include "../src/json.h"
#include "../src/mailbox.h"
#include <cstdio>
static int failures = 0;
#define CHECK(c) do { if (!(c)) { failures++; printf("FAILED line %d: %s\n", __LINE__, #c); } } while (0)
struct Box : Mailbox {
    std::vector<std::string> sent; int reads = 0; std::string refusal;
    Box() { transmit = [this](auto &s) { sent.push_back(s); }; wasRead = [this](int n) { reads += n; }; refused = [this](auto &e) { refusal = e; }; }
};
static std::string hello(std::string messages, std::string seen = "") { return "{\"type\":\"hello\",\"messages\":[" + messages + "],\"seen\":[" + seen + "],\"animations\":[]}"; }
int main() {
    Json j;
    CHECK(Json::parse(R"({"a":[1,-2.5e1,true,null],"b":"\ud83d\udc7b \"x\"\n","c":{}})", j));
    CHECK(j["a"].items.size() == 4 && j["a"].items[1].number == -25 && j["b"].text == "\xF0\x9F\x91\xBB \"x\"\n");
    CHECK(j["nope"]["deeper"].text.empty());
    for (auto bad : {"", "{", "[1,", "\"abc", "{\"a\"}", "tru", "1 2", "{\"a\":\"\\u12\"}", "-", "[1]]"}) CHECK(!Json::parse(bad, j));
    CHECK(!Json::parse(std::string(100000, '['), j));
    std::string odd = "a\"b\\c\n\t\x01 \xE0\xA4\xA8";
    CHECK(Json::parse(Json::quote(odd), j) && j.text == odd);

    { Box b; b.send("id-1", "hi");                                   // sent, confirmed, read
      CHECK(b.sent.size() == 1 && b.unsent() == 1);
      b.receive(R"({"type":"sent","id":"id-1"})"); CHECK(b.unsent() == 0);
      b.receive(R"({"type":"seen","id":"id-1"})"); b.receive(R"({"type":"seen","id":"id-1"})"); CHECK(b.reads == 1); }
    { Box a; a.code = "c"; a.device = "d"; a.send("id-1", "line\n\"two\"");  // written offline, then a restart
      Box b; b.restore(a.saved()); CHECK(b.unsent() == 1 && b.code == "c" && b.device == "d");
      b.receive(hello("")); CHECK(b.sent.size() == 1 && Json::parse(b.sent[0], j) && j["text"].text == "line\n\"two\""); }
    { Box b; b.send("id-1", "hi"); b.receive(hello("", "\"id-1\"")); // the confirmation got lost, but it was read
      CHECK(b.unsent() == 0 && b.reads == 1 && b.sent.size() == 1); }
    { Box b; std::string m = R"({"id":"m-1","text":"yo","at":5})";   // the same message twice
      b.receive("{\"type\":\"message\",\"message\":" + m + "}"); b.receive(hello(m)); CHECK(b.inbox.size() == 1 && b.inbox[0].text == "yo");
      b.markRead("m-1"); CHECK(b.inbox.empty());
      Box c; c.restore(b.saved()); c.receive(hello(m));              // "read" got lost: say it again, don't show it again
      CHECK(c.inbox.empty() && c.sent.size() == 1 && Json::parse(c.sent[0], j) && j["type"].text == "seen");
      c.receive(hello("")); c.receive(hello(m)); CHECK(c.inbox.size() == 1); }
    { Box b; b.receive(hello(R"({"id":"m-1","text":"1"},{"id":"m-2","text":"2"})")); CHECK(b.inbox.size() == 2 && b.inbox[0].id == "m-1");
      b.receive(R"({"type":"seen","id":"m-1"})"); CHECK(b.inbox.size() == 1);    // read on another computer
      b.receive(hello("")); CHECK(b.inbox.empty()); }
    { Box b; b.send("id-1", "hi"); b.receive(R"({"type":"error","id":"id-1","error":"full"})"); CHECK(b.unsent() == 0 && b.refusal == "full"); }
    { Box b; for (auto s : {"", "nope", "[]", "{}", R"({"type":"message"})", R"({"type":5,"id":[]})", R"({"type":"hello","messages":7})"}) b.receive(s); CHECK(b.inbox.empty()); }
    printf(failures ? "%d failures\n" : "mailbox ok\n", failures);
    return failures != 0;
}
