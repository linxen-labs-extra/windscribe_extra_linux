#!/bin/bash
# Runs INSIDE a `docker run --network none --cap-add NET_ADMIN --cap-add SYS_ADMIN` container.
# Builds a throwaway IKEv2 responder in a private network namespace of the container (test CA,
# server certificate, EAP-MSCHAPv2 user, address pool + DNS attribute), then runs the real helper
# Ikev2Controller against it. Nothing here is visible to, or can reach, the host network.
set -euo pipefail

CHARON=${CHARON:-/usr/sbin/charon-systemd}
WORK=/tmp/itest
mkdir -p $WORK && cd $WORK

# --- PKI: test CA + server certificate for test-001.example.com -------------------------------------
openssl req -x509 -newkey rsa:2048 -nodes -days 2 -subj "/CN=Windscribe Test Root CA" \
    -keyout ca.key -out ca.pem -addext "basicConstraints=critical,CA:TRUE" -addext "keyUsage=critical,keyCertSign,cRLSign" 2>/dev/null
openssl req -newkey rsa:2048 -nodes -subj "/CN=test-001.example.com" -keyout server.key -out server.csr 2>/dev/null
cat > server.ext <<EOF
subjectAltName=DNS:test-001.example.com
extendedKeyUsage=serverAuth,1.3.6.1.5.5.7.3.17
keyUsage=critical,digitalSignature,keyEncipherment
EOF
openssl x509 -req -in server.csr -CA ca.pem -CAkey ca.key -CAcreateserial -days 2 -extfile server.ext -out server.pem 2>/dev/null
# A server identity whose connection rekeys aggressively (rekey/PFS test).
openssl req -newkey rsa:2048 -nodes -subj "/CN=rekey-001.example.com" -keyout rekey.key -out rekey.csr 2>/dev/null
sed 's/test-001/rekey-001/' server.ext > rekey.ext
openssl x509 -req -in rekey.csr -CA ca.pem -CAkey ca.key -CAcreateserial -days 2 -extfile rekey.ext -out rekey.pem 2>/dev/null
# A certificate from a CA the client does NOT trust, for the server-certificate failure case.
openssl req -x509 -newkey rsa:2048 -nodes -days 2 -subj "/CN=untrusted.example.com" \
    -addext "subjectAltName=DNS:untrusted.example.com" -keyout untrusted.key -out untrusted.pem 2>/dev/null
# The client trusts the system bundle, as on a real machine: add the test root to it.
cat ca.pem >> /etc/ssl/certs/ca-certificates.crt

# --- network: client (this namespace) <-> responder namespace "srv" ----------------------------------
# A second network namespace for the responder, held open by a sleeping process (no /run/netns
# mounts needed, so this works under Docker's default AppArmor profile).
unshare --net sleep infinity &
SRV_PID=$!
echo $SRV_PID > /tmp/srv.pid
sleep 0.3
srv() { nsenter -t $SRV_PID -n "$@"; }
ip link add c0 type veth peer name s0
ip link set s0 netns $SRV_PID
ip addr add 10.99.0.2/24 dev c0 && ip link set c0 up && ip link set lo up
srv ip addr add 10.99.0.1/24 dev s0
srv ip link set s0 up
srv ip link set lo up
srv ip addr add 10.250.0.1/32 dev lo   # only reachable through the tunnel

