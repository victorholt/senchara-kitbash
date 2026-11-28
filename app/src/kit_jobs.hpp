// kit_jobs.hpp -- the kit app's build workers (docs/app.md "Threading"): N std::threads, each owning its own
// kitbash::Builder (one Lua state per thread, core/mesh.hpp), over a priority queue. A job builds one kit with a
// style into GLBs under `<out root>/<generation>/` (temp file + rename, so a reader never sees half a file) and lands
// in an inbox the main thread drains. Godot-free: nothing here touches a Godot object.
#pragma once
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace kitbash_app {

class KitJobs {
public:
    struct Result {
        uint64_t job = 0, gen = 0;   // gen: the data dirs it was built over (set_dirs)
        int prio = 0;
        std::string kit, style, error;   // error "" + no outputs = a template (builds nothing)
        std::vector<std::pair<std::string, std::string>> outputs;   // (variant, GLB path)
        double ms = 0;
    };

    ~KitJobs() { stop(); }
    void start(int threads);   // idempotent
    void stop();               // drops the queue, lets running builds finish, joins
    /// The data dirs every later build opens over (a worker re-opens its Builder when they change); bumps and returns
    /// the generation. Queued jobs stay queued and build over the new dirs.
    uint64_t set_dirs(std::vector<std::string> dirs, const std::string &out_root);
    uint64_t gen() const;
    /// Queue a build; lower prio runs first (0 = the view, 1 = visible thumbnails), FIFO within one. Returns its id.
    uint64_t submit(int prio, const std::string &kit, const std::string &style);
    /// Drop every queued (not running) job of `prio`; returns their (kit, style) keys.
    std::vector<std::pair<std::string, std::string>> cancel(int prio);
    std::vector<Result> take();   // the inbox, emptied
    int threads() const { return (int)threads_.size(); }

private:
    struct Job { uint64_t id; int prio; std::string kit, style; };
    void run(int index);

    mutable std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<Job> queue_;
    std::vector<Result> inbox_;
    std::vector<std::string> dirs_;
    std::string out_root_;
    uint64_t gen_ = 0, next_id_ = 1;
    bool quit_ = false;
    std::vector<std::thread> threads_;
};

} // namespace kitbash_app
