import { clockTime } from "./utils/date.js";

export function create() {
    return {
        *translate(input) {
            if (input !== "time") return;
            yield { text: clockTime() };
        },
    };
}
