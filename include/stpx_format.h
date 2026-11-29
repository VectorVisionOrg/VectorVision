#pragma once

#include <array>
#include <cstdint>
#include <span>

namespace vv {

// STPX v0 identity. This signature is frozen; the payload syntax is still being designed.
inline constexpr std::array<std::uint8_t, 8> kStpxMagic{
    'S', 'T', 'P', 'X', '\r', '\n', 0x1a, '\n'
};

// Checks only the eight-byte file signature, not the not-yet-defined STPX payload.
bool has_stpx_magic(std::span<const std::uint8_t> bytes) noexcept;

} // namespace vv
