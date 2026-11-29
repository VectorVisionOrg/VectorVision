#include "stpx_format.h"

#include <algorithm>

namespace vv {

bool has_stpx_magic(std::span<const std::uint8_t> bytes) noexcept {
    return bytes.size() >= kStpxMagic.size() &&
           std::equal(kStpxMagic.begin(), kStpxMagic.end(), bytes.begin());
}

} // namespace vv
