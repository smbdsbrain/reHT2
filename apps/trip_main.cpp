#include "trip_program.hpp"
#include <reht2/base/result.hpp>
#include <filesystem>
#include <iostream>
#include <stdexcept>

#ifdef _MSC_VER
int wmain(int argc, wchar_t** argv)
#else
int main(int argc, char** argv)
#endif
try {
    std::vector<std::string> args;
    for (int i = 0; i < argc; ++i) args.push_back(std::filesystem::path(argv[i]).u8string());
    auto result=trip::execute(args,false);
    while (result==30) result=trip::execute(args,true);
    return result;
} catch (const reht2::base::Diagnostic& e) {
    std::cerr << e.path << ':' << e.offset << ": " << e.field << ' ' << e.reason << '\n';
    return 1;
} catch (const std::invalid_argument& e) {
    std::cerr << e.what() << '\n';
    return 2;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
