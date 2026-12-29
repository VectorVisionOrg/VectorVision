#include "stpx_format.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <zlib.h>

namespace vv {
namespace {

using Bytes = std::vector<std::uint8_t>;

void need(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}


void put8(Bytes& b, std::uint8_t v) { b.push_back(v); }
void put32(Bytes& b, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) b.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
}
void put64(Bytes& b, std::uint64_t v) {
    for (int i = 0; i < 8; ++i) b.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
}
void put_f64(Bytes& b, double v) {
    std::uint64_t u = 0;
    std::memcpy(&u, &v, 8);
    put64(b, u);
}
void put_f32(Bytes& b, float v) {
    std::uint32_t u = 0;
    std::memcpy(&u, &v, 4);
    put32(b, u);
}
void put_bytes(Bytes& b, std::span<const std::uint8_t> s) {
    b.insert(b.end(), s.begin(), s.end());
}
void put_string(Bytes& b, const std::string& s) {
    put32(b, static_cast<std::uint32_t>(s.size()));
    b.insert(b.end(), s.begin(), s.end());
}

struct Reader {
    std::span<const std::uint8_t> b;
    std::size_t p = 0;
    explicit Reader(std::span<const std::uint8_t> bytes) : b(bytes) {}
    void need_n(std::size_t n) { need(n <= b.size() - p, "truncated payload"); }
    std::uint8_t u8() { need_n(1); return b[p++]; }
    std::uint16_t u16() {
        std::uint16_t v = 0;
        for (int i = 0; i < 2; ++i) v |= static_cast<std::uint16_t>(u8()) << (8 * i);
        return v;
    }
    std::uint32_t u32() {
        std::uint32_t v = 0;
        for (int i = 0; i < 4; ++i) v |= static_cast<std::uint32_t>(u8()) << (8 * i);
        return v;
    }
    std::uint64_t u64() {
        std::uint64_t v = 0;
        for (int i = 0; i < 8; ++i) v |= static_cast<std::uint64_t>(u8()) << (8 * i);
        return v;
    }
    double f64() {
        std::uint64_t u = u64();
        double v = 0;
        std::memcpy(&v, &u, 8);
        return v;
    }
    float f32() {
        std::uint32_t u = u32();
        float v = 0;
        std::memcpy(&v, &u, 4);
        return v;
    }
    std::span<const std::uint8_t> take(std::size_t n) {
        need_n(n);
        auto s = b.subspan(p, n);
        p += n;
        return s;
    }
    std::string str(std::uint32_t n) {
        auto s = take(n);
        return std::string(s.begin(), s.end());
    }
};

std::uint32_t read_count(Reader& r) {
    std::uint32_t n = r.u32();
    need(n <= (1u << 22), "too many entities");
    need(n <= r.b.size() - r.p, "entity count exceeds payload");
    return n;
}

std::uint32_t crc32_ieee(std::span<const std::uint8_t> bytes) noexcept {
    std::uint32_t c = 0xffffffffu;
    for (auto x : bytes) {
        c ^= x;
        for (int i = 0; i < 8; ++i) c = (c >> 1) ^ (0xedb88320u & -(c & 1u));
    }
    return c ^ 0xffffffffu;
}

Bytes compress_bytes(std::span<const std::uint8_t> raw) {
    uLongf n = compressBound(static_cast<uLong>(raw.size()));
    Bytes out(n);
    need(compress2(out.data(), &n, raw.data(), static_cast<uLong>(raw.size()), Z_BEST_COMPRESSION) == Z_OK,
         "zlib compression failed");
    out.resize(n);
    return out;
}

Bytes decompress_bytes(std::span<const std::uint8_t> data, std::uint64_t raw_size) {
    need(raw_size <= kStpxMaxPayload, "payload exceeds limit");
    Bytes out(static_cast<std::size_t>(raw_size));
    uLongf n = static_cast<uLongf>(out.size());
    need(uncompress(out.data(), &n, data.data(), static_cast<uLong>(data.size())) == Z_OK && n == raw_size,
         "invalid compressed payload");
    return out;
}

// --- chunk payload writers -------------------------------------------------

Bytes meta_payload(const StpxDocument& d) {
    Bytes b;
    put32(b, static_cast<std::uint32_t>(d.meta.size()));
    for (const auto& e : d.meta) {
        put_string(b, e.key);
        put_string(b, e.value);
    }
    return b;
}

Bytes matl_payload(const StpxDocument& d) {
    Bytes b;
    put32(b, static_cast<std::uint32_t>(d.materials.size()));
    for (const auto& m : d.materials) {
        put32(b, m.id);
        for (float v : m.base_color) put_f32(b, v);
        put_f32(b, m.metallic);
        put_f32(b, m.roughness);
        put_f32(b, m.ior);
        for (float v : m.emissive) put_f32(b, v);
    }
    return b;
}

void put_curve(Bytes& b, const StpxCurve& c) {
    put8(b, static_cast<std::uint8_t>(c.kind));
    switch (c.kind) {
    case StpxCurveKind::Line:
    case StpxCurveKind::Circle:
        put32(b, c.placement);
        put_f64(b, c.value_a);
        break;
    case StpxCurveKind::Ellipse:
        put32(b, c.placement);
        put_f64(b, c.value_a);
        put_f64(b, c.value_b);
        break;
    case StpxCurveKind::BSpline:
        put8(b, c.degree);
        put8(b, c.rational ? 1 : 0);
        put32(b, static_cast<std::uint32_t>(c.control_points.size()));
        for (auto cp : c.control_points) put32(b, cp);
        put32(b, static_cast<std::uint32_t>(c.knots.size()));
        for (double k : c.knots) put_f64(b, k);
        if (c.rational)
            for (double w : c.weights) put_f64(b, w);
        break;
    }
}

void put_surface(Bytes& b, const StpxSurface& s) {
    put8(b, static_cast<std::uint8_t>(s.kind));
    switch (s.kind) {
    case StpxSurfaceKind::Plane:
        put32(b, s.placement);
        break;
    case StpxSurfaceKind::Cylindrical:
    case StpxSurfaceKind::Spherical:
        put32(b, s.placement);
        put_f64(b, s.value_a);
        break;
    case StpxSurfaceKind::Conical:
    case StpxSurfaceKind::Toroidal:
        put32(b, s.placement);
        put_f64(b, s.value_a);
        put_f64(b, s.value_b);
        break;
    case StpxSurfaceKind::BSpline:
        put8(b, s.u_degree);
        put8(b, s.v_degree);
        put8(b, s.rational ? 1 : 0);
        put32(b, s.u_count);
        put32(b, s.v_count);
        put32(b, static_cast<std::uint32_t>(s.u_knots.size()));
        for (double k : s.u_knots) put_f64(b, k);
        put32(b, static_cast<std::uint32_t>(s.v_knots.size()));
        for (double k : s.v_knots) put_f64(b, k);
        put32(b, static_cast<std::uint32_t>(s.control_points.size()));
        for (auto cp : s.control_points) put32(b, cp);
        if (s.rational)
            for (double w : s.weights) put_f64(b, w);
        break;
    }
}

Bytes geom_payload(const StpxDocument& d) {
    Bytes b;
    put32(b, static_cast<std::uint32_t>(d.points.size()));
    for (const auto& p : d.points) {
        put_f64(b, p.x);
        put_f64(b, p.y);
        put_f64(b, p.z);
    }
    put32(b, static_cast<std::uint32_t>(d.directions.size()));
    for (const auto& v : d.directions) {
        put_f64(b, v.dx);
        put_f64(b, v.dy);
        put_f64(b, v.dz);
    }
    put32(b, static_cast<std::uint32_t>(d.placements.size()));
    for (const auto& a : d.placements) {
        put32(b, a.origin);
        put32(b, a.axis);
        put32(b, a.ref_direction);
    }
    put32(b, static_cast<std::uint32_t>(d.curves.size()));
    for (const auto& c : d.curves) put_curve(b, c);
    put32(b, static_cast<std::uint32_t>(d.surfaces.size()));
    for (const auto& s : d.surfaces) put_surface(b, s);
    put32(b, static_cast<std::uint32_t>(d.vertices.size()));
    for (const auto& v : d.vertices) put32(b, v.point);
    put32(b, static_cast<std::uint32_t>(d.edges.size()));
    for (const auto& e : d.edges) {
        put32(b, e.start_vertex);
        put32(b, e.end_vertex);
        put32(b, e.curve);
        put8(b, e.same_sense ? 1 : 0);
    }
    put32(b, static_cast<std::uint32_t>(d.oriented_edges.size()));
    for (const auto& e : d.oriented_edges) {
        put32(b, e.edge);
        put8(b, e.forward ? 1 : 0);
    }
    put32(b, static_cast<std::uint32_t>(d.loops.size()));
    for (const auto& l : d.loops) {
        put32(b, static_cast<std::uint32_t>(l.edges.size()));
        for (auto i : l.edges) put32(b, i);
    }
    put32(b, static_cast<std::uint32_t>(d.bounds.size()));
    for (const auto& bd : d.bounds) {
        put32(b, bd.loop);
        put8(b, bd.orientation ? 1 : 0);
    }
    put32(b, static_cast<std::uint32_t>(d.faces.size()));
    for (const auto& f : d.faces) {
        put32(b, static_cast<std::uint32_t>(f.bounds.size()));
        for (auto i : f.bounds) put32(b, i);
        put32(b, f.surface);
        put32(b, f.material);
        put8(b, f.same_sense ? 1 : 0);
    }
    put32(b, static_cast<std::uint32_t>(d.shells.size()));
    for (const auto& s : d.shells) {
        put32(b, static_cast<std::uint32_t>(s.faces.size()));
        for (auto i : s.faces) put32(b, i);
    }
    put32(b, static_cast<std::uint32_t>(d.solids.size()));
    for (const auto& s : d.solids) {
        put32(b, s.shell);
        put_string(b, s.name);
    }
    return b;
}

Bytes asmb_payload(const StpxDocument& d) {
    Bytes b;
    put32(b, static_cast<std::uint32_t>(d.nodes.size()));
    for (const auto& n : d.nodes) {
        put32(b, n.id);
        put32(b, n.parent);
        put32(b, n.solid);
        for (double v : n.transform) put_f64(b, v);
        put32(b, n.material_override);
    }
    return b;
}

Bytes rigs_payload(const StpxDocument& d) {
    Bytes b;
    put32(b, static_cast<std::uint32_t>(d.joints.size()));
    for (const auto& j : d.joints) {
        put32(b, j.id);
        put8(b, static_cast<std::uint8_t>(j.type));
        put32(b, j.parent_node);
        put32(b, j.child_node);
        put32(b, j.parent_frame);
        put32(b, j.child_frame);
        put8(b, static_cast<std::uint8_t>(j.dofs.size()));
        for (const auto& dof : j.dofs) {
            put8(b, dof.has_limit ? 1 : 0);
            put_f64(b, dof.min_limit);
            put_f64(b, dof.max_limit);
            put_f64(b, dof.default_value);
        }
    }
    put32(b, static_cast<std::uint32_t>(d.bones.size()));
    for (const auto& bone : d.bones) {
        put32(b, bone.id);
        put32(b, bone.parent);
        for (double v : bone.bind_transform) put_f64(b, v);
    }
    put32(b, static_cast<std::uint32_t>(d.bindings.size()));
    for (const auto& bind : d.bindings) {
        put32(b, bind.bone);
        put8(b, bind.target_kind);
        put32(b, bind.target);
        put32(b, bind.control_point);
        put_f64(b, bind.weight);
    }
    return b;
}

// --- chunk payload readers -------------------------------------------------

void parse_meta(Reader& r, StpxDocument& d) {
    auto n = read_count(r);
    std::unordered_set<std::string> keys;
    d.meta.reserve(n);
    for (std::uint32_t i = 0; i < n; ++i) {
        auto kl = r.u32();
        need(kl > 0 && kl <= r.b.size() - r.p, "invalid meta key length");
        auto key = r.str(kl);
        need(key.find('\0') == std::string::npos, "NUL in meta key");
        need(keys.insert(key).second, "duplicate meta key");
        auto vl = r.u32();
        need(vl <= r.b.size() - r.p, "invalid meta value length");
        auto value = r.str(vl);
        need(value.find('\0') == std::string::npos, "NUL in meta value");
        d.meta.push_back({std::move(key), std::move(value)});
    }
}

void parse_matl(Reader& r, StpxDocument& d) {
    auto n = read_count(r);
    d.materials.reserve(n);
    std::unordered_set<std::uint32_t> ids;
    for (std::uint32_t i = 0; i < n; ++i) {
        StpxMaterial m;
        m.id = r.u32();
        need(ids.insert(m.id).second, "duplicate material id");
        for (float& v : m.base_color) v = r.f32();
        m.metallic = r.f32();
        m.roughness = r.f32();
        m.ior = r.f32();
        for (float& v : m.emissive) v = r.f32();
        d.materials.push_back(m);
    }
}

void parse_geom(Reader& r, StpxDocument& d) {
    auto n = read_count(r);
    d.points.reserve(n);
    for (std::uint32_t i = 0; i < n; ++i) {
        StpxPoint p;
        p.x = r.f64();
        p.y = r.f64();
        p.z = r.f64();
        d.points.push_back(p);
    }
    n = read_count(r);
    d.directions.reserve(n);
    for (std::uint32_t i = 0; i < n; ++i) {
        StpxDirection v;
        v.dx = r.f64();
        v.dy = r.f64();
        v.dz = r.f64();
        d.directions.push_back(v);
    }
    n = read_count(r);
    d.placements.reserve(n);
    for (std::uint32_t i = 0; i < n; ++i) {
        StpxAxis2 a;
        a.origin = r.u32();
        a.axis = r.u32();
        a.ref_direction = r.u32();
        d.placements.push_back(a);
    }
    n = read_count(r);
    d.curves.reserve(n);
    for (std::uint32_t i = 0; i < n; ++i) {
        StpxCurve c;
        auto kind = r.u8();
        need(kind >= 1 && kind <= 4, "invalid curve kind");
        c.kind = static_cast<StpxCurveKind>(kind);
        switch (c.kind) {
        case StpxCurveKind::Line:
        case StpxCurveKind::Circle:
            c.placement = r.u32();
            c.value_a = r.f64();
            break;
        case StpxCurveKind::Ellipse:
            c.placement = r.u32();
            c.value_a = r.f64();
            c.value_b = r.f64();
            break;
        case StpxCurveKind::BSpline: {
            c.degree = r.u8();
            c.rational = r.u8() != 0;
            auto nn = read_count(r);
            c.control_points.resize(nn);
            for (auto& cp : c.control_points) cp = r.u32();
            auto kn = read_count(r);
            c.knots.resize(kn);
            for (auto& k : c.knots) k = r.f64();
            if (c.rational) {
                auto wn = read_count(r);
                c.weights.resize(wn);
                for (auto& w : c.weights) w = r.f64();
            }
            break;
        }
        }
        d.curves.push_back(std::move(c));
    }
    n = read_count(r);
    d.surfaces.reserve(n);
    for (std::uint32_t i = 0; i < n; ++i) {
        StpxSurface s;
        auto kind = r.u8();
        need(kind >= 1 && kind <= 6, "invalid surface kind");
        s.kind = static_cast<StpxSurfaceKind>(kind);
        switch (s.kind) {
        case StpxSurfaceKind::Plane:
            s.placement = r.u32();
            break;
        case StpxSurfaceKind::Cylindrical:
        case StpxSurfaceKind::Spherical:
            s.placement = r.u32();
            s.value_a = r.f64();
            break;
        case StpxSurfaceKind::Conical:
        case StpxSurfaceKind::Toroidal:
            s.placement = r.u32();
            s.value_a = r.f64();
            s.value_b = r.f64();
            break;
        case StpxSurfaceKind::BSpline: {
            s.u_degree = r.u8();
            s.v_degree = r.u8();
            s.rational = r.u8() != 0;
            s.u_count = r.u32();
            s.v_count = r.u32();
            auto ukn = read_count(r);
            s.u_knots.resize(ukn);
            for (auto& k : s.u_knots) k = r.f64();
            auto vkn = read_count(r);
            s.v_knots.resize(vkn);
            for (auto& k : s.v_knots) k = r.f64();
            auto cpn = read_count(r);
            s.control_points.resize(cpn);
            for (auto& cp : s.control_points) cp = r.u32();
            if (s.rational) {
                auto wn = read_count(r);
                s.weights.resize(wn);
                for (auto& w : s.weights) w = r.f64();
            }
            break;
        }
        }
        d.surfaces.push_back(std::move(s));
    }
    n = read_count(r);
    d.vertices.reserve(n);
    for (std::uint32_t i = 0; i < n; ++i) d.vertices.push_back({r.u32()});
    n = read_count(r);
    d.edges.reserve(n);
    for (std::uint32_t i = 0; i < n; ++i) {
        StpxEdge e;
        e.start_vertex = r.u32();
        e.end_vertex = r.u32();
        e.curve = r.u32();
        e.same_sense = r.u8() != 0;
        d.edges.push_back(e);
    }
    n = read_count(r);
    d.oriented_edges.reserve(n);
    for (std::uint32_t i = 0; i < n; ++i) {
        StpxOrientedEdge e;
        e.edge = r.u32();
        e.forward = r.u8() != 0;
        d.oriented_edges.push_back(e);
    }
    n = read_count(r);
    d.loops.reserve(n);
    for (std::uint32_t i = 0; i < n; ++i) {
        StpxLoop l;
        auto cnt = read_count(r);
        l.edges.resize(cnt);
        for (auto& e : l.edges) e = r.u32();
        d.loops.push_back(std::move(l));
    }
    n = read_count(r);
    d.bounds.reserve(n);
    for (std::uint32_t i = 0; i < n; ++i) {
        StpxBound bd;
        bd.loop = r.u32();
        bd.orientation = r.u8() != 0;
        d.bounds.push_back(bd);
    }
    n = read_count(r);
    d.faces.reserve(n);
    for (std::uint32_t i = 0; i < n; ++i) {
        StpxFace f;
        auto cnt = read_count(r);
        f.bounds.resize(cnt);
        for (auto& x : f.bounds) x = r.u32();
        f.surface = r.u32();
        f.material = r.u32();
        f.same_sense = r.u8() != 0;
        d.faces.push_back(std::move(f));
    }
    n = read_count(r);
    d.shells.reserve(n);
    for (std::uint32_t i = 0; i < n; ++i) {
        StpxShell s;
        auto cnt = read_count(r);
        s.faces.resize(cnt);
        for (auto& x : s.faces) x = r.u32();
        d.shells.push_back(std::move(s));
    }
    n = read_count(r);
    d.solids.reserve(n);
    for (std::uint32_t i = 0; i < n; ++i) {
        StpxSolid s;
        s.shell = r.u32();
        auto nl = r.u32();
        need(nl <= r.b.size() - r.p, "invalid solid name length");
        s.name = r.str(nl);
        d.solids.push_back(std::move(s));
    }
}

void parse_asmb(Reader& r, StpxDocument& d) {
    auto n = read_count(r);
    d.nodes.reserve(n);
    std::unordered_set<std::uint32_t> ids;
    for (std::uint32_t i = 0; i < n; ++i) {
        StpxNode node;
        node.id = r.u32();
        need(ids.insert(node.id).second, "duplicate node id");
        node.parent = r.u32();
        node.solid = r.u32();
        for (double& v : node.transform) v = r.f64();
        node.material_override = r.u32();
        d.nodes.push_back(node);
    }
}

void parse_rigs(Reader& r, StpxDocument& d) {
    auto n = read_count(r);
    d.joints.reserve(n);
    std::unordered_set<std::uint32_t> ids;
    for (std::uint32_t i = 0; i < n; ++i) {
        StpxJoint j;
        j.id = r.u32();
        need(ids.insert(j.id).second, "duplicate joint id");
        auto type = r.u8();
        need(type >= 1 && type <= 6, "invalid joint type");
        j.type = static_cast<StpxJointType>(type);
        j.parent_node = r.u32();
        j.child_node = r.u32();
        j.parent_frame = r.u32();
        j.child_frame = r.u32();
        auto dn = r.u8();
        j.dofs.reserve(dn);
        for (std::uint8_t k = 0; k < dn; ++k) {
            StpxJointDof dof;
            dof.has_limit = r.u8() != 0;
            dof.min_limit = r.f64();
            dof.max_limit = r.f64();
            dof.default_value = r.f64();
            j.dofs.push_back(dof);
        }
        d.joints.push_back(std::move(j));
    }
    n = read_count(r);
    d.bones.reserve(n);
    std::unordered_set<std::uint32_t> bone_ids;
    for (std::uint32_t i = 0; i < n; ++i) {
        StpxBone bone;
        bone.id = r.u32();
        need(bone_ids.insert(bone.id).second, "duplicate bone id");
        bone.parent = r.u32();
        for (double& v : bone.bind_transform) v = r.f64();
        d.bones.push_back(bone);
    }
    n = read_count(r);
    d.bindings.reserve(n);
    for (std::uint32_t i = 0; i < n; ++i) {
        StpxBinding b;
        b.bone = r.u32();
        b.target_kind = r.u8();
        b.target = r.u32();
        b.control_point = r.u32();
        b.weight = r.f64();
        d.bindings.push_back(b);
    }
}

// --- chunk framing ----------------------------------------------------------

struct ChunkRecord {
    std::string fourcc;
    std::uint32_t flags = 0;
    std::uint64_t raw_size = 0;
    std::uint64_t stored_size = 0;
    std::span<const std::uint8_t> payload;
};

ChunkRecord read_chunk(Reader& r) {
    ChunkRecord c;
    auto fcc = r.take(4);
    for (auto b : fcc) need(b >= 0x20 && b <= 0x7E, "invalid chunk fourcc");
    c.fourcc.assign(fcc.begin(), fcc.end());
    c.flags = r.u32();
    need((c.flags & ~std::uint32_t{1}) == 0, "invalid chunk flags");
    c.raw_size = r.u64();
    c.stored_size = r.u64();
    need(c.raw_size <= kStpxMaxPayload, "chunk raw size exceeds limit");
    need(c.stored_size <= kStpxMaxPayload, "chunk stored size exceeds limit");
    c.payload = r.take(static_cast<std::size_t>(c.stored_size));
    std::size_t pad = (4 - (static_cast<std::size_t>(c.stored_size) % 4)) % 4;
    auto padbytes = r.take(pad);
    for (auto b : padbytes) need(b == 0, "non-zero chunk padding");
    auto crc = r.u32();
    need(crc == crc32_ieee(c.payload), "chunk CRC mismatch");
    return c;
}

bool is_critical(const std::string& fourcc) {
    return fourcc[0] >= 'A' && fourcc[0] <= 'Z';
}

bool is_known(const std::string& fourcc) {
    return fourcc == "META" || fourcc == "MATL" || fourcc == "GEOM" ||
           fourcc == "ASMB" || fourcc == "RIGS";
}

} // namespace

