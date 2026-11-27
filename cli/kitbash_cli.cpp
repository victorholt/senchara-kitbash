// kitbash -- the command line tool.
//   kitbash build <data_dir>... --out <dir> [--check] [--allow-failures]
// Builds every kit's outputs from the data dirs (later dirs override earlier by id) into <out>/<output path>.
// Prints `built N, failed M` and each failure with its reason; exits 1 when M > 0 (unless --allow-failures), 2 on bad
// usage. --check builds and validates everything but writes nothing (no --out needed).
#include "core/glb_writer.hpp"
#include "core/mesh.hpp"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace kitbash;

static int usage() {
    std::fprintf(stderr, "usage: kitbash build <data_dir>... --out <dir> [--check] [--allow-failures]\n");
    return 2;
}

int main(int argc, char **argv) {
    if (argc < 2 || std::strcmp(argv[1], "build") != 0) return usage();
    std::vector<std::string> dirs;
    std::string out;
    bool check = false, allow = false;
    for (int i = 2; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--out" && i + 1 < argc) out = argv[++i];
        else if (a == "--check") check = true;
        else if (a == "--allow-failures") allow = true;
        else if (a.rfind("--", 0) == 0) return usage();
        else dirs.push_back(a);
    }
    if (dirs.empty() || (out.empty() && !check)) return usage();

    auto b = Builder::open(dirs);
    if (!b) { std::fprintf(stderr, "kitbash: %s\n", b.error().c_str()); return 2; }
    for (const auto &w : b->catalog().warnings) std::printf("warning: %s\n", w.c_str());
    for (const auto &l : b->log()) std::printf("log: %s\n", l.c_str());

    int built = 0, failed = 0, files = 0;
    std::vector<std::string> failures;
    for (const auto &[id, entry] : b->catalog().kits) {
        auto outs = b->build(id);
        std::string why = outs ? "" : outs.error();
        for (size_t i = 0; outs && i < outs->size() && why.empty(); ++i) {
            const MeshData &m = outs.value()[i];
            if (check) {   // the GLB is still encoded, so a write failure is caught without writing
                if (auto bytes = write_glb(m, &b->catalog()); !bytes) why = bytes.error();
            } else if (auto w = write_glb_file(m, out + "/" + m.output_path, &b->catalog()); !w) {
                why = w.error();
            } else {
                ++files;
            }
        }
        if (why.empty()) ++built;
        else { ++failed; failures.push_back(why); }
    }
    for (const auto &f : failures) std::printf("FAILED %s\n", f.c_str());
    std::printf("built %d, failed %d%s\n", built, failed,
                check ? " (check only: nothing written)" : (", " + std::to_string(files) + " GLBs written").c_str());
    return failed > 0 && !allow ? 1 : 0;
}
