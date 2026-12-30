#!/bin/sh
# No panel or kernel modules required.
set -eu
bin=${1:-./s1lcd}
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
# Upgrades keep the local configuration. A missing key enables Beastie.
echo 'interval=3' > "$d/legacy"
case "$("$bin" -C -c "$d/legacy")" in *beastie=yes) ;; *) exit 1 ;; esac
echo 'beastie=no' >> "$d/legacy"
case "$("$bin" -C -c "$d/legacy")" in *beastie=no) ;; *) exit 1 ;; esac
case "$("$bin" -B -b -C -c "$d/legacy")" in *beastie=yes) ;; *) exit 1 ;; esac
case "$("$bin" -b -B -C -c /dev/null)" in *beastie=no) ;; *) exit 1 ;; esac
cat > "$d/test" <<'CONF'
# Custom defaults
modes = "network,zfs"
rotation = 7 # seconds
interval = 3
interface = re0
reverse = yes
beastie = yes
CONF
expected='modes=network,zfs
rotation=7
interval=3
interface=re0
reverse=yes
beastie=yes'
[ "$("$bin" -C -c "$d/test")" = "$expected" ]
[ "$("$bin" -m freq,nvme -R 5 -C -c "$d/test" -u -B -I auto)" = 'modes=freq,nvme
rotation=5
interval=3
interface=auto
reverse=no
beastie=no' ]
[ "$("$bin" -C -c /dev/null -r -i 6)" = 'modes=freq,nvme,uptime,network,zfs
rotation=10
interval=6
interface=auto
reverse=yes
beastie=yes' ]
if "$bin" -C -c "$d/no-file" 2>/dev/null; then exit 1; fi
for bad in 'interval=0' 'rotation=-1' 'modes=bad' 'beastie=maybe' 'reverse=maybe' 'unknown=x' 'missing'; do
    echo "$bad" > "$d/test"
    if "$bin" -C -c "$d/test" 2>/dev/null; then exit 1; fi
done
echo 'PASS configuration, overrides, reset, invalid files'
