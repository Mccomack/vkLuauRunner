module;
#include <cerrno>
#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>
#include <windows.h>
#else
#include <cstdio>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

export module fsio;

import std;

export namespace fsio {
    // 확장자, 끝의 공백과 무관하게 장치로 열리는 이름. 예: nul, COM1.txt
    bool isWindowsReservedName(std::string_view component);

    enum class Error {
        NotFound,
        Exists,
        NotAFile,
        NotADirectory,
        NotEmpty,
        TooLarge,
        NoSpace,
        Denied,
        Io
    };
    inline constexpr std::string_view kErrorNames[] = {
        "NotFound",
        "Exists",
        "NotAFile",
        "NotADirectory",
        "NotEmpty",
        "TooLarge",
        "NoSpace",
        "Denied",
        "Io",
    };

    enum class Kind { File, Directory, Other };
    inline constexpr std::string_view kKindNames[] = {
        "File", "Directory", "Other"
    };

    inline constexpr std::uint64_t kMaxRead = 64ull * 1024 * 1024;
    inline constexpr std::uint64_t kNoLimit =
        std::numeric_limits<std::uint64_t>::max();
    // 이보다 깊은 폴더는 만들지 않음 (TooLarge)
    inline constexpr std::size_t kMaxCreateDepth = 256;

    struct Failure {
        Error error;
        std::string message;
    };

    template <class T>
    using Result = std::expected<T, Failure>;
    using Done = std::expected<void, Failure>;

    struct Entry {
        std::string name;
        // 링크는 Other
        Kind kind;
    };

    struct Info {
        Kind kind;
        std::uint64_t size;
        // 유닉스 초
        std::int64_t modified;
    };

    // contained면 root 밖(.., 링크)으로 못 나감. 아니면 root는 파일 시스템 루트
    struct Place {
        std::filesystem::path root;
        std::vector<std::string> parts;
        bool contained = false;
        bool createRoot = false;
        // 메시지에 쓰는 이름. 예: data:/save.json
        std::string shown;
        // contained일 때 숨길 root 기준 하위 경로. 예: "apps", "logs".
        // 대소문자 무시. 그 안은 Denied, 목록에서도 뺌
        std::vector<std::string> hidden;
    };

    // 절대 경로 하나. root는 그 경로의 루트
    Place rawPlace(std::string_view absolute);

    // relative(root 기준)가 hidden 중 하나이거나 그 안이면 true
    bool hides(
        std::span<const std::string> hidden,
        const std::filesystem::path& relative
    );

    Result<std::string> read(const Place& p, std::uint64_t limit = kMaxRead);
    // 같은 폴더의 임시 파일에 쓰고 rename. 부모 폴더 생성, 기존 권한 유지
    Done write(const Place& p, std::string_view data);
    Done append(const Place& p, std::string_view data);
    // 이름순
    Result<std::vector<Entry>> list(const Place& p);
    Result<Info> stat(const Place& p);
    // 부모 폴더 생성. 이미 폴더면 성공
    Done makeDir(const Place& p);
    // 양쪽 모두 마지막 링크는 따라가지 않음
    Done rename(const Place& from, const Place& to);
    // 링크 안으로 들어가지 않고 링크 자체를 지움. 루트는 거부
    Done remove(const Place& p, bool recursive);

    // Contained 큐는 넣은 순서대로 실행. Raw는 별도 스레드
    enum class Queue { Contained, Raw };
    // 아무 스레드에서. shutdown 뒤면 받지 않고 false.
    // 프로세스 종료 때 shutdown(5초)으로 남은 작업 실행
    bool submit(Queue queue, std::function<void()> job);
    void drain();
    // 이후 submit을 거절하고 받은 작업을 limit까지만 기다림.
    // 반환: 끝나지 않고 남은 작업 수
    std::size_t shutdown(std::chrono::milliseconds limit);
    // shutdown 취소. 테스트용
    void reopen();
}

bool fsio::isWindowsReservedName(std::string_view component) {
    std::string_view stem = component.substr(0, component.find('.'));
    while (!stem.empty() && stem.back() == ' ')
        stem.remove_suffix(1);

    std::string upper(stem);
    for (char& c : upper)
        if (c >= 'a' && c <= 'z')
            c = static_cast<char>(c - 'a' + 'A');

    if (upper == "CON" || upper == "PRN" || upper == "AUX" || upper == "NUL" ||
        upper == "CONIN$" || upper == "CONOUT$")
        return true;

    if (!upper.starts_with("COM") && !upper.starts_with("LPT"))
        return false;
    std::string_view port = std::string_view(upper).substr(3);
    if (port.size() == 1)
        return port[0] >= '1' && port[0] <= '9';
    // 위 첨자 1, 2, 3 (UTF-8)
    return port == "\xC2\xB9" || port == "\xC2\xB2" || port == "\xC2\xB3";
}

namespace {
    namespace stdfs = std::filesystem;
    using fsio::Error;
    using fsio::Failure;
    using fsio::Place;

    constexpr int kMaxLinkHops = 40;

    enum class Type { Regular, Directory, Link, Other };

    struct Stat {
        Type type;
        std::uint64_t size;
        std::int64_t modified;
        unsigned mode;
        // Windows는 0
        std::uint64_t dev = 0;
        std::uint64_t ino = 0;
    };

    stdfs::path fromUtf8(std::string_view s) {
        return stdfs::path(std::u8string_view(
            reinterpret_cast<const char8_t*>(s.data()), s.size()
        ));
    }

    std::string toUtf8(const stdfs::path& p) {
        std::u8string u = p.generic_u8string();
        return std::string(u.begin(), u.end());
    }

