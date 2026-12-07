#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 x3ro
# SPDX-License-Identifier: GPL-3.0-or-later
# Runs the dev build from build/ next to an installed X3RO Deck without either
# seeing the other: private sockets, tmux server, session daemon, config.json
# and QSettings, all under one state folder that survives between runs.
#
#   scripts/dev-run.sh [--fresh] [--copy-config] [--] [app args...]
#   eval "$(scripts/dev-run.sh --env)"    # same environment in this shell,
#                                          # e.g. for ./build/x3ro-deck-hook
#   scripts/dev-run.sh --stop             # stop the private tmux server
#
#   --fresh        stop the private sessions and delete the state folder first
#   --copy-config  start from the installed app's config.json (with
#                  autostartAgents off), replacing the dev one
#
# X3RO_DECK_DEV_HOME moves the state folder (default ~/.cache/x3ro-deck-dev);
# keep it short, socket paths over 103 bytes fail to bind.
# X3RO_DECK_DEV_BIN picks another binary.
#
# XDG_RUNTIME_DIR is left alone: it also holds the Wayland and portal sockets.
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
state=${X3RO_DECK_DEV_HOME:-$HOME/.cache/x3ro-deck-dev}
run=$state/run
config=$state/config

case "$(uname -s)" in
Darwin)
    bin=${X3RO_DECK_DEV_BIN:-$root/build/x3ro-deck.app/Contents/MacOS/x3ro-deck}
    realConfig=$HOME/Library/Preferences/x3ro-deck/config.json
    ;;
*)
    bin=${X3RO_DECK_DEV_BIN:-$root/build/x3ro-deck}
    realConfig=${XDG_CONFIG_HOME:-$HOME/.config}/x3ro-deck/config.json
    ;;
esac

environment() {
    cat <<EOF
export X3RO_DECK_SOCKET='$run/x3ro-deck.sock'
export X3RO_DECK_INSTANCE_SOCKET='$run/x3ro-deck-instance.sock'
export X3RO_DECK_SESSIOND_SOCKET='$run/x3ro-deck-sessiond.sock'
export TMUX_TMPDIR='$run'
export X3RO_DECK_CONFIG_DIR='$config'
EOF
}

# Only ever the private server: TMUX_TMPDIR points into the state folder.
stop() {
    if [[ -d $run ]]; then
        TMUX_TMPDIR=$run tmux -L x3ro-deck kill-server 2>/dev/null || true
        # The session daemon exits once its socket file is gone.
        rm -f "$run/x3ro-deck-sessiond.sock"
    fi
}

fresh=0
copy=0
while (($#)); do
    case $1 in
    --env)
        environment
        exit 0
        ;;
    --stop)
        stop
        exit 0
        ;;
    --fresh) fresh=1 ;;
    --copy-config) copy=1 ;;
    --)
        shift
        break
        ;;
    *) break ;;
    esac
    shift
done

if ((fresh)); then
    stop
    rm -rf "$state"
fi

mkdir -p "$run" "$config"
chmod 700 "$state" "$run"

if ((copy)); then
    [[ -f $realConfig ]] || {
        echo "dev-run: no config at $realConfig" >&2
        exit 1
    }
    python3 -I - "$realConfig" "$config/config.json" <<'EOF'
import json, sys
with open(sys.argv[1]) as f:
    cfg = json.load(f)
cfg["autostartAgents"] = False
with open(sys.argv[2], "w") as f:
    json.dump(cfg, f, indent=4)
    f.write("\n")
EOF
elif [[ ! -f $config/config.json ]]; then
    # Agents started here would be second agents in your real checkouts.
    printf '{"autostartAgents": false}\n' >"$config/config.json"
fi

[[ -x $bin ]] || {
    echo "dev-run: $bin is missing; build first (cmake --build --preset <os>)" >&2
    exit 1
}

eval "$(environment)"
echo "dev-run: state in $state (hook socket $X3RO_DECK_SOCKET)" >&2
exec "$bin" "$@"
