#!/bin/bash
# Update a cube over Wi-Fi and wait until it keeps the new firmware.
#
#   tools/flash.sh <build dir> [address]
#
# The host name and the update token come from the build's sdkconfig. Give
# the address if <host name>.local does not resolve. Exits 0 once the cube
# is back on the network with the new image.
set -u
build=$1
setting() { sed -n "s/^CONFIG_CUBE_$1=\"\(.*\)\"/\1/p" "$build/sdkconfig"; }
host=$(setting HOSTNAME)
address=${2:-$host.local}

if ! page=$(curl -sS -m 5 "http://$address/"); then
    exit 1
fi
if [[ $page == *$'\n'"host "* && $page != *$'\n'"host $host,"* ]]; then
    echo "$address is another cube, not $host" >&2
    exit 1
fi

# The token goes in over stdin, to keep it out of the process list.
printf 'Authorization: Bearer %s' "$(setting OTA_TOKEN)" |
    curl -fsS -m 60 -H @- --data-binary "@$build/gravity-cube.bin" "http://$address/ota" || exit 1

for _ in $(seq 45); do
    sleep 1
    if curl -s -m 2 "http://$address/log" | grep -aq "New firmware kept"; then
        echo "$host runs the new firmware"
        exit 0
    fi
done
echo "$host did not come back with the new firmware" >&2
exit 1