bool has_stpx_magic(std::span<const std::uint8_t> bytes) noexcept {
    return bytes.size() >= kStpxMagic.size() &&
           std::equal(kStpxMagic.begin(), kStpxMagic.end(), bytes.begin());
}

// --- validation -------------------------------------------------------------

void validate_stpx(const StpxDocument& d) {
    need((d.flags & ~(kStpxFlagZlibCompression | kStpxFlagRightHandedZUp)) == 0, "invalid STPX flags");
    need(std::isfinite(d.unit_scale_to_mm) && d.unit_scale_to_mm > 0, "invalid unit scale");

    {
        std::unordered_set<std::string> keys;
        for (const auto& e : d.meta) {
            need(!e.key.empty() && e.key.find('\0') == std::string::npos, "invalid meta key");
            need(e.value.find('\0') == std::string::npos, "invalid meta value");
            need(keys.insert(e.key).second, "duplicate meta key");
        }
    }

    {
        std::unordered_set<std::uint32_t> ids;
        for (const auto& m : d.materials)
            need(ids.insert(m.id).second, "duplicate material id");
    }

    for (const auto& p : d.points)
        need(std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z), "non-finite point");

    for (const auto& v : d.directions) {
        need(std::isfinite(v.dx) && std::isfinite(v.dy) && std::isfinite(v.dz), "non-finite direction");
        need(v.dx * v.dx + v.dy * v.dy + v.dz * v.dz > 0, "zero direction vector");
    }

    for (const auto& a : d.placements) {
        need(a.origin < d.points.size(), "placement origin out of range");
        need(a.axis < d.directions.size(), "placement axis out of range");
        need(a.ref_direction < d.directions.size(), "placement ref_direction out of range");
    }

    for (const auto& c : d.curves) {
        switch (c.kind) {
        case StpxCurveKind::Line:
            need(c.placement < d.placements.size(), "line placement out of range");
            need(std::isfinite(c.value_a) && c.value_a > 0, "invalid line length");
            break;
        case StpxCurveKind::Circle:
            need(c.placement < d.placements.size(), "circle placement out of range");
            need(std::isfinite(c.value_a) && c.value_a > 0, "invalid circle radius");
            break;
        case StpxCurveKind::Ellipse:
            need(c.placement < d.placements.size(), "ellipse placement out of range");
            need(std::isfinite(c.value_a) && c.value_a > 0, "invalid ellipse major radius");
            need(std::isfinite(c.value_b) && c.value_b > 0, "invalid ellipse minor radius");
            break;
        case StpxCurveKind::BSpline: {
            need(c.degree >= 1, "invalid b-spline degree");
            need(c.control_points.size() + c.degree + 1 == c.knots.size(), "invalid b-spline knot count");
            for (auto cp : c.control_points) need(cp < d.points.size(), "b-spline control point out of range");
            for (std::size_t i = 0; i < c.knots.size(); ++i) {
                need(std::isfinite(c.knots[i]), "non-finite b-spline knot");
                if (i > 0) need(c.knots[i] >= c.knots[i - 1], "b-spline knots must be non-decreasing");
            }
            if (c.rational) {
                need(c.weights.size() == c.control_points.size(), "b-spline weight count mismatch");
                for (double w : c.weights) need(std::isfinite(w) && w > 0, "invalid b-spline weight");
            } else {
                need(c.weights.empty(), "unexpected b-spline weights");
            }
            break;
        }
        }
    }

    for (const auto& s : d.surfaces) {
        switch (s.kind) {
        case StpxSurfaceKind::Plane:
            need(s.placement < d.placements.size(), "plane placement out of range");
            break;
        case StpxSurfaceKind::Cylindrical:
        case StpxSurfaceKind::Spherical:
            need(s.placement < d.placements.size(), "surface placement out of range");
            need(std::isfinite(s.value_a) && s.value_a > 0, "invalid surface radius");
            break;
        case StpxSurfaceKind::Conical:
            need(s.placement < d.placements.size(), "conical placement out of range");
            need(std::isfinite(s.value_a) && s.value_a > 0, "invalid cone radius");
            need(std::isfinite(s.value_b) && s.value_b > 0, "invalid cone semi-angle");
            break;
        case StpxSurfaceKind::Toroidal:
            need(s.placement < d.placements.size(), "toroidal placement out of range");
            need(std::isfinite(s.value_a) && s.value_a > 0, "invalid torus major radius");
            need(std::isfinite(s.value_b) && s.value_b > 0, "invalid torus minor radius");
            break;
        case StpxSurfaceKind::BSpline: {
            need(s.u_degree >= 1 && s.v_degree >= 1, "invalid b-spline surface degree");
            need(s.u_knots.size() == static_cast<std::size_t>(s.u_count) + s.u_degree + 1,
                 "invalid b-spline u knot count");
            need(s.v_knots.size() == static_cast<std::size_t>(s.v_count) + s.v_degree + 1,
                 "invalid b-spline v knot count");
            need(s.control_points.size() == static_cast<std::size_t>(s.u_count) * s.v_count,
                 "b-spline surface control point count mismatch");
            for (auto cp : s.control_points) need(cp < d.points.size(), "surface control point out of range");
            for (std::size_t i = 0; i < s.u_knots.size(); ++i) {
                need(std::isfinite(s.u_knots[i]), "non-finite b-spline u knot");
                if (i > 0) need(s.u_knots[i] >= s.u_knots[i - 1], "b-spline u knots must be non-decreasing");
            }
            for (std::size_t i = 0; i < s.v_knots.size(); ++i) {
                need(std::isfinite(s.v_knots[i]), "non-finite b-spline v knot");
                if (i > 0) need(s.v_knots[i] >= s.v_knots[i - 1], "b-spline v knots must be non-decreasing");
            }
            if (s.rational) {
                need(s.weights.size() == s.control_points.size(), "b-spline surface weight count mismatch");
                for (double w : s.weights) need(std::isfinite(w) && w > 0, "invalid b-spline surface weight");
            } else {
                need(s.weights.empty(), "unexpected b-spline surface weights");
            }
            break;
        }
        }
    }

    for (const auto& v : d.vertices) need(v.point < d.points.size(), "vertex point out of range");
    for (const auto& e : d.edges) {
        need(e.start_vertex < d.vertices.size(), "edge start vertex out of range");
        need(e.end_vertex < d.vertices.size(), "edge end vertex out of range");
        need(e.curve < d.curves.size(), "edge curve out of range");
    }
    for (const auto& e : d.oriented_edges) need(e.edge < d.edges.size(), "oriented edge out of range");
    for (const auto& l : d.loops)
        for (auto e : l.edges) need(e < d.oriented_edges.size(), "loop oriented edge out of range");
    for (const auto& b : d.bounds) need(b.loop < d.loops.size(), "bound loop out of range");
    for (const auto& f : d.faces) {
        for (auto b : f.bounds) need(b < d.bounds.size(), "face bound out of range");
        need(f.surface < d.surfaces.size(), "face surface out of range");
        need(f.material == kStpxNone || f.material < d.materials.size(), "face material out of range");
    }
    for (const auto& s : d.shells)
        for (auto f : s.faces) need(f < d.faces.size(), "shell face out of range");
    for (const auto& s : d.solids) need(s.shell < d.shells.size(), "solid shell out of range");

    {
        std::unordered_map<std::uint32_t, std::size_t> index_of;
        for (std::size_t i = 0; i < d.nodes.size(); ++i)
            index_of.emplace(d.nodes[i].id, i);
        for (std::size_t i = 0; i < d.nodes.size(); ++i) {
            const auto& n = d.nodes[i];
            need(n.solid == kStpxNone || n.solid < d.solids.size(), "node solid out of range");
            need(n.material_override == kStpxNone || n.material_override < d.materials.size(),
                 "node material override out of range");
            for (double v : n.transform) need(std::isfinite(v), "non-finite node transform");
            std::unordered_set<std::size_t> chain;
            std::size_t cur = i;
            while (d.nodes[cur].parent != kStpxNone) {
                auto it = index_of.find(d.nodes[cur].parent);
                need(it != index_of.end(), "node parent does not exist");
                cur = it->second;
                need(chain.insert(cur).second, "cyclic assembly parent");
            }
        }
    }

    {
        std::unordered_map<std::uint32_t, std::size_t> node_index;
        for (std::size_t i = 0; i < d.nodes.size(); ++i) node_index[d.nodes[i].id] = i;
        std::unordered_set<std::uint32_t> joint_ids;
        for (const auto& j : d.joints) {
            need(joint_ids.insert(j.id).second, "duplicate joint id");
            std::size_t expected = 0;
            switch (j.type) {
            case StpxJointType::Revolute: expected = 1; break;
            case StpxJointType::Prismatic: expected = 1; break;
            case StpxJointType::Cylindrical: expected = 2; break;
            case StpxJointType::Spherical: expected = 3; break;
            case StpxJointType::Planar: expected = 3; break;
            case StpxJointType::Fixed: expected = 0; break;
            }
            need(j.dofs.size() == expected, "joint dof count does not match type");
            need(j.parent_node == kStpxNone || node_index.count(j.parent_node), "joint parent node missing");
            need(j.child_node == kStpxNone || node_index.count(j.child_node), "joint child node missing");
            need(j.parent_frame < d.placements.size(), "joint parent frame out of range");
            need(j.child_frame < d.placements.size(), "joint child frame out of range");
            for (const auto& dof : j.dofs) {
                need(std::isfinite(dof.min_limit) && std::isfinite(dof.max_limit) &&
                         std::isfinite(dof.default_value),
                     "non-finite joint dof");
                if (dof.has_limit) {
                    need(dof.min_limit <= dof.max_limit, "joint limit min > max");
                    need(dof.min_limit <= dof.default_value && dof.default_value <= dof.max_limit,
                         "joint default outside limits");
                }
            }
        }
    }

    {
        std::unordered_set<std::uint32_t> bone_ids;
        for (const auto& b : d.bones) {
            need(bone_ids.insert(b.id).second, "duplicate bone id");
            need(b.parent == kStpxNone || b.parent < d.bones.size(), "bone parent out of range");
            for (double v : b.bind_transform) need(std::isfinite(v), "non-finite bone transform");
        }
        for (std::size_t i = 0; i < d.bones.size(); ++i) {
            std::unordered_set<std::size_t> chain;
            std::size_t cur = i;
            while (d.bones[cur].parent != kStpxNone) {
                cur = d.bones[cur].parent;
                need(chain.insert(cur).second, "cyclic bone parent");
            }
        }
    }

    for (const auto& b : d.bindings) {
        need(b.bone < d.bones.size(), "binding bone out of range");
        if (b.target_kind == 1) {
            need(b.target < d.curves.size(), "binding curve out of range");
            const auto& c = d.curves[b.target];
            need(c.kind == StpxCurveKind::BSpline, "binding target must be a b-spline curve");
            need(b.control_point < c.control_points.size(), "binding control point out of range");
        } else if (b.target_kind == 2) {
            need(b.target < d.surfaces.size(), "binding surface out of range");
            const auto& s = d.surfaces[b.target];
            need(s.kind == StpxSurfaceKind::BSpline, "binding target must be a b-spline surface");
            need(static_cast<std::uint64_t>(b.control_point) <
                     static_cast<std::uint64_t>(s.u_count) * s.v_count,
                 "binding control point out of range");
        } else {
            throw std::runtime_error("invalid binding target kind");
        }
        need(std::isfinite(b.weight) && b.weight >= 0 && b.weight <= 1, "binding weight out of range");
    }
}

