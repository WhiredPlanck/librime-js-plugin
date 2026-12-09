#!/usr/bin/env bash
#
# Smoke test through rime's own C API console: deploy a schema, load the plugin
# from rime-plugins/, drive a real session, and check what gets committed.
#
# Usage: test/console-smoke.sh [build-dir]
#
# The build must have ENABLE_EXTERNAL_PLUGINS=ON and rime_api_console. This is
# the path the plugin package uses; the gear tests call the classes directly.

set -euo pipefail

here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo="$(cd "$here/.." && pwd)"

if [[ $# -gt 0 ]]; then
    build="$1"
elif [[ -n "${RIME_BUILD_DIR:-}" ]]; then
    build="$RIME_BUILD_DIR"
elif [[ -x "$PWD/build/bin/rime_api_console" ]]; then
    build="$PWD/build"
elif [[ -x "$repo/../../build/bin/rime_api_console" ]]; then
    build="$repo/../../build"
else
    build="$repo/build"
fi

console="$build/bin/rime_api_console"
plugin_dir="$build/lib/rime-plugins"
[[ -d "$plugin_dir" ]] || plugin_dir="$build/bin/rime-plugins"

if [[ ! -x "$console" ]]; then
    echo "console-smoke: no rime_api_console at $console" >&2
    echo "configure a build with -DENABLE_EXTERNAL_PLUGINS=ON" >&2
    exit 1
fi
if [[ -f "$build/CMakeCache.txt" ]] &&
    ! grep -Eq '^ENABLE_EXTERNAL_PLUGINS:BOOL=ON$' "$build/CMakeCache.txt"; then
    echo "console-smoke: $build does not load external plugins" >&2
    echo "configure a build with -DENABLE_EXTERNAL_PLUGINS=ON" >&2
    exit 1
fi
plugin=""
for candidate in "$plugin_dir/librime-js.so" "$plugin_dir/librime-js.dylib" \
    "$plugin_dir/librime-js.dll"; do
    if [[ -f "$candidate" ]]; then
        plugin="$candidate"
        break
    fi
done
if [[ -z "$plugin" ]]; then
    echo "console-smoke: no librime-js plugin in $plugin_dir" >&2
    echo "configure a build with -DENABLE_EXTERNAL_PLUGINS=ON" >&2
    exit 1
fi

tmp="$(mktemp -d "${TMPDIR:-/tmp}/rime-js-console-smoke.XXXXXX")"
trap 'rm -rf "$tmp"' EXIT
home="$tmp/home"
mkdir -p "$home"

write_defaults() {
    local dir="$1"
    cat > "$dir/default.yaml" <<'YAML'
config_version: "1"
schema_list:
  - schema: smoke
YAML
}

new_case() {
    local name="$1"
    local dir="$tmp/$name"
    mkdir -p "$dir/js/utils"
    write_defaults "$dir"
    printf '%s\n' "$dir"
}

copy_sample() {
    local dir="$1"
    shift
    local file
    for file in "$@"; do
        mkdir -p "$dir/js/$(dirname "$file")"
        cp "$repo/sample/js/$file" "$dir/js/$file"
    done
}

run_case() {
    local dir="$1"
    local input="$2"
    printf '%s' "$input" > "$dir/input"
    (cd "$dir" && HOME="$home" \
        XDG_CONFIG_HOME="$home/.config" \
        XDG_DATA_HOME="$home/.local/share" \
        "$console" < input > console.out 2> console.err)
}

assert_contains() {
    local name="$1"
    local file="$2"
    local text="$3"
    local what="$4"
    if ! grep -Fq -- "$text" "$file"; then
        echo "console-smoke: $name: expected $what" >&2
        echo "  missing: $text" >&2
        sed -n '1,160p' "$file" >&2
        exit 1
    fi
}

assert_matches() {
    local name="$1"
    local file="$2"
    local pattern="$3"
    local what="$4"
    if ! grep -Eq -- "$pattern" "$file"; then
        echo "console-smoke: $name: expected $what" >&2
        sed -n '1,160p' "$file" >&2
        exit 1
    fi
}

today="$(date +%Y-%m-%d)"

# Translator, filter and processor in one schema.
dir="$(new_case translator_filter_processor)"
copy_sample "$dir" date_translator.js drop_short_filter.js f4_processor.js \
    utils/date.js
cat > "$dir/smoke.schema.yaml" <<'YAML'
schema:
  schema_id: smoke
  name: JS smoke
  version: "1"
engine:
  processors:
    - speller
    - js_processor@f4_processor
    - selector
    - navigator
    - express_editor
  segmentors:
    - abc_segmentor
    - fallback_segmentor
  translators:
    - js_translator@date_translator
  filters:
    - js_filter@drop_short_filter
    - uniquifier
YAML
run_case "$dir" $'date\n{F4}\n{space}\nexit\n'
assert_contains translator_filter_processor "$dir/console.out" \
    "commit: $today" "the date translator to commit the ISO date"
assert_contains translator_filter_processor "$dir/console.out" "筛" \
    "drop_short_filter to mark its candidates"
assert_contains translator_filter_processor "$dir/console.out" \
    "[option] simplified" "f4_processor to toggle its option"

# The key binder reads a config map, parses keys, and sends a sequence back.
dir="$(new_case key_binder)"
copy_sample "$dir" date_translator.js key_binder.js utils/date.js
cat > "$dir/smoke.schema.yaml" <<'YAML'
schema:
  schema_id: smoke
  name: JS smoke
  version: "1"
engine:
  processors:
    - speller
    - js_processor@key_binder
    - selector
    - navigator
    - express_editor
  segmentors:
    - abc_segmentor
    - fallback_segmentor
  translators:
    - js_translator@date_translator
  filters:
    - uniquifier
key_binder:
  tags: [abc]
  bindings:
    - { accept: "Control+p", send_sequence: "{Down}" }
YAML
run_case "$dir" $'date\n{Control+p}\n{space}\nexit\n'
assert_matches key_binder "$dir/console.out" \
    'commit: [0-9]{4}年[0-9]{1,2}月[0-9]{1,2}日' \
    "the binding to move to and commit the second candidate"

# A segmentor tags a literal date; a translator only acts on that tag.
dir="$(new_case segmentor)"
copy_sample "$dir" date_segmentor.js
cat > "$dir/js/smoke_tag_translator.js" <<'JS'
export function create() {
    return {
        *translate(input, segment) {
            if (!segment.hasTag("date")) return;
            yield { text: "date:" + input };
        },
    };
}
JS
cat > "$dir/smoke.schema.yaml" <<'YAML'
schema:
  schema_id: smoke
  name: JS smoke
  version: "1"
engine:
  processors:
    - speller
    - selector
    - navigator
    - express_editor
  segmentors:
    - js_segmentor@date_segmentor
    - abc_segmentor
    - fallback_segmentor
  translators:
    - js_translator@smoke_tag_translator
  filters:
    - uniquifier
speller:
  alphabet: "abcdefghijklmnopqrstuvwxyz0123456789-"
YAML
run_case "$dir" $'2026-12-09\n{space}\nexit\n'
assert_contains segmentor "$dir/console.out" "commit: date:2026-12-09" \
    "the segmentor's date tag to reach the translator"

echo "console-smoke: ok"