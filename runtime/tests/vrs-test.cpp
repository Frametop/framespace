#include "../vrs/map.h"
#include <cassert>
int main() {
    for (int width : {2048, 2240, 2560}) {
        vrs::Map m(width, 1793);
        m.Protect(0, width - 1, 0, 512, 512);
        assert(m.bytes[m.w - 1] == 0 && m.bytes[m.w] == 5);
        m.Protect(1, -8, 8, 9, 1);
        assert(m.bytes[3 * m.w - 1] == 0 && m.bytes[3 * m.w] == 0 && m.bytes[3 * m.w + 1] == 5);
        m.Protect(1, width - 2, 1792, 1, 5);
        assert(m.bytes.back() == 0);
        assert(std::count(m.bytes.begin(), m.bytes.end(), 0) == 66);
    }
    try {
        vrs::Map bad(2049, 1024);
        assert(false);
    } catch (const std::invalid_argument &) {
    }
}