// --- writing -----------------------------------------------------------------

std::vector<std::uint8_t> write_stpx(const StpxDocument& d) {
    struct OutChunk {
        std::string fourcc;
        Bytes raw;
    };
    std::vector<OutChunk> chunks;
    if (!d.meta.empty()) chunks.push_back({"META", meta_payload(d)});
    if (!d.materials.empty()) chunks.push_back({"MATL", matl_payload(d)});
    chunks.push_back({"GEOM", geom_payload(d)});
    if (!d.nodes.empty()) chunks.push_back({"ASMB", asmb_payload(d)});
    if (!d.joints.empty() || !d.bones.empty() || !d.bindings.empty())
        chunks.push_back({"RIGS", rigs_payload(d)});
    need(chunks.size() <= kStpxMaxChunks, "too many chunks");

    std::uint32_t flags = d.flags & (kStpxFlagZlibCompression | kStpxFlagRightHandedZUp);
    bool use_zlib = (flags & kStpxFlagZlibCompression) != 0;

    Bytes out(32, 0);
    std::uint32_t chunk_count = 0;
    for (const auto& c : chunks) {
        Bytes stored = use_zlib ? compress_bytes(c.raw) : c.raw;
        need(stored.size() <= kStpxMaxPayload && c.raw.size() <= kStpxMaxPayload, "chunk too large");
        put_bytes(out, std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(c.fourcc.data()), 4));
        put32(out, use_zlib ? 1u : 0u);
        put64(out, static_cast<std::uint64_t>(c.raw.size()));
        put64(out, static_cast<std::uint64_t>(stored.size()));
        put_bytes(out, stored);
        std::size_t pad = (4 - (stored.size() % 4)) % 4;
        for (std::size_t i = 0; i < pad; ++i) out.push_back(0);
        put32(out, crc32_ieee(stored));
        ++chunk_count;
    }

    Bytes header(32, 0);
    std::copy(kStpxMagic.begin(), kStpxMagic.end(), header.begin());
    header[8] = static_cast<std::uint8_t>(kStpxVersionMajor & 0xFF);
    header[9] = static_cast<std::uint8_t>(kStpxVersionMajor >> 8);
    header[10] = static_cast<std::uint8_t>(kStpxVersionMinor & 0xFF);
    header[11] = static_cast<std::uint8_t>(kStpxVersionMinor >> 8);
    for (int i = 0; i < 4; ++i) header[12 + i] = static_cast<std::uint8_t>(flags >> (8 * i));
    std::uint64_t us = 0;
    std::memcpy(&us, &d.unit_scale_to_mm, 8);
    for (int i = 0; i < 8; ++i) header[16 + i] = static_cast<std::uint8_t>(us >> (8 * i));
    for (int i = 0; i < 4; ++i) header[24 + i] = static_cast<std::uint8_t>(chunk_count >> (8 * i));
    std::uint32_t crc = crc32_ieee(std::span<const std::uint8_t>(header.data(), 28));
    for (int i = 0; i < 4; ++i) header[28 + i] = static_cast<std::uint8_t>(crc >> (8 * i));

    std::copy(header.begin(), header.end(), out.begin());
    return out;
}

