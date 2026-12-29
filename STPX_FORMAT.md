# STPX — VectorVision’s third format (v1.0)

**Status:** v1.0 binary specification. This is an AP242-inspired subset written for
VectorVision: exact mathematical/logical geometry (B-rep topology plus analytic and
NURBS primitives), PBR colour, assembly structure, and dual-mode rigging.

**No triangle meshes.** STPX v1 has no mesh/triangle entity, chunk, or canonical
triangle cache. Renderers may tessellate derived display data on demand, but such
data is never stored in an `.stpx` file and is not required for validation.

## File identity

The first eight bytes at offset zero are the STPX signature. No BOM or prefix is allowed.

| Extension | Purpose | Bytes (escaped) | Hex |
|---|---|---|---|
| `.stpx` | VectorVision’s custom STEP-derived 3D format | `STPX\r\n\x1A\n` | `53 54 50 58 0D 0A 1A 0A` |

All multi-byte fields are little-endian. Floating-point values are IEEE 754 binary64
(`double`) unless a field explicitly says `f32` (IEEE 754 binary32). CRC-32 is IEEE
802.3 (reflected polynomial `0xEDB88320`, initial/final XOR `0xFFFFFFFF`).

## File header — 32 bytes at offset 0

| Offset | Size | Field | Encoding |
|---:|---:|---|---|
| 0 | 8 | `magic` | The STPX signature above |
| 8 | 2 | `version_major` | `u16` = `1` |
| 10 | 2 | `version_minor` | `u16` = `0` |
| 12 | 4 | `flags` | `u32`: bit 0 = zlib-compressed chunks allowed; bit 1 = canonical right-handed Z-up frame; bits 2..31 reserved and must be 0 |
| 16 | 8 | `unit_scale_to_mm` | `f64` millimetres per model unit; finite and `> 0` (default `1.0`) |
| 24 | 4 | `chunk_count` | `u32`, number of chunks; `1..64` |
| 28 | 4 | `header_crc32` | `u32` CRC-32 over bytes `[0x00, 0x1C)` |

Readers reject unknown versions, reserved flag bits, non-positive or non-finite
`unit_scale_to_mm`, a wrong header CRC, or a chunk count outside the limit.

## Chunk framing

Every chunk immediately follows the previous one; chunks tile the file exactly from
offset 32 to end-of-file (no trailing bytes).

| Offset | Size | Field | Encoding |
|---:|---:|---|---|
| 0 | 4 | `fourcc` | 4 printable ASCII chars; first char uppercase `A–Z` = critical, lowercase `a–z` = optional/non-critical |
| 4 | 4 | `chunk_flags` | `u32`: bit 0 = payload is zlib-compressed (`raw_size` is the uncompressed size, `stored_size` the compressed size); bits 1..31 reserved and must be 0 |
| 8 | 8 | `raw_size` | `u64` uncompressed payload length |
| 16 | 8 | `stored_size` | `u64` payload bytes actually stored |
| 24 | `stored_size` | `payload` | Chunk payload |
| — | `pad` | padding | `pad = (4 - (stored_size % 4)) % 4` zero bytes |
| — | 4 | `chunk_crc32` | `u32` CRC-32 over the `stored_size` payload bytes (headers and padding are not covered) |

Rules:

- `stored_size <= raw_size` when compressed; both `<= 256 MiB`.
- A compressed chunk (`chunk_flags` bit 0) is only valid when the header `flags` bit 0
  is set. Uncompressed chunks are allowed regardless.
- **Critical chunks** (uppercase first char) that are unknown must fail validation.
- **Non-critical chunks** (lowercase first char) that are unknown must be safely
  skipped after their CRC is verified.
- Each known chunk name may appear at most once. Writers emit known chunks in the
  canonical order `META`, `MATL`, `GEOM`, `ASMB`, `RIGS`. Readers accept any order.
- `GEOM` is required; every other known chunk is optional.

## Known chunks

