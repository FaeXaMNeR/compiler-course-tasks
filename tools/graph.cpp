#include "graph.hpp"

#include <stdexcept>
#include <string>

namespace graph {
namespace detail {

[[noreturn]] void check_failed(const char* condition, const char* file, int line) {
    throw std::logic_error(std::string(file) + ":" + std::to_string(line) +
                           ": invalid graph: " + condition);
}

std::string escape_dot(std::string value) {
    std::string result;
    result.reserve(value.size() + 8);
    for (char c : value) {
        switch (c) {
        case '\\': result += "\\\\"; break;
        case '"':  result += "\\\""; break;
        case '\n': result += "\\n";  break;
        default:   result += c;      break;
        }
    }
    return result;
}

} // detail
} // graph
