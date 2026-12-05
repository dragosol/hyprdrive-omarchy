// StoreFile.hpp: the stacks store is replaced whole or not at all (review
// 2026-11-09). The old write let a full disk rename an empty temp file over
// `stacks`. Here the disk "fills" two ways -- a file size limit that cuts the
// write short (EFBIG), and the temp file landing on /dev/full (ENOSPC) -- and
// the old file must come through byte for byte, with no temp file left.
#include "StoreFile.hpp"

#include <csignal>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

namespace fs = std::filesystem;
using Hyprdrive::StoreFile::replace;
using Hyprdrive::StoreFile::ERead;
using Hyprdrive::StoreFile::readBounded;

static int checks = 0, failed = 0;

static void expect(bool ok, const std::string& what) {
    ++checks;
    if (!ok) {
        ++failed;
        std::printf("FAIL %s\n", what.c_str());
    }
}

// The file's bytes, or "<not a regular file>" -- never read through a link
// (a renamed /dev/full link would read zeros forever).
static std::string contents(const fs::path& p) {
    std::error_code ec;
    if (!fs::is_regular_file(fs::symlink_status(p, ec)))
        return "<not a regular file>";
    std::ifstream     f(p, std::ios::binary);
    std::stringstream s;
    s << f.rdbuf();
    return s.str();
}

