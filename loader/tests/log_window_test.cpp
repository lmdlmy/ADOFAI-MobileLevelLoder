#include "../src/log_window.hpp"
#include <cassert>
#include <fstream>
#include <vector>
#include <cstdlib>
static std::vector<std::string> read_lines(const std::string& path) {
    std::ifstream input(path);
    std::vector<std::string> rows;
    for (std::string line; std::getline(input,line);) rows.push_back(line);
    return rows;
}
int main() {
    char dir[] = "/tmp/loader-log-XXXXXX";
    assert(mkdtemp(dir));
    std::string path = std::string(dir)+"/adofailoader.log";
    LogWindow w;
    assert(w.open(path));
    for (int i=1;i<=1000;++i) assert(w.append(std::to_string(i)));
    assert(read_lines(path).size()==1000);
    assert(w.append("1001"));
    auto rows = read_lines(path);
    assert(rows.size()==1000 && rows.front()=="2" && rows.back()=="1001");
    assert(w.open(path));
    for (int i=1002;i<=2500;++i) assert(w.append(std::to_string(i)));
    rows=read_lines(path);
    assert(rows.size()==1000);
    for (int i=0;i<1000;++i) assert(rows[i]==std::to_string(1501+i));
    {
        std::ofstream old(path);
        for (int i=0;i<6000;++i) old << "old " << i << '\n';
        old << "partial";
    }
    assert(w.open(path));
    rows=read_lines(path);
    assert(rows.size()==1000 && rows.front()=="old 5001" && rows.back()=="partial");
    w.reset();
    assert(!unlink(path.c_str()));
    assert(w.open(path) && w.append("a\nb"));
    assert(read_lines(path)==std::vector<std::string>{"a b"});
    unlink(path.c_str());
    rmdir(dir);
    puts("log window tests passed");
}
