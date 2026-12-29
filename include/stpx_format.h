#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vv {

inline constexpr std::array<std::uint8_t, 8> kStpxMagic{
    'S', 'T', 'P', 'X', '\r', '\n', 0x1a, '\n'
};
inline constexpr std::uint16_t kStpxVersionMajor = 1;
inline constexpr std::uint16_t kStpxVersionMinor = 0;
inline constexpr std::uint32_t kStpxFlagZlibCompression = 1u << 0;
inline constexpr std::uint32_t kStpxFlagRightHandedZUp = 1u << 1;
inline constexpr std::uint32_t kStpxNone = 0xFFFFFFFFu;
inline constexpr std::uint64_t kStpxMaxPayload = 256ull * 1024 * 1024;
inline constexpr std::uint32_t kStpxMaxChunks = 64;

// Checks only the eight-byte file signature, not the payload.
bool has_stpx_magic(std::span<const std::uint8_t> bytes) noexcept;

// ---------------------------------------------------------------------------
// STPX v1 data model
// ---------------------------------------------------------------------------

struct StpxPoint {
    double x = 0, y = 0, z = 0;
    bool operator==(const StpxPoint&) const = default;
};

struct StpxDirection {
    double dx = 0, dy = 0, dz = 0;
    bool operator==(const StpxDirection&) const = default;
};

struct StpxAxis2 {
    std::uint32_t origin = 0;
    std::uint32_t axis = 0;
    std::uint32_t ref_direction = 0;
    bool operator==(const StpxAxis2&) const = default;
};

enum class StpxCurveKind : std::uint8_t { Line = 1, Circle = 2, Ellipse = 3, BSpline = 4 };
enum class StpxSurfaceKind : std::uint8_t {
    Plane = 1, Cylindrical = 2, Conical = 3, Spherical = 4, Toroidal = 5, BSpline = 6
};

struct StpxCurve {
    StpxCurveKind kind = StpxCurveKind::Line;
    std::uint32_t placement = 0; // used by Line/Circle/Ellipse
    double value_a = 0;           // Line: length; Circle: radius; Ellipse: radius_major
    double value_b = 0;           // Ellipse: radius_minor
    std::uint8_t degree = 0;      // B-spline degree, >= 1
    bool rational = false;        // B-spline rational flag
    std::vector<std::uint32_t> control_points;
    std::vector<double> knots;
    std::vector<double> weights;
    bool operator==(const StpxCurve&) const = default;
};

struct StpxSurface {
    StpxSurfaceKind kind = StpxSurfaceKind::Plane;
    std::uint32_t placement = 0; // used by Plane/Cylindrical/Conical/Spherical/Toroidal
    double value_a = 0;           // Cylindrical/Conical/Spherical: radius; Toroidal: major_radius
    double value_b = 0;           // Conical: semi_angle; Toroidal: minor_radius
    std::uint8_t u_degree = 0;    // B-spline u degree, >= 1
    std::uint8_t v_degree = 0;    // B-spline v degree, >= 1
    bool rational = false;
    std::uint32_t u_count = 0;
    std::uint32_t v_count = 0;
    std::vector<std::uint32_t> control_points;
    std::vector<double> u_knots;
    std::vector<double> v_knots;
    std::vector<double> weights;
    bool operator==(const StpxSurface&) const = default;
};

struct StpxVertex {
    std::uint32_t point = 0;
    bool operator==(const StpxVertex&) const = default;
};

struct StpxEdge {
    std::uint32_t start_vertex = 0;
    std::uint32_t end_vertex = 0;
    std::uint32_t curve = 0;
    bool same_sense = true;
    bool operator==(const StpxEdge&) const = default;
};

struct StpxOrientedEdge {
    std::uint32_t edge = 0;
    bool forward = true;
    bool operator==(const StpxOrientedEdge&) const = default;
};

struct StpxLoop {
    std::vector<std::uint32_t> edges;
    bool operator==(const StpxLoop&) const = default;
};

struct StpxBound {
    std::uint32_t loop = 0;
    bool orientation = true;
    bool operator==(const StpxBound&) const = default;
};

