#pragma once

#include <cstdint>
#include <istream>
#include <streambuf>
#include <vector>

class VectorMemBuf : public std::streambuf {
public:
    explicit VectorMemBuf(std::vector<uint8_t>& data) {
        char* begin = reinterpret_cast<char*>(data.data());
        char* end   = begin + data.size();
        setg(begin, begin, end);
    }

protected:
    // Support seekg/tellg (absolute and relative).
    pos_type seekoff(off_type off, std::ios_base::seekdir dir,
                      std::ios_base::openmode which) override {
        if (which & std::ios_base::in) {
            char* newPos = nullptr;
            switch (dir) {
                case std::ios_base::beg: newPos = eback() + off; break;
                case std::ios_base::cur: newPos = gptr() + off;  break;
                case std::ios_base::end: newPos = egptr() + off; break;
                default: return pos_type(off_type(-1));
            }
            if (newPos < eback() || newPos > egptr()) return pos_type(off_type(-1));
            setg(eback(), newPos, egptr());
            return pos_type(newPos - eback());
        }
        return pos_type(off_type(-1));
    }

    pos_type seekpos(pos_type pos, std::ios_base::openmode which) override {
        return seekoff(off_type(pos), std::ios_base::beg, which);
    }
};

class VectorInputStream : public std::istream {
public:
    explicit VectorInputStream(std::vector<uint8_t>& data)
        : std::istream(&buf_), buf_(data) {}

private:
    VectorMemBuf buf_;
};