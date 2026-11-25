module;

export module vfs;

import std;

export class VFS {
   public:
    struct Resolved {
        std::string virt;           // 정규화된 가상 경로. 예: "/asset/script/main.luau"
        std::filesystem::path real;  // 실제 경로
    };

   private:
    std::filesystem::path root;
    std::vector<std::string> cwd;

    std::optional<std::vector<std::string>> normalize(
        std::string_view path
    ) const;

    bool contained(const std::filesystem::path& real) const;

    static std::string join(const std::vector<std::string>& parts);

   public:
    explicit VFS(const std::filesystem::path& rootDir);

    const std::filesystem::path& rootPath() const { return root; }

    std::string currentPath() const { return join(cwd); }

    bool moveToParent();

    void moveToRoot() { cwd.clear(); }

    bool moveTo(std::string_view path);

    // 가상 경로를 실제 경로로 바꾼다. 루트 밖이면 nullopt.
    // 파일이 없어도 루트 안이면 성공한다
    std::optional<Resolved> resolve(std::string_view path) const;

    bool exists(std::string_view path) const;
    bool isFile(std::string_view path) const;
    bool isDirectory(std::string_view path) const;

    std::optional<std::string> readFile(std::string_view path) const;
};

VFS::VFS(const std::filesystem::path& rootDir) {
    std::error_code ec;
    root = std::filesystem::canonical(rootDir, ec);

    if (ec || !std::filesystem::is_directory(root, ec))
        throw std::runtime_error(
            "vfs root is not a directory: " + rootDir.string()
        );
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

bool VFS::contained(const std::filesystem::path& real) const {
    std::error_code ec;
    std::filesystem::path canon = std::filesystem::weakly_canonical(real, ec);
    if (ec)
        return false;

    std::filesystem::path rel = canon.lexically_relative(root);
    if (rel.empty())
        return false;

    return *rel.begin() != "..";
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
    auto resolved = resolve(path);
    if (!resolved)
        return false;

    std::error_code ec;
    if (!std::filesystem::is_directory(resolved->real, ec))
        return false;

    cwd = *normalize(resolved->virt);
    return true;
}

std::optional<VFS::Resolved> VFS::resolve(std::string_view path) const {
    auto parts = normalize(path);
    if (!parts)
        return std::nullopt;

    std::filesystem::path real = root;
    for (const std::string& p : *parts)
        real /= p;

    if (!contained(real))
        return std::nullopt;

    return Resolved{join(*parts), std::move(real)};
}

bool VFS::exists(std::string_view path) const {
    auto r = resolve(path);
    std::error_code ec;
    return r && std::filesystem::exists(r->real, ec);
}

bool VFS::isFile(std::string_view path) const {
    auto r = resolve(path);
    std::error_code ec;
    return r && std::filesystem::is_regular_file(r->real, ec);
}

bool VFS::isDirectory(std::string_view path) const {
    auto r = resolve(path);
    std::error_code ec;
    return r && std::filesystem::is_directory(r->real, ec);
}

std::optional<std::string> VFS::readFile(std::string_view path) const {
    if (!isFile(path))
        return std::nullopt;

    auto r = resolve(path);

    std::ifstream file(r->real, std::ios::binary);
    if (!file.is_open())
        return std::nullopt;

    std::ostringstream ss;
    ss << file.rdbuf();
    return ss.str();
}
