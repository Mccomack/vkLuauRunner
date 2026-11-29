module;

export module vfs;

import std;

// 정규화된 경로만 받음. 스레드 안전해야 함 (복사본끼리 백엔드 공유)
export class VFSBackend {
   public:
    virtual ~VFSBackend() = default;

    // 파일이 없어도 접근 허용이면 true (심볼릭 링크가 루트 밖이면 false)
    virtual bool contains(const std::string& virt) const = 0;

    virtual bool exists(const std::string& virt) const = 0;
    virtual bool isFile(const std::string& virt) const = 0;
    virtual bool isDirectory(const std::string& virt) const = 0;

    virtual std::optional<std::string> readFile(const std::string& virt
    ) const = 0;
};

export class DirBackend final : public VFSBackend {
   private:
    std::filesystem::path root;

    std::filesystem::path toReal(const std::string& virt) const;

    bool contained(const std::filesystem::path& real) const;

    std::optional<std::filesystem::path> locate(const std::string& virt) const;

   public:
    // 루트가 폴더가 아니면 std::runtime_error
    explicit DirBackend(const std::filesystem::path& rootDir);

    const std::filesystem::path& rootPath() const { return root; }

    bool contains(const std::string& virt) const override;
    bool exists(const std::string& virt) const override;
    bool isFile(const std::string& virt) const override;
    bool isDirectory(const std::string& virt) const override;
    std::optional<std::string> readFile(const std::string& virt) const override;
};

export class VFS {
   private:
    std::shared_ptr<const VFSBackend> backend;
    std::vector<std::string> cwd;

    std::optional<std::vector<std::string>> normalize(
        std::string_view path
    ) const;

    static std::string join(const std::vector<std::string>& parts);

   public:
    // 폴더 없으면 std::runtime_error
    explicit VFS(const std::filesystem::path& rootDir);

    // nullptr이면 std::invalid_argument
    explicit VFS(std::shared_ptr<const VFSBackend> backend);

    std::string currentPath() const { return join(cwd); }

    const void* backendId() const { return backend.get(); }

    bool moveToParent();

    void moveToRoot() { cwd.clear(); }

    bool moveTo(std::string_view path);

    std::optional<std::string> resolve(std::string_view path) const;

    bool exists(std::string_view path) const;
    bool isFile(std::string_view path) const;
    bool isDirectory(std::string_view path) const;

    std::optional<std::string> readFile(std::string_view path) const;
};

DirBackend::DirBackend(const std::filesystem::path& rootDir) {
    std::error_code ec;
    root = std::filesystem::canonical(rootDir, ec);

    if (ec || !std::filesystem::is_directory(root, ec))
        throw std::runtime_error(
            "vfs root is not a directory: " + rootDir.string()
        );
}

std::filesystem::path DirBackend::toReal(const std::string& virt) const {
    if (virt.size() <= 1)
        return root;
    return root / std::filesystem::path(virt.substr(1));
}

bool DirBackend::contained(const std::filesystem::path& real) const {
    std::error_code ec;

    // 깨진 링크 거부: weakly_canonical이 따라가지 못해 루트 안으로 보임
    std::filesystem::path prefix = root;
    for (const auto& part : real.lexically_relative(root)) {
        prefix /= part;
        if (std::filesystem::symlink_status(prefix, ec).type() ==
                std::filesystem::file_type::symlink &&
            !std::filesystem::exists(prefix, ec))
            return false;
    }

    std::filesystem::path canon = std::filesystem::weakly_canonical(real, ec);
    if (ec)
        return false;

    std::filesystem::path rel = canon.lexically_relative(root);
    if (rel.empty())
        return false;

    return *rel.begin() != "..";
}

std::optional<std::filesystem::path> DirBackend::locate(
    const std::string& virt
) const {
    std::filesystem::path real = toReal(virt);
    if (!contained(real))
        return std::nullopt;
    return real;
}

bool DirBackend::contains(const std::string& virt) const {
    return locate(virt).has_value();
}

bool DirBackend::exists(const std::string& virt) const {
    auto real = locate(virt);
    std::error_code ec;
    return real && std::filesystem::exists(*real, ec);
}

bool DirBackend::isFile(const std::string& virt) const {
    auto real = locate(virt);
    std::error_code ec;
    return real && std::filesystem::is_regular_file(*real, ec);
}

bool DirBackend::isDirectory(const std::string& virt) const {
    auto real = locate(virt);
    std::error_code ec;
    return real && std::filesystem::is_directory(*real, ec);
}

std::optional<std::string> DirBackend::readFile(const std::string& virt) const {
    auto real = locate(virt);
    std::error_code ec;
    if (!real || !std::filesystem::is_regular_file(*real, ec))
        return std::nullopt;

    std::ifstream file(*real, std::ios::binary);
    if (!file.is_open())
        return std::nullopt;

    std::ostringstream ss;
    ss << file.rdbuf();
    return ss.str();
}

VFS::VFS(const std::filesystem::path& rootDir)
    : backend(std::make_shared<DirBackend>(rootDir)) {}

VFS::VFS(std::shared_ptr<const VFSBackend> b) : backend(std::move(b)) {
    if (!backend)
        throw std::invalid_argument("vfs backend is null");
}

std::optional<std::vector<std::string>> VFS::normalize(
    std::string_view path
) const {
    std::vector<std::string> parts;

    if (path.empty() || (path.front() != '/' && path.front() != '\\'))
        parts = cwd;

    std::size_t i = 0;
    while (i <= path.size()) {
        std::size_t j = i;
        while (j < path.size() && path[j] != '/' && path[j] != '\\')
            j++;

        std::string_view comp = path.substr(i, j - i);
        i = j + 1;

        if (comp.empty() || comp == ".")
            continue;

        if (comp == "..") {
            if (parts.empty())
                return std::nullopt;
            parts.pop_back();
            continue;
        }

        // 드라이브 문자, NTFS 스트림, NUL 거부
        if (comp.find(':') != std::string_view::npos ||
            comp.find('\0') != std::string_view::npos)
            return std::nullopt;

        parts.emplace_back(comp);
    }

    return parts;
}

std::string VFS::join(const std::vector<std::string>& parts) {
    if (parts.empty())
        return "/";

    std::string out;
    for (const std::string& p : parts) {
        out += '/';
        out += p;
    }
    return out;
}

bool VFS::moveToParent() {
    if (cwd.empty())
        return false;

    cwd.pop_back();
    return true;
}

bool VFS::moveTo(std::string_view path) {
    auto virt = resolve(path);
    if (!virt || !backend->isDirectory(*virt))
        return false;

    cwd = *normalize(*virt);
    return true;
}

std::optional<std::string> VFS::resolve(std::string_view path) const {
    auto parts = normalize(path);
    if (!parts)
        return std::nullopt;

    std::string virt = join(*parts);
    if (!backend->contains(virt))
        return std::nullopt;

    return virt;
}

bool VFS::exists(std::string_view path) const {
    auto virt = resolve(path);
    return virt && backend->exists(*virt);
}

bool VFS::isFile(std::string_view path) const {
    auto virt = resolve(path);
    return virt && backend->isFile(*virt);
}

bool VFS::isDirectory(std::string_view path) const {
    auto virt = resolve(path);
    return virt && backend->isDirectory(*virt);
}

std::optional<std::string> VFS::readFile(std::string_view path) const {
    auto virt = resolve(path);
    if (!virt)
        return std::nullopt;

    return backend->readFile(*virt);
}