# --- responder charon ------------------------------------------------------------------------------
mkdir -p srv/x509 srv/private
cp server.pem untrusted.pem rekey.pem srv/x509/ && cp server.key untrusted.key rekey.key srv/private/
cat > srv/strongswan.conf <<EOF
charon {
    load = random nonce openssl pem pkcs1 pkcs8 x509 revocation constraints pubkey kernel-netlink socket-default vici eap-identity eap-mschapv2 attr
    plugins {
        vici {
            socket = unix://$WORK/srv/vici
        }
    }
    filelog {
        srv {
            path = $WORK/srv/charon.log
            default = 1
            ike = 2
        }
    }
}
charon-systemd {
    journal {
        default = -1
    }
}
EOF
cat > srv/swanctl.conf <<EOF
connections {
    srv {
        local_addrs = 10.99.0.1
        pools = p
        proposals = aes256gcm16-prfsha384-ecp384
        send_certreq = no
        local {
            auth = pubkey
            certs = server.pem
            id = test-001.example.com
        }
        remote {
            auth = eap-mschapv2
            eap_id = %any
        }
        children {
            net {
                local_ts = 0.0.0.0/0
                esp_proposals = aes256gcm16-ecp384
            }
        }
    }
    srv3 {
        local_addrs = 10.99.0.1
        pools = p
        proposals = aes256gcm16-prfsha384-ecp384
        send_certreq = no
        rekey_time = 15s
        local {
            auth = pubkey
            certs = rekey.pem
            id = rekey-001.example.com
        }
        remote {
            auth = eap-mschapv2
            eap_id = %any
        }
        children {
            net {
                local_ts = 0.0.0.0/0
                esp_proposals = aes256gcm16-ecp384
                rekey_time = 6s
            }
        }
    }
    srv2 {
        local_addrs = 10.99.0.1
        pools = p
        proposals = aes256gcm16-prfsha384-ecp384
        send_certreq = no
        local {
            auth = pubkey
            certs = untrusted.pem
            id = untrusted.example.com
        }
        remote {
            auth = eap-mschapv2
            eap_id = %any
        }
        children {
            net {
                local_ts = 0.0.0.0/0
                esp_proposals = aes256gcm16-ecp384
            }
        }
    }
}
pools {
    p {
        addrs = 10.200.0.0/24
        dns = 10.255.255.1
    }
}
secrets {
    eap-u {
        id = testuser
        secret = testpass
    }
    eap-s {
        id = special
        secret = "p@\$\$ w0rd\"';{}\\\\"
    }
}
EOF
# The responder always runs charon-systemd (no pid file). CLIENT_CHARON selects what the helper under
# test may find: with /usr/lib/ipsec/charon, charon-systemd is hidden from it after the responder starts.
srv env STRONGSWAN_CONF=$WORK/srv/strongswan.conf /usr/sbin/charon-systemd &
for i in $(seq 50); do [ -S $WORK/srv/vici ] && break; sleep 0.1; done
SWANCTL_DIR=$WORK/srv srv swanctl --load-all --file $WORK/srv/swanctl.conf --uri unix://$WORK/srv/vici

if [ "$CHARON" != /usr/sbin/charon-systemd ]; then
    chmod a-x /usr/sbin/charon-systemd
fi

# Stand-in for the app's DNS scripts (same location and env contract); records up/down calls.
mkdir -p /opt/windscribe/scripts
cat > /opt/windscribe/scripts/fake-dns <<'EOF'
#!/bin/sh
echo "$script_type $dev $foreign_option_1" >> /tmp/dns.log
EOF
chmod 755 /opt/windscribe/scripts/fake-dns
printf '#!/bin/sh\nexit 1\n' > /opt/windscribe/scripts/fail-dns
chmod 755 /opt/windscribe/scripts/fail-dns

rc=0
run() {
    local name=$1; shift
    if [ -n "${ONLY:-}" ] && [[ " $ONLY " != *" $name "* ]]; then return; fi
    /t/controller_itest "$@" || rc=1
    cp /run/charon.windscribe.log $WORK/client-$name.log 2>/dev/null || true
}
run ok     ok   test-001.example.com      10.99.0.1 testuser testpass
run auth   auth test-001.example.com      10.99.0.1 testuser wrongpass
run cert   cert untrusted.example.com     10.99.0.1 testuser testpass
run idr    fail wrong-name.example.com    10.99.0.1 testuser testpass
run crash  crash test-001.example.com     10.99.0.1 testuser testpass
run badparams badparams test-001.example.com 10.99.0.1 testuser testpass
run double double test-001.example.com    10.99.0.1 testuser testpass
run switch switch test-001.example.com    10.99.0.1 testuser testpass
run server server test-001.example.com    10.99.0.1 testuser testpass
run charonkill charonkill test-001.example.com 10.99.0.1 testuser testpass
run rekey  rekey  rekey-001.example.com   10.99.0.1 testuser testpass
run dpd    dpd    test-001.example.com    10.99.0.1 testuser testpass
run dnsfail dnsfail test-001.example.com  10.99.0.1 testuser testpass
run sockets sockets test-001.example.com  10.99.0.1 testuser testpass
run special ok    test-001.example.com    10.99.0.1 special 'p@$$ w0rd"'"'"';{}\'

for f in ok auth cert idr crash dpd rekey; do
    echo "---- client charon log: $f ----"; grep -v "loaded certificate" $WORK/client-$f.log || true
done
echo "---- responder log ----"; cat $WORK/srv/charon.log
exit $rc
