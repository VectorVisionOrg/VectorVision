#include "stpx_format.h"

#include <array>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace vv;

static int g_failures = 0;

static void check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << "\n";
        ++g_failures;
    }
}
#define CHECK(cond) check((cond), #cond)

static void expect_throw(const std::vector<std::uint8_t>& bytes, const char* message) {
    try {
        read_stpx(bytes);
    } catch (const std::exception&) {
        return;
    }
    check(false, message);
}

// ---------------------------------------------------------------------------
// Test document
// ---------------------------------------------------------------------------

static StpxDocument make_document() {
    StpxDocument d;
    d.flags = vv::kStpxFlagRightHandedZUp;
    d.meta.push_back({"author", "VectorVision test"});
    d.meta.push_back({"name", "part"});
    StpxMaterial m;
    m.id = 0;
    m.base_color = {0.8f, 0.1f, 0.1f, 1.0f};
    m.metallic = 0.5f;
    m.roughness = 0.25f;
    m.ior = 1.45f;
    m.emissive = {0.0f, 0.0f, 0.0f};
    d.materials.push_back(m);
    // points 0..5
    d.points.push_back({0, 0, 0});
    d.points.push_back({1, 0, 0});
    d.points.push_back({1, 1, 0});
    d.points.push_back({0, 1, 0});
    d.points.push_back({2, 0, 0});
    d.points.push_back({0, 0, 2});
    // directions: 0 -> (1,0,0), 1 -> (0,0,1)
    d.directions.push_back({1, 0, 0});
    d.directions.push_back({0, 0, 1});
    // placement 0: origin point 0, axis dir 0, ref dir 1
    d.placements.push_back({0, 0, 1});
    // curves: 0 = line, 1 = b-spline, 2 = circle
    StpxCurve line;
    line.kind = StpxCurveKind::Line;
    line.placement = 0;
    line.value_a = 1.0;
    d.curves.push_back(line);
    StpxCurve bspline;
    bspline.kind = StpxCurveKind::BSpline;
    bspline.degree = 1;
    bspline.control_points = {0, 1, 2};
    bspline.knots = {0, 1, 2, 3, 4}; // 3 + 1 + 1
    d.curves.push_back(bspline);
    StpxCurve circle;
    circle.kind = StpxCurveKind::Circle;
    circle.placement = 0;
    circle.value_a = 2.0;
    d.curves.push_back(circle);
    // surfaces: 0 = plane, 1 = b-spline surface, 2 = cylindrical
    StpxSurface plane;
    plane.kind = StpxSurfaceKind::Plane;
    plane.placement = 0;
    d.surfaces.push_back(plane);
    StpxSurface bsurf;
    bsurf.kind = StpxSurfaceKind::BSpline;
    bsurf.u_degree = 1;
    bsurf.v_degree = 1;
    bsurf.u_count = 2;
    bsurf.v_count = 2;
    bsurf.u_knots = {0, 1, 2, 3};   // 2 + 1 + 1
    bsurf.v_knots = {0, 1, 2, 3};
    bsurf.control_points = {0, 1, 2, 3};
    d.surfaces.push_back(bsurf);
    StpxSurface cyl;
    cyl.kind = StpxSurfaceKind::Cylindrical;
    cyl.placement = 0;
    cyl.value_a = 3.0;
    d.surfaces.push_back(cyl);
    // vertices / edges / oriented edges / loops / bounds / faces / shells / solids
    d.vertices.push_back({0});
    d.vertices.push_back({1});
    StpxEdge e0;
    e0.start_vertex = 0;
    e0.end_vertex = 1;
    e0.curve = 0; // line
    e0.same_sense = true;
    d.edges.push_back(e0);
    StpxEdge e1;
    e1.start_vertex = 1;
    e1.end_vertex = 0;
    e1.curve = 0;
    e1.same_sense = false;
    d.edges.push_back(e1);
    StpxOrientedEdge oe0;
    oe0.edge = 0;
    oe0.forward = true;
    d.oriented_edges.push_back(oe0);
    StpxOrientedEdge oe1;
    oe1.edge = 1;
    oe1.forward = false;
    d.oriented_edges.push_back(oe1);
    StpxLoop loop;
    loop.edges = {0, 1};
    d.loops.push_back(loop);
    StpxBound bound;
    bound.loop = 0;
    bound.orientation = true;
    d.bounds.push_back(bound);
    StpxFace face;
    face.bounds = {0};
    face.surface = 0;
    face.material = 0;
    face.same_sense = true;
    d.faces.push_back(face);
    StpxShell shell;
    shell.faces = {0};
    d.shells.push_back(shell);
    StpxSolid solid;
    solid.shell = 0;
    solid.name = "part";
    d.solids.push_back(solid);
    // nodes: 0 root, 1 child
    StpxNode n0;
    n0.id = 100;
    d.nodes.push_back(n0);
    StpxNode n1;
    n1.id = 101;
    n1.parent = 100;
    d.nodes.push_back(n1);
    // joints: revolute between nodes
    StpxJoint j0;
    j0.id = 1;
    j0.type = StpxJointType::Revolute;
    j0.parent_node = 100;
    j0.child_node = 101;
    j0.parent_frame = 0;
    j0.child_frame = 0;
    StpxJointDof dof;
    dof.has_limit = true;
    dof.min_limit = 0.0;
    dof.max_limit = 1.0;
    dof.default_value = 0.5;
    j0.dofs.push_back(dof);
    d.joints.push_back(j0);
    // bones: root only
    StpxBone bone;
    bone.id = 1;
    d.bones.push_back(bone);
    // binding: curve control point 0 of the b-spline curve (index 1)
    StpxBinding bind;
    bind.bone = 0;
    bind.target_kind = 1;
    bind.target = 1; // b-spline curve index
    bind.control_point = 0;
    bind.weight = 1.0;
    d.bindings.push_back(bind);
    return d;
}