    std::vector<std::string> components(const stdfs::path& relative) {
        std::vector<std::string> out;
        for (const stdfs::path& part : relative) {
            std::string s = toUtf8(part);
            if (!s.empty() && s != "." && s != "/")
                out.push_back(std::move(s));
        }
        return out;
    }

    std::error_code errc(std::errc e) {
        return std::make_error_code(e);
    }

#ifdef _WIN32
    constexpr bool kWindows = true;

    std::error_code crtError() {
        return {errno, std::generic_category()};
    }

    std::error_code winError() {
        return {static_cast<int>(GetLastError()), std::system_category()};
    }

    // 작업이 끝날 때까지 루트부터 연 폴더 핸들. FILE_SHARE_DELETE 없이 열어
    // 도중에 이름 변경, 삭제, 정션 교체 불가
    struct Pin {
        HANDLE handle;
        std::shared_ptr<const Pin> parent;

        Pin(HANDLE h, std::shared_ptr<const Pin> p)
            : handle(h),
              parent(std::move(p)) {}
        Pin(const Pin&) = delete;
        Pin& operator=(const Pin&) = delete;
        ~Pin() { CloseHandle(handle); }
    };

    struct Dir {
        stdfs::path path;
        std::shared_ptr<const Pin> pin;
        // 루트의 최종 경로. 비면 파일 시스템 루트 기준이라 검사 안 함
        std::wstring rootFinal;

        explicit operator bool() const { return !path.empty(); }
    };

    HANDLE pinDirectory(const stdfs::path& p) {
        return CreateFileW(
            p.c_str(),
            FILE_READ_ATTRIBUTES,
            FILE_SHARE_READ | FILE_SHARE_WRITE,
            nullptr,
            OPEN_EXISTING,
            FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT,
            nullptr
        );
    }

    std::optional<std::wstring> finalPath(HANDLE h) {
        std::wstring buf(MAX_PATH, L'\0');
        while (true) {
            DWORD n = GetFinalPathNameByHandleW(
                h,
                buf.data(),
                static_cast<DWORD>(buf.size()),
                FILE_NAME_NORMALIZED | VOLUME_NAME_DOS
            );
            if (n == 0)
                return std::nullopt;
            if (n < buf.size()) {
                buf.resize(n);
                return buf;
            }
            buf.resize(n + 1);
        }
    }

    bool sameIgnoringCaseW(std::wstring_view a, std::wstring_view b) {
        return a.size() == b.size() &&
               CompareStringOrdinal(
                   a.data(),
                   static_cast<int>(a.size()),
                   b.data(),
                   static_cast<int>(b.size()),
                   TRUE
               ) == CSTR_EQUAL;
    }

    // h가 가리키는 실제 위치가 dir의 루트 안인지
    bool insideRoot(const Dir& dir, HANDLE h) {
        if (dir.rootFinal.empty())
            return true;
        std::optional<std::wstring> real = finalPath(h);
        if (!real)
            return false;
        std::wstring_view root = dir.rootFinal;
        std::wstring_view head =
            std::wstring_view(*real).substr(0, root.size());
        if (real->size() < root.size() || !sameIgnoringCaseW(head, root))
            return false;
        return real->size() == root.size() || (*real)[root.size()] == L'\\' ||
               root.ends_with(L'\\');
    }

    Dir openRoot(const stdfs::path& root, std::error_code& ec) {
        stdfs::path canon = stdfs::canonical(root, ec);
        if (ec)
            return {};
        if (!stdfs::is_directory(canon, ec)) {
            if (!ec)
                ec = errc(std::errc::not_a_directory);
            return {};
        }
        HANDLE h = pinDirectory(canon);
        if (h == INVALID_HANDLE_VALUE) {
            ec = winError();
            return {};
        }
        auto pin = std::make_shared<const Pin>(h, nullptr);
        std::wstring rootFinal;
        if (canon != canon.root_path()) {
            std::optional<std::wstring> real = finalPath(h);
            if (!real) {
                ec = winError();
                return {};
            }
            rootFinal = std::move(*real);
        }
        return {canon, std::move(pin), std::move(rootFinal)};
    }

    std::optional<Stat> statAt(
        const Dir& dir,
        const std::string& name,
        std::error_code& ec
    ) {
        stdfs::path p = dir.path / fromUtf8(name);
        DWORD attrs = GetFileAttributesW(p.c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES) {
            ec = std::error_code(
                static_cast<int>(GetLastError()), std::system_category()
            );
            return std::nullopt;
        }
        if (attrs & FILE_ATTRIBUTE_REPARSE_POINT)
            return Stat{Type::Link, 0, 0, 0};

        stdfs::file_status st = stdfs::status(p, ec);
        if (ec)
            return std::nullopt;
        Stat out{Type::Other, 0, 0, 0};
        if (st.type() == stdfs::file_type::regular) {
            out.type = Type::Regular;
            out.size = stdfs::file_size(p, ec);
        } else if (st.type() == stdfs::file_type::directory) {
            out.type = Type::Directory;
        }
        auto written = stdfs::last_write_time(p, ec);
        if (!ec) {
            using std::chrono::system_clock;
            auto since = std::chrono::clock_cast<system_clock>(written);
            out.modified = std::chrono::duration_cast<std::chrono::seconds>(
                               since.time_since_epoch()
            )
                               .count();
        }
        ec.clear();
        return out;
    }

