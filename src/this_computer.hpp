#pragma once

#include <optional>
#include <string>

// Implemented in this_computer_linux.cpp and this_computer_windows.cpp.
std::string computer_name();

// The address of the home router, if it can be found reliably.
std::optional<std::string> find_router();