// ---------------------------------------------------------------------------
// Test helpers for crafting raw files
// ---------------------------------------------------------------------------

static std::uint32_t test_crc32(std::span<const std::uint8_t> bytes) {
    std::uint32_t c = 0xffffffffu;
    for (auto x : bytes) {
        c ^= x;
        for (int i = 0; i < 8; ++i) c = (c >> 1) ^ (0xedb88320u & -(c & 1u));
    }
    return c ^ 0xffffffffu;
}

static void put32_at(std::vector<std::uint8_t>& b, std::size_t off, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) b[off + i] = static_cast<std::uint8_t>(v >> (8 * i));
}
static std::uint32_t get32_at(const std::vector<std::uint8_t>& b, std::size_t off) {
    std::uint32_t v = 0;
    for (int i = 0; i < 4; ++i) v |= static_cast<std::uint32_t>(b[off + i]) << (8 * i);
    return v;
}

static std::vector<std::uint8_t> patch_chunk_count(std::vector<std::uint8_t> file, std::uint32_t count) {
    put32_at(file, 24, count);
    std::uint32_t crc = test_crc32(std::span<const std::uint8_t>(file.data(), 28));
    put32_at(file, 28, crc);
    return file;
}

static std::vector<std::uint8_t> append_chunk(const std::vector<std::uint8_t>& file,
                                               const std::string& fourcc,
                                               const std::vector<std::uint8_t>& payload) {
    std::vector<std::uint8_t> chunk;
    chunk.reserve(24 + payload.size() + 4);
    for (std::size_t i = 0; i < 4; ++i) chunk.push_back(static_cast<std::uint8_t>(fourcc[i]));
    for (int i = 0; i < 4; ++i) chunk.push_back(0); // chunk flags
    std::uint64_t raw = payload.size();
    for (int i = 0; i < 8; ++i) chunk.push_back(static_cast<std::uint8_t>(raw >> (8 * i)));
    std::uint64_t stored = payload.size();
    for (int i = 0; i < 8; ++i) chunk.push_back(static_cast<std::uint8_t>(stored >> (8 * i)));
    chunk.insert(chunk.end(), payload.begin(), payload.end());
    std::size_t pad = (4 - (payload.size() % 4)) % 4;
    chunk.insert(chunk.end(), pad, 0);
    std::uint32_t crc = test_crc32(payload);
    for (int i = 0; i < 4; ++i) chunk.push_back(static_cast<std::uint8_t>(crc >> (8 * i)));
    auto out = file;
    out.insert(out.end(), chunk.begin(), chunk.end());
    return patch_chunk_count(out, get32_at(out, 24) + 1);
}

