#include <cstdio>
#include <exception>
#include <string_view>
#include <vector>

#include "cachelab/runner.hpp"

int main(int argc, char** argv) {
    try {
        const std::vector<std::string_view> args(argv + 1, argv + argc);
        const auto cli = cachelab::parse_cli(args);
        if (!cli.error.empty()) {
            std::fprintf(stderr, "%s\n\n%s", cli.error.c_str(), cachelab::cli_usage().data());
            return 2;
        }
        if (cli.help) {
            std::fputs(cachelab::cli_usage().data(), stdout);
            return 0;
        }
        return cachelab::run(cli.options);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "fatal: %s\n", e.what());
        return 2;
    }
}
