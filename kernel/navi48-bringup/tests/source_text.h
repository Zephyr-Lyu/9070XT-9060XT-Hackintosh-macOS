// source_text.h — for the tests that pin source text: read a driver source file as the compiler sees it.
// A large file is kept in parts named after it (Navi48Bringup.cpp includes "Navi48BringupNativeBoot.inc", ...). A test that
// checks "this call stands once, before that one" must see the whole text in its order, so source_with_parts() puts every such
// part back in place of its #include line. Includes of other files stay as they are.
#ifndef N48_TEST_SOURCE_TEXT_H
#define N48_TEST_SOURCE_TEXT_H
#include <fstream>
#include <sstream>
#include <string>

namespace n48test {

inline std::string read_file(const std::string &path) { std::ifstream f(path); std::stringstream b; b << f.rdbuf(); return b.str(); }

// The text of `path` with each line `#include "<stem>....inc"` replaced by that file's text, where <stem> is the file's own
// name without its extension and the part lies in the same folder.
inline std::string source_with_parts(const std::string &path) {
    const size_t slash = path.find_last_of('/');
    const std::string dir = slash == std::string::npos ? std::string() : path.substr(0, slash + 1);
    std::string stem = slash == std::string::npos ? path : path.substr(slash + 1);
    const size_t dot = stem.find_last_of('.');
    if (dot != std::string::npos) stem.resize(dot);
    const std::string text = read_file(path), open = "#include \"" + stem;
    std::string out;
    size_t copied = 0, search = 0;
    for (;;) {
        const size_t at = text.find(open, search);
        if (at == std::string::npos) break;
        search = at + 1;
        if (at != 0 && text[at - 1] != '\n') continue;                        // not at the start of a line
        const size_t nameAt = at + 10, quote = text.find('"', nameAt), eol = text.find('\n', at);
        if (quote == std::string::npos || (eol != std::string::npos && quote > eol)) continue;
        const std::string name = text.substr(nameAt, quote - nameAt);
        if (name.size() < 5 || name.compare(name.size() - 4, 4, ".inc") != 0 || name.find('/') != std::string::npos) continue;
        out += text.substr(copied, at - copied);
        out += read_file(dir + name);
        copied = eol == std::string::npos ? text.size() : eol + 1;
        search = copied;
    }
    out += text.substr(copied);
    return out;
}

}  // namespace n48test
#endif
