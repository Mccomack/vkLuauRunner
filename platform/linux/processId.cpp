#include <unistd.h>
import luau;

namespace {
    // 정적 초기화: main 전에 끝나서 첫 State보다 먼저
    const bool registered = (luau::library::setProcessId(getpid()), true);
}
