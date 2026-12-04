export module luau:object.base;

import std;

namespace luau::object {
    // 클래스 이름과 IsA. 이름과 상속 이름 배열은 프로그램 끝까지 살아야 함
    export class Base {
       private:
        const char* name;
        std::span<const char* const> bases;

       public:
        Base(const char* className, std::span<const char* const> bases)
            : name(className),
              bases(bases) {}

        Base(const Base&) = delete;
        Base& operator=(const Base&) = delete;

        std::string_view className() const { return name; }

        bool isA(std::string_view other) const {
            return other == name ||
                   std::ranges::contains(bases, other, [](const char* b) {
                       return std::string_view(b);
                   });
        }
    };
}
