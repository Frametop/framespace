# Used by install and uninstall. The server and apps are transient units.
# Include earlier versions' app units, but only when launched by this copy.
stop_framespace_units() {
  local prefix=$1 group unit command
  command -v systemctl >/dev/null && [ -S "/run/user/$(id -u)/bus" ] || return 0
  local -x XDG_RUNTIME_DIR=/run/user/$(id -u)
  local -x DBUS_SESSION_BUS_ADDRESS=unix:path=$XDG_RUNTIME_DIR/bus
  group=$(printf %s "$prefix/bin" | sha256sum)
  while read -r unit _; do
    [ -n "$unit" ] || continue
    command=$(systemctl --user show -p ExecStart --value "$unit" 2>/dev/null || true)
    case "$command" in
      *"path=$prefix/bin/framespace-open ;"*|*"path=$prefix/bin/framespace ;"*)
        systemctl --user stop "$unit" ;;
    esac
  done < <(systemctl --user list-units --plain --no-legend --no-pager "framespace-${group:0:16}-*.service" 'framespace-app-*.service' 2>/dev/null)
}
