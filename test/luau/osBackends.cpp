import luau;
import luauFsImpl;
import luauProcessImpl;

namespace {
    // 정적 초기화: 첫 테스트의 State보다 먼저
    LuauFsImpl fsImpl;
    LuauProcessImpl processImpl;
    const bool installed = (luau::library::setFsBackend(&fsImpl),
                            luau::library::setProcessBackend(&processImpl),
                            true);
}
