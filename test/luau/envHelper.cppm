export module luauHelper;
import luau;
import std;

export namespace luauHelper {
    luau::Environment getEnv() {
        static luau::State state = [] {
            luau::State s;
            luau::sandbox(s);
            return s;
        }();

        auto env = luau::Environment(state);
        luau::sandbox(env);

        return env;
    }

    void registerAll(const luau::Environment& env) {
        luau::global::registerDefaultFunctions(*env);
        luau::library::registerDefaultLibraries(*env);
        luau::object::registerDefaultObjects(*env);
    }
}