    Dir openDirAt(
        const Dir& dir,
        const std::string& name,
        std::error_code& ec
    ) {
        auto st = statAt(dir, name, ec);
        if (!st)
            return {};
        if (st->type == Type::Link) {
            ec = errc(std::errc::too_many_symbolic_link_levels);
            return {};
        }
        if (st->type != Type::Directory) {
            ec = errc(std::errc::not_a_directory);
            return {};
        }
        // 잡아 둔 부모를 다시 씀: 자식 핸들이 남아 그 폴더를 못 지우는 일 방지
        if (name == ".." && dir.pin && dir.pin->parent)
            return {dir.path.parent_path(), dir.pin->parent, dir.rootFinal};
        stdfs::path p = dir.path / fromUtf8(name);
        HANDLE h = pinDirectory(p);
        if (h == INVALID_HANDLE_VALUE) {
            ec = winError();
            return {};
        }
        auto pin = std::make_shared<const Pin>(h, dir.pin);
        if (!insideRoot(dir, h)) {
            ec = errc(std::errc::permission_denied);
            return {};
        }
        return {std::move(p), std::move(pin), dir.rootFinal};
    }

    std::string readLinkAt(
        const Dir& dir,
        const std::string& name,
        std::error_code& ec
    ) {
        return toUtf8(stdfs::read_symlink(dir.path / fromUtf8(name), ec));
    }

    bool makeDirAt(
        const Dir& dir,
        const std::string& name,
        std::error_code& ec
    ) {
        if (stdfs::create_directory(dir.path / fromUtf8(name), ec))
            return true;
        if (!ec)
            ec = errc(std::errc::file_exists);
        return false;
    }

    enum class Mode { Read, Append, CreateNew };

    class File {
        int fd = -1;

       public:
        File() = default;
        explicit File(int fd)
            : fd(fd) {}
        File(File&& other) noexcept
            : fd(std::exchange(other.fd, -1)) {}
        File& operator=(File&& other) noexcept {
            std::swap(fd, other.fd);
            return *this;
        }
        ~File() {
            if (fd >= 0)
                _close(fd);
        }

        explicit operator bool() const { return fd >= 0; }

        HANDLE handle() const {
            return reinterpret_cast<HANDLE>(_get_osfhandle(fd));
        }

        std::optional<Stat> info(std::error_code& ec) const {
            struct _stat64 st {};
            if (_fstat64(fd, &st) != 0) {
                ec = crtError();
                return std::nullopt;
            }
            Type type = (st.st_mode & _S_IFMT) == _S_IFREG   ? Type::Regular
                        : (st.st_mode & _S_IFMT) == _S_IFDIR ? Type::Directory
                                                             : Type::Other;
            return Stat{
                type,
                static_cast<std::uint64_t>(st.st_size),
                static_cast<std::int64_t>(st.st_mtime),
                static_cast<unsigned>(st.st_mode)
            };
        }

        int readSome(char* buf, std::size_t size) {
            return _read(fd, buf, static_cast<unsigned>(size));
        }

        int writeSome(const char* buf, std::size_t size) {
            return _write(fd, buf, static_cast<unsigned>(size));
        }

        std::error_code sync() {
            return _commit(fd) == 0 ? std::error_code{} : crtError();
        }

        // 읽기 전용 비트만 있는 OS
        std::error_code setMode(unsigned) { return {}; }

        std::error_code close() {
            int result = _close(std::exchange(fd, -1));
            return result == 0 ? std::error_code{} : crtError();
        }
    };

    File openFileAt(
        const Dir& dir,
        const std::string& name,
        Mode mode,
        std::error_code& ec,
        unsigned perm = 0666
    ) {
        bool existed = false;
        if (mode != Mode::CreateNew) {
            std::error_code statEc;
            auto st = statAt(dir, name, statEc);
            if (st && st->type == Type::Link) {
                ec = errc(std::errc::too_many_symbolic_link_levels);
                return {};
            }
            existed = st.has_value();
        }
        int flags = _O_BINARY | _O_NOINHERIT;
        switch (mode) {
            case Mode::Read:
                flags |= _O_RDONLY;
                break;
            case Mode::Append:
                flags |= _O_WRONLY | _O_APPEND | _O_CREAT;
                break;
            case Mode::CreateNew:
                flags |= _O_WRONLY | _O_CREAT | _O_EXCL;
                break;
        }
        stdfs::path p = dir.path / fromUtf8(name);
        int fd = _wopen(p.c_str(), flags, _S_IREAD | _S_IWRITE);
        if (fd < 0) {
            ec = crtError();
            return {};
        }
        File f(fd);
        if (!insideRoot(dir, f.handle())) {
            f = File();
            if (mode == Mode::CreateNew || (mode == Mode::Append && !existed))
                DeleteFileW(p.c_str());
            ec = errc(std::errc::permission_denied);
            return {};
        }
        return f;
    }

    void renameAt(
        const Dir& fromDir,
        const std::string& from,
        const Dir& toDir,
        const std::string& to,
        std::error_code& ec
    ) {
        stdfs::rename(
            fromDir.path / fromUtf8(from), toDir.path / fromUtf8(to), ec
        );
    }

    void removeAt(
        const Dir& dir,
        const std::string& name,
        bool,
        std::error_code& ec
    ) {
        stdfs::path p = dir.path / fromUtf8(name);
        // 링크, 정션은 대상이 아니라 자신만
        DWORD attrs = GetFileAttributesW(p.c_str());
        if (attrs != INVALID_FILE_ATTRIBUTES &&
            (attrs & FILE_ATTRIBUTE_REPARSE_POINT) &&
            (attrs & FILE_ATTRIBUTE_DIRECTORY)) {
            if (!RemoveDirectoryW(p.c_str()))
                ec = std::error_code(
                    static_cast<int>(GetLastError()), std::system_category()
                );
            return;
        }
        stdfs::remove(p, ec);
    }

    std::vector<std::string> namesIn(const Dir& dir, std::error_code& ec) {
        std::vector<std::string> out;
        for (stdfs::directory_iterator it(dir.path, ec), end; !ec && it != end;
             it.increment(ec))
            out.push_back(toUtf8(it->path().filename()));
        return out;
    }
#else
    constexpr bool kWindows = false;

