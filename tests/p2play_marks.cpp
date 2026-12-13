#include "p2play_marks.h"
#include "../src/filer/Browser/json.hpp"

#include <cassert>
#include <string>
#include <vector>

int main() {
    using pplay::P2PlayMarks::fromJson;
    using pplay::P2PlayMarks::join;
    using pplay::P2PlayMarks::split;
    using pplay::P2PlayMarks::toJsonArray;
    using json = nlohmann::json;

    const std::vector<std::string> marks = split(" Drama, Adventure ,, Drama, Mystery ");
    assert((marks == std::vector<std::string>{"Drama", "Adventure", "Mystery"}));
    assert(join(marks) == "Drama, Adventure, Mystery");
    assert(split("").empty());
    assert(split(" , , ").empty());
    assert((split("Остросюжетный, Комедия") ==
            std::vector<std::string>{"Остросюжетный", "Комедия"}));

    const json wire = toJsonArray<json>("Drama, Adventure, Drama");
    assert(wire.is_array());
    assert((wire == json::array({"Drama", "Adventure"})));
    assert(fromJson<json>(wire) == "Drama, Adventure");
    assert(fromJson<json>(json("Legacy, Comedy")) == "Legacy, Comedy");
    assert(fromJson<json>(json::array()) == "");
}