static bool contains_ascii(const std::vector<std::uint8_t>& bytes, const std::string& needle) {
    if (needle.empty() || bytes.size() < needle.size()) return false;
    for (std::size_t i = 0; i + needle.size() <= bytes.size(); ++i)
        if (std::memcmp(bytes.data() + i, needle.data(), needle.size()) == 0) return true;
    return false;
}

// ---------------------------------------------------------------------------
// Tests
// ---------------------------------------------------------------------------

static void run_signature_tests() {
    static constexpr std::array<std::uint8_t, 8> expected{
        0x53, 0x54, 0x50, 0x58, 0x0d, 0x0a, 0x1a, 0x0a};
    check(kStpxMagic == expected, "STPX magic bytes must match the frozen signature");
    check(has_stpx_magic(expected), "STPX signature detected");
    std::vector<std::uint8_t> file(expected.begin(), expected.end());
    file.push_back(0);
    check(has_stpx_magic(file), "STPX signature recognized at offset zero");
    check(!has_stpx_magic(std::span<const std::uint8_t>(expected.data(), 7)),
          "truncated STPX signature rejected");
    auto wrong = expected;
    wrong[3] = 'V';
    check(!has_stpx_magic(wrong), "wrong signature rejected");
}

static void run_roundtrip_tests() {
    StpxDocument doc = make_document();
    auto bytes = write_stpx(doc);
    check(!bytes.empty(), "written file not empty");
    StpxDocument back = read_stpx(bytes);
    check(back == doc, "round-trip document equality");
    auto bytes2 = write_stpx(back);
    check(bytes == bytes2, "byte-identical rewrite");

    // No triangle mesh data anywhere in the file.
    check(!contains_ascii(bytes, "MESH"), "no MESH string in file");
    check(!contains_ascii(bytes, "TRIANG"), "no TRIANG string in file");
    check(!contains_ascii(bytes, "TRIAN"), "no TRIAN string in file");
}

static void run_rejection_tests() {
    StpxDocument doc = make_document();
    auto bytes = write_stpx(doc);

    auto bad_magic = bytes;
    bad_magic[0] ^= 0xFF;
    expect_throw(bad_magic, "wrong magic accepted");

    auto bad_crc = bytes;
    bad_crc[60] ^= 0xFF;
    expect_throw(bad_crc, "corrupted chunk payload accepted");

    auto bad_doc = doc;
    bad_doc.edges[0].curve = 9999;
    expect_throw(write_stpx(bad_doc), "out-of-range edge index accepted");

    auto bad_doc2 = doc;
    bad_doc2.curves[1].knots.pop_back();
    expect_throw(write_stpx(bad_doc2), "invalid b-spline knot count accepted");

    auto bad_doc3 = doc;
    bad_doc3.nodes[0].parent = bad_doc3.nodes[1].id;
    bad_doc3.nodes[1].parent = bad_doc3.nodes[0].id;
    expect_throw(write_stpx(bad_doc3), "cyclic assembly accepted");

    auto bad_doc4 = doc;
    bad_doc4.curves[1].control_points.push_back(9999);
    expect_throw(write_stpx(bad_doc4), "b-spline control point out of range accepted");

    auto bad_doc5 = doc;
    bad_doc5.bindings[0].weight = 2.0;
    expect_throw(write_stpx(bad_doc5), "binding weight out of range accepted");

    // Unknown critical chunk must fail.
    auto with_unknown = append_chunk(bytes, "ZZZZ", {'x'});
    expect_throw(with_unknown, "unknown critical chunk accepted");

    // Unknown non-critical chunk must be skipped.
    auto with_skip = append_chunk(bytes, "zzzz", {});
    StpxDocument skipped = read_stpx(with_skip);
    check(skipped == doc, "unknown non-critical chunk changed the document");
}

int main() {
    run_signature_tests();
    run_roundtrip_tests();
    run_rejection_tests();
    if (g_failures == 0) {
        std::cout << "STPX tests passed\n";
        return 0;
    }
    std::cout << g_failures << " check(s) failed\n";
    return 1;
}
