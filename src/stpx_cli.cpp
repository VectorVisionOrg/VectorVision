#include "stpx_format.h"

#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

namespace {

std::vector<std::uint8_t> read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("cannot open file");
    in.seekg(0, std::ios::end);
    std::streamoff size = in.tellg();
    if (size < 0) throw std::runtime_error("cannot read file");
    std::vector<std::uint8_t> data(static_cast<std::size_t>(size));
    in.seekg(0, std::ios::beg);
    in.read(reinterpret_cast<char*>(data.data()), size);
    if (!in && size > 0) throw std::runtime_error("short read");
    return data;
}

void print_doc(const vv::StpxDocument& d) {
    std::cout << "version 1.0\n";
    std::cout << "flags 0x" << std::hex << d.flags << std::dec << "\n";
    std::cout << "unit_scale_to_mm " << d.unit_scale_to_mm << "\n";
    std::cout << "meta entries " << d.meta.size() << "\n";
    std::cout << "materials " << d.materials.size() << "\n";
    std::cout << "points " << d.points.size() << "\n";
    std::cout << "directions " << d.directions.size() << "\n";
    std::cout << "placements " << d.placements.size() << "\n";
    std::cout << "curves " << d.curves.size() << "\n";
    std::cout << "surfaces " << d.surfaces.size() << "\n";
    std::cout << "vertices " << d.vertices.size() << "\n";
    std::cout << "edges " << d.edges.size() << "\n";
    std::cout << "oriented_edges " << d.oriented_edges.size() << "\n";
    std::cout << "loops " << d.loops.size() << "\n";
    std::cout << "bounds " << d.bounds.size() << "\n";
    std::cout << "faces " << d.faces.size() << "\n";
    std::cout << "shells " << d.shells.size() << "\n";
    std::cout << "solids " << d.solids.size() << "\n";
    std::cout << "nodes " << d.nodes.size() << "\n";
    std::cout << "joints " << d.joints.size() << "\n";
    std::cout << "bones " << d.bones.size() << "\n";
    std::cout << "bindings " << d.bindings.size() << "\n";
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "usage: stpx_cli <inspect|validate> <file>\n";
        return 2;
    }
    try {
        auto data = read_file(argv[2]);
        if (std::string(argv[1]) == "validate") {
            vv::read_stpx(data);
            std::cout << "valid\n";
            return 0;
        }
        if (std::string(argv[1]) == "inspect") {
            auto doc = vv::read_stpx(data);
            print_doc(doc);
            return 0;
        }
        std::cerr << "unknown command\n";
        return 2;
    } catch (const std::exception& e) {
        std::cerr << "error: " << e.what() << "\n";
        return 1;
    }
}
