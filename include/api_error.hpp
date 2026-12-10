#pragma once
#include <stdexcept>
#include <string>
#include <utility>

namespace uu {
// Keep the service's business code separate from the HTTP transport status.
class ApiError : public std::runtime_error {
    long httpStatus_;
    int code_;
  public:
    ApiError(long status,int code,std::string message)
        : std::runtime_error(std::move(message)),httpStatus_(status),code_(code) {}
    long httpStatus()const noexcept{return httpStatus_;}
    int code()const noexcept{return code_;}
};
} // namespace uu
