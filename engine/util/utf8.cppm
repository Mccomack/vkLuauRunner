export module utf8;
import std;

export namespace utf8 {
    std::u32string decode(std::string_view str);
    std::string index(std::string_view str, std::size_t& i);
    // 잘못된 바이트가 없으면 true
    bool valid(std::string_view str);
}

namespace {
    constexpr char32_t REPLACEMENT = U'\uFFFD';

    char32_t decodeNext(std::string_view str, std::size_t& i) {
        auto c = static_cast<unsigned char>(str[i++]);

        if (c < 0x80)
            return c;

        int needed;
        char32_t cp;
        unsigned char lower = 0x80;
        unsigned char upper = 0xBF;

        if (c >= 0xC2 && c <= 0xDF) {
            needed = 1;
            cp = c & 0x1F;
        } else if (c >= 0xE0 && c <= 0xEF) {
            if (c == 0xE0)
                lower = 0xA0;
            if (c == 0xED)
                upper = 0x9F;
            needed = 2;
            cp = c & 0x0F;
        } else if (c >= 0xF0 && c <= 0xF4) {
            if (c == 0xF0)
                lower = 0x90;
            if (c == 0xF4)
                upper = 0x8F;
            needed = 3;
            cp = c & 0x07;
        } else {
            return REPLACEMENT;
        }

        // 범위 밖 바이트는 소비하지 않음: 다음 문자의 시작
        for (; needed > 0; needed--) {
            if (i >= str.size())
                return REPLACEMENT;

            auto cc = static_cast<unsigned char>(str[i]);
            if (cc < lower || cc > upper)
                return REPLACEMENT;

            lower = 0x80;
            upper = 0xBF;
            cp = (cp << 6) | (cc & 0x3F);
            i++;
        }

        return cp;
    }
}

std::u32string utf8::decode(std::string_view str) {
    std::u32string out;
    out.reserve(str.size());

    for (std::size_t i = 0; i < str.size();)
        out.push_back(decodeNext(str, i));

    return out;
}

std::string utf8::index(std::string_view str, std::size_t& i) {
    std::size_t start = i;

    if (decodeNext(str, i) == REPLACEMENT)
        return "\xEF\xBF\xBD";

    return std::string(str.substr(start, i - start));
}

bool utf8::valid(std::string_view str) {
    for (std::size_t i = 0; i < str.size();) {
        std::size_t start = i;
        if (decodeNext(str, i) == REPLACEMENT &&
            str.substr(start, i - start) != "\xEF\xBF\xBD")
            return false;
    }
    return true;
}