### `META` — UTF-8 key/value metadata

```
u32 entry_count
repeat entry_count:
    u32 key_len,  key bytes   (UTF-8, key_len > 0)
    u32 value_len, value bytes (UTF-8)
```

Keys must be unique and non-empty; no NUL byte is allowed in either string. Common
keys: `author`, `source`, `name`.

### `MATL` — PBR material/colour table

```
u32 material_count
repeat material_count:
    u32 material_id
    f32 base_color[4]     (RGBA, 0..1)
    f32 metallic, roughness, ior
    f32 emissive[3]       (RGB)
```

`material_id` values are unique. No textures or raster data are stored: colour is
numeric only. `material_id = 0xFFFFFFFF` means “no material” in references.

### `GEOM` — exact geometry and B-rep topology pools

Pools are emitted in this fixed order. Indices are 0-based into the corresponding pool.

```
u32 point_count;      CARTESIAN_POINT[point_count]      : f64 x, y, z
u32 direction_count;  DIRECTION[direction_count]        : f64 dx, dy, dz   (non-zero vector)
u32 placement_count;  AXIS2_PLACEMENT_3D[placement_count]: u32 origin_point, axis_direction, ref_direction

u32 curve_count;      CURVE[curve_count]
u32 surface_count;    SURFACE[surface_count]

u32 vertex_count;     VERTEX_POINT[vertex_count]        : u32 point_index
u32 edge_count;       EDGE_CURVE[edge_count]            : u32 start_vertex, end_vertex, curve, u8 same_sense
u32 edge_orient_count; ORIENTED_EDGE[edge_orient_count] : u32 edge, u8 forward
u32 loop_count;       EDGE_LOOP[loop_count]             : u32 count, u32 oriented_edge_index[count]
u32 bound_count;      FACE_BOUND[bound_count]           : u32 loop, u8 orientation
u32 face_count;       ADVANCED_FACE[face_count]         : u32 bound_count, u32 bound_index[bound_count],
                                                          u32 surface, u32 material (0xFFFFFFFF = none), u8 same_sense
u32 shell_count;      CLOSED_SHELL[shell_count]         : u32 face_count, u32 face_index[face_count]
u32 solid_count;      MANIFOLD_SOLID_BREP[solid_count]  : u32 shell, u32 name_len, name bytes (UTF-8)
```

`CURVE` record — `u8 kind` then kind-specific data:

| kind | Entity | Payload |
|---:|---|---|
| 1 | `LINE` | `u32 placement`, `f64 length` |
| 2 | `CIRCLE` | `u32 placement`, `f64 radius` |
| 3 | `ELLIPSE` | `u32 placement`, `f64 radius_major`, `f64 radius_minor` |
| 4 | `B_SPLINE_CURVE_WITH_KNOTS` | `u8 degree`, `u8 rational`, `u32 cp_count`, `u32 cp_index[cp_count]`, `u32 knot_count`, `f64 knot[knot_count]`, and if rational: `f64 weight[cp_count]` |

`SURFACE` record — `u8 kind` then kind-specific data:

| kind | Entity | Payload |
|---:|---|---|
| 1 | `PLANE` | `u32 placement` |
| 2 | `CYLINDRICAL_SURFACE` | `u32 placement`, `f64 radius` |
| 3 | `CONICAL_SURFACE` | `u32 placement`, `f64 radius`, `f64 semi_angle` |
| 4 | `SPHERICAL_SURFACE` | `u32 placement`, `f64 radius` |
| 5 | `TOROIDAL_SURFACE` | `u32 placement`, `f64 major_radius`, `f64 minor_radius` |
| 6 | `B_SPLINE_SURFACE_WITH_KNOTS` | `u8 u_degree`, `u8 v_degree`, `u8 rational`, `u32 u_count`, `u32 v_count`, `u32 u_knot_count`, `f64 u_knot[u_knot_count]`, `u32 v_knot_count`, `f64 v_knot[v_knot_count]`, `u32 cp_index[u_count * v_count]` (row-major: `ui * v_count + vi`), and if rational: `f64 weight[u_count * v_count]` |

