#pragma once

#include <string>
#include <utility>

namespace litelsm {

// Status represents the outcome of an operation, modeled after the
// LevelDB/RocksDB Status type. It carries a code and an optional message,
// avoiding exceptions on the hot path.
class Status {
public:
    enum class Code {
        kOk = 0,
        kNotFound,
        kCorruption,
        kIOError,
        kInvalidArgument,
        kNotSupported,
    };

    Status() noexcept = default;

    static Status Ok() noexcept { return Status{}; }
    static Status NotFound(std::string msg = "") {
        return Status{Code::kNotFound, std::move(msg)};
    }
    static Status Corruption(std::string msg = "") {
        return Status{Code::kCorruption, std::move(msg)};
    }
    static Status IOError(std::string msg = "") {
        return Status{Code::kIOError, std::move(msg)};
    }
    static Status InvalidArgument(std::string msg = "") {
        return Status{Code::kInvalidArgument, std::move(msg)};
    }
    static Status NotSupported(std::string msg = "") {
        return Status{Code::kNotSupported, std::move(msg)};
    }

    [[nodiscard]] bool ok() const noexcept { return code_ == Code::kOk; }
    [[nodiscard]] bool is_not_found() const noexcept { return code_ == Code::kNotFound; }
    [[nodiscard]] Code code() const noexcept { return code_; }
    [[nodiscard]] const std::string& message() const noexcept { return message_; }

    [[nodiscard]] std::string to_string() const {
        switch (code_) {
            case Code::kOk: return "OK";
            case Code::kNotFound: return "NotFound: " + message_;
            case Code::kCorruption: return "Corruption: " + message_;
            case Code::kIOError: return "IOError: " + message_;
            case Code::kInvalidArgument: return "InvalidArgument: " + message_;
            case Code::kNotSupported: return "NotSupported: " + message_;
        }
        return "Unknown";
    }

private:
    Status(Code code, std::string message)
        : code_(code), message_(std::move(message)) {}

    Code code_ = Code::kOk;
    std::string message_;
};

}  // namespace litelsm
