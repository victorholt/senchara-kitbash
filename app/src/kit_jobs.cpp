// kit_jobs.cpp -- the build workers (kit_jobs.hpp).
#include "kit_jobs.hpp"

#include "core/glb_writer.hpp"
#include "core/mesh.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <memory>

namespace kitbash_app {

void KitJobs::start(int threads) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!threads_.empty()) return;
    quit_ = false;
    for (int i = 0; i < std::max(1, threads); ++i) threads_.emplace_back([this, i] { run(i); });
}

void KitJobs::stop() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        quit_ = true;
        queue_.clear();
    }
    wake_.notify_all();
    for (std::thread &t : threads_) if (t.joinable()) t.join();
    threads_.clear();
}

uint64_t KitJobs::set_dirs(std::vector<std::string> dirs, const std::string &out_root) {
    std::lock_guard<std::mutex> lock(mutex_);
    dirs_ = std::move(dirs);
    out_root_ = out_root;
    return ++gen_;
}

uint64_t KitJobs::gen() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return gen_;
}

uint64_t KitJobs::submit(int prio, const std::string &kit, const std::string &style) {
    uint64_t id;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        id = next_id_++;
        queue_.push_back({id, prio, kit, style});
    }
    wake_.notify_one();
    return id;
}

std::vector<std::pair<std::string, std::string>> KitJobs::cancel(int prio) {
    std::vector<std::pair<std::string, std::string>> out;
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto it = queue_.begin(); it != queue_.end();)
        if (it->prio == prio) out.emplace_back(it->kit, it->style), it = queue_.erase(it);
        else ++it;
    return out;
}

std::vector<KitJobs::Result> KitJobs::take() {
    std::vector<Result> out;
    std::lock_guard<std::mutex> lock(mutex_);
    out.swap(inbox_);
    return out;
}

void KitJobs::run(int index) {
    std::unique_ptr<kitbash::Builder> builder;
    uint64_t builder_gen = 0;
    std::string open_error;
    for (;;) {
        Job job;
        std::vector<std::string> dirs;
        std::string root;
        uint64_t gen;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            wake_.wait(lock, [&] { return quit_ || !queue_.empty(); });
            if (quit_) return;
            auto best = std::min_element(queue_.begin(), queue_.end(),   // lowest prio, then oldest
                                         [](const Job &a, const Job &b) { return a.prio != b.prio ? a.prio < b.prio : a.id < b.id; });
            job = std::move(*best);
            queue_.erase(best);
            gen = gen_, root = out_root_;
            if (builder_gen != gen) dirs = dirs_;
        }
        const auto t0 = std::chrono::steady_clock::now();
        Result r;
        r.job = job.id, r.gen = gen, r.prio = job.prio, r.kit = job.kit, r.style = job.style;
        if (builder_gen != gen) {   // the dirs changed (an edit's overlay, a re-read): this thread's Builder re-opens
            builder.reset();
            auto b = kitbash::Builder::open(dirs);
            if (b) builder = std::make_unique<kitbash::Builder>(std::move(b.value())), open_error.clear();
            else open_error = b.error();
            builder_gen = gen;
        }
        if (!builder) r.error = open_error;
        else if (auto meshes = builder->build(job.kit, job.style); !meshes) r.error = meshes.error();
        else {
            const std::string tag = ".tmp" + std::to_string(index);
            for (const kitbash::MeshData &m : meshes.value()) {
                const std::string path = root + "/" + std::to_string(gen) + "/" + m.output_path;
                auto w = kitbash::write_glb_file(m, path + tag, &builder->catalog());
                std::error_code ec;
                if (w) std::filesystem::rename(std::filesystem::u8path(path + tag), std::filesystem::u8path(path), ec);
                if (!w || ec) {
                    r.error = w ? "cannot write " + path + ": " + ec.message() : w.error();
                    r.outputs.clear();
                    break;
                }
                r.outputs.emplace_back(m.variant, path);
            }
        }
        r.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        std::lock_guard<std::mutex> lock(mutex_);
        if (quit_) return;
        inbox_.push_back(std::move(r));
    }
}

} // namespace kitbash_app
