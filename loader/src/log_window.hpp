#pragma once
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <string>
#include <unistd.h>

// All calls are serialized by g_log_mutex. The public file always stays
// chronological and readable without a ring-buffer decoder.
class LogWindow {
    static constexpr size_t limit = 1000;
    std::string path, lines;
    size_t count = 0;

    bool replace() const {
        const auto tmp = path + ".tmp";
        FILE* f = fopen(tmp.c_str(), "wb");
        if (!f) return false;
        bool ok = fwrite(lines.data(), 1, lines.size(), f) == lines.size();
        if (fclose(f) != 0) ok = false;
        if (ok && rename(tmp.c_str(), path.c_str()) == 0) return true;
        unlink(tmp.c_str());
        return false;
    }
public:
    void reset() { path.clear(); lines.clear(); count = 0; }
    bool open(const std::string& filename) {
        reset();
        path = filename;
        FILE* f = fopen(path.c_str(), "rb");
        if (!f) return errno == ENOENT;
        // Scan backwards so upgrading a very large legacy log has bounded cost.
        if (fseek(f,0,SEEK_END)) { fclose(f); return false; }
        long end = ftell(f);
        if (end < 0) { fclose(f); return false; }
        long pos = end, start = 0;
        char block[8192];
        while (pos > 0 && !start) {
            long n = pos < long(sizeof(block)) ? pos : long(sizeof(block));
            pos -= n;
            if (fseek(f,pos,SEEK_SET) || fread(block,1,n,f) != size_t(n)) {
                fclose(f); return false;
            }
            for (long j=n-1; j>=0; --j) {
                if (block[j]=='\n' && pos+j != end-1 && ++count == limit) {
                    start = pos+j+1;
                    break;
                }
            }
        }
        lines.resize(end-start);
        bool ok = !fseek(f,start,SEEK_SET) && fread(lines.data(),1,lines.size(),f)==lines.size();
        fclose(f);
        if (!ok) return false;
        const bool partial = !lines.empty() && lines.back()!='\n';
        if (partial) lines += '\n';
        count = 0;
        for (char c : lines) count += c=='\n';
        return (!start && !partial) || replace();
    }

    bool append(std::string record) {
        for (char& c : record) if (c=='\n' || c=='\r') c=' ';
        record += '\n';
        if (count == limit) {
            lines.erase(0,lines.find('\n')+1);
            lines += record;
            return replace();
        }
        FILE* f = fopen(path.c_str(),"ab");
        if (!f) return false;
        bool ok = fwrite(record.data(),1,record.size(),f)==record.size();
        if (fclose(f)!=0 || !ok) return false;
        lines += record;
        ++count;
        return true;
    }
};
