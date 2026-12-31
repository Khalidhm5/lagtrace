#include <unistd.h>

#include <array>

#include "this_computer.hpp"

std::string computer_name() {
    std::array<char, 256> name{};
    ::gethostname(name.data(), name.size() - 1);
    return name.data();
}

// Inside WSL or a container, Linux would name a virtual router that always
// answers quickly. That would hide real problems, so we ask the user instead.
std::optional<std::string> find_router() { return std::nullopt; }
