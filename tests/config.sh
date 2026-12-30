#!/bin/sh
# No panel or kernel modules required.
set -eu
bin=${1:-./s1lcd}
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
cat > "$d/test" <<'CONF'
# Custom defaults
modes = "network,zfs"
rotation = 7 # seconds
interval = 3
interface = re0
reverse = yes
CONF
expected='modes=network,zfs
rotation=7
interval=3
interface=re0
reverse=yes'
[ "$("$bin" -C -c "$d/test")" = "$expected" ]
[ "$("$bin" -m freq,nvme -R 5 -C -c "$d/test" -u -I auto)" = 'modes=freq,nvme
rotation=5
interval=3
interface=auto
reverse=no' ]
[ "$("$bin" -C -c /dev/null -r -i 6)" = 'modes=freq,nvme,uptime,network,zfs
rotation=10
interval=6
interface=auto
reverse=yes' ]
if "$bin" -C -c "$d/no-file" 2>/dev/null; then exit 1; fi
for bad in 'interval=0' 'rotation=-1' 'modes=bad' 'reverse=maybe' 'unknown=x' 'missing'; do
    echo "$bad" > "$d/test"
    if "$bin" -C -c "$d/test" 2>/dev/null; then exit 1; fi
done
echo 'PASS configuration, overrides, reset, invalid files'
