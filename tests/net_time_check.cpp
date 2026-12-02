#include "net_time_check.h"

#include <cassert>
#include <iostream>

using pplay::NetTimeCheck::Sample;
using pplay::NetTimeCheck::evaluate;

int main() {
    constexpr long long local = 1900000000ll;
    constexpr long long oneAndHalfDays = 36ll * 60 * 60;

    auto result = evaluate({});
    assert(!result.consensus && !result.warning);

    result = evaluate({{local, local - oneAndHalfDays}});
    assert(result.consensus && result.warning);
    assert(result.agreeing == 1);
    assert(result.offset == oneAndHalfDays);

    result = evaluate({{local, local - 900}});
    assert(result.consensus && !result.warning);
    assert(result.offset == 900);

    // Invalid primary response: fail over to the first valid secondary source.
    result = evaluate({{0, 0}, {local + 1, local + 1 - 901},
                       {local + 2, local + 2 - oneAndHalfDays}});
    assert(result.consensus && !result.warning);
    assert(result.agreeing == 1);
    assert(result.offset == 901);

    // Later sources are ignored after the first usable Date header.
    result = evaluate({{local, local - 300},
                       {local + 1, local + 1 - oneAndHalfDays}});
    assert(result.consensus && !result.warning);
    assert(result.offset == 300);

    result = evaluate({{0, local}, {local, 0}, {-1, -1}});
    assert(!result.consensus && !result.warning);

    std::cout << "PASS network time: ordered fail-over, first usable Date and drift threshold\n";
}
