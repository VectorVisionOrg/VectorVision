# STPX — VectorVision’s third format

**Status:** early design and coding scaffold. The file signature is fixed; the geometry and rigging payload are not specified yet.

## Identity

The first eight bytes at offset zero are the STPX signature. No BOM or prefix is allowed.

| Extension | Purpose | Bytes | Hex |
|---|---|---|---|
| `.stpx` | VectorVision’s custom STEP-derived 3D format | `STPX\r\n\x1A\n` | `53 54 50 58 0D 0A 1A 0A` |

## Design intent

- STPX is its own VectorVision format, derived from and modifying the STEP approach; it is not a renamed STL, OBJ, or FBX.
- Keep the model’s mathematical/logical geometry as the primary representation. Polygon triangulation is **not required** and must not be treated as the canonical model.
- Support color and rigging in the format’s own data model. Define their precise representation before freezing a payload grammar.
- Keep the format lean: do not add raster pixels, triangle caches, or duplicate geometry unless a later, explicit use case justifies them.

## Still to define

- Which STEP edition/application schema and which geometry entities STPX adopts or changes.
- The core representation needed for exact solids, surfaces, curves, assemblies, and transforms.
- Rig semantics: articulated-part joints/motion, deformable skeletal rigs, or both—and the mathematical data needed for each.
- Color/material semantics, units, coordinate conventions, versioning, validation, and any optional compression.

## Initial implementation

The C++ scaffold currently recognizes the fixed signature only. It does not claim to read, write, or validate an STPX geometry payload. That work begins after the logical data model is agreed.
