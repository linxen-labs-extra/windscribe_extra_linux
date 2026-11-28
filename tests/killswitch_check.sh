#!/bin/bash
# Called while the IKEv2 tunnel is up. Installs the same OUTPUT allow-list the helper's kill switch uses
# for the VPN server (policy drop; tunnel interface; server only for gid 0 / no-uid / our marks) and
# sends traffic through the tunnel as an unprivileged user. The encrypted packets keep that user's
# socket, so they can only pass through the IKEv2 mark rule.
set -u
SERVER=$1
nft -f - <<NFT
table inet ks {
    chain out {
        type filter hook output priority 0; policy drop;
        oifname "lo" accept
        oifname "wsikev2" accept
        ip daddr $SERVER meta skgid 0 accept
        ip daddr $SERVER meta skuid != 0-4294967294 accept
        ip daddr $SERVER meta mark 45000 meta l4proto { esp, udp } counter accept comment "ikev2"
        counter drop comment "dropped"
    }
}
NFT
for i in 1 2 3; do
    setpriv --reuid=65534 --regid=65534 --clear-groups bash -c 'echo leak-test > /dev/udp/10.250.0.1/9' 2>/dev/null
done
sleep 0.5
nft list table inet ks
ikev2=$(nft list table inet ks | grep 'comment "ikev2"' | grep -o 'packets [0-9]*' | cut -d' ' -f2)
dropped=$(nft list table inet ks | grep 'comment "dropped"' | grep -o 'packets [0-9]*' | cut -d' ' -f2)
nft delete table inet ks
echo "ikev2-mark packets=$ikev2 dropped=$dropped"
[ "${ikev2:-0}" -ge 3 ] && [ "${dropped:-1}" -eq 0 ]
