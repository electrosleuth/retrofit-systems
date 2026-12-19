#!/usr/bin/env bash
#
# Color cheat sheet for elog: prints each elog::ansi name and its escape code in that color,
# plain (as used for task names) and inverted (as used for tag boxes).
#
# The list is read from elog.h, so it stays in sync with the code.
#
# Usage: ./colors.sh

header="$(dirname "$0")/include/elog/elog.h"

# Matches lines like:  inline constexpr std::string_view bright_cyan = "\x1b[96m";
# and extracts "bright_cyan 96"
extract_colors() {
    sed -nE 's/.*std::string_view ([a-z_]+) *= *"\\x1b\[([0-9;]+)m".*/\1 \2/p' "$header"
}

reset=$'\e[0m'

extract_colors | while read -r name code; do
    color=$'\e['"${code}m"
    inverted=$'\e['"${code};7m"
    escape_text="\\x1b[${code}m"

    printf '%s%-15s %-10s%s   %s %-15s %s\n' \
        "$color" "$name" "$escape_text" "$reset" \
        "$inverted" "$name" "$reset"
done