    std::error_code lastError() {
        return {errno, std::generic_category()};
    }

    class Descriptor {
        int fd = -1;

       public:
        Descriptor() = default;
        explicit Descriptor(int fd)
            : fd(fd) {}
        Descriptor(Descriptor&& other) noexcept
            : fd(std::exchange(other.fd, -1)) {}
        Descriptor& operator=(Descriptor&& other) noexcept {
            std::swap(fd, other.fd);
            return *this;
        }
        ~Descriptor() {
            if (fd >= 0)
                ::close(fd);
        }

        explicit operator bool() const { return fd >= 0; }
        int get() const { return fd; }
        int release() { return std::exchange(fd, -1); }
    };

    using Dir = Descriptor;

    Stat toStat(const struct stat& st) {
        Type type = S_ISREG(st.st_mode)   ? Type::Regular
                    : S_ISDIR(st.st_mode) ? Type::Directory
                    : S_ISLNK(st.st_mode) ? Type::Link
                                          : Type::Other;
        return Stat{
            type,
            static_cast<std::uint64_t>(st.st_size),
            static_cast<std::int64_t>(st.st_mtime),
            static_cast<unsigned>(st.st_mode & 07777),
            static_cast<std::uint64_t>(st.st_dev),
            static_cast<std::uint64_t>(st.st_ino)
        };
    }

