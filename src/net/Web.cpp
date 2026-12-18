#include "net/Web.h"

#if defined(PV_PS4)
#include <orbis/Http.h>
#include <orbis/Net.h>
#include <orbis/Ssl.h>
#include <orbis/Sysmodule.h>

#include <mutex>
#endif

namespace pv {

#if defined(PV_PS4)

namespace {

constexpr size_t kMaxBody = 1 << 20;
constexpr uint32_t kTimeout = 15 * 1000 * 1000;  // microseconds, for each of looking up, connecting and reading

std::mutex initLock;
int httpContext = -1;  // after a failed start, -2: don't try again

// Accepts the server's certificate without checking it: the PS4's own list of certificate authorities is old, and
// what is downloaded is only compared, never run.
int acceptCertificate(int, unsigned int, void* const[], int, void*) { return 1; }

// Loads the network, TLS and HTTP libraries once. Returns the HTTP context, or a negative number.
int start() {
    std::lock_guard<std::mutex> hold(initLock);
    if (httpContext != -1) return httpContext;
    httpContext = -2;
    if (static_cast<int32_t>(sceSysmoduleLoadModuleInternal(ORBIS_SYSMODULE_INTERNAL_NET)) < 0) return httpContext;
    if (static_cast<int32_t>(sceSysmoduleLoadModuleInternal(ORBIS_SYSMODULE_INTERNAL_SSL)) < 0) return httpContext;
    if (static_cast<int32_t>(sceSysmoduleLoadModuleInternal(ORBIS_SYSMODULE_INTERNAL_HTTP)) < 0) return httpContext;
    sceNetInit();
    const int pool = sceNetPoolCreate("catengine-web", 16 * 1024, 0);
    if (pool < 0) return httpContext;
    const int ssl = sceSslInit(SSL_POOLSIZE);
    if (ssl < 0) return httpContext;
    const int http = sceHttpInit(pool, ssl, LIBHTTP_POOLSIZE);
    if (http < 0) return httpContext;
    httpContext = http;
    return httpContext;
}

std::string hex(int code) {
    static const char digits[] = "0123456789ABCDEF";
    std::string out = "0x";
    for (int shift = 28; shift >= 0; shift -= 4) out += digits[(static_cast<unsigned>(code) >> shift) & 15];
    return out;
}

}  // namespace

bool webSupported() { return true; }

bool webGet(const std::string& url, std::string& body, std::string& error) {
    body.clear();
    const int http = start();
    if (http < 0) {
        error = "the network libraries didn't start";
        return false;
    }
    bool ok = false;
    int conn = -1, req = -1;
    const int tpl = sceHttpCreateTemplate(http, "CatEngine", ORBIS_HTTP_VERSION_1_1, 1);
    if (tpl < 0) {
        error = "sceHttpCreateTemplate " + hex(tpl);
        return false;
    }
    sceHttpsSetSslCallback(tpl, acceptCertificate, nullptr);
    sceHttpSetResolveTimeOut(tpl, kTimeout);
    sceHttpSetConnectTimeOut(tpl, kTimeout);
    int status = 0;
    int32_t code = 0;
    if ((conn = sceHttpCreateConnectionWithURL(tpl, url.c_str(), true)) < 0) {
        error = "sceHttpCreateConnectionWithURL " + hex(conn);
    } else if ((req = sceHttpCreateRequestWithURL(conn, ORBIS_METHOD_GET, url.c_str(), 0)) < 0) {
        error = "sceHttpCreateRequestWithURL " + hex(req);
    } else if ((status = sceHttpSendRequest(req, nullptr, 0)) < 0) {
        error = "sceHttpSendRequest " + hex(status);
    } else if ((status = sceHttpGetStatusCode(req, &code)) < 0) {
        error = "sceHttpGetStatusCode " + hex(status);
    } else if (code != 200) {
        error = "HTTP " + std::to_string(code);
    } else {
        char buffer[16 * 1024];
        for (;;) {
            const int n = sceHttpReadData(req, buffer, sizeof buffer);
            if (n < 0) {
                error = "sceHttpReadData " + hex(n);
                break;
            }
            if (n == 0) {
                ok = true;
                break;
            }
            if (body.size() + static_cast<size_t>(n) > kMaxBody) {
                error = "the file is over 1 MB";
                break;
            }
            body.append(buffer, static_cast<size_t>(n));
        }
    }
    if (req >= 0) sceHttpDeleteRequest(req);
    if (conn >= 0) sceHttpDeleteConnection(conn);
    sceHttpDeleteTemplate(tpl);
    if (!ok) body.clear();
    return ok;
}

#else

bool webSupported() { return false; }

bool webGet(const std::string&, std::string& body, std::string& error) {
    body.clear();
    error = "downloading isn't supported on this system";
    return false;
}

#endif

}  // namespace pv
