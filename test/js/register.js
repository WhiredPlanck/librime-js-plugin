// Registers the `rime` specifier for this process. Use it with --import:
//
//     node --import ./test/js/register.js --test test/js
//
// `registerHooks` runs the resolve hook in this thread and is available from
// Node 22.15. Older releases fall back to the asynchronous `register()`, which
// works the same way but prints a deprecation warning.

import { register, registerHooks } from "node:module";

import { resolve } from "./loader.js";

if (typeof registerHooks === "function") {
    registerHooks({ resolve });
} else {
    register("./loader.js", import.meta.url);
}