    Dir openRoot(const stdfs::path& root, std::error_code& ec) {
        Dir d(::open(root.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
        if (!d)
            ec = lastError();
        return d;
    }

    std::optional<Stat> statAt(
        const Dir& dir,
        const std::string& name,
        std::error_code& ec
    ) {
        struct stat st {};
        if (::fstatat(dir.get(), name.c_str(), &st, AT_SYMLINK_NOFOLLOW) != 0) {
            ec = lastError();
            return std::nullopt;
        }
        return toStat(st);
    }

    // 링크면 ELOOP: 확인 뒤 바꿔치기된 링크 거부
    Dir openDirAt(
        const Dir& dir,
        const std::string& name,
        std::error_code& ec
    ) {
        Dir d(::openat(
            dir.get(),
            name.c_str(),
            O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC
        ));
        if (!d)
            ec = lastError();
        return d;
    }

    std::string readLinkAt(
        const Dir& dir,
        const std::string& name,
        std::error_code& ec
    ) {
        std::string buf(256, '\0');
        while (true) {
            ssize_t n =
                ::readlinkat(dir.get(), name.c_str(), buf.data(), buf.size());
            if (n < 0) {
                ec = lastError();
                return {};
            }
            if (static_cast<std::size_t>(n) < buf.size()) {
                buf.resize(static_cast<std::size_t>(n));
                return buf;
            }
            buf.resize(buf.size() * 2);
        }
    }

    bool makeDirAt(
        const Dir& dir,
        const std::string& name,
        std::error_code& ec
    ) {
        if (::mkdirat(dir.get(), name.c_str(), 0777) == 0)
            return true;
        ec = lastError();
        return false;
    }

    enum class Mode { Read, Append, CreateNew };

    class File {
        Descriptor fd;

       public:
        File() = default;
        explicit File(int fd)
            : fd(fd) {}

        explicit operator bool() const { return bool(fd); }

        std::optional<Stat> info(std::error_code& ec) const {
            struct stat st {};
            if (::fstat(fd.get(), &st) != 0) {
                ec = lastError();
                return std::nullopt;
            }
            return toStat(st);
        }

        ssize_t readSome(char* buf, std::size_t size) {
            return ::read(fd.get(), buf, size);
        }

        ssize_t writeSome(const char* buf, std::size_t size) {
            return ::write(fd.get(), buf, size);
        }

        std::error_code sync() {
            return ::fsync(fd.get()) == 0 ? std::error_code{} : lastError();
        }

        std::error_code setMode(unsigned mode) {
            return ::fchmod(fd.get(), static_cast<mode_t>(mode)) == 0
                       ? std::error_code{}
                       : lastError();
        }

        std::error_code close() {
            return ::close(fd.release()) == 0 ? std::error_code{} : lastError();
        }
    };

    // O_NONBLOCK: FIFO, 장치에서 멈추지 않음
    File openFileAt(
        const Dir& dir,
        const std::string& name,
        Mode mode,
        std::error_code& ec,
        unsigned perm = 0666
    ) {
        int flags = O_NOFOLLOW | O_CLOEXEC;
        switch (mode) {
            case Mode::Read:
                flags |= O_RDONLY | O_NONBLOCK;
                break;
            case Mode::Append:
                flags |= O_WRONLY | O_APPEND | O_CREAT | O_NONBLOCK;
                break;
            case Mode::CreateNew:
                flags |= O_WRONLY | O_CREAT | O_EXCL;
                break;
        }
        int fd = ::openat(dir.get(), name.c_str(), flags, perm);
        if (fd < 0)
            ec = lastError();
        return File(fd);
    }

    void renameAt(
        const Dir& fromDir,
        const std::string& from,
        const Dir& toDir,
        const std::string& to,
        std::error_code& ec
    ) {
        int result =
            ::renameat(fromDir.get(), from.c_str(), toDir.get(), to.c_str());
        if (result != 0)
            ec = lastError();
    }

    void removeAt(
        const Dir& dir,
        const std::string& name,
        bool directory,
        std::error_code& ec
    ) {
        int flags = directory ? AT_REMOVEDIR : 0;
        if (::unlinkat(dir.get(), name.c_str(), flags) != 0)
            ec = lastError();
    }

    std::vector<std::string> namesIn(const Dir& dir, std::error_code& ec) {
        std::vector<std::string> out;
        int copy = ::dup(dir.get());
        if (copy < 0) {
            ec = lastError();
            return out;
        }
        DIR* d = ::fdopendir(copy);
        if (!d) {
            ec = lastError();
            ::close(copy);
            return out;
        }
        ::rewinddir(d);
        errno = 0;
        while (dirent* e = ::readdir(d)) {
            std::string_view name = e->d_name;
            if (name != "." && name != "..")
                out.emplace_back(name);
            errno = 0;
        }
        if (errno != 0)
            ec = lastError();
        ::closedir(d);
        return out;
    }
#endif

    Error errorOf(const std::error_code& ec) {
        using std::errc;
        if (ec == errc::no_such_file_or_directory)
            return Error::NotFound;
        if (ec == errc::file_exists)
            return Error::Exists;
        if (ec == errc::is_a_directory || ec == errc::no_such_device_or_address)
            return Error::NotAFile;
        if (ec == errc::not_a_directory)
            return Error::NotADirectory;
        if (ec == errc::directory_not_empty)
            return Error::NotEmpty;
        if (ec == errc::file_too_large)
            return Error::TooLarge;
        if (ec == errc::no_space_on_device)
            return Error::NoSpace;
        if (ec == errc::permission_denied ||
            ec == errc::operation_not_permitted ||
            ec == errc::read_only_file_system ||
            ec == errc::too_many_symbolic_link_levels)
            return Error::Denied;
#ifdef EDQUOT
        if (ec.value() == EDQUOT && ec.category() == std::generic_category())
            return Error::NoSpace;
#endif
        return Error::Io;
    }

    std::unexpected<Failure> fail(
        const Place& p,
        Error e,
        std::string_view why
    ) {
        return std::unexpected(Failure{e, std::format("{}: {}", p.shown, why)});
    }

    std::unexpected<Failure> fail(const Place& p, const std::error_code& ec) {
        return fail(p, errorOf(ec), ec.message());
    }

    std::unexpected<Failure> outside(const Place& p) {
        return fail(p, Error::Denied, "leaves the allowed folder");
    }

    // name이 "."이면 dir 자신. walked: root에서 dir까지 실제 이름
    struct Resolved {
        Dir dir;
        std::string name;
        std::vector<std::string> walked;

        bool isSelf() const { return name == "."; }
    };

    bool sameIgnoringCase(std::string_view a, std::string_view b) {
        auto lower = [](char c) {
            return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
        };
        return a.size() == b.size() &&
               std::ranges::equal(a, b, {}, lower, lower);
    }

    // 대소문자 구분 없는 파일 시스템(macOS, Windows)에서도 우회 불가
    class Hidden {
        std::vector<std::vector<std::string>> paths;

       public:
        explicit Hidden(std::span<const std::string> hidden) {
            for (const std::string& h : hidden)
                if (auto parts = components(fromUtf8(h)); !parts.empty())
                    paths.push_back(std::move(parts));
        }

        explicit Hidden(const Place& p)
            : Hidden(
                  p.contained ? std::span<const std::string>(p.hidden)
                              : std::span<const std::string>()
              ) {}

        bool covers(
            const std::vector<std::string>& walked,
            std::string_view name = {}
        ) const {
            const std::size_t depth = walked.size() + (name.empty() ? 0 : 1);
            for (const auto& h : paths) {
                if (h.size() > depth)
                    continue;
                bool match = true;
                for (std::size_t i = 0; i < h.size() && match; ++i)
                    match = sameIgnoringCase(
                        h[i], i < walked.size() ? walked[i] : name
                    );
                if (match)
                    return true;
            }
            return false;
        }
    };

    std::unexpected<Failure> hiddenFailure(const Place& p) {
        return fail(p, Error::Denied, "not accessible");
    }

    std::unexpected<Failure> tooDeep(const Place& p) {
        return fail(p, Error::TooLarge, "folders nested too deeply");
    }

    Dir walkFrom(
        const stdfs::path& root,
        const std::vector<std::string>& walked,
        std::error_code& ec
    ) {
        Dir cur = openRoot(root, ec);
        for (const std::string& name : walked) {
            if (!cur)
                break;
            cur = openDirAt(cur, name, ec);
        }
        return cur;
    }

    // 링크 대상의 구성 요소. 절대 경로면 base를 새 루트 기준으로 바꿈
    // 대상 경로의 링크(/tmp -> /private/tmp)는 풀어서 비교.
    // 결과 구성 요소는 다시 O_NOFOLLOW로 걸음
    std::optional<std::vector<std::string>> linkParts(
        const Place& p,
        const stdfs::path& root,
        const std::string& target,
        bool& fromRoot
    ) {
        stdfs::path t = fromUtf8(target);
        fromRoot = t.is_absolute();
        if (!fromRoot)
            return components(t);
        if (!p.contained)
            return components(t.relative_path());
        std::error_code ec;
        stdfs::path real = stdfs::weakly_canonical(t, ec);
        if (ec)
            real = t.lexically_normal();
        stdfs::path rel = real.lexically_relative(root);
        if (rel.empty() || *rel.begin() == "..")
            return std::nullopt;
        return components(rel);
    }

    std::expected<Resolved, Failure> resolve(
        const Place& p,
        bool followLast,
        bool createParents
    ) {
        std::error_code ec;
        stdfs::path root = p.root;
        if (p.createRoot)
            stdfs::create_directories(root, ec);
        ec.clear();
        if (p.contained) {
            root = stdfs::canonical(root, ec);
            if (ec)
                return fail(p, ec);
        }

        Dir cur = openRoot(root, ec);
        if (!cur)
            return fail(p, ec);

        const Hidden hidden(p);
        std::deque<std::string> pending(p.parts.begin(), p.parts.end());
        std::vector<std::string> walked;
        using Out = std::expected<Resolved, Failure>;
        auto resolved = [&](std::string name) -> Out {
            if (hidden.covers(walked, name == "." ? "" : name))
                return hiddenFailure(p);
            return Resolved{std::move(cur), std::move(name), std::move(walked)};
        };
        int hops = 0;
        while (!pending.empty()) {
            std::string name = std::move(pending.front());
            pending.pop_front();
            if (name.empty() || name == ".")
                continue;
            if (name == "..") {
                if (walked.empty()) {
                    if (p.contained)
                        return outside(p);
                    continue;
                }
                walked.pop_back();
                cur = walkFrom(root, walked, ec);
                if (!cur)
                    return fail(p, ec);
                continue;
            }
            // Win32는 끝의 점, 공백을 뗌: 숨긴 이름 우회 방지
            if (p.contained && kWindows &&
                (fsio::isWindowsReservedName(name) || name.contains(':') ||
                 name.ends_with('.') || name.ends_with(' ')))
                return fail(p, Error::Denied, "reserved name");

            const bool last = pending.empty();
            if (last && !followLast)
                return resolved(std::move(name));

            auto st = statAt(cur, name, ec);
            if (!st) {
                if (ec != std::errc::no_such_file_or_directory)
                    return fail(p, ec);
                if (last)
                    return resolved(std::move(name));
                if (!createParents)
                    return fail(p, ec);
                if (walked.size() + 1 > fsio::kMaxCreateDepth)
                    return tooDeep(p);
                if (hidden.covers(walked, name))
                    return hiddenFailure(p);
                ec.clear();
                if (!makeDirAt(cur, name, ec) && ec != std::errc::file_exists)
                    return fail(p, ec);
            } else if (st->type == Type::Link) {
                if (++hops > kMaxLinkHops)
                    return fail(
                        p, errc(std::errc::too_many_symbolic_link_levels)
                    );
                std::string target = readLinkAt(cur, name, ec);
                if (ec)
                    return fail(p, ec);
                bool fromRoot = false;
                auto parts = linkParts(p, root, target, fromRoot);
                if (!parts)
                    return outside(p);
                if (fromRoot) {
                    walked.clear();
                    cur = openRoot(
                        p.contained ? root : fromUtf8(target).root_path(), ec
                    );
                    if (!cur)
                        return fail(p, ec);
                }
                pending.insert(pending.begin(), parts->begin(), parts->end());
                continue;
            } else if (last) {
                return resolved(std::move(name));
            } else if (st->type != Type::Directory) {
                return fail(p, errc(std::errc::not_a_directory));
            }

            if (hidden.covers(walked, name))
                return hiddenFailure(p);
            Dir next = openDirAt(cur, name, ec);
            if (!next)
                return fail(p, ec);
            cur = std::move(next);
            walked.push_back(std::move(name));
        }
        return resolved(".");
    }

    std::error_code writeAll(File& f, std::string_view data) {
        while (!data.empty()) {
            auto n = f.writeSome(data.data(), data.size());
            if (n < 0) {
                if (errno == EINTR)
                    continue;
                return {errno, std::generic_category()};
            }
            data.remove_prefix(static_cast<std::size_t>(n));
        }
        return {};
    }

    std::string tempName(const std::string& name) {
        // 해제 안 함: 종료 중에도 I/O 스레드가 씀
        static auto* mutex = new std::mutex;
        static auto* rng = new std::mt19937_64(std::random_device{}());
        std::uint64_t salt;
        {
            std::scoped_lock lock(*mutex);
            salt = (*rng)();
        }
        return std::format(".{}.{:016x}.tmp", name.substr(0, 200), salt);
    }

    fsio::Kind kindOf(Type t) {
        switch (t) {
            case Type::Regular:
                return fsio::Kind::File;
            case Type::Directory:
                return fsio::Kind::Directory;
            default:
                return fsio::Kind::Other;
        }
    }

    struct Identity {
        std::uint64_t dev = 0;
        std::uint64_t ino = 0;

        bool operator==(const Identity&) const = default;
    };

    std::optional<Identity> identityOf(const Dir& dir, std::error_code& ec) {
        auto st = statAt(dir, ".", ec);
        if (!st)
            return std::nullopt;
        return Identity{st->dev, st->ino};
    }

    // 깊이와 무관하게 디렉터리 fd 둘만 씀. 위로는 ".."로 가고 신원을 확인:
    // 도중에 옮겨진 폴더를 따라 엉뚱한 곳을 지우지 않음
    std::error_code removeTree(const Dir& parent, const std::string& name) {
        struct Level {
            std::string name;
            Identity parent;
        };

        std::error_code ec;
        Dir cur = openDirAt(parent, name, ec);
        if (!cur)
            return ec;
        auto id = identityOf(cur, ec);
        if (!id)
            return ec;
        std::vector<Level> path;
        while (true) {
            std::optional<std::string> subdir;
            for (std::string& child : namesIn(cur, ec)) {
                auto st = statAt(cur, child, ec);
                if (!st)
                    return ec;
                if (st->type == Type::Directory) {
                    subdir = std::move(child);
                    break;
                }
                removeAt(cur, child, false, ec);
                if (ec)
                    return ec;
            }
            if (ec)
                return ec;

            if (subdir) {
                Dir next = openDirAt(cur, *subdir, ec);
                if (!next)
                    return ec;
                path.push_back({std::move(*subdir), *id});
                cur = std::move(next);
                id = identityOf(cur, ec);
                if (!id)
                    return ec;
                continue;
            }
            if (path.empty())
                break;

            Level done = std::move(path.back());
            path.pop_back();
            Dir up = openDirAt(cur, "..", ec);
            if (!up)
                return ec;
            id = identityOf(up, ec);
            if (!id)
                return ec;
            if (*id != done.parent)
                return errc(std::errc::device_or_resource_busy);
            cur = std::move(up);
            removeAt(cur, done.name, true, ec);
            if (ec)
                return ec;
        }
        cur = Dir{};
        removeAt(parent, name, true, ec);
        return ec;
    }
}

bool fsio::hides(
    std::span<const std::string> hidden,
    const std::filesystem::path& relative
) {
    return Hidden(hidden).covers(components(relative));
}

fsio::Place fsio::rawPlace(std::string_view absolute) {
    stdfs::path p = fromUtf8(absolute);
    return Place{
        p.root_path(),
        components(p.relative_path()),
        false,
        false,
        std::string(absolute)
    };
}

fsio::Result<std::string> fsio::read(const Place& p, std::uint64_t limit) {
    auto r = resolve(p, true, false);
    if (!r)
        return std::unexpected(r.error());
    if (r->isSelf())
        return fail(p, Error::NotAFile, "is a directory");

    std::error_code ec;
    File f = openFileAt(r->dir, r->name, Mode::Read, ec);
    if (!f)
        return fail(p, ec);
    auto st = f.info(ec);
    if (!st)
        return fail(p, ec);
    if (st->type != Type::Regular)
        return fail(p, Error::NotAFile, "not a regular file");
    if (st->size > limit)
        return fail(p, Error::TooLarge, "file too large");

    std::string out;
    out.reserve(static_cast<std::size_t>(st->size));
    std::array<char, 65536> chunk;
    while (true) {
        auto n = f.readSome(chunk.data(), chunk.size());
        if (n == 0)
            return out;
        if (n < 0) {
            if (errno == EINTR)
                continue;
            return fail(p, std::error_code(errno, std::generic_category()));
        }
        out.append(chunk.data(), static_cast<std::size_t>(n));
        if (out.size() > limit)
            return fail(p, Error::TooLarge, "file too large");
    }
}

fsio::Done fsio::write(const Place& p, std::string_view data) {
    auto r = resolve(p, true, true);
    if (!r)
        return std::unexpected(r.error());
    if (r->isSelf())
        return fail(p, Error::NotAFile, "is a directory");

    std::error_code ec;
    std::optional<unsigned> keepMode;
    if (auto existing = statAt(r->dir, r->name, ec)) {
        if (existing->type == Type::Directory)
            return fail(p, Error::NotAFile, "is a directory");
        if (existing->type != Type::Regular)
            return fail(p, Error::NotAFile, "not a regular file");
        keepMode = existing->mode;
    } else if (ec != std::errc::no_such_file_or_directory) {
        return fail(p, ec);
    }
    ec.clear();

    const std::string temp = tempName(r->name);
    bool tempExists = false;
    // f보다 먼저 생성: 닫힌 뒤 지움 (Windows는 열린 파일 삭제 불가)
    struct Cleanup {
        const Dir& dir;
        const std::string& temp;
        const bool& exists;
        ~Cleanup() {
            std::error_code ignored;
            if (exists)
                removeAt(dir, temp, false, ignored);
        }
    } cleanup{r->dir, temp, tempExists};

    // 채우는 동안 원본보다 넓게 열리지 않음. 최종 권한은 끝에 설정
    const unsigned tempMode = keepMode ? (*keepMode & 0600) : 0666;
    File f = openFileAt(r->dir, temp, Mode::CreateNew, ec, tempMode);
    if (!f)
        return fail(p, ec);
    tempExists = true;

    ec = writeAll(f, data);
    if (!ec && keepMode)
        ec = f.setMode(*keepMode);
    if (!ec)
        ec = f.sync();
    if (!ec)
        ec = f.close();
    if (!ec)
        renameAt(r->dir, temp, r->dir, r->name, ec);
    if (ec)
        return fail(p, ec);
    tempExists = false;
    return {};
}

fsio::Done fsio::append(const Place& p, std::string_view data) {
    auto r = resolve(p, true, true);
    if (!r)
        return std::unexpected(r.error());
    if (r->isSelf())
        return fail(p, Error::NotAFile, "is a directory");

    std::error_code ec;
    File f = openFileAt(r->dir, r->name, Mode::Append, ec);
    if (!f)
        return fail(p, ec);
    auto st = f.info(ec);
    if (!st)
        return fail(p, ec);
    if (st->type != Type::Regular)
        return fail(p, Error::NotAFile, "not a regular file");
    ec = writeAll(f, data);
    if (!ec)
        ec = f.close();
    if (ec)
        return fail(p, ec);
    return {};
}

fsio::Result<std::vector<fsio::Entry>> fsio::list(const Place& p) {
    auto r = resolve(p, true, false);
    if (!r)
        return std::unexpected(r.error());

    std::error_code ec;
    Dir dir = openDirAt(r->dir, r->name, ec);
    if (!dir) {
        if (ec == std::errc::too_many_symbolic_link_levels)
            return outside(p);
        return fail(p, ec);
    }
    std::vector<std::string> names = namesIn(dir, ec);
    if (ec)
        return fail(p, ec);

    std::vector<std::string> listed = std::move(r->walked);
    if (!r->isSelf())
        listed.push_back(r->name);
    const Hidden hidden(p);

    std::vector<Entry> out;
    out.reserve(names.size());
    for (std::string& name : names) {
        if (hidden.covers(listed, name))
            continue;
        auto st = statAt(dir, name, ec);
        if (!st) {
            // 나열과 확인 사이에 지워진 항목
            ec.clear();
            continue;
        }
        out.push_back(Entry{std::move(name), kindOf(st->type)});
    }
    std::ranges::sort(out, {}, &Entry::name);
    return out;
}

fsio::Result<fsio::Info> fsio::stat(const Place& p) {
    auto r = resolve(p, true, false);
    if (!r)
        return std::unexpected(r.error());

    std::error_code ec;
    auto st = statAt(r->dir, r->name, ec);
    if (!st)
        return fail(p, ec);
    return Info{kindOf(st->type), st->size, st->modified};
}

fsio::Done fsio::makeDir(const Place& p) {
    auto r = resolve(p, true, true);
    if (!r)
        return std::unexpected(r.error());
    if (r->isSelf())
        return {};
    if (r->walked.size() + 1 > kMaxCreateDepth)
        return tooDeep(p);

    std::error_code ec;
    if (makeDirAt(r->dir, r->name, ec))
        return {};
    if (ec != std::errc::file_exists)
        return fail(p, ec);
    auto st = statAt(r->dir, r->name, ec);
    if (st && st->type == Type::Directory)
        return {};
    return fail(p, Error::Exists, "exists and is not a directory");
}

fsio::Done fsio::rename(const Place& from, const Place& to) {
    auto a = resolve(from, false, false);
    if (!a)
        return std::unexpected(a.error());
    auto b = resolve(to, false, false);
    if (!b)
        return std::unexpected(b.error());
    if (a->isSelf())
        return fail(from, Error::Denied, "cannot rename a root");
    if (b->isSelf())
        return fail(to, Error::Denied, "cannot replace a root");

    std::error_code ec;
    renameAt(a->dir, a->name, b->dir, b->name, ec);
    if (!ec)
        return {};
    // 어느 쪽 문제인지 모를 때는 원본 이름으로
    if (ec == std::errc::no_such_file_or_directory) {
        std::error_code ignored;
        if (statAt(a->dir, a->name, ignored))
            return fail(to, ec);
    }
    if (ec == std::errc::directory_not_empty || ec == std::errc::file_exists)
        return fail(to, Error::NotEmpty, ec.message());
    return fail(from, ec);
}

fsio::Done fsio::remove(const Place& p, bool recursive) {
    auto r = resolve(p, false, false);
    if (!r)
        return std::unexpected(r.error());
    if (r->isSelf())
        return fail(p, Error::Denied, "cannot remove a root");

    std::error_code ec;
    auto st = statAt(r->dir, r->name, ec);
    if (!st)
        return fail(p, ec);
    if (st->type != Type::Directory)
        removeAt(r->dir, r->name, false, ec);
    else if (recursive)
        ec = removeTree(r->dir, r->name);
    else
        removeAt(r->dir, r->name, true, ec);

    if (!ec)
        return {};
    if (ec == std::errc::directory_not_empty || ec == std::errc::file_exists)
        return fail(p, Error::NotEmpty, "directory is not empty");
    return fail(p, ec);
}

namespace {
    // 해제 안 함(아래 workers). 스레드는 join 없이 종료 때 shutdown으로 비움
    class Worker {
        std::mutex mutex;
        std::condition_variable wake;
        std::condition_variable idle;
        std::deque<std::function<void()>> jobs;
        bool busy = false;
        bool closed = false;
        bool started = false;

        void run() {
            std::unique_lock lock(mutex);
            while (true) {
                wake.wait(lock, [&] { return !jobs.empty(); });
                std::function<void()> job = std::move(jobs.front());
                jobs.pop_front();
                busy = true;
                lock.unlock();
                try {
                    job();
                } catch (...) {
                }
                job = nullptr;
                lock.lock();
                busy = false;
                if (jobs.empty())
                    idle.notify_all();
            }
        }

        bool idleNow() const { return jobs.empty() && !busy; }

       public:
        bool submit(std::function<void()> job) {
            std::scoped_lock lock(mutex);
            if (closed)
                return false;
            if (!started) {
                std::thread([this] { run(); }).detach();
                started = true;
            }
            jobs.push_back(std::move(job));
            wake.notify_one();
            return true;
        }

        void drain() {
            std::unique_lock lock(mutex);
            idle.wait(lock, [&] { return idleNow(); });
        }

        void close() {
            std::scoped_lock lock(mutex);
            closed = true;
        }

        void reopen() {
            std::scoped_lock lock(mutex);
            closed = false;
        }

        // 남은 작업 수
        std::size_t waitUntil(std::chrono::steady_clock::time_point deadline) {
            std::unique_lock lock(mutex);
            idle.wait_until(lock, deadline, [&] { return idleNow(); });
            return jobs.size() + (busy ? 1 : 0);
        }
    };

    struct Workers {
        Worker contained;
        Worker raw;
    };

    struct DrainAtExit {
        ~DrainAtExit() { fsio::shutdown(std::chrono::seconds(5)); }
    };

    Workers& workers() {
        // 해제 안 함: 시간 초과로 남은 작업이 종료 중에도 큐를 씀
        static auto* w = new Workers;
        static DrainAtExit atExit;
        return *w;
    }
}

bool fsio::submit(Queue queue, std::function<void()> job) {
    Workers& w = workers();
    return (queue == Queue::Contained ? w.contained : w.raw)
        .submit(std::move(job));
}

void fsio::drain() {
    Workers& w = workers();
    w.contained.drain();
    w.raw.drain();
}

std::size_t fsio::shutdown(std::chrono::milliseconds limit) {
    Workers& w = workers();
    w.contained.close();
    w.raw.close();
    const auto deadline = std::chrono::steady_clock::now() + limit;
    return w.contained.waitUntil(deadline) + w.raw.waitUntil(deadline);
}

void fsio::reopen() {
    Workers& w = workers();
    w.contained.reopen();
    w.raw.reopen();
}
