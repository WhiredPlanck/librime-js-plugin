// SPDX-License-Identifier: GPL-3.0-only
// Port of rime-ice's reduce_english_filter: some short English readings are
// common words but rare candidates, so they are lowered past the first few
// places. The list and its modes come from the original.

const COMMON = [
    "aid", "aim", "air", "and", "ann", "ant", "any", "bad", "bag", "bail", "bait", "bam",
    "ban", "band", "bang", "bank", "bans", "bar", "bat", "bay", "bend", "benq", "bent", "benz",
    "bib", "bid", "bien", "big", "bin", "bog", "bind", "bit", "biz", "bob", "boc", "bop",
    "bos", "bot", "bow", "box", "boy", "bud", "buf", "bug", "bus", "but", "buy", "cab",
    "cad", "cain", "cam", "can", "cans", "cant", "cap", "car", "cat", "cef", "cen", "cent",
    "chad", "chan", "chap", "char", "chat", "chef", "chen", "cher", "chew", "chic", "chin", "chip",
    "chit", "coup", "cum", "cunt", "cup", "cur", "cut", "dab", "dad", "dag", "dal", "dam",
    "day", "def", "del", "den", "dent", "deny", "der", "dew", "dial", "did", "died", "dies",
    "diet", "dig", "dim", "din", "dip", "dir", "dis", "dit", "diy", "doug", "dub", "dug",
    "dun", "dunn", "don", "end", "err", "fab", "fan", "fans", "faq", "far", "fat", "fend",
    "fax", "fob", "fog", "for", "foul", "four", "fox", "fun", "fur", "gag", "gail", "gain",
    "gal", "gam", "gan", "gang", "gank", "gaol", "gap", "gas", "gay", "ged", "gel", "gem",
    "gen", "ger", "get", "guam", "guid", "gum", "gun", "guns", "gus", "gut", "guy", "had",
    "hail", "hair", "ham", "han", "hand", "hang", "hank", "hans", "has", "hat", "hay", "heil",
    "heir", "hem", "hen", "hep", "her", "hex", "hey", "hour", "hub", "hud", "hug", "huh",
    "hum", "hung", "hunk", "hunt", "hut", "jim", "jug", "junk", "kat", "kent", "key", "lab",
    "lad", "lag", "laid", "lam", "lan", "land", "lang", "laos", "lap", "lat", "law", "lax",
    "lay", "led", "leg", "len", "let", "lex", "liam", "liar", "lib", "lid", "lied", "lien",
    "lies", "ling", "link", "linn", "lip", "lit", "liz", "lob", "log", "lol", "lot", "loud",
    "low", "lug", "lund", "lung", "lux", "mac", "mad", "mag", "maid", "mail", "main", "man",
    "mann", "many", "map", "mar", "mat", "max", "may", "med", "mel", "men", "mend", "mens",
    "ment", "met", "mic", "mid", "mil", "min", "mind", "ming", "mins", "mint", "mit", "mix",
    "mob", "moc", "mod", "mom", "mop", "mos", "mot", "mud", "mug", "mum", "nad", "nail",
    "nan", "nap", "nas", "nat", "nay", "neil", "net", "new", "nib", "nil", "nip", "noun",
    "nous", "nun", "nut", "nvm", "our", "out", "pac", "pad", "paid", "pail", "pain", "pair",
    "pak", "pal", "pam", "pan", "pans", "pant", "pap", "par", "pat", "paw", "pax", "pay",
    "pens", "pic", "pier", "pies", "pig", "pin", "ping", "pink", "pins", "pint", "pit", "pix",
    "pod", "pop", "por", "pos", "pot", "pour", "pow", "pub", "put", "rand", "rang", "rank",
    "rant", "red", "rent", "rep", "res", "ret", "rex", "rib", "rid", "rig", "rim", "rip",
    "rub", "rug", "ruin", "rum", "run", "runc", "runs", "sac", "sad", "said", "sail", "sal",
    "sam", "san", "sand", "sang", "sans", "sap", "sat", "saw", "sax", "say", "sec", "send",
    "sent", "set", "sew", "sex", "sham", "shaw", "shed", "shin", "ship", "shit", "shut", "sig",
    "sim", "sin", "sip", "sir", "sis", "sit", "six", "soul", "soup", "sour", "sub", "suit",
    "sum", "sun", "sung", "suns", "sup", "sur", "sus", "tab", "tad", "tag", "tail", "taj",
    "tan", "tang", "tank", "tap", "tar", "tax", "tec", "ted", "tel", "ten", "ter", "tex",
    "tic", "tied", "tier", "ties", "tim", "tin", "tip", "tit", "tour", "tout", "tum", "wag",
    "wait", "wail", "wan", "wand", "womens", "want", "wap", "war", "was", "wax", "way", "weir",
    "went", "won", "wow", "yan", "yang", "yen", "yep", "yes", "yet", "yin", "your", "yum",
    "zen", "zip", "bach", "bash", "bench", "bush", "cash", "couch", "dash", "dish", "hash", "hush",
    "lash", "loch", "lunch", "lush", "mesh", "much", "nash", "pinch", "pouch", "push", "ranch", "rich",
    "rush", "such", "tech", "touch", "wash", "zach", "eg", "my", "mt", "dj", "as", "js",
    "cs", "ak", "ps", "cd", "cn", "hk", "bt", "pk", "ml",
];

function cleanName(name) {
    return name.replace(/^\*/, "");
}

export function create({ engine, name }) {
    const config = engine.schema.config;
    const section = cleanName(name);
    const index = config.getInt(section + "/idx") ?? 0;
    const custom = new Set(config.get(section + "/words") ?? []);
    const mode = config.getString(section + "/mode") ?? "all";
    let words;
    if (mode === "none") {
        words = new Set();
    } else if (mode === "custom") {
        words = custom;
    } else {
        words = new Set([...COMMON, ...custom]);
    }

    return {
        *filter(translation) {
            const code = engine.context.input;
            if (words.has(code)) {
                const pending = [];
                let seen = 0;
                for (const candidate of translation) {
                    seen += 1;
                    if (candidate.preedit.includes(" ") ||
                        !/[A-Za-z]/.test(candidate.text) ||
                        candidate.type === "user_table") {
                        yield candidate;
                    } else {
                        pending.push(candidate);
                    }
                    if (seen >= index + pending.length - 1) break;
                }
                for (const candidate of pending) yield candidate;
            }
            yield* translation;
        },
    };
}
