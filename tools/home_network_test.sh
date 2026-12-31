#!/bin/bash
# Builds a small pretend home inside Linux and causes real lag in it:
#
#     pc -----+
#             +-- router ---- internet
#     laptop -+
#
# Each box is a network namespace, and "tc netem" delays or drops real packets.
# Then it checks that LagTrace names the right cause. Needs root.
# Usage: sudo tools/home_network_test.sh BUILD_FOLDER
set -euo pipefail
build=$(realpath "${1:?Usage: $0 BUILD_FOLDER}")
logs=$(mktemp -d)
boxes=(pc laptop router internet)
in_box() { local box=$1; shift; ip netns exec "lt-$box" "$@"; }

cleanup() {
  for box in "${boxes[@]}"; do
    ip netns pids "lt-$box" 2>/dev/null | xargs -r kill 2>/dev/null || true
    ip netns del "lt-$box" 2>/dev/null || true
  done
  rm -rf "$logs"
}
trap cleanup EXIT

for box in "${boxes[@]}"; do
  ip netns add "lt-$box"
  in_box "$box" ip link set lo up
  # New namespaces forbid ping sockets; normal Ubuntu allows them for everyone.
  in_box "$box" sysctl -qw net.ipv4.ping_group_range="0 2147483647"
done
in_box router sysctl -qw net.ipv4.ip_forward=1
in_box router ip link add br0 type bridge
in_box router ip addr add 10.77.0.1/24 dev br0
in_box router ip link set br0 up

host=2
for box in pc laptop; do
  ip link add eth0 netns "lt-$box" type veth peer name "to-$box" netns lt-router
  in_box router ip link set "to-$box" master br0 up
  in_box "$box" ip addr add "10.77.0.$host/24" dev eth0
  in_box "$box" ip link set eth0 up
  in_box "$box" ip route add default via 10.77.0.1
  host=$((host + 1))
done
ip link add eth0 netns lt-internet type veth peer name wan netns lt-router
in_box router ip addr add 10.88.0.1/24 dev wan
in_box router ip link set wan up
in_box internet ip addr add 10.88.0.2/24 dev eth0
in_box internet ip link set eth0 up
in_box internet ip route add default via 10.88.0.1

in_box pc "$build/lagtrace_server" --bind 0.0.0.0 >"$logs/server" 2>&1 &
sleep 0.5
for box in pc laptop; do
  in_box "$box" "$build/lagtrace_agent" --name "$box" --router 10.77.0.1 --internet 10.88.0.2 \
    --server 10.77.0.2 >"$logs/$box" 2>&1 &
done

failed=0
expect() { # what we did, expected cause for pc, expected cause for laptop
  sleep 8
  echo; echo "$1"
  local box want got
  for box in pc laptop; do
    [ "$box" = pc ] && want=$2 || want=$3
    got=$(tail -n 1 "$logs/$box")
    if [ "${got##*Likely cause: }" = "$want" ]; then echo "  PASS  $box: $got"
    else echo "  FAIL  $box: $got   (expected: $want)"; failed=1; fi
  done
}
lag() { local box=$1 device=$2; shift 2; in_box "$box" tc qdisc replace dev "$device" root netem "$@"; }
no_lag() { in_box "$1" tc qdisc del dev "$2" root; }

expect "Everything is fine" "no lag" "no lag"

lag laptop eth0 delay 60ms
expect "Laptop has bad Wi-Fi (+60 ms)" "no lag" "this computer or its Wi-Fi"
no_lag laptop eth0

lag internet eth0 delay 150ms
expect "The internet provider is slow (+150 ms)" "the internet provider" "the internet provider"

lag internet eth0 loss 100%
expect "The internet is down" "the internet provider" "the internet provider"
no_lag internet eth0

lag router br0 delay 60ms
expect "The router is overloaded (+60 ms)" "the router or home Wi-Fi" "the router or home Wi-Fi"
no_lag router br0

expect "Everything is fixed again" "no lag" "no lag"

echo; echo "Server log:"; cat "$logs/server"
exit $failed
