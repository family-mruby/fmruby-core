// The ways into lwIP before lwIP has been started: an ordinary failure.
//
// esp_netif_init(), which starts lwIP's own task and its mailbox, is called
// by wifi_task.c, and only when WiFi is on. lwIP itself does not check: a
// name lookup or a new socket before that posts to a mailbox that is not
// there (tcpip.c has an LWIP_ASSERT for it, which our builds leave out) and
// the board reboots.
//
// Everything else in the sockets API needs a descriptor, so these two are
// all the ways in: TCPSocket, TCPServer, UDPSocket and SSLSocket
// (picoruby-socket), Zenoh's links and mbedtls_net_connect go through them.
// main/CMakeLists.txt links them in with --wrap, one place for every caller,
// the ones in checkouts we do not edit included.
#include <errno.h>
#include <stdbool.h>

#include "arch/sys_arch.h"
#include "lwip/netdb.h"
#include "lwip/sockets.h"

#include "fmrb_log.h"

static const char *TAG = "net_guard";

int __real_lwip_socket(int domain, int type, int protocol);
int __real_lwip_getaddrinfo(const char *nodename, const char *servname,
                            const struct addrinfo *hints, struct addrinfo **res);

// The question esp_netif_init() asks to know whether it has run. lwIP's task
// answers it from its first line on, and tcpip_init() makes the mailbox
// before that task, so "yes" means the mailbox is there.
static bool lwip_started(void)
{
    if (sys_thread_tcpip(LWIP_CORE_IS_TCPIP_INITIALIZED)) return true;
    FMRB_LOGW(TAG, "network not started (WiFi is off)");
    return false;
}

int __wrap_lwip_socket(int domain, int type, int protocol)
{
    if (!lwip_started()) {
        errno = ENETDOWN;
        return -1;
    }
    return __real_lwip_socket(domain, type, protocol);
}

int __wrap_lwip_getaddrinfo(const char *nodename, const char *servname,
                            const struct addrinfo *hints, struct addrinfo **res)
{
    if (!lwip_started()) {
        if (res) *res = NULL;
        errno = ENETDOWN;
        return EAI_FAIL;
    }
    return __real_lwip_getaddrinfo(nodename, servname, hints, res);
}
