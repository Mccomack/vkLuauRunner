import luau;

// windows.h와 import std 충돌 회피용 직접 선언
extern "C" __declspec(dllimport) unsigned long __stdcall GetCurrentProcessId();

namespace {
    // 정적 초기화: main 전에 끝나서 첫 State보다 먼저
    const bool registered =
        (luau::library::setProcessId(GetCurrentProcessId()), true);
}