struct StpxFace {
    std::vector<std::uint32_t> bounds;
    std::uint32_t surface = 0;
    std::uint32_t material = kStpxNone;
    bool same_sense = true;
    bool operator==(const StpxFace&) const = default;
};

struct StpxShell {
    std::vector<std::uint32_t> faces;
    bool operator==(const StpxShell&) const = default;
};

struct StpxSolid {
    std::uint32_t shell = 0;
    std::string name;
    bool operator==(const StpxSolid&) const = default;
};

struct StpxMaterial {
    std::uint32_t id = 0;
    std::array<float, 4> base_color{{0.0f, 0.0f, 0.0f, 1.0f}};
    float metallic = 0.0f;
    float roughness = 0.0f;
    float ior = 1.0f;
    std::array<float, 3> emissive{{0.0f, 0.0f, 0.0f}};
    bool operator==(const StpxMaterial&) const = default;
};

struct StpxNode {
    std::uint32_t id = 0;
    std::uint32_t parent = kStpxNone;
    std::uint32_t solid = kStpxNone;
    std::array<double, 16> transform{};
    std::uint32_t material_override = kStpxNone;
    bool operator==(const StpxNode&) const = default;
};

enum class StpxJointType : std::uint8_t {
    Revolute = 1, Prismatic = 2, Cylindrical = 3, Spherical = 4, Planar = 5, Fixed = 6
};

struct StpxJointDof {
    bool has_limit = false;
    double min_limit = 0, max_limit = 0, default_value = 0;
    bool operator==(const StpxJointDof&) const = default;
};

struct StpxJoint {
    std::uint32_t id = 0;
    StpxJointType type = StpxJointType::Fixed;
    std::uint32_t parent_node = kStpxNone;
    std::uint32_t child_node = kStpxNone;
    std::uint32_t parent_frame = kStpxNone;
    std::uint32_t child_frame = kStpxNone;
    std::vector<StpxJointDof> dofs;
    bool operator==(const StpxJoint&) const = default;
};

struct StpxBone {
    std::uint32_t id = 0;
    std::uint32_t parent = kStpxNone;
    std::array<double, 16> bind_transform{};
    bool operator==(const StpxBone&) const = default;
};

struct StpxBinding {
    std::uint32_t bone = 0;
    std::uint8_t target_kind = 0; // 1 = curve control point, 2 = surface control point
    std::uint32_t target = 0;
    std::uint32_t control_point = 0;
    double weight = 0;
    bool operator==(const StpxBinding&) const = default;
};

struct StpxMetaEntry {
    std::string key;
    std::string value;
    bool operator==(const StpxMetaEntry&) const = default;
};

struct StpxDocument {
    std::uint32_t flags = kStpxFlagRightHandedZUp;
    double unit_scale_to_mm = 1.0;
    std::vector<StpxMetaEntry> meta;
    std::vector<StpxMaterial> materials;
    std::vector<StpxPoint> points;
    std::vector<StpxDirection> directions;
    std::vector<StpxAxis2> placements;
    std::vector<StpxCurve> curves;
    std::vector<StpxSurface> surfaces;
    std::vector<StpxVertex> vertices;
    std::vector<StpxEdge> edges;
    std::vector<StpxOrientedEdge> oriented_edges;
    std::vector<StpxLoop> loops;
    std::vector<StpxBound> bounds;
    std::vector<StpxFace> faces;
    std::vector<StpxShell> shells;
    std::vector<StpxSolid> solids;
    std::vector<StpxNode> nodes;
    std::vector<StpxJoint> joints;
    std::vector<StpxBone> bones;
    std::vector<StpxBinding> bindings;
    bool operator==(const StpxDocument&) const = default;
};

// Serializes a document to a complete `.stpx` v1 file.
std::vector<std::uint8_t> write_stpx(const StpxDocument& doc);

// Parses and validates a `.stpx` v1 file; throws std::runtime_error on any error.
StpxDocument read_stpx(std::span<const std::uint8_t> file);

// Validates a document; throws std::runtime_error on any error.
void validate_stpx(const StpxDocument& doc);

} // namespace vv
