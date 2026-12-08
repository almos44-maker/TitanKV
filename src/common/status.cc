#pragma once
#include <string>
#include <utility>

namespace titankv {
class [[nodiscard]] Status {
 public:
  enum class Code { kOk, kNotFound, kCorruption, kInvalidArgument, kIOError };

  // default constructor
  Status() : code_(Code::kOk) {}

  // factory methods
  static Status Ok() { return Status(); }
  static Status NotFound(std::string msg = "") { return Status(Code::kNotFound, std::move(msg)); }
  static Status Corruption(std::string msg = "") {
    return Status(Code::kCorruption, std::move(msg));
  }
  static Status InvalidArgument(std::string msg = "") {
    return Status(Code::kInvalidArgument, std::move(msg));
  }
  static Status IOError(std::string msg = "") { return Status(Code::kIOError, std::move(msg)); }

  // state check
  bool IsOk() const { return code_ == Code::kOk; }
  bool IsNotFound() const { return code_ == Code::kNotFound; }
  bool IsCorruption() const { return code_ == Code::kCorruption; }
  bool IsInvalidArgument() const { return code_ == Code::kInvalidArgument; }
  bool IsIOError() const { return code_ == Code::kIOError; }

  Code code() const { return code_; }
  const std::string& message() const { return message_; }

  std::string ToString() const;

 private:
  Code code_;
  std::string message_;

  // error constructor with message
  Status(Code code, std::string msg) : code_(code), message_(std::move(msg)) {}
};
}  // namespace titankv
