#include "titankv/status.h"

namespace titankv {

std::string Status::ToString() const {
  if (IsOk()) return "OK";
  std::string result;
  switch (this->code()) {
    case Code::kNotFound:
      result = "Not Found";
      break;
    case Code::kCorruption:
      result = "Corruption";
      break;
    case Code::kInvalidArgument:
      result = "Invalid Argument";
      break;
    case Code::kIOError:
      result = "IO Error";
      break;
    default:
      result = "unknown";
      break;
  }
  if (!this->message().empty()) {
    result += ": " + this->message_;
  }
  return result;
}
}  // namespace titankv
