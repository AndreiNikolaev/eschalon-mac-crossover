#!/bin/bash

source "$(dirname -- "$0")/installer-common.sh"

install_game() {
  if [[ ! -d "$GAME_DIR" || ! -f "$GAME_DIR/$GAME_EXE" ]]; then
    if [[ "$GAME_SELECTION" == "All three books" ]]; then
      SUMMARY+="Skipped $GAME_NAME: not installed.
"
      return
    fi
    fail "$GAME_NAME was not found in the selected bottle."
  fi

  assert_game_closed
  backup_game_files

  local file
  for file in ddraw.dll d3d9.dll dxvk.conf; do
    [[ -f "$INSTALLER_DIR/$file" ]] || fail "The package is missing $file."
    cp "$INSTALLER_DIR/$file" "$GAME_DIR/.$file.eschalon-new"
    mv "$GAME_DIR/.$file.eschalon-new" "$GAME_DIR/$file"
    cmp "$INSTALLER_DIR/$file" "$GAME_DIR/$file" >/dev/null || fail "Could not verify $file for $GAME_NAME."
  done

  local dll
  for dll in d3d9 ddraw; do
    "$CX_WINE" reg add "HKEY_CURRENT_USER\\Software\\Wine\\AppDefaults\\$GAME_EXE\\DllOverrides" /v "$dll" /d native,builtin /f >/dev/null \
      || fail "Could not register $dll for $GAME_NAME."
  done

  SUMMARY+="Installed $GAME_NAME successfully.
"
}

locate_wine
select_bottle
select_game
run_selected_games install_game

[[ -n "$BACKUP_DIR" ]] || fail "No installed Eschalon games were found in the selected bottle."

ensure_env "WINEMSYNC" "1"
ensure_env "CX_GRAPHICS_BACKEND" "d3dmetal"
ensure_env "DXVK_MANAGED_HOST_IMPORT" "1"

SUMMARY+="
Backup: $BACKUP_DIR
EmulateModeset was not changed. Existing environment values were preserved."
show_dialog "$SUMMARY"
