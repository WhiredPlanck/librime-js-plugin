// Maps the `rime` specifier to the JavaScript test host.
//
// Register it before the test runner loads a component:
//
//     node --import ./test/js/register.js --test test/js
//
// The host is a test double (see rime.js); it is never loaded inside librime.

/** @type {import("node:module").ResolveHook} */
export function resolve(specifier, context, nextResolve) {
    if (specifier === "rime") {
        return { url: new URL("./rime.js", import.meta.url).href, shortCircuit: true };
    }
    return nextResolve(specifier, context);
}
