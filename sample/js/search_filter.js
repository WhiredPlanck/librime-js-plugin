// Prototype of rime-frost's search.filter without a host LevelDb: the table is
// a tab-separated "text<TAB>code" file read with `std.loadFile`, then kept as
// a Map for exact lookup and a sorted key array for prefix search.
//
// The filter reads the code after the backtick, moves the candidates whose text
// is in the matches to the front, and leaves the rest in order. The qjs
// component's selection bookkeeping is left out: the question here is what the
// table costs, not how a schema keeps its conductor.
//
// The table path comes from `search_filter/table`; the default is
// `<user data>/js/data/radical.tsv`.

import * as std from "std";
import { userDataDir } from "rime";

function loadTable(path) {
    const text = std.loadFile(path);
    if (text === null) throw new Error("search_filter: cannot read " + path);

    const codes = new Map();
    for (const line of text.split("\n")) {
        if (!line || (line.startsWith("#") && !line.includes("\t"))) continue;
        const tab = line.indexOf("\t");
        if (tab <= 0) continue;
        const word = line.slice(0, tab);
        const code = line.slice(tab + 1).trim();
        if (!word || !code) continue;

        let words = codes.get(code);
        if (words === undefined) codes.set(code, (words = []));
        words.push(word);
    }
    return { codes, keys: Array.from(codes.keys()).sort() };
}

function prefixSearch(table, prefix, limit = 100) {
    let low = 0;
    let high = table.keys.length;
    while (low < high) {
        const middle = (low + high) >> 1;
        if (table.keys[middle] < prefix) {
            low = middle + 1;
        } else {
            high = middle;
        }
    }

    const words = [];
    for (let at = low; at < table.keys.length; at += 1) {
        const key = table.keys[at];
        if (!key.startsWith(prefix)) break;
        for (const word of table.codes.get(key)) {
            words.push(word);
            if (words.length >= limit) return words;
        }
    }
    return words;
}

export function create({ engine, name }) {
    const { context, schema } = engine;
    const path = schema.config.getString(name + "/table") ??
        userDataDir + "/js/data/radical.tsv";
    const table = loadTable(path);

    return {
        *filter(translation) {
            const input = context.input;
            const at = input.indexOf("`");
            if (at < 1 || at === input.length - 1) {
                yield* translation;
                return;
            }

            const words = prefixSearch(table, input.slice(at + 1));
            if (words.length === 0) {
                yield* translation;
                return;
            }

            const wanted = new Set(words);
            const matched = [];
            const others = [];
            let seen = 0;
            for (const candidate of translation) {
                if (seen >= 500) {
                    others.push(candidate);
                    break;
                }
                seen += 1;
                (wanted.has(candidate.text) ? matched : others).push(candidate);
            }

            yield* matched;
            yield* others;
            // Continue after the candidates read above.
            yield* translation;
        },
    };
}