// SPDX-License-Identifier: GPL-3.0-only
// A small user-scoped daily counter, following the date-shard layout used by
// rime-snow-pinyin's statistics. One module serves the processor and translator
// roles:
//
//   engine/processors:  - js_processor@input_stats
//   engine/translators: - js_translator@input_stats
//
// Each commit updates one JSON shard under the user-scoped private directory:
//
//   <userDataDir>/js-data/user/input_stats/schemas/<schemaId>/<installation>/<YYYYMMDD>.json
//
// The installation label comes from `<namespace>/installation`, otherwise from
// `getInstallationId()`, otherwise "local". The processor batches all fields of
// a commit into one atomic file write. The translator lists matching day
// shards across installations and sums them: `stats` shows today, `stats/2026`
// or `stats/202607` filters by date prefix, and `stats/all` sums everything
// stored for the current schema.

import { componentData, getInstallationId } from "rime";

function encodeSegment(value) {
    return encodeURIComponent(value).replace(/\./g, "%2E");
}

function dateKey(date = new Date()) {
    const year = String(date.getFullYear()).padStart(4, "0");
    const month = String(date.getMonth() + 1).padStart(2, "0");
    const day = String(date.getDate()).padStart(2, "0");
    return `${year}${month}${day}`;
}

function parseCounts(text) {
    if (!text) return null;
    try {
        const value = JSON.parse(text);
        if (!value || typeof value !== "object" ||
            !Number.isSafeInteger(value.commits) || value.commits < 0 ||
            !Number.isSafeInteger(value.chars) || value.chars < 0) {
            return null;
        }
        return { commits: value.commits, chars: value.chars };
    } catch {
        return null;
    }
}

function nonEmptyLabel(value) {
    if (typeof value !== "string") return null;
    const trimmed = value.trim();
    return trimmed.length > 0 ? trimmed : null;
}

export function create({ engine, kind, namespace }) {
    const context = engine.context;
    const config = engine.schema.config;
    const schemaId = engine.schema.schemaId;
    if (!schemaId) throw new Error("input_stats requires a schema id");
    const data = componentData(engine, { name: "input_stats", scope: "user" });

    if (kind === "processor") {
        const installation =
            nonEmptyLabel(config.getString(`${namespace}/installation`)) ??
            nonEmptyLabel(getInstallationId()) ?? "local";
        const base = `schemas/${encodeSegment(schemaId)}/${encodeSegment(installation)}/`;
        context.on("commit", () => {
            const chars = Array.from(context.getCommitText()).length;
            if (chars === 0) return;
            const file = `${base}${dateKey()}.json`;
            const raw = data.readText(file);
            const counts = parseCounts(raw);
            if (raw !== null && counts === null) {
                console.warn(`input_stats: resetting malformed ${file}`);
            }
            const next = counts ?? { commits: 0, chars: 0 };
            next.commits += 1;
            next.chars += chars;
            data.writeText(file, `${JSON.stringify(next)}\n`);
        });
        return {
            process() {
                return "noop";
            },
        };
    }

    const prefix = nonEmptyLabel(config.getString(`${namespace}/prefix`)) ??
        "stats";
    return {
        *translate(input) {
            let datePrefix;
            if (input === prefix) datePrefix = dateKey();
            else if (input === `${prefix}/all`) datePrefix = "";
            else if (input.startsWith(`${prefix}/`)) {
                datePrefix = input.slice(prefix.length + 1);
                if (!/^\d{4}(\d{2})?(\d{2})?$/.test(datePrefix)) return;
            } else return;

            const base = `schemas/${encodeSegment(schemaId)}/`;
            let commits = 0;
            let chars = 0;
            for (const file of data.list(base)) {
                const relative = file.slice(base.length);
                const slash = relative.indexOf("/");
                if (slash <= 0) continue;
                const basename = relative.slice(slash + 1);
                if (!basename.endsWith(".json")) continue;
                const date = basename.slice(0, -5);
                if (!/^\d{8}$/.test(date) || !date.startsWith(datePrefix)) continue;
                const counts = parseCounts(data.readText(file));
                if (!counts) continue;
                commits += counts.commits;
                chars += counts.chars;
            }
            if (commits === 0) return;
            yield {
                text: `统计：${commits} 条，${chars} 字`,
                type: "input_stats",
                comment: datePrefix || "全部",
            };
        },
    };
}
