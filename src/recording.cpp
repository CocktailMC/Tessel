#include <tessel/recording.hpp>
#include "debug_text.hpp"
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <fstream>
#include <random>
#ifdef _WIN32
#include <io.h>
#include <sys/stat.h>
#else
#include <unistd.h>
#endif

namespace tessel {
std::string loadRecording(const std::filesystem::path& path) {
    if (!std::filesystem::is_regular_file(path))
        throw std::runtime_error("expected a regular recording file");
    std::ifstream file(path,std::ios::binary|std::ios::ate);
    const std::streamoff size=file.tellg();
    if (size<0) throw std::runtime_error("cannot open recording");
    if (size>std::streamoff(detail::maxTapeSize)) throw detail::RecordingLimit(detail::maxTapeSize);
    if (!size) throw std::invalid_argument("empty recording");
    std::string bytes(std::size_t(size),'\0');
    if (!file.seekg(0).read(bytes.data(),size) || file.peek()!=EOF || file.bad())
        throw std::runtime_error("cannot read recording or size changed");
    return bytes;
}

namespace {
// Stage in the destination directory. Only a file we created exclusively is
// eligible for cleanup, never the caller's path (which can change mid-write).
struct StagedFile {
    std::filesystem::path name;
    int fd=-1;
    explicit StagedFile(const std::filesystem::path& destination) {
        std::random_device random;
        for (int i=0;i<16;++i) {
            name=destination.parent_path()/(".tessel-"+std::to_string(random())+".tmp");
            if (name==destination) continue;
#ifdef _WIN32
            fd=_wopen(name.c_str(),_O_WRONLY|_O_CREAT|_O_EXCL|_O_BINARY,_S_IREAD|_S_IWRITE);
#else
            fd=::open(name.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0600);
#endif
            if (fd>=0) return;
            if (errno!=EEXIST) break;
        }
        throw std::runtime_error("cannot create temporary recording");
    }
    StagedFile(const StagedFile&)=delete;
    StagedFile& operator=(const StagedFile&)=delete;
    ~StagedFile() {
        if (fd>=0) closeFile();
        if (!name.empty()) {
            std::error_code ignored;
            std::filesystem::remove(name,ignored);
        }
    }
    int closeFile() {
        int handle=fd;
        fd=-1;
#ifdef _WIN32
        return _close(handle);
#else
        return ::close(handle);
#endif
    }
    void writeAll(std::string_view bytes) {
        while (!bytes.empty()) {
#ifdef _WIN32
            int n=_write(fd,bytes.data(),unsigned(bytes.size()));
#else
            auto n=::write(fd,bytes.data(),bytes.size());
#endif
            if (n<0 && errno==EINTR) continue;
            if (n<=0) throw std::runtime_error("cannot write recording");
            bytes.remove_prefix(std::size_t(n));
        }
        if (closeFile()!=0) throw std::runtime_error("cannot close recording");
    }
    bool publish(const std::filesystem::path& path) {
        // Ordinary POSIX rename would silently replace a competing writer.
#ifdef _WIN32
        if (_wrename(name.c_str(),path.c_str())!=0) return false;
        name.clear();
        return true;
#else
#if defined(__linux__) && defined(RENAME_NOREPLACE)
        if (::renameat2(AT_FDCWD,name.c_str(),AT_FDCWD,path.c_str(),RENAME_NOREPLACE)==0) {
            name.clear();
            return true;
        }
        if (errno!=ENOSYS && errno!=EINVAL && errno!=EOPNOTSUPP) return false;
#endif
        // POSIX fallback. The destructor removes the private staging name.
        return ::link(name.c_str(),path.c_str())==0;
#endif
    }
};
}

void saveNewRecording(const std::filesystem::path& path,std::string_view tape) {
    if (tape.empty()) throw std::invalid_argument("empty recording");
    if (tape.size()>detail::maxTapeSize) throw detail::RecordingLimit(detail::maxTapeSize);
    if (path.filename().empty()) throw std::invalid_argument("expected a recording file name");
    StagedFile file(path);
    file.writeAll(tape);
    if (!file.publish(path)) throw std::runtime_error("cannot save recording, use a new path");
}
}