Geometry validation rules:

- All pool indices are in range.
- `DIRECTION` vectors and `AXIS2_PLACEMENT_3D` axis/reference vectors are non-zero and finite.
- Radii, major/minor radii, and line lengths are finite and `> 0`.
- B-spline degrees are `>= 1`; `knot_count == control_point_count + degree + 1`;
  knot values are finite and non-decreasing; rational weights are finite and `> 0`.
- Surface: `u_knot_count == u_count + u_degree + 1`, `v_knot_count == v_count + v_degree + 1`,
  and `control_points.size() == u_count * v_count`.

### `ASMB` — assembly hierarchy and rigid transforms

```
u32 node_count
repeat node_count:
    u32 node_id
    u32 parent_id             (node_id of the parent, 0xFFFFFFFF = root)
    u32 solid_index           (index into GEOM MANIFOLD_SOLID_BREP; 0xFFFFFFFF = subassembly)
    f64 transform[16]         (4x4 row-major, rigid transform)
    u32 material_override_id  (MATL id; 0xFFFFFFFF = none)
```

Validation: `node_id` values are unique; parent references exist and the parent graph is
acyclic; transforms are finite; solid and material references are valid or `0xFFFFFFFF`.

### `RIGS` — dual-mode rigging

```
u32 joint_count
repeat joint_count:            (Mode A — kinematic articulated joints)
    u32 joint_id
    u8  joint_type            1 REVOLUTE, 2 PRISMATIC, 3 CYLINDRICAL, 4 SPHERICAL, 5 PLANAR, 6 FIXED
    u32 parent_node_id, child_node_id       (ASMB node ids)
    u32 parent_frame, child_frame           (AXIS2_PLACEMENT_3D indices)
    u8  dof_count
    repeat dof_count: u8 has_limit, f64 min_limit, f64 max_limit, f64 default_value

u32 bone_count
repeat bone_count:             (Mode B — parametric control-point skinning)
    u32 bone_id
    u32 parent_bone_index       (index into this bone table; 0xFFFFFFFF = root)
    f64 bind_transform[16]      (4x4 row-major)

u32 binding_count
repeat binding_count:
    u32 bone_index              (index into the bone table)
    u8  target_kind            1 = curve control point, 2 = surface control point
    u32 target_index            (GEOM curve or surface index)
    u32 control_point_index
    f64 weight                  (0..1)
```

Rules:

- Joint `dof_count` is fixed per type: REVOLUTE `1`, PRISMATIC `1`, CYLINDRICAL `2`,
  SPHERICAL `3`, PLANAR `3`, FIXED `0`.
- A DOF with `has_limit != 0` must satisfy `min_limit <= default_value <= max_limit`;
  `FIXED` joints have no DOFs.
- `parent_node_id`/`child_node_id` must reference existing ASMB node ids; frames must be
  valid AXIS2 placements.
- Bone parent references form acyclic trees.
- A binding’s curve/surface target must be a B-spline primitive and the control-point
  index must be within that primitive’s control-point count; `weight` is finite and
  `0 <= weight <= 1`.

## Validation summary

A conforming reader must reject: wrong magic/version/flags, bad header or chunk CRCs,
truncated or over-long data, non-zero padding, length mismatches, unknown critical
chunks, duplicate known chunks, out-of-range references, non-finite coordinates,
non-positive radii/lengths/device scales, invalid knot counts, and cyclic parent trees.

## Why this is not a full STEP AP242 implementation

STPX borrows AP242-style entity concepts (B-rep topology, analytic and NURBS geometry,
kinematic joints) but defines its own compact binary framing, its own colour/material
table, and its own rigging blocks. It is an AP242-inspired subset, not an interchange
claim of ISO 10303-242 conformance.
