// kit_mcp.hpp -- the app's MCP server (docs/app.md "MCP"), the transport senchara's EditorMcpServer uses
// (modules/senchara/src/services/tools/editor_mcp_server.cpp there): newline-delimited JSON-RPC 2.0 on stdin, read on
// a thread; every reply is ONE stdout line prefixed `MCP| ` (bin/app.sh --mcp passes only those lines through, the rest
// of Godot's stdout goes to a log). Dual-era like senchara's: `initialize` (legacy) and `server/discover` / a `_meta`
// protocol version (2026-07-28). End of input ends the app. No network port. The tools themselves are KitApp's
// (kit_app_mcp.cpp): this class is the protocol only, so it carries no Godot types.
#pragma once
#include <nlohmann/json.hpp>

#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace kitbash_app {

class KitMcp {
public:
    using json = nlohmann::json;
    struct Tool {
        std::string name, description;
        json schema;   // the inputSchema's properties; `required` rides in `required`
        std::vector<std::string> required;
    };
    /// A tool call: (name, arguments, request id) -> the tool's answer {ok, errors, ...}, or a null json when the
    /// answer comes later through reply_tool() (a shot waits for frames).
    using Call = std::function<json(const std::string &, const json &, const json &)>;

    ~KitMcp();
    void start(std::vector<Tool> tools, Call call);
    /// Answer the queued lines in order; while a call's answer is deferred the rest wait (a client never sees a later
    /// call race an earlier one). True once stdin has ended and nothing is left to answer (the app quits).
    bool poll();
    /// One request line -> the reply line ("" for a notification, a response, or a deferred call).
    std::string handle(const std::string &raw);
    /// The deferred answer of tool call `id`.
    void reply_tool(const json &id, const json &answer);
    static constexpr const char *PREFIX = "MCP| ";

private:
    json dispatch(const json &msg, bool &deferred);
    void emit(const json &reply);
    std::vector<Tool> tools_;
    Call call_;
    std::thread reader_;
    std::mutex mutex_;
    std::vector<std::string> queue_;
    std::atomic<bool> eof_{false};
    bool waiting_ = false;   // a deferred call has not been answered yet (main thread only)
};

} // namespace kitbash_app
