// kit_mcp.cpp -- JSON-RPC 2.0 / MCP over stdio (see kit_mcp.hpp); a line-for-line port of senchara's
// EditorMcpServer::handle / dispatch / call_tool onto nlohmann::json.
#include "kit_mcp.hpp"

#include <cstdio>
#include <iostream>

namespace kitbash_app {
using json = nlohmann::json;

namespace {
const char *META_VERSION = "io.modelcontextprotocol/protocolVersion";
const char *INSTRUCTIONS =
    "The senchara-kitbash kit app: list kits / styles / plans, open a kit or plan, select a part, edit it with the "
    "KitEdit ops, undo / redo, rebuild, set the view, take a shot (a PNG path), save the kit's JSON. kit_validate / "
    "kit_describe / kit_edit / kit_build work on files as senchara's editor MCP does. Each tool answers {ok, errors: "
    "[{path, message}], ...}.";
const json MODERN = json::array({"2026-07-28"});
const json LEGACY = json::array({"2025-11-25", "2025-06-18", "2025-03-26", "2024-11-05"});

bool has(const json &list, const json &v) {
    for (const auto &x : list) if (x == v) return true;
    return false;
}
json all_versions() {
    json a = MODERN;
    for (const auto &v : LEGACY) a.push_back(v);
    return a;
}
json info() { return {{"name", "kitbash-app"}, {"version", "1.0.0"}}; }
json error_of(int code, const std::string &message, const json &data = nullptr) {
    json e = {{"code", code}, {"message", message}};
    if (!data.is_null()) e["data"] = data;
    return {{"error", e}};
}
json tool_result(const json &answer) {
    json r = {{"resultType", "complete"}, {"structuredContent", answer}, {"isError", !answer.value("ok", false)}};
    r["content"] = json::array({{{"type", "text"}, {"text", answer.dump()}}});
    return {{"result", r}};
}
} // namespace

KitMcp::~KitMcp() {
    if (reader_.joinable()) reader_.detach();   // blocked in a stdin read; the process is ending
}

void KitMcp::start(std::vector<Tool> tools, Call call) {
    tools_ = std::move(tools);
    call_ = std::move(call);
    reader_ = std::thread([this] {
        std::string line;
        while (std::getline(std::cin, line)) {
            std::lock_guard<std::mutex> lock(mutex_);
            queue_.push_back(line);
        }
        eof_ = true;
    });
}

bool KitMcp::poll() {
    bool eof = false, wrote = false;
    while (!waiting_) {
        std::string l;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (queue_.empty()) {
                eof = eof_;   // read under the lock: every line queued before EOF has been taken
                break;
            }
            l = std::move(queue_.front());
            queue_.erase(queue_.begin());
        }
        const std::string reply = handle(l);
        if (!reply.empty()) {
            std::fputs(reply.c_str(), stdout);
            std::fputc('\n', stdout);
            wrote = true;
        }
    }
    if (wrote) std::fflush(stdout);
    if (eof && reader_.joinable()) reader_.join();
    return eof;
}

void KitMcp::emit(const json &reply) {
    const std::string line = PREFIX + reply.dump();
    std::fputs(line.c_str(), stdout);
    std::fputc('\n', stdout);
    std::fflush(stdout);
}

void KitMcp::reply_tool(const json &id, const json &answer) {
    waiting_ = false;
    json out = {{"jsonrpc", "2.0"}, {"id", id}};
    out.update(tool_result(answer));
    emit(out);
}

std::string KitMcp::handle(const std::string &raw) {
    const size_t a = raw.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    const json msg = json::parse(raw, nullptr, false);
    auto line = [](const json &o) { return std::string(PREFIX) + o.dump(); };
    if (msg.is_discarded()) return line({{"jsonrpc", "2.0"}, {"id", nullptr}, {"error", {{"code", -32700}, {"message", "Parse error"}}}});
    const bool is_obj = msg.is_object();
    if (!is_obj || msg.value("jsonrpc", "") != "2.0" || !msg.contains("method") || !msg["method"].is_string()) {
        if (is_obj && !msg.contains("method") && (msg.contains("result") || msg.contains("error"))) return "";   // a response
        return line({{"jsonrpc", "2.0"}, {"id", is_obj ? msg.value("id", json()) : json()},
                     {"error", {{"code", -32600}, {"message", "Invalid Request (one JSON-RPC 2.0 object per line; no batches)"}}}});
    }
    bool deferred = false;
    const json reply = dispatch(msg, deferred);
    if (!msg.contains("id") || deferred) return "";   // a notification gets no reply; a deferred one comes later
    json out = {{"jsonrpc", "2.0"}, {"id", msg["id"]}};
    out.update(reply);
    return line(out);
}

json KitMcp::dispatch(const json &msg, bool &deferred) {
    json params = msg.value("params", json::object());
    if (params.is_null()) params = json::object();
    if (!params.is_object()) return error_of(-32602, "params must be an object");
    const std::string method = msg["method"];
    if (params.contains("_meta") && params["_meta"].is_object() && params["_meta"].contains(META_VERSION) &&
        !has(MODERN, params["_meta"][META_VERSION]))
        return error_of(-32022, "Unsupported protocol version",
                        {{"supported", all_versions()}, {"requested", params["_meta"][META_VERSION]}});
    const json caps = {{"tools", {{"listChanged", false}}}};
    if (method == "initialize") {
        const json v = params.value("protocolVersion", json());
        return {{"result", {{"protocolVersion", has(LEGACY, v) ? v : LEGACY[0]}, {"capabilities", caps},
                            {"serverInfo", info()}, {"instructions", INSTRUCTIONS}}}};
    }
    if (method == "server/discover")
        return {{"result", {{"resultType", "complete"}, {"supportedVersions", all_versions()}, {"capabilities", caps},
                            {"_meta", {{"io.modelcontextprotocol/serverInfo", info()}}}, {"instructions", INSTRUCTIONS}}}};
    if (method == "ping") return {{"result", json::object()}};
    if (method == "tools/list") {
        json list = json::array();
        for (const Tool &t : tools_) {
            json schema = {{"type", "object"}, {"properties", t.schema.is_null() ? json::object() : t.schema},
                           {"additionalProperties", false}};
            if (!t.required.empty()) schema["required"] = t.required;
            list.push_back({{"name", t.name}, {"title", t.name}, {"description", t.description}, {"inputSchema", schema}});
        }
        return {{"result", {{"resultType", "complete"}, {"tools", list}}}};
    }
    if (method == "tools/call") {
        const std::string name = params.value("name", "");
        const Tool *tool = nullptr;
        for (const Tool &t : tools_) if (t.name == name) tool = &t;
        if (!tool) return error_of(-32602, "Unknown tool: " + name);
        json args = params.value("arguments", json::object());
        if (args.is_null()) args = json::object();
        if (!args.is_object()) return error_of(-32602, "arguments must be an object");
        for (const std::string &r : tool->required)
            if (!args.contains(r)) return tool_result({{"ok", false}, {"errors", json::array({{{"path", "params." + r}, {"message", "required"}}})}});
        for (auto it = args.begin(); it != args.end(); ++it)
            if (!tool->schema.contains(it.key()))
                return tool_result({{"ok", false}, {"errors", json::array({{{"path", "params." + it.key()}, {"message", "unknown parameter"}}})}});
        const json answer = call_(name, args, msg.value("id", json()));
        if (answer.is_null()) { deferred = waiting_ = true; return json(); }
        return tool_result(answer);
    }
    return error_of(-32601, "Method not found: " + method);
}

} // namespace kitbash_app
