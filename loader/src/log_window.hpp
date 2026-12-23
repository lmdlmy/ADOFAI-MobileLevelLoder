#pragma once
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <string>
#include <unistd.h>

// All calls are serialized by g_log_mutex. The public file always stays
// chronological and readable without a ring-buffer decoder.
class LogWindow {
    size_t limit = 200 * 1024;
    std::string path, lines;
    void trim() {
        if (lines.size() <= limit) return;
        const auto end = lines.find('\n', lines.size()-limit-1);
        lines.erase(0, end == std::string::npos ? lines.size() : end+1);
    }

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
    void reset() { path.clear(); lines.clear(); }
    bool open(const std::string& filename, int kb = 200) {
        limit = size_t(kb >= 1 && kb <= 200 ? kb : 200) * 1024;
        reset();
        path = filename;
        FILE* f = fopen(path.c_str(), "rb");
        if (!f) return errno == ENOENT;
        // Read one extra byte to tell whether the first retained line is complete.
        if (fseek(f,0,SEEK_END)) { fclose(f); return false; }
        long end = ftell(f);
        if (end < 0) { fclose(f); return false; }
        const long start = end > long(limit) ? end-long(limit)-1 : 0;
        lines.resize(end-start);
        bool ok = !fseek(f,start,SEEK_SET) && fread(lines.data(),1,lines.size(),f)==lines.size();
        fclose(f);
        if (!ok) return false;
        const bool partial = !lines.empty() && lines.back()!='\n';
        if (partial) lines += '\n';
        const bool oversized = lines.size() > limit;
        trim();
        return (!oversized && !partial) || replace();
    }

    bool append(std::string record) {
        for (char& c : record) if (c=='\n' || c=='\r') c=' ';
        record += '\n';
        if (record.size() > limit) return false;
        if (lines.size() + record.size() > limit) {
            lines += record;
            trim();
            return replace();
        }
        FILE* f = fopen(path.c_str(),"ab");
        if (!f) return false;
        bool ok = fwrite(record.data(),1,record.size(),f)==record.size();
        if (fclose(f)!=0 || !ok) return false;
        lines += record;
        return true;
    }
};