// --- reading ------------------------------------------------------------------
StpxDocument read_stpx(std::span<const std::uint8_t> file) {
    need(file.size() >= 32, "truncated file header");
    need(has_stpx_magic(file), "wrong magic");
    Reader r{file};
    r.take(8);
    auto vmaj = r.u16();
    auto vmin = r.u16();
    need(vmaj == kStpxVersionMajor && vmin == kStpxVersionMinor, "unsupported STPX version");
    auto flags = r.u32();
    need((flags & ~(kStpxFlagZlibCompression | kStpxFlagRightHandedZUp)) == 0, "invalid header flags");
    auto unit_scale = r.f64();
    need(std::isfinite(unit_scale) && unit_scale > 0, "invalid unit scale");
    auto chunk_count = r.u32();
    need(chunk_count >= 1 && chunk_count <= kStpxMaxChunks, "invalid chunk count");
    auto header_crc = r.u32();
    need(header_crc == crc32_ieee(file.subspan(0, 28)), "header CRC mismatch");

    StpxDocument d;
    d.flags = flags;
    d.unit_scale_to_mm = unit_scale;
    bool have_geom = false;
    std::unordered_set<std::string> seen;

    for (std::uint32_t i = 0; i < chunk_count; ++i) {
        auto chunk = read_chunk(r);
        if (is_critical(chunk.fourcc)) {
            need(is_known(chunk.fourcc), "unknown critical chunk");
            need(seen.insert(chunk.fourcc).second, "duplicate chunk");
        }
        Bytes raw_storage;
        std::span<const std::uint8_t> raw;
        if (chunk.flags & 1u) {
            need((flags & kStpxFlagZlibCompression) != 0, "compressed chunk but header forbids compression");
            raw_storage = decompress_bytes(chunk.payload, chunk.raw_size);
            raw = raw_storage;
        } else {
            need(chunk.payload.size() == chunk.raw_size, "payload length mismatch");
            raw = chunk.payload;
        }
        if (chunk.fourcc == "META") {
            Reader cr{raw};
            parse_meta(cr, d);
            need(cr.p == cr.b.size(), "trailing META payload");
        } else if (chunk.fourcc == "MATL") {
            Reader cr{raw};
            parse_matl(cr, d);
            need(cr.p == cr.b.size(), "trailing MATL payload");
        } else if (chunk.fourcc == "GEOM") {
            Reader cr{raw};
            parse_geom(cr, d);
            need(cr.p == cr.b.size(), "trailing GEOM payload");
            have_geom = true;
        } else if (chunk.fourcc == "ASMB") {
            Reader cr{raw};
            parse_asmb(cr, d);
            need(cr.p == cr.b.size(), "trailing ASMB payload");
        } else if (chunk.fourcc == "RIGS") {
            Reader cr{raw};
            parse_rigs(cr, d);
            need(cr.p == cr.b.size(), "trailing RIGS payload");
        }
        // Unknown non-critical chunks were CRC-checked and are skipped.
    }
    need(r.p == file.size(), "trailing data after chunks");
    need(have_geom, "GEOM chunk missing");
    validate_stpx(d);
    return d;
}

} // namespace vv
