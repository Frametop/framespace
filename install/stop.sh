# Used by install and uninstall. The server and apps are transient units.
# Include earlier versions' app units, but only when launched by this copy.
stop_framespace_units() {
  local prefix group unit command rc
  prefix=$(cd "$1" && pwd -P)
  command -v systemctl >/dev/null || return 0
  local -x XDG_RUNTIME_DIR=/run/user/$(id -u)
  local -x DBUS_SESSION_BUS_ADDRESS=unix:path=$XDG_RUNTIME_DIR/bus
  group=$(printf %s "$prefix/bin" | sha256sum)
  while read -r unit _; do
    [ -n "$unit" ] || continue
    command=$(systemctl --user show -p ExecStart --value "$unit" 2>/dev/null || true)
    case "$command" in
      *"path=$prefix/bin/framespace-open ;"*|*"path=$prefix/bin/framespace ;"*)
        # A --collect unit may disappear after show. Preserve other errors.
        systemctl --user stop "$unit" || { rc=$?; [[ $rc == 5 ]] || return "$rc"; } ;;
    esac
  done < <(systemctl --user list-units --plain --no-legend --no-pager "framespace-${group:0:16}-*.service" 'framespace-app-*.service' 2>/dev/null)
}
