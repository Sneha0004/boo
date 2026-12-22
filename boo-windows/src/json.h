// Just enough JSON to talk to the server. Bad input gives nulls and empty values, never a crash.
#pragma once
#include <string>
#include <vector>

struct Json {
    enum class Type { null, boolean, number, text, array, object } type = Type::null;
    bool yes = false;
    double number = 0;
    std::string text;                                  // UTF-8
    std::vector<Json> items;
    std::vector<std::pair<std::string, Json>> fields;

    const Json &operator[](const char *name) const;    // null when it isn't there
    static bool parse(const std::string &source, Json &out);
    static std::string quote(const std::string &s);
};
