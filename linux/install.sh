#!/usr/bin/env bash
# install.sh: installs Platemaker from the unpacked archive, for this user or into another prefix.
#
#   ./install.sh               into ~/.local, no administrator needed
#   ./install.sh /some/prefix  into another prefix (for /usr/local, run it with sudo)
#
# It first asks the system whether every library Platemaker takes from it is there. If not, it says how to install
# them and stops; it installs none itself. Platemaker also runs from the unpacked folder: bin/Platemaker.
set -euo pipefail

here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
prefix="${1:-$HOME/.local}"

# ── The system's libraries ──────────────────────────────────────────────────────
# The GTK plugin is left out: Qt loads it only on a desktop that has GTK.
answer="$(find "$here/bin/Platemaker" "$here/plugins" -type f ! -name 'libqgtk3.so' ! -path '*/credits/*' -print0 \
          | LD_LIBRARY_PATH="$here/lib" xargs -0 -n1 ldd 2>&1 || true)"

if grep -q "version .* not found" <<< "$answer"; then
    echo "This system is older than the one Platemaker was built on, and cannot run it:"
    grep -o "version .* not found" <<< "$answer" | sort -u | sed 's/^/  /'
    exit 1
fi

mapfile -t missing < <(awk '/=> not found/ {print $1}' <<< "$answer" | sort -u)
if [ "${#missing[@]}" -gt 0 ]; then
    echo "Platemaker needs libraries this system does not have:"
    printf '  %s\n' "${missing[@]}"
    echo "Install them, then run this script again:"
    if command -v apt-get > /dev/null; then
        packages="$(for name in "${missing[@]}"; do awk -v name="$name" '$1 == name {print $2}' "$here/share/system-packages.txt"; done | sort -u)"
        echo "  sudo apt install" $packages
    elif command -v dnf > /dev/null; then
        echo "  sudo dnf install$(printf " '%s()(64bit)'" "${missing[@]}")"
    elif command -v zypper > /dev/null; then
        echo "  sudo zypper install$(printf " '%s()(64bit)'" "${missing[@]}")"
    elif command -v pacman > /dev/null; then
        echo "  the packages that this names: pacman -F ${missing[*]}"
    else
        echo "  with your distribution's package manager"
    fi
    exit 1
fi

# ── The files ───────────────────────────────────────────────────────────────────
if ! mkdir -p "$prefix" 2> /dev/null || [ ! -w "$prefix" ]; then
    echo "$prefix is not writable: run this with sudo, or without a prefix to install for yourself only."
    exit 1
fi
prefix="$(cd "$prefix" && pwd)"
program="$prefix/lib/platemaker"
if [ -e "$program" ]; then
    # An earlier version goes, so that none of its files is left among the new ones; anything else is not ours.
    [ -x "$program/bin/Platemaker" ] || { echo "$program exists and is not Platemaker: nothing changed."; exit 1; }
    [ "$program" != "$here" ] || { echo "This is the installed copy itself: run the script of the unpacked archive."; exit 1; }
    rm -rf "$program"
fi

entry="$prefix/share/applications/platemaker.desktop"
icon="$prefix/share/icons/hicolor/256x256/apps/platemaker.png"
mkdir -p "$program" "$prefix/bin" "$(dirname "$entry")" "$(dirname "$icon")"
cp -a "$here/bin" "$here/lib" "$here/plugins" "$here/translations" "$program/"
ln -sfn "$program/bin/Platemaker" "$prefix/bin/platemaker"
cp "$here/share/platemaker.png" "$icon"
# The full path: a desktop session does not always have ~/.local/bin in its PATH.
sed '/^Exec=/d' "$here/share/platemaker.desktop" > "$entry"
echo "Exec=\"$program/bin/Platemaker\"" >> "$entry"
update-desktop-database "$prefix/share/applications" 2> /dev/null || true

echo "Platemaker is installed in $program and in the applications menu."
echo "To remove it, delete:"
printf '  %s\n' "$program" "$prefix/bin/platemaker" "$entry" "$icon"
