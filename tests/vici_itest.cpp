// Sealed integration test: runs a private charon exactly as the helper does (generated strongswan.conf,
// STRONGSWAN_CONF env, /run/charon.windscribe.* paths) and drives it with our own VICI client.
// Meant to run inside `docker run --network none` so nothing can leave the container: the IKE
// initiation targets 192.0.2.10 (TEST-NET-1) in a namespace without any route.

#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

#include "ikev2_config.h"
#include "vici_client.h"

static int g_failures = 0;
#define VERIFY(expr) do { if (!(expr)) { ++g_failures; fprintf(stderr, "FAILED line %d: %s\n", __LINE__, #expr); } \
                          else { printf("ok: %s\n", #expr); } } while (0)

static bool writeFile(const std::string &path, const std::string &content)
{
    std::ofstream f(path, std::ios::trunc);
    f << content;
    return static_cast<bool>(f);
}

static std::string readFile(const std::string &path)
{
    std::ifstream f(path);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

int main(int argc, char **argv)
{
    const std::string charon = argc > 1 ? argv[1] : "/usr/sbin/charon-systemd";
    const auto paths = ikev2::makeDaemonPaths();
    VERIFY(writeFile(paths.confFile, ikev2::buildStrongswanConf(paths)));
    VERIFY(writeFile(paths.resolvFile, ""));

    // XFRM interface, as the helper creates it.
    const std::string ifId = std::to_string(ikev2::kIfId);
    VERIFY(system(("ip link add wsikev2 type xfrm if_id " + ifId).c_str()) == 0);
    VERIFY(system("ip link set dev wsikev2 mtu 1400 up") == 0);

    const pid_t pid = fork();
    if (pid == 0) {
        setenv("STRONGSWAN_CONF", paths.confFile.c_str(), 1);
        execl(charon.c_str(), charon.c_str(), static_cast<char *>(nullptr));
        _exit(127);
    }

    vici::Client client;
    bool connected = false;
    for (int i = 0; i < 100 && !connected; ++i) {
        connected = client.connect(paths.viciSocket, 500);
        if (!connected) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }
    VERIFY(connected);
    if (!connected) {
        fprintf(stderr, "%s\n", readFile(paths.logFile).c_str());
        kill(pid, SIGKILL);
        return 1;
    }

    vici::Section resp;
    VERIFY(client.request("version", vici::Section(), resp, 3000));
    if (const std::string *v = resp.get("version")) {
        printf("charon version: %s\n", v->c_str());
    }

    // Loaded plugins must include everything the connection needs.
    std::vector<vici::Section> events;
    VERIFY(client.request("get-algorithms", vici::Section(), resp, 3000));
    std::string algos;
    for (const auto &e : resp.elements()) {
        if (e.kind == vici::Element::Kind::Section) {
            for (const auto &kv : e.sub.front().elements()) {
                algos += e.name + ":" + kv.name + "(" + kv.value + ") ";
            }
        }
    }
    printf("algorithms: %s\n", algos.c_str());
    VERIFY(algos.find("HASH_MD4") != std::string::npos);           // MSCHAPv2 needs MD4
    VERIFY(algos.find("AES_GCM_16") != std::string::npos);
    VERIFY(algos.find("ECP_384") != std::string::npos);
    VERIFY(algos.find("PRF_HMAC_SHA2_384") != std::string::npos);

    // CA bundle, exactly as the helper loads it.
    std::string bundle;
    for (const auto &p : ikev2::caBundleCandidates()) {
        bundle = readFile(p);
        if (!bundle.empty()) {
            break;
        }
    }
    const auto certs = ikev2::splitPemCertificates(bundle);
    std::size_t loaded = 0;
    for (const auto &cert : certs) {
        if (client.request("load-cert", ikev2::buildLoadCaCertMessage(cert), resp, 3000) && vici::Client::isSuccess(resp)) {
            ++loaded;
        }
    }
    printf("CA certificates loaded: %zu of %zu\n", loaded, certs.size());
    VERIFY(certs.size() > 50 && loaded == certs.size());

    std::string err;
    VERIFY(client.request("load-shared", ikev2::buildLoadSharedMessage("testuser", "testpass"), resp, 3000) &&
           vici::Client::isSuccess(resp, &err));
    ikev2::ConnParams params;
    params.remoteId = "test-001.example.com";
    params.serverIp = "192.0.2.10";
    params.username = "testuser";
    const bool loadOk = client.request("load-conn", ikev2::buildLoadConnMessage(params), resp, 3000) &&
                        vici::Client::isSuccess(resp, &err);
    if (!loadOk) {
        fprintf(stderr, "load-conn: %s\n", err.c_str());
    }
    VERIFY(loadOk);

    // The loaded connection as charon sees it.
    vici::Section listArgs;
    VERIFY(client.streamedRequest("list-conns", "list-conn", listArgs, events, resp, 3000));
    VERIFY(events.size() == 1 && events.front().section("windscribe") != nullptr);

    VERIFY(client.request("initiate", ikev2::buildInitiateMessage(), resp, 3000) && vici::Client::isSuccess(resp, &err));

    // Poll like the helper; the attempt must end with no SA (no route in this namespace).
    bool sawConnecting = false;
    bool gone = false;
    for (int i = 0; i < 120 && !gone; ++i) {
        VERIFY(client.streamedRequest("list-sas", "list-sa", ikev2::buildListSasMessage(), events, resp, 3000));
        const auto info = ikev2::parseListSaEvents(events);
        sawConnecting = sawConnecting || info.state == ikev2::SaState::Connecting;
        gone = (i > 2 && info.state == ikev2::SaState::None);
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
    printf("saw CONNECTING: %d, SA gone: %d\n", sawConnecting, gone);
    VERIFY(gone);
    const std::string log = readFile(paths.logFile);
    printf("classified failure: %d (0=unknown 1=auth 2=cert 3=unreachable)\n", static_cast<int>(ikev2::classifyFailure(log)));

    VERIFY(client.request("terminate", ikev2::buildTerminateMessage(), resp, 3000));
    client.close();

    kill(pid, SIGTERM);
    int status = 0;
    for (int i = 0; i < 50; ++i) {
        if (waitpid(pid, &status, WNOHANG) == pid) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    VERIFY(kill(pid, 0) != 0);
    VERIFY(system("ip link delete wsikev2") == 0);

    printf("---- charon log ----\n%s\n", log.c_str());
    printf(g_failures == 0 ? "VICI ITEST PASSED\n" : "VICI ITEST FAILED (%d)\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
