// kitbash -- the command line tool.
//   kitbash build <data_dir>... --out <dir> [--check] [--allow-failures] [--style <id>]... [--all-styles]
// Builds every kit's outputs from the data dirs (later dirs override earlier by id) into <out>/<output path>.
// A kit with abstract parts (docs/style-packs.md) builds once per --style given (--all-styles: every style pack in the
// catalog), its `{style}` paths filled in; with no style it fails, named. Other kits build once.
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
    std::fprintf(stderr, "usage: kitbash build <data_dir>... --out <dir> [--check] [--allow-failures] "
                         "[--style <id>]... [--all-styles]\n");
    return 2;
}

int main(int argc, char **argv) {
    if (argc < 2 || std::strcmp(argv[1], "build") != 0) return usage();
    std::vector<std::string> dirs;
    std::string out;
    std::vector<std::string> styles;
    bool check = false, allow = false, all_styles = false;
    for (int i = 2; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--out" && i + 1 < argc) out = argv[++i];
        else if (a == "--check") check = true;
        else if (a == "--allow-failures") allow = true;
        else if (a == "--style" && i + 1 < argc) styles.push_back(argv[++i]);
        else if (a == "--all-styles") all_styles = true;
        else if (a.rfind("--", 0) == 0) return usage();
        else dirs.push_back(a);
    }
    if (dirs.empty() || (out.empty() && !check)) return usage();

    auto b = Builder::open(dirs);
    if (!b) { std::fprintf(stderr, "kitbash: %s\n", b.error().c_str()); return 2; }
    for (const auto &w : b->catalog().warnings) std::printf("warning: %s\n", w.c_str());
    for (const auto &l : b->log()) std::printf("log: %s\n", l.c_str());

    if (all_styles) {
        for (const auto &[id, e] : b->catalog().styles) styles.push_back(id);
    }
    for (const auto &st : styles) {
        if (!b->catalog().styles.count(st)) { std::fprintf(stderr, "kitbash: unknown style %s\n", st.c_str()); return 2; }
    }

    int built = 0, failed = 0, files = 0;
    std::vector<std::string> failures;
    for (const auto &[id, entry] : b->catalog().kits) {
        std::vector<MeshData> all;
        std::string why;
        const bool styled = b->needs_style(id);
        if (styled && styles.size() > 1 && entry.def.contains("outputs") && entry.def["outputs"].is_object()) {
            for (auto it = entry.def["outputs"].begin(); it != entry.def["outputs"].end() && why.empty(); ++it) {
                if (!it->is_string() || it->get<std::string>().find("{style}") == std::string::npos)
                    why = "kit " + id + ": outputs." + it.key() + " has no {style}, so " + std::to_string(styles.size()) +
                          " styles would write one file";
            }
        }
        const std::vector<std::string> runs = styled && !styles.empty() ? styles : std::vector<std::string>{""};
        for (size_t r = 0; r < runs.size() && why.empty(); ++r) {
            auto one = b->build(id, runs[r]);
            if (!one) why = one.error();
            else all.insert(all.end(), one->begin(), one->end());
        }
        for (size_t i = 0; i < all.size() && why.empty(); ++i) {
            const MeshData &m = all[i];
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
