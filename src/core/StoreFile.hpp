#pragma once

// A STORE FILE IS REPLACED WHOLE OR NOT AT ALL (review 2026-11-09). The
// stacks store wrote its temp file through an ofstream and renamed it over
// the real one without asking whether the text had reached the disk. The text
// sat in the stream's buffer, so the write that failed on a full disk was the
// one in the destructor, unchecked -- and an empty temp file was renamed over
// `stacks`. Every pinned stack was gone at the next login.
//
// Here every step is checked (open, each write, close) and a temp file that
// did not take all of the text is deleted, leaving the old file as it was.
//
// NO FSYNC, on purpose: this runs on the compositor thread, and an fsync
// there is a stall -- 2.4 ms median, 9 ms worst, for this file on an idle
// btrfs (measured 2026-11-09), and far more under writeback load. The
// rename is what keeps a crash from leaving half a file, and ext4
// (auto_da_alloc) and btrfs both start writing a file's data when it is
// renamed over an existing one.
//
// Pure POSIX: tests/unit/store_file_test.cpp runs it on the host (and
// readBounded, below, too).

#include <cerrno>
#include <cstdint>
#include <fcntl.h>
#include <sys/stat.h>
#include <string>
#include <string_view>
#include <unistd.h>

namespace Hyprdrive::StoreFile {

    // `path` holds exactly `text` afterwards, or is untouched. 0 on success,
    // else the errno of the step that failed. `mode`: the new file's, before
    // the umask (0666, the default, is what every store had); a PRIVATE store
    // passes 0600, and the temp file gets it from its first byte -- also when
    // a stale temp file of another mode is lying there (O_TRUNC keeps a
    // file's mode, so it is set again).
    inline int replace(const std::string& path, std::string_view text, mode_t mode = 0666) {
        const std::string TMP = path + ".tmp";
        // A private store never writes through a temp file someone planted
        // as a symlink (O_NOFOLLOW). The others keep following one: their
        // test points the temp file at /dev/full to make a full disk.
        const int         FD  = ::open(TMP.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | (mode != 0666 ? O_NOFOLLOW : 0), mode);
        if (FD < 0)
            return errno;
        int error = 0;
        if (mode != 0666 && ::fchmod(FD, mode) != 0)
            error = errno;
        for (size_t at = 0; !error && at < text.size();) {
            const ssize_t N = ::write(FD, text.data() + at, text.size() - at);
            if (N > 0)
                at += static_cast<size_t>(N);
            else if (N < 0 && errno != EINTR)
                error = errno;
            else if (N == 0)
                error = EIO;
        }
        if (::close(FD) != 0 && !error)
            error = errno;
        if (!error && ::rename(TMP.c_str(), path.c_str()) != 0)
            error = errno;
        if (error)
            ::unlink(TMP.c_str());
        return error;
    }

    // A STORE FILE IS READ ONLY WHEN IT IS ONE (marketplace review,
    // 2026-12-04). The compositor thread reads it, so a reader that takes
    // "whatever the path gives until it ends" can be held there: a FIFO
    // (or a symlink to one) blocks the open and the read, a device can stream
    // forever, a huge file takes as long as it takes. Here the open never
    // waits (O_NONBLOCK; it means nothing for a regular file), what it opened
    // must be a regular file, and at most `cap` bytes are read -- a file
    // larger than that (now, or grown while read) is refused whole, never
    // half-read.
    enum class ERead : uint8_t {
        Ok,
        Missing,    // no such file (or a dangling link)
        NotRegular, // a FIFO, a device, a socket, a directory
        TooLarge,   // more than `cap` bytes
        Error,      // the open or a read failed (`*err` has its errno)
    };

    inline const char* readName(ERead r) {
        switch (r) {
            case ERead::Ok: return "ok";
            case ERead::Missing: return "missing";
            case ERead::NotRegular: return "not a regular file";
            case ERead::TooLarge: return "too large";
            case ERead::Error: return "unreadable";
        }
        return "?";
    }

    inline ERead readBounded(const std::string& path, size_t cap, std::string& out, int* err = nullptr) {
        out.clear();
        const int FD = ::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOCTTY);
        if (FD < 0) {
            if (err)
                *err = errno;
            return errno == ENOENT || errno == ENOTDIR ? ERead::Missing : ERead::Error;
        }
        struct stat st {};
        ERead       r = ERead::Ok;
        if (::fstat(FD, &st) != 0) {
            if (err)
                *err = errno;
            r = ERead::Error;
        } else if (!S_ISREG(st.st_mode))
            r = ERead::NotRegular;
        else if (st.st_size < 0 || static_cast<unsigned long long>(st.st_size) > cap)
            r = ERead::TooLarge;
        if (r == ERead::Ok) {
            out.reserve(static_cast<size_t>(st.st_size));
            char buf[16384];
            while (true) {
                const ssize_t N = ::read(FD, buf, sizeof(buf));
                if (N > 0) {
                    if (out.size() + static_cast<size_t>(N) > cap) {
                        r = ERead::TooLarge;
                        break;
                    }
                    out.append(buf, static_cast<size_t>(N));
                } else if (N == 0)
                    break;
                else if (errno != EINTR) {
                    if (err)
                        *err = errno;
                    r = ERead::Error;
                    break;
                }
            }
        }
        ::close(FD);
        if (r != ERead::Ok)
            out.clear();
        return r;
    }
}
