#!/bin/bash

set -euo pipefail

INSTALLER_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
GAME_SELECTION="${ESCHALON_GAME:-}"
SUMMARY=""
BACKUP_DIR=""

show_dialog() {
  local message="$1"
  if [[ "${ESCHALON_INSTALLER_NO_UI:-0}" == "1" ]]; then
    printf '%s\n' "$message"
  else
    /usr/bin/osascript - "$message" <<'APPLESCRIPT'
on run argv
  display dialog (item 1 of argv) buttons {"OK"} default button "OK"
end run
APPLESCRIPT
  fi
}

fail() {
  show_dialog "Eschalon installer: $1" >&2
  exit 1
}

choose() {
  local title="$1"
  local prompt="$2"
  shift 2

  /usr/bin/osascript - "$title" "$prompt" "$@" <<'APPLESCRIPT'
on run argv
  set options to {}
  repeat with index from 3 to count of argv
    set end of options to item index of argv
  end repeat
  set picked to choose from list options with title (item 1 of argv) with prompt (item 2 of argv)
  if picked is false then error number -128
  return item 1 of picked
end run
APPLESCRIPT
}

locate_wine() {
  if [[ -z "${CX_WINE:-}" ]]; then
    CX_WINE="/Applications/CrossOver.app/Contents/SharedSupport/CrossOver/bin/wine"
  fi

  if [[ ! -x "$CX_WINE" ]]; then
    local app
    app=$(/usr/bin/osascript -e 'POSIX path of (choose application with prompt "Select CrossOver.app")')
    CX_WINE="${app%/}/Contents/SharedSupport/CrossOver/bin/wine"
  fi

  [[ -x "$CX_WINE" ]] || fail "CrossOver's wine executable was not found."
  export CX_WINE
}

select_bottle() {
  if [[ -n "${CX_BOTTLE:-}" && -f "$CX_BOTTLE/cxbottle.conf" ]]; then
    export CX_BOTTLE
    return
  fi

  local root="$HOME/Library/Application Support/CrossOver/Bottles"
  local candidates=()
  local candidate

  for candidate in "$root"/*; do
    if [[ -d "$candidate" && -f "$candidate/cxbottle.conf" ]]; then
      candidates+=("$candidate")
    fi
  done

  if [[ ${#candidates[@]} -eq 0 ]]; then
    CX_BOTTLE=$(/usr/bin/osascript -e 'POSIX path of (choose folder with prompt "Select the CrossOver bottle folder")')
    CX_BOTTLE="${CX_BOTTLE%/}"
  elif [[ ${#candidates[@]} -eq 1 ]]; then
    CX_BOTTLE="${candidates[0]}"
  else
    CX_BOTTLE=$(choose "Eschalon installer" "Select the CrossOver bottle:" "${candidates[@]}")
  fi

  [[ -f "$CX_BOTTLE/cxbottle.conf" ]] || fail "The selected folder is not a CrossOver bottle."
  export CX_BOTTLE
}

select_game() {
  if [[ -z "$GAME_SELECTION" ]]; then
    GAME_SELECTION=$(choose "Eschalon installer" "What would you like to process?" "Book I" "Book II" "Book III" "All three books")
  fi

  case "$GAME_SELECTION" in
    "Book I"|"Book II"|"Book III"|"All three books") ;;
    *) fail "Unknown game selection: $GAME_SELECTION" ;;
  esac
}

set_game() {
  case "$1" in
    "Book I")
      GAME_NAME="Book I"
      GAME_EXE="Eschalon Book I.exe"
      GAME_DIR="$CX_BOTTLE/drive_c/GOG Games/Eschalon - Book I"
      ;;
    "Book II")
      GAME_NAME="Book II"
      GAME_EXE="Eschalon Book II.exe"
      GAME_DIR="$CX_BOTTLE/drive_c/GOG Games/Eschalon - Book II"
      ;;
    "Book III")
      GAME_NAME="Book III"
      GAME_EXE="eschalon_book_3.exe"
      GAME_DIR="$CX_BOTTLE/drive_c/GOG Games/Eschalon - Book III"
      ;;
    *) fail "Internal game selection error." ;;
  esac
}

run_selected_games() {
  local callback="$1"
  local games=()

  if [[ "$GAME_SELECTION" == "All three books" ]]; then
    games=("Book I" "Book II" "Book III")
  else
    games=("$GAME_SELECTION")
  fi

  local game
  for game in "${games[@]}"; do
    set_game "$game"
    "$callback"
  done
}

assert_game_closed() {
  if /usr/bin/pgrep -fi "$GAME_EXE" >/dev/null || /usr/bin/pgrep -f "Eschalon - $GAME_NAME.*Menu Helper" >/dev/null; then
    fail "Close $GAME_NAME before continuing."
  fi
}

ensure_backup() {
  if [[ -z "$BACKUP_DIR" ]]; then
    local timestamp
    timestamp=$(date +%Y%m%d-%H%M%S)
    BACKUP_DIR="$CX_BOTTLE/.eschalon-installer-backup/$timestamp"
    mkdir -p "$BACKUP_DIR"
    cp -p "$CX_BOTTLE/cxbottle.conf" "$BACKUP_DIR/cxbottle.conf"
  fi
}

backup_game_files() {
  ensure_backup

  local destination="$BACKUP_DIR/$GAME_NAME"
  mkdir -p "$destination"
  : > "$destination/manifest.txt"

  local file
  for file in ddraw.dll d3d9.dll dxvk.conf; do
    if [[ -f "$GAME_DIR/$file" ]]; then
      cp -p "$GAME_DIR/$file" "$destination/$file"
      printf '%s=present\n' "$file" >> "$destination/manifest.txt"
    else
      printf '%s=absent\n' "$file" >> "$destination/manifest.txt"
    fi
  done
}

ensure_env() {
  local key="$1"
  local value="$2"
  local config="$CX_BOTTLE/cxbottle.conf"

  if /usr/bin/grep -Eq "^[[:space:]]*\"$key\"[[:space:]]*=" "$config"; then
    return
  fi

  local temporary
  temporary=$(mktemp "$config.eschalon.XXXXXX")

  /usr/bin/awk -v assignment="\"$key\" = \"$value\"" '
    /^\[EnvironmentVariables\][[:space:]]*$/ && !inserted {
      print
      print assignment
      inserted = 1
      next
    }
    { print }
    END {
      if (!inserted) {
        print ""
        print "[EnvironmentVariables]"
        print assignment
      }
    }
  ' "$config" > "$temporary"

  mv "$temporary" "$config"
}

select_backup() {
  local root="$CX_BOTTLE/.eschalon-installer-backup"
  local candidates=()
  local candidate

  for candidate in "$root"/*; do
    if [[ -d "$candidate" && -f "$candidate/cxbottle.conf" ]]; then
      candidates+=("$(basename "$candidate")")
    fi
  done

  [[ ${#candidates[@]} -gt 0 ]] || fail "No installation backups were found in this bottle."

  if [[ -n "${ESCHALON_BACKUP:-}" ]]; then
    BACKUP_DIR="$root/$ESCHALON_BACKUP"
  elif [[ ${#candidates[@]} -eq 1 ]]; then
    BACKUP_DIR="$root/${candidates[0]}"
  else
    BACKUP_DIR="$root/$(choose "Eschalon uninstaller" "Select the installation backup to restore:" "${candidates[@]}")"
  fi

  [[ -f "$BACKUP_DIR/cxbottle.conf" ]] || fail "The selected backup is invalid."
}
