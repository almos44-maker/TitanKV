#pragma once
#include <string>
#include <utility>

class [[nodiscard]] Status{

    public:

    enum class Code{
        OK,
        NotFound,
        Corruption,
        InvalidArgument,
        IOError
    };

    ActionStatus status;
    // default constructor
    Status(): code_(Code::OK){}
    Status(const Status& s)=default{}
    ~Status()=default{}

    private:
    Code code_;
    str
}