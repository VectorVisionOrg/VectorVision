#include "stpx_format.h"

#include <array>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace vv;

static void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

int main() {
    try {
        constexpr std::array<std::uint8_t, 8> expected{
            0x53, 0x54, 0x50, 0x58, 0x0d, 0x0a, 0x1a, 0x0a
        };
        check(kStpxMagic == expected, "STPX magic bytes must match the frozen signature");
        check(has_stpx_magic(expected), "STPX signature not detected");

        std::vector<std::uint8_t> file(expected.begin(), expected.end());
        file.push_back(0); // Payload is intentionally unspecified at this stage.
        check(has_stpx_magic(file), "STPX signature must be recognized at file offset zero");

        check(!has_stpx_magic(std::span<const std::uint8_t>(expected.data(), 7)),
              "truncated STPX signature accepted");
        auto wrong = expected;
        wrong[3] = 'V';
        check(!has_stpx_magic(wrong), "wrong signature accepted as STPX");

        std::cout << "STPX signature tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
