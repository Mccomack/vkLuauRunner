module;
#include <SDL3/SDL.h>

export module globalshortcut;
import menumodel;

import std;

export namespace globalshortcut {
    // 눌림을 SDL 이벤트 루프로 보내는 사용자 이벤트. user.code는 등록 id
    Uint32 eventType();

    // 어느 스레드에서든 호출 가능
    void postTrigger(int id);

    // CmdOrCtrl을 해석한 뒤의 조합
    struct Accelerator {
        bool ctrl = false;
        bool shift = false;
        bool alt = false;
        // macOS의 Command, Windows의 Win 키
        bool meta = false;
        // menu::parseShortcut의 키 이름: 소문자 한 글자, F1..F12, Enter 등
        std::string key;

        bool operator==(const Accelerator&) const = default;
    };

    // 형식 오류, 수정자 중복, F 키가 아닌데 수정자가 없으면 nullopt.
    // 수정자 없는 일반 키를 막는 이유: 시스템 전체의 타이핑을 가로챔
    std::optional<Accelerator> parse(std::string_view text, bool primaryIsMeta);

    // 같은 조합이면 같은 문자열. 예: "Ctrl+Shift+k"
    std::string canonical(const Accelerator& acc);

    // 시스템 전역 단축키. 메인 스레드에서만 호출. OS별 구현은 platform/
    class Backend {
       public:
        virtual ~Backend() = default;

        virtual bool supported() const = 0;

        // 눌리면 postTrigger(id). 다른 앱이 쓰는 중이거나 모르는 키면 false
        virtual bool registerKey(int id, const Accelerator& acc) = 0;
        virtual void unregister(int id) = 0;
    };

    class NullBackend : public Backend {
       public:
        bool supported() const override { return false; }
        bool registerKey(int, const Accelerator&) override { return false; }
        void unregister(int) override {}
    };

    // 문자열 단위 등록 관리. 소멸 때 모두 해제. 메인 스레드 전용
    class Registry {
       public:
        static constexpr std::size_t kMaxShortcuts = 32;

        Registry(Backend& backend, bool primaryIsMeta);
        ~Registry();

        Registry(const Registry&) = delete;
        Registry& operator=(const Registry&) = delete;

        // 형식 오류는 std::invalid_argument, 개수 초과는 std::length_error.
        // 이미 등록됐거나 OS가 거부하면 false
        bool add(std::string_view text);
        // 형식 오류는 std::invalid_argument. 등록돼 있지 않으면 false
        bool remove(std::string_view text);
        bool contains(std::string_view text) const;
        void clear();

        std::size_t size() const { return entries.size(); }

        // 처음 등록할 때 쓴 문자열. 해제된 id는 nullopt
        std::optional<std::string> textFor(int id) const;

       private:
        struct Entry {
            int id = 0;
            std::string text;
        };

        std::string keyOf(std::string_view text) const;

        Backend& backend;
        bool primaryIsMeta;
        int nextId = 1;
        std::map<std::string, Entry, std::less<>> entries;
    };
}

Uint32 globalshortcut::eventType() {
    static const Uint32 type = SDL_RegisterEvents(1);
    return type;
}

void globalshortcut::postTrigger(int id) {
    SDL_Event e{};
    e.type = eventType();
    e.user.code = id;
    SDL_PushEvent(&e);
}

std::optional<globalshortcut::Accelerator> globalshortcut::parse(
    std::string_view text,
    bool primaryIsMeta
) {
    std::optional<menu::Shortcut> s = menu::parseShortcut(text);
    if (!s)
        return std::nullopt;

    Accelerator acc;
    acc.ctrl = s->ctrl;
    acc.shift = s->shift;
    acc.alt = s->alt;
    acc.meta = s->meta;
    acc.key = s->key;

    if (s->primary) {
        bool& target = primaryIsMeta ? acc.meta : acc.ctrl;
        if (target)
            return std::nullopt;
        target = true;
    }

    bool functionKey = acc.key.size() >= 2 && acc.key[0] == 'F';
    if (!functionKey && !(acc.ctrl || acc.shift || acc.alt || acc.meta))
        return std::nullopt;
    // Shift만으로는 대문자 입력을 가로챔
    if (!functionKey && acc.shift && !(acc.ctrl || acc.alt || acc.meta))
        return std::nullopt;

    return acc;
}

std::string globalshortcut::canonical(const Accelerator& acc) {
    std::string out;
    if (acc.ctrl)
        out += "Ctrl+";
    if (acc.alt)
        out += "Alt+";
    if (acc.shift)
        out += "Shift+";
    if (acc.meta)
        out += "Meta+";
    return out + acc.key;
}

globalshortcut::Registry::Registry(Backend& backend, bool primaryIsMeta)
    : backend(backend),
      primaryIsMeta(primaryIsMeta) {}

globalshortcut::Registry::~Registry() {
    clear();
}

std::string globalshortcut::Registry::keyOf(std::string_view text) const {
    std::optional<Accelerator> acc = parse(text, primaryIsMeta);
    if (!acc)
        throw std::invalid_argument(
            std::format("invalid accelerator '{}'", text)
        );
    return canonical(*acc);
}

bool globalshortcut::Registry::add(std::string_view text) {
    std::string key = keyOf(text);
    if (entries.contains(key))
        return false;
    if (entries.size() >= kMaxShortcuts)
        throw std::length_error(std::format(
            "too many global shortcuts (max {})", kMaxShortcuts
        ));

    int id = nextId++;
    if (!backend.registerKey(id, *parse(text, primaryIsMeta)))
        return false;

    entries.emplace(std::move(key), Entry{id, std::string(text)});
    return true;
}

bool globalshortcut::Registry::remove(std::string_view text) {
    auto it = entries.find(keyOf(text));
    if (it == entries.end())
        return false;

    backend.unregister(it->second.id);
    entries.erase(it);
    return true;
}

bool globalshortcut::Registry::contains(std::string_view text) const {
    return entries.contains(keyOf(text));
}

void globalshortcut::Registry::clear() {
    for (auto& [key, entry] : entries)
        backend.unregister(entry.id);
    entries.clear();
}

std::optional<std::string> globalshortcut::Registry::textFor(int id) const {
    for (const auto& [key, entry] : entries)
        if (entry.id == id)
            return entry.text;
    return std::nullopt;
}
