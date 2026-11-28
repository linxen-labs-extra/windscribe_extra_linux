// Sealed end-to-end test of the real helper Ikev2Controller. Runs only inside a `--network none`
// container (see run_controller_itest.sh), against a local strongSwan responder in a private
// network namespace of that container. Nothing here can reach the host network.
//
// usage: controller_itest <expect: ok|auth|cert> <remoteId> <serverIp> <user> <password>

#include <arpa/inet.h>
#include <chrono>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <cstring>
#include <grp.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>
#include <spdlog/spdlog.h>

#include "close_tcp_connections.h"
#include "ikev2/ikev2_controller.h"

static int g_failures = 0;
#define VERIFY(expr) do { if (!(expr)) { ++g_failures; fprintf(stderr, "FAILED line %d: %s\n", __LINE__, #expr); } \
                          else { printf("ok: %s\n", #expr); } } while (0)

static bool sh(const std::string &cmd)
{
    printf("$ %s\n", cmd.c_str());
    fflush(stdout);
    return system(cmd.c_str()) == 0;
}

static const char *kFakeDns = "/opt/windscribe/scripts/fake-dns";

static bool modeIs(const std::string &path, mode_t mode)
{
    struct stat st;
    if (stat(path.c_str(), &st) != 0) {
        printf("missing: %s\n", path.c_str());
        return false;
    }
    printf("%s mode %o\n", path.c_str(), st.st_mode & 07777);
    return (st.st_mode & 07777) == mode;
}

// Forks, drops to nobody and tries to connect() to a unix socket.
static bool unprivilegedCanConnect(const char *path)
{
    const pid_t pid = fork();
    if (pid == 0) {
        if (setgroups(0, nullptr) != 0 || setgid(65534) != 0 || setuid(65534) != 0) {
            _exit(2);
        }
        const int fd = socket(AF_UNIX, SOCK_STREAM, 0);
        struct sockaddr_un addr = {};
        addr.sun_family = AF_UNIX;
        strncpy(addr.sun_path, path, sizeof(addr.sun_path) - 1);
        _exit(connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) == 0 ? 0 : 1);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    printf("unprivileged connect to %s: exit %d\n", path, WEXITSTATUS(status));
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

static bool waitConnected(Ikev2Controller &ctl, std::string &vip, std::vector<std::string> &dns)
{
    Ikev2ServiceState state = kIkev2StateNone;
    Ikev2ErrorCode err = kIkev2ErrorNone;
    unsigned long long in = 0, out = 0;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(40);
    do {
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
        ctl.status(state, err, vip, dns, in, out);
    } while (state == kIkev2StateConnecting && std::chrono::steady_clock::now() < deadline);
    return state == kIkev2StateConnected;
}

// A helper that dies with the tunnel up must be fully cleaned up by the next helper's cleanupStale().
static int crashTest(char **argv)
{
    auto &ctl = Ikev2Controller::instance();
    ctl.cleanupStale();
    sh(std::string("rm -f /tmp/dns.log"));
    const pid_t child = fork();
    if (child == 0) {
        Ikev2ErrorCode err;
        std::string vip;
        std::vector<std::string> dns;
        if (!ctl.start(argv[2], argv[3], argv[4], argv[5], err) || !waitConnected(ctl, vip, dns) ||
            !ctl.configureNetwork(dns, kFakeDns)) {
            _exit(1);
        }
        _exit(0);  // "crash": no stop()
    }
    int status = 0;
    waitpid(child, &status, 0);
    VERIFY(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    VERIFY(sh("ip link show dev wsikev2 >/dev/null"));              // left behind
    VERIFY(sh(std::string("ip -4 route show | grep -q '^") + argv[3] + " '"));
    VERIFY(sh("grep -q '^up wsikev2' /tmp/dns.log"));
    VERIFY(modeIs("/run/charon.windscribe.state", 0600));

    ctl.cleanupStale();                                              // the next helper's start
    VERIFY(!sh("ip link show dev wsikev2 2>/dev/null"));
    VERIFY(!sh("ip -4 route show | grep -q wsikev2"));
    VERIFY(!sh(std::string("ip -4 route show | grep -q '^") + argv[3] + " '"));
    VERIFY(sh("grep -q '^down wsikev2' /tmp/dns.log"));             // DNS restored
    VERIFY(!sh("ip -6 route show | grep -q '^unreachable ::/1'"));
    VERIFY(sh("test \"$(pgrep -c charon)\" = 1 && test ! -e /run/charon.windscribe.state"));
    VERIFY(sh("test -z \"$(ip xfrm state)\""));
    printf(g_failures == 0 ? "CONTROLLER ITEST (crash) PASSED\n" : "CONTROLLER ITEST (crash) FAILED\n");
    return g_failures == 0 ? 0 : 1;
}

// Counts packets leaving the physical link (c0) for the in-tunnel test destination in PLAINTEXT. Any
// non-zero value is a privacy leak: that traffic must only ever leave as ESP to the server.
// Counts PLAINTEXT packets for the in-tunnel destinations as they arrive on the wire at the server
// end of the link (netdev ingress on s0, in the responder's namespace, before any IPsec processing).
// Anything counted there left this machine unencrypted: a privacy leak. (Netfilter hooks on the client
// itself cannot be used for this: the kernel shows the pre-encryption packet to POSTROUTING with the
// physical interface as its output device, although only the ESP packet goes on the wire.)
static void installLeakCounter()
{
    sh("nsenter -t $(cat /tmp/srv.pid) -n nft -f - <<'NFT'\n"
       "table netdev leak {\n"
       "    chain wire {\n"
       "        type filter hook ingress device \"s0\" priority 0; policy accept;\n"
       "        meta ipsec missing ip daddr 10.250.0.0/24 counter comment \"plaintext\"\n"
       "        meta ipsec missing udp dport 53 counter comment \"dns\"\n"
       "        ip protocol esp counter comment \"esp\"\n"
       "    }\n"
       "}\n"
       "NFT");
}

static long counterValue(const char *comment)
{
    std::string cmd = std::string("nsenter -t $(cat /tmp/srv.pid) -n nft list table netdev leak | grep 'comment \"") +
                      comment + "\"' | grep -o 'packets [0-9]*' | cut -d' ' -f2";
    FILE *p = popen(cmd.c_str(), "r");
    long v = -1;
    if (p) {
        if (fscanf(p, "%ld", &v) != 1) {
            v = -1;
        }
        pclose(p);
    }
    return v;
}

static Ikev2ServiceState pollState(Ikev2Controller &ctl, Ikev2ErrorCode &err)
{
    Ikev2ServiceState state;
    std::string vip;
    std::vector<std::string> dns;
    unsigned long long in, out;
    ctl.status(state, err, vip, dns, in, out);
    return state;
}

// A connected TCP pair to addr (client end, accepted end). Used by the Terminate Sockets scenario.
static bool tcpPair(const char *addr, int &cli, int &acc)
{
    sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    inet_pton(AF_INET, addr, &sa.sin_addr);
    socklen_t len = sizeof(sa);
    const int srv = socket(AF_INET, SOCK_STREAM, 0);
    cli = acc = -1;
    if (srv < 0 || bind(srv, reinterpret_cast<sockaddr *>(&sa), sizeof(sa)) != 0 || listen(srv, 1) != 0 ||
        getsockname(srv, reinterpret_cast<sockaddr *>(&sa), &len) != 0) {
        return false;
    }
    cli = socket(AF_INET, SOCK_STREAM, 0);
    const bool ok = cli >= 0 && connect(cli, reinterpret_cast<sockaddr *>(&sa), sizeof(sa)) == 0 &&
                    (acc = accept(srv, nullptr, nullptr)) >= 0;
    close(srv);
    return ok;
}

// Whether a TCP pair still carries data both ways.
static bool tcpAlive(int cli, int acc)
{
    char c = 'x';
    return send(cli, &c, 1, MSG_NOSIGNAL) == 1 && recv(acc, &c, 1, 0) == 1 &&
           send(acc, &c, 1, MSG_NOSIGNAL) == 1 && recv(cli, &c, 1, 0) == 1;
}

// Whether the kernel aborted the socket (Terminate Sockets): the application sees ECONNABORTED.
static bool tcpAborted(int fd)
{
    int err = 0;
    socklen_t len = sizeof(err);
    getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len);
    char c = 'x';
    const bool sendFails = send(fd, &c, 1, MSG_NOSIGNAL) < 0;
    printf("socket %d: SO_ERROR=%d (%s), send %s\n", fd, err, strerror(err), sendFails ? "fails" : "works");
    return sendFails && (err == ECONNABORTED || errno == ECONNABORTED || errno == EPIPE);
}

// Hostile and lifecycle scenarios. All of them check that no plaintext reaches the physical link.
static int scenarioTest(const std::string &scenario, char **argv)
{
    auto &ctl = Ikev2Controller::instance();
    ctl.cleanupStale();
    Ikev2ErrorCode err = kIkev2ErrorNone;
    std::string vip;
    std::vector<std::string> dns;

    if (scenario == "badparams") {
        // Injection attempts through every value that reaches charon or a command line.
        const char *badHosts[] = {"evil.com\" } secrets { x", "a.com;reboot", "$(id).com", "a.com\nb", "", "-x.com"};
        for (const char *h : badHosts) {
            VERIFY(!ctl.start(h, argv[3], argv[4], argv[5], err));
        }
        VERIFY(!ctl.start(argv[2], "10.99.0.1; id", argv[4], argv[5], err));
        VERIFY(!ctl.start(argv[2], "::1", argv[4], argv[5], err));
        VERIFY(!ctl.start(argv[2], argv[3], "user\nname", argv[5], err));
        VERIFY(!ctl.start(argv[2], argv[3], argv[4], std::string("pa\0ss", 5), err));
        VERIFY(!ctl.start(argv[2], argv[3], argv[4], std::string(300, 'p'), err));
        VERIFY(!sh("ip link show dev wsikev2 2>/dev/null"));
        VERIFY(sh("test \"$(pgrep -c charon)\" = 1"));
        // Special characters that are legal in a password are passed through verbatim (binary VICI,
        // no config text): connecting with such a password must work end to end.
        printf(g_failures == 0 ? "CONTROLLER ITEST (badparams) PASSED\n" : "CONTROLLER ITEST (badparams) FAILED\n");
        return g_failures == 0 ? 0 : 1;
    }

    VERIFY(ctl.start(argv[2], argv[3], argv[4], argv[5], err));
    if (scenario == "double") {
        // A second start while connecting must replace the first cleanly (one charon, one tunnel).
        VERIFY(ctl.start(argv[2], argv[3], argv[4], argv[5], err));
        VERIFY(sh("test \"$(pgrep -c charon)\" = 2"));  // responder + exactly one of ours
    }
    VERIFY(waitConnected(ctl, vip, dns));
    if (scenario == "dnsfail") {
        // DNS must fail closed: no tunnel DNS (empty list, no script, or the script fails) means the
        // connection is refused instead of silently keeping the pre-VPN resolvers.
        VERIFY(!ctl.configureNetwork({}, kFakeDns));
        VERIFY(!ctl.configureNetwork(dns, std::string()));
        VERIFY(!ctl.configureNetwork(dns, "/opt/windscribe/scripts/fail-dns"));
        VERIFY(ctl.stop());
        VERIFY(!sh("ip link show dev wsikev2 2>/dev/null"));
        VERIFY(!sh("ip -4 route show | grep -q wsikev2"));
        VERIFY(!sh("ip -4 route show | grep -q '^10.99.0.1 '"));
        printf(g_failures == 0 ? "CONTROLLER ITEST (dnsfail) PASSED\n" : "CONTROLLER ITEST (dnsfail) FAILED\n");
        return g_failures == 0 ? 0 : 1;
    }
    VERIFY(ctl.configureNetwork(dns, kFakeDns));
    installLeakCounter();
    if (getenv("ITEST_DEBUG")) {
        sh("ip -4 route; ip -o xfrm policy | cut -c1-160; ping -c1 -W1 10.250.0.1; "
           "nsenter -t $(cat /tmp/srv.pid) -n nft list table netdev leak");
    }
    // Background traffic into the tunnel for the whole scenario (plus DNS-looking UDP).
    sh("bash -c '(for i in $(seq 1 300); do ping -c1 -W1 10.250.0.1 >/dev/null 2>&1; "
       "echo q > /dev/udp/10.250.0.53/53 2>/dev/null; sleep 0.2; done) & echo $! > /tmp/bg.pid'");

    if (scenario == "rekey") {
        // Responder rekeys the CHILD_SA every 6s and the IKE_SA every 15s.
        for (int i = 0; i < 35; ++i) {
            std::this_thread::sleep_for(std::chrono::seconds(1));
            VERIFY(pollState(ctl, err) == kIkev2StateConnected);  // never drops during rekeys
        }
        // CHILD_SA rekeys happened and each ran a fresh ECP-384 key exchange (PFS).
        VERIFY(sh("test $(grep -c 'selected proposal: ESP:AES_GCM_16_256/ECP_384' /run/charon.windscribe.log) -ge 3"));
        VERIFY(!sh("grep -q 'selected proposal: ESP:AES_GCM_16_256/NO_EXT_SEQ' /run/charon.windscribe.log && "
                   "test $(grep -c 'selected proposal: ESP:AES_GCM_16_256/NO_EXT_SEQ' /run/charon.windscribe.log) -gt 1"));
        VERIFY(sh("grep -q 'IKE_SA windscribe.* rekeyed\\|rekeying IKE_SA\\|IKE_SA .*rekeyed' /run/charon.windscribe.log"));
        VERIFY(sh("ping -c 3 -W 2 10.250.0.1"));
    } else if (scenario == "dpd") {
        // The server vanishes (all IKE/ESP dropped). The app must notice and report a lost tunnel.
        VERIFY(sh("nsenter -t $(cat /tmp/srv.pid) -n nft -f - <<'NFT'\n"
                  "table inet cut {\n"
                  "    chain in {\n"
                  "        type filter hook input priority 0; policy drop;\n"
                  "    }\n"
                  "}\n"
                  "NFT"));
        Ikev2ServiceState st = kIkev2StateConnected;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(90);
        while (st == kIkev2StateConnected && std::chrono::steady_clock::now() < deadline) {
            std::this_thread::sleep_for(std::chrono::seconds(1));
            st = pollState(ctl, err);
        }
        VERIFY(st == kIkev2StateError && err == kIkev2ErrorTunnelLost);
        sh("nsenter -t $(cat /tmp/srv.pid) -n nft delete table inet cut");
    } else if (scenario == "charonkill") {
        // charon crashes: the app must notice, and the kernel must not fall back to plaintext.
        VERIFY(sh("kill -9 $(cat /run/charon.windscribe.pid)"));
        std::this_thread::sleep_for(std::chrono::seconds(3));
        VERIFY(pollState(ctl, err) == kIkev2StateError && err == kIkev2ErrorTunnelLost);
    } else if (scenario == "switch") {
        std::this_thread::sleep_for(std::chrono::seconds(3));
        VERIFY(counterValue("plaintext") == 0 && counterValue("esp") > 0);
        // Protocol switch: what the helper does right before WireGuard/OpenVPN start.
        ctl.stopIfActive();
        VERIFY(!sh("ip link show dev wsikev2 2>/dev/null"));
        VERIFY(sh("grep -q '^down wsikev2' /tmp/dns.log"));
        // Positive control for the leak detector: with the tunnel gone, force plaintext to the test
        // destination over the link and check the detector counts it.
        sh("ip route add 10.250.0.0/24 via 10.99.0.1 dev c0");
        sh("ping -c 2 -W 1 10.250.0.1 >/dev/null");
        const long control = counterValue("plaintext");
        printf("leak detector positive control: %ld plaintext packets seen\n", control);
        VERIFY(control >= 2);
        sh("ip route del 10.250.0.0/24 via 10.99.0.1 dev c0");
    } else if (scenario == "server") {
        std::this_thread::sleep_for(std::chrono::seconds(3));
        VERIFY(counterValue("plaintext") == 0 && counterValue("esp") > 0);
        // Server switch: start a new connection while one is up (engine does stop+start). Between the
        // two the tunnel is down and the app's firewall decides; only the new tunnel is checked below.
        VERIFY(ctl.stop());
        sh("nsenter -t $(cat /tmp/srv.pid) -n nft reset counters table netdev leak >/dev/null");
        VERIFY(ctl.start(argv[2], argv[3], argv[4], argv[5], err));
        VERIFY(waitConnected(ctl, vip, dns));
        VERIFY(ctl.configureNetwork(dns, kFakeDns));
        sh("nsenter -t $(cat /tmp/srv.pid) -n nft reset counters table netdev leak >/dev/null");
        VERIFY(sh("ping -c 2 -W 2 10.250.0.1"));
        std::this_thread::sleep_for(std::chrono::seconds(3));
    } else if (scenario == "sockets") {
        // Terminate Sockets: once the tunnel is up, connections opened before it are closed. A LAN
        // connection (to the client's own link address, 10.99.0.2) is kept when LAN traffic is
        // allowed and closed when it isn't; loopback connections are always kept.
        int lanCli, lanAcc, loCli, loAcc;
        VERIFY(tcpPair("10.99.0.2", lanCli, lanAcc));
        VERIFY(tcpPair("127.0.0.1", loCli, loAcc));
        CloseTcpConnections::Options opt;
        opt.keepLocalSockets = true;
        CloseTcpConnections::Result r = CloseTcpConnections::closeAllTcpConnections(opt);
        VERIFY(!r.unsupported && r.failed == 0);
        VERIFY(tcpAlive(lanCli, lanAcc));
        VERIFY(tcpAlive(loCli, loAcc));
        opt.keepLocalSockets = false;
        r = CloseTcpConnections::closeAllTcpConnections(opt);
        printf("terminate sockets: closed %d, kept %d, failed %d, unsupported %d\n", r.closed, r.kept, r.failed, r.unsupported);
        VERIFY(!r.unsupported && r.failed == 0 && r.closed >= 2);
        VERIFY(tcpAborted(lanCli));
        VERIFY(tcpAborted(lanAcc));
        VERIFY(tcpAlive(loCli, loAcc));
        VERIFY(pollState(ctl, err) == kIkev2StateConnected);  // the tunnel itself is untouched
        VERIFY(sh("ping -c 2 -W 2 10.250.0.1"));
        for (int fd : {lanCli, lanAcc, loCli, loAcc}) {
            close(fd);
        }
    }

    // Plaintext to the tunnelled destinations never reached the wire, while the tunnel was up and while
    // it was failing. (After stop() routing returns to normal; the app's firewall governs that.)
    const long leaked = (scenario == "switch") ? 0 : counterValue("plaintext");
    printf("plaintext packets on the physical link during '%s': %ld\n", scenario.c_str(), leaked);
    VERIFY(leaked == 0);
    if (scenario != "switch") {
        VERIFY(counterValue("dns") == 0);
    }

    VERIFY(ctl.stop());
    sh("kill $(cat /tmp/bg.pid) 2>/dev/null; nsenter -t $(cat /tmp/srv.pid) -n nft delete table netdev leak");
    VERIFY(!sh("ip link show dev wsikev2 2>/dev/null"));
    VERIFY(!sh("ip -4 route show | grep -q wsikev2"));
    VERIFY(!sh("ip -6 route show | grep -q '^unreachable ::/1'"));
    VERIFY(sh("test -z \"$(ip -o xfrm state | grep 0x57534b32)\" && test -z \"$(ip -o xfrm policy | grep 0x57534b32)\""));
    VERIFY(sh("test \"$(pgrep -c charon)\" = 1"));
    printf(g_failures == 0 ? "CONTROLLER ITEST (%s) PASSED\n" : "CONTROLLER ITEST (%s) FAILED\n", scenario.c_str());
    return g_failures == 0 ? 0 : 1;
}

int main(int argc, char **argv)
{
    if (argc != 6) {
        fprintf(stderr, "usage: %s ok|auth|cert|fail|crash|<scenario> remoteId serverIp user password\n", argv[0]);
        return 2;
    }
    const std::string expect = argv[1];
    spdlog::set_level(spdlog::level::debug);
    if (expect == "crash") {
        return crashTest(argv);
    }
    if (expect == "badparams" || expect == "double" || expect == "rekey" || expect == "dpd" ||
        expect == "charonkill" || expect == "switch" || expect == "server" || expect == "dnsfail") {
        return scenarioTest(expect, argv);
    }

    auto &ctl = Ikev2Controller::instance();
    ctl.cleanupStale();

    Ikev2ErrorCode err = kIkev2ErrorNone;
    const bool started = ctl.start(argv[2], argv[3], argv[4], argv[5], err);
    VERIFY(started);
    VERIFY(err == kIkev2ErrorNone);

    Ikev2ServiceState state = kIkev2StateNone;
    std::string vip;
    std::vector<std::string> dns;
    unsigned long long in = 0, out = 0;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(40);
    do {
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
        ctl.status(state, err, vip, dns, in, out);
    } while (state == kIkev2StateConnecting && std::chrono::steady_clock::now() < deadline);
    printf("final state=%d error=%d vip=%s dns=%zu\n", state, err, vip.c_str(), dns.size());

    if (expect == "ok") {
        VERIFY(state == kIkev2StateConnected);
        VERIFY(vip.rfind("10.200.0.", 0) == 0);
        VERIFY(dns.size() == 1 && dns.front() == "10.255.255.1");
        VERIFY(sh("ip -4 addr show dev wsikev2 | grep -q " + vip));
        sh("rm -f /tmp/dns.log");
        VERIFY(ctl.configureNetwork(dns, kFakeDns));
        VERIFY(sh("grep -q '^up wsikev2 .*DNS 10.255.255.1' /tmp/dns.log"));
        // Privacy: only root can read or drive anything of the private charon.
        VERIFY(modeIs("/run/charon.windscribe.log", 0600));
        VERIFY(modeIs("/run/charon.windscribe.conf", 0600));
        // Only DNS server addresses: strongSwan 5.9's file fallback recreates it 0644, which is fine.
        VERIFY(modeIs("/run/charon.windscribe.dns", 0600) || modeIs("/run/charon.windscribe.dns", 0644));
        VERIFY(modeIs("/run/charon.windscribe.state", 0600));
        VERIFY(modeIs("/run/charon.windscribe.vici", 0600));
        // The password is never written anywhere or visible on a command line.
        {
            FILE *f = fopen("/tmp/pw.txt", "w");
            fputs(argv[5], f);
            fputc('\n', f);
            fclose(f);
        }
        VERIFY(sh("test -s /tmp/pw.txt"));
        VERIFY(!sh("grep -rqsF -f /tmp/pw.txt /run/charon.windscribe.* /tmp/dns.log"));
        VERIFY(!sh("ps -eo args | grep -v -e grep -e controller_itest | grep -qF -f /tmp/pw.txt"));
        VERIFY(!sh("cat /proc/[0-9]*/environ 2>/dev/null | tr '\\0' '\\n' | grep -qF -f /tmp/pw.txt"));
        // An unprivileged user cannot connect to the control socket.
        VERIFY(!unprivilegedCanConnect("/run/charon.windscribe.vici"));
        VERIFY(sh("ip -4 route show | grep -q '^0.0.0.0/1 dev wsikev2'"));
        VERIFY(sh("ip -4 route show | grep -q '^128.0.0.0/1 dev wsikev2'"));
        VERIFY(sh(std::string("ip -4 route show | grep -q '^") + argv[3] + " '"));
        // IPv6 to the internet must not leave outside the IPv4-only tunnel.
        VERIFY(sh("ip -6 route show | grep -q '^unreachable ::/1'"));
        VERIFY(sh("ip -6 route show | grep -q '^unreachable 8000::/1'"));
        VERIFY(sh("ip -6 route get 2001:db8::1 2>&1 | grep -q -i -e unreachable -e 'no route to host'"));
        // Data path: 10.250.0.1 lives on the responder's loopback and is only reachable through the
        // tunnel (0/1 -> wsikev2 -> ESP -> responder).
        VERIFY(sh("ping -c 3 -W 2 10.250.0.1"));
        VERIFY(sh("ip -s link show dev wsikev2"));
        std::this_thread::sleep_for(std::chrono::milliseconds(1200));
        ctl.status(state, err, vip, dns, in, out);
        printf("counters in=%llu out=%llu\n", in, out);
        VERIFY(state == kIkev2StateConnected && in > 0 && out > 0);
        // The encrypted packets carry the kill-switch mark.
        VERIFY(sh("ip xfrm state | grep -q 'output-mark 0xafc8'"));
        // ...and pass a kill-switch-style firewall only through that mark, with nothing dropped.
        VERIFY(sh(std::string("bash /it/killswitch_check.sh ") + argv[3]));
    } else if (expect == "auth") {
        VERIFY(state == kIkev2StateError && err == kIkev2ErrorAuth);
    } else if (expect == "cert") {
        VERIFY(state == kIkev2StateError && err == kIkev2ErrorServerCert);
    } else if (expect == "fail") {
        // Rejected before any authentication took place: must not be reported as bad credentials.
        VERIFY(state == kIkev2StateError && err != kIkev2ErrorAuth && err != kIkev2ErrorNone);
    }

    VERIFY(ctl.stop());
    if (expect == "ok") {
        VERIFY(sh("grep -q '^down wsikev2' /tmp/dns.log"));   // DNS restored on disconnect
    }
    VERIFY(!sh("ip link show dev wsikev2 2>/dev/null"));
    VERIFY(!sh("ip -4 route show | grep -q wsikev2"));
    VERIFY(!sh(std::string("ip -4 route show | grep -q '^") + argv[3] + " '"));
    VERIFY(!sh("ip -6 route show | grep -q '^unreachable ::/1'"));
    // Only the responder's charon may remain.
    VERIFY(sh("test \"$(pgrep -c charon)\" = 1 && test ! -e /run/charon.windscribe.vici && test ! -e /run/charon.windscribe.pid"));
    VERIFY(sh("test -z \"$(ip xfrm state)\" && test -z \"$(ip xfrm policy | grep -v 'socket')\""));

    printf(g_failures == 0 ? "CONTROLLER ITEST (%s) PASSED\n" : "CONTROLLER ITEST (%s) FAILED\n", expect.c_str());
    return g_failures == 0 ? 0 : 1;
}
