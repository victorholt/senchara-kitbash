// result.hpp -- Result<T>: a value or an error message. Nothing in the public API throws.
#pragma once
#include <optional>
#include <string>
#include <utility>

namespace kitbash {

template <class T> class Result {
public:
    static Result ok(T v) { Result r; r.value_ = std::move(v); return r; }
    static Result fail(std::string why) { Result r; r.error_ = std::move(why); return r; }
    bool ok() const { return value_.has_value(); }
    explicit operator bool() const { return ok(); }
    T &value() { return *value_; }
    const T &value() const { return *value_; }
    T *operator->() { return &*value_; }
    const T *operator->() const { return &*value_; }
    const std::string &error() const { return error_; }

private:
    std::optional<T> value_;
    std::string error_;
};

const char *version();

} // namespace kitbash
