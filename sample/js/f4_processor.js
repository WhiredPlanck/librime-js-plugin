// F4 toggles simplified Chinese, the same trick many rime.lua setups use.

export function create(env) {
    return {
        process(key) {
            if (key.repr !== "F4") return "noop";
            const simplified = !env.context.getOption("simplified");
            env.context.setOption("simplified", simplified);
            return "accepted";
        },
    };
}
