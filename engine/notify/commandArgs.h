#pragma once

// .mm도 포함: 모듈 대신 헤더, C++17 범위
#include <string>
#include <vector>

namespace notify {
    inline std::string joinedBody(const std::string& subtitle,
                                  const std::string& body) {
        return subtitle.empty() ? body : subtitle + "\n" + body;
    }

    // 실행 파일 경로를 뺀 osascript 인자
    inline std::vector<std::string> osascriptArgs(const std::string& title,
                                                  const std::string& subtitle,
                                                  const std::string& body) {
        // 문자열은 argv 전용: AppleScript 소스 삽입 금지
        // "--" 필수: "-e" 같은 제목의 옵션 해석 방지
        return {
            "-e", "on run argv",
            "-e",
            "display notification (item 2 of argv) with title (item 1 of argv) "
            "subtitle (item 3 of argv)",
            "-e", "end run",
            "--", title, body, subtitle
        };
    }

    // argv[0] 포함
    inline std::vector<std::string> notifySendArgs(const std::string& title,
                                                   const std::string& subtitle,
                                                   const std::string& body) {
        // "--" 필수: '-'로 시작하는 제목의 옵션 해석 방지
        return {
            "notify-send", "--app-name=vkLuauRunner", "--", title,
            joinedBody(subtitle, body)
        };
    }
}
