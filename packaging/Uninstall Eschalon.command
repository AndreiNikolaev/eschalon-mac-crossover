#!/bin/bash

source "$(dirname -- "$0")/installer-common.sh"

restore_game() {
  local backup="$BACKUP_DIR/$GAME_NAME"

  if [[ ! -f "$backup/manifest.txt" ]]; then
    if [[ "$GAME_SELECTION" == "All three books" ]]; then
      SUMMARY+="Skipped $GAME_NAME: no files in this backup.
"
      return
    fi
    fail "No $GAME_NAME files were found in the selected backup."
  fi

  assert_game_closed

  local file
  local state
  for file in ddraw.dll d3d9.dll dxvk.conf; do
    state=$(/usr/bin/grep -E "^$file=(present|absent)$" "$backup/manifest.txt") \
      || fail "The $GAME_NAME backup manifest is incomplete."

    case "$state" in
      "$file=present")
        [[ -f "$backup/$file" ]] || fail "The backup is missing $file for $GAME_NAME."
        cp "$backup/$file" "$GAME_DIR/.$file.eschalon-restore"
        mv "$GAME_DIR/.$file.eschalon-restore" "$GAME_DIR/$file"
        ;;
      "$file=absent")
        rm -f "$GAME_DIR/$file"
        ;;
    esac
  done

  SUMMARY+="Restored $GAME_NAME.
"
}

select_bottle
select_backup
select_game
run_selected_games restore_game

SUMMARY+="
Wine DLL overrides and environment variables were left unchanged. They do not prevent Wine from using its built-in DLLs when the native files are absent.
The backed-up cxbottle.conf was not applied automatically, so unrelated later changes are safe."
show_dialog "$SUMMARY"
