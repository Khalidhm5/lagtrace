#pragma once

#include <charconv>
#include <map>
#include <set>
#include <stdexcept>
#include <string>

// Reads command line options written as "--name value".
class Options {
public:
    Options(int argc, char** argv, const std::set<std::string>& allowed) {
        for (int i = 1; i < argc; i += 2) {
            const std::string name = argv[i];
            if (allowed.count(name) == 0) throw std::invalid_argument("unknown option " + name);
            if (i + 1 >= argc) throw std::invalid_argument(name + " needs a value");
            values_[name] = argv[i + 1];
        }
    }

    std::string text(const std::string& name, const std::string& fallback) const {
        const auto found = values_.find(name);
        return found == values_.end() ? fallback : found->second;
    }

    int number(const std::string& name, int fallback, int min, int max) const {
        const auto found = values_.find(name);
        if (found == values_.end()) return fallback;
        const std::string& value = found->second;
        int result = 0;
        const char* end = value.data() + value.size();
        const auto [stopped_at, error] = std::from_chars(value.data(), end, result);
        if (error != std::errc{} || stopped_at != end || result < min || result > max)
            throw std::invalid_argument(name + " must be a number from " + std::to_string(min) + " to " +
                                        std::to_string(max));
        return result;
    }

private:
    std::map<std::string, std::string> values_;
};
