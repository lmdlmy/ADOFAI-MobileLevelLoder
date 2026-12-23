#include "../src/log_window.hpp"
#include <cassert>
#include <fstream>
#include <cstdlib>
#include <iterator>
static std::string contents(const std::string& path) {
    std::ifstream f(path);
    return {std::istreambuf_iterator<char>(f),std::istreambuf_iterator<char>()};
}
int main() {
    char dir[]="/tmp/loader-log-XXXXXX";
    assert(mkdtemp(dir));
    std::string path=std::string(dir)+"/adofailoader.log";
    LogWindow w;
    assert(w.open(path));
    for (int i=0;i<2048;++i) assert(w.append(std::string(99,'a')));
    auto text=contents(path);
    assert(text.size()==200*1024);
    assert(w.append("new"));
    assert(contents(path)==text.substr(100)+"new\n");
    assert(w.open(path,10));
    text=contents(path);
    assert(text.size()==10204 && text.substr(text.size()-4)=="new\n");
    assert(w.open(path,10) && contents(path)==text);
    { std::ofstream old(path); old<<std::string(300000,'x')<<"\n中文\npartial"; }
    assert(w.open(path));
    assert(contents(path)=="中文\npartial\n");
    assert(w.append("a\nb"));
    assert(contents(path)=="中文\npartial\na b\n");
    w.reset();
    unlink(path.c_str());
    rmdir(dir);
    puts("200 KB, >1000 records, shrink, reopen and UTF-8 passed");
}