// readBounded in a child that SIGALRM ends after 5 s: a read that blocks
// (a FIFO nobody writes) fails the check instead of hanging the test.
// -1 = the child hung or died; else the ERead it got (and `bytes` read).
static int boundedInChild(const std::string& path, size_t cap, size_t* bytes = nullptr) {
    int fds[2];
    if (::pipe(fds) != 0)
        return -1;
    const pid_t PID = ::fork();
    if (PID < 0)
        return -1;
    if (PID == 0) {
        ::close(fds[0]);
        ::alarm(5);
        std::string text;
        const auto  R = readBounded(path, cap, text);
        const unsigned long long N = text.size();
        (void)!::write(fds[1], &N, sizeof(N));
        ::_exit(static_cast<int>(R));
    }
    ::close(fds[1]);
    int status = 0;
    while (::waitpid(PID, &status, 0) < 0 && errno == EINTR) {
    }
    unsigned long long n = 0;
    if (::read(fds[0], &n, sizeof(n)) == sizeof(n) && bytes)
        *bytes = n;
    ::close(fds[0]);
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

int main() {
    std::string made = (fs::temp_directory_path() / "store_file_test.XXXXXX").string();
    if (!mkdtemp(made.data())) {
        std::printf("FAIL mkdtemp\n");
        return 1;
    }
    const fs::path    DIR  = made;
    const fs::path    PATH = DIR / "stacks";
    const fs::path    TMP  = DIR / "stacks.tmp";
    const std::string OLD  = "# hyprdrive stacks v2\nseeded\nfan\tname\tauto\t\t/home/u/Downloads\nfan\tname\tauto\t\t/home/u/Projects\n";
    const std::string NEW  = OLD + "fan\tname\tauto\t\t/home/u/Pictures\n";

    // The ordinary save.
    expect(replace(PATH.string(), OLD) == 0, "a save on a healthy disk succeeds");
    expect(contents(PATH) == OLD, "and the file holds the text");
    expect(!fs::exists(fs::symlink_status(TMP)), "and no temp file is left");

    // The write cut short: past 16 bytes every write fails, as on a full disk.
    {
        std::signal(SIGXFSZ, SIG_IGN);
        rlimit was{};
        getrlimit(RLIMIT_FSIZE, &was);
        rlimit cap = was;
        cap.rlim_cur = 16;
        setrlimit(RLIMIT_FSIZE, &cap);
        const int ERR = replace(PATH.string(), NEW);
        setrlimit(RLIMIT_FSIZE, &was);
        expect(ERR != 0, "a short write is reported");
        expect(contents(PATH) == OLD, "a short write leaves the old file exactly as it was");
        expect(!fs::exists(fs::symlink_status(TMP)), "and removes its temp file");
    }

    // ENOSPC itself: the temp file is /dev/full.
    if (fs::exists("/dev/full")) {
        fs::create_symlink("/dev/full", TMP);
        const int ERR = replace(PATH.string(), NEW);
        expect(ERR == ENOSPC, "a full disk is reported as ENOSPC");
        expect(contents(PATH) == OLD, "a full disk leaves the old file exactly as it was");
        expect(!fs::exists(fs::symlink_status(TMP)), "and removes its temp file");
    }

    // A state directory that cannot be written: nothing is touched.
    if (geteuid() != 0) {
        ::chmod(DIR.c_str(), 0500);
        const int ERR = replace(PATH.string(), NEW);
        ::chmod(DIR.c_str(), 0700);
        expect(ERR == EACCES, "an unwritable folder is reported");
        expect(contents(PATH) == OLD, "and the old file stays");
    }

    // And the disk has room again: the next save goes through.
    expect(replace(PATH.string(), NEW) == 0 && contents(PATH) == NEW, "the next save after a failure succeeds");

    // READ ONLY WHAT IS A FILE (marketplace review, 2026-12-04): the search
    // prefs are read on the compositor thread. A FIFO, a link to one, a
    // device, a folder and an oversized file are refused at once, never
    // waited on, and nothing of them is returned.
    {
        const fs::path    PREFS = DIR / "search";
        const std::string REAL  = "hyprdrive-search 1\npin\t1\tfi\tapp:firefox\tFirefox\n";
        std::ofstream(PREFS, std::ios::binary) << REAL;
        std::string text = "stale";
        expect(readBounded(PREFS.string(), 1 << 20, text) == ERead::Ok && text == REAL, "a real prefs file is read whole");
        expect(readBounded(PREFS.string(), REAL.size(), text) == ERead::Ok && text == REAL, "a file exactly at the cap is read");
        expect(readBounded(PREFS.string(), REAL.size() - 1, text) == ERead::TooLarge && text.empty(), "one byte over the cap is refused, nothing returned");
        expect(readBounded((DIR / "none").string(), 1 << 20, text) == ERead::Missing && text.empty(), "no file reads as missing");
        expect(readBounded(DIR.string(), 1 << 20, text) == ERead::NotRegular, "a folder is refused");

        // An oversized file (2 MiB, a sparse one) against a 1 MiB cap.
        const fs::path BIG = DIR / "big";
        {
            std::ofstream f(BIG, std::ios::binary);
            f.seekp((2 << 20) - 1);
            f.put('x');
        }
        size_t n = 99;
        expect(boundedInChild(BIG.string(), 1 << 20, &n) == static_cast<int>(ERead::TooLarge) && n == 0, "an oversized file is refused at once");

        // A FIFO nobody writes to (an open without O_NONBLOCK blocks forever).
        const fs::path FIFO = DIR / "fifo";
        if (::mkfifo(FIFO.c_str(), 0600) == 0) {
            n = 99;
            expect(boundedInChild(FIFO.string(), 1 << 20, &n) == static_cast<int>(ERead::NotRegular) && n == 0, "a FIFO is refused without blocking");
            const fs::path LINK = DIR / "fifo-link";
            fs::create_symlink(FIFO, LINK);
            expect(boundedInChild(LINK.string(), 1 << 20) == static_cast<int>(ERead::NotRegular), "a link to a FIFO is refused without blocking");
        } else
            expect(false, "mkfifo for the FIFO case");
        // A device that never ends.
        if (fs::exists("/dev/zero"))
            expect(boundedInChild("/dev/zero", 1 << 20) == static_cast<int>(ERead::NotRegular), "a character device is refused");
    }

    std::error_code ec;
    fs::remove_all(DIR, ec);
    std::printf("store_file_test: %d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
