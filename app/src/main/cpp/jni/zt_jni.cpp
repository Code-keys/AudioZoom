/**
 * libzt Android JNI wrapper
 *
 * Bridges Java (com.example.ztjni.ZtNode) to the libzt C API. Demonstrates:
 *   - starting a ZeroTier node
 *   - joining a virtual network
 *   - waiting for and retrieving the assigned IPv4/IPv6 address
 *   - (optional) opening a TCP connection over the virtual network
 *
 * Link against the prebuilt aarch64 Android libzt (see CMakeLists.txt).
 */

#include <jni.h>
#include <android/log.h>

#include "ZeroTierSockets.h"

#include <atomic>
#include <endian.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define LOG_TAG "libzt-jni"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

static std::atomic<bool> g_node_online(false);
static std::atomic<bool> g_node_started(false);

// ---------------------------------------------------------------------------
// Event handler (called from a libzt-internal thread)
// ---------------------------------------------------------------------------
static void on_zts_event(void* msgPtr)
{
    zts_event_msg_t* msg = (zts_event_msg_t*)msgPtr;
    switch (msg->event_code) {
        case ZTS_EVENT_NODE_ONLINE:
            g_node_online = true;
            LOGI("ZTS_EVENT_NODE_ONLINE: node_id=%llx",
                 (unsigned long long)msg->node->node_id);
            break;
        case ZTS_EVENT_NODE_OFFLINE:
            g_node_online = false;
            LOGW("ZTS_EVENT_NODE_OFFLINE: check physical connectivity");
            break;
        case ZTS_EVENT_NETWORK_NOT_FOUND:
            LOGW("ZTS_EVENT_NETWORK_NOT_FOUND: net_id=%llx",
                 (unsigned long long)msg->network->net_id);
            break;
        case ZTS_EVENT_NETWORK_ACCESS_DENIED:
            LOGW("ZTS_EVENT_NETWORK_ACCESS_DENIED: net_id=%llx (authorize this node)",
                 (unsigned long long)msg->network->net_id);
            break;
        case ZTS_EVENT_NETWORK_READY_IP4:
            LOGI("ZTS_EVENT_NETWORK_READY_IP4: net_id=%llx",
                 (unsigned long long)msg->network->net_id);
            break;
        case ZTS_EVENT_ADDR_ADDED_IP4: {
            char ipstr[ZTS_INET6_ADDRSTRLEN] = { 0 };
            struct zts_sockaddr_in* in4 = (struct zts_sockaddr_in*)&(msg->addr->addr);
            zts_inet_ntop(ZTS_AF_INET, &(in4->sin_addr), ipstr, sizeof(ipstr));
            LOGI("ZTS_EVENT_ADDR_ADDED_IP4: net_id=%llx addr=%s",
                 (unsigned long long)msg->addr->net_id, ipstr);
            break;
        }
        case ZTS_EVENT_ADDR_ADDED_IP6: {
            char ipstr[ZTS_INET6_ADDRSTRLEN] = { 0 };
            struct zts_sockaddr_in6* in6 = (struct zts_sockaddr_in6*)&(msg->addr->addr);
            zts_inet_ntop(ZTS_AF_INET6, &(in6->sin6_addr), ipstr, sizeof(ipstr));
            LOGI("ZTS_EVENT_ADDR_ADDED_IP6: net_id=%llx addr=%s",
                 (unsigned long long)msg->addr->net_id, ipstr);
            break;
        }
        default:
            break;
    }
}

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------
static const char* copy_jstring(JNIEnv* env, jstring js, char* buf, size_t buflen)
{
    const char* utf = env->GetStringUTFChars(js, NULL);
    if (! utf) {
        return NULL;
    }
    snprintf(buf, buflen, "%s", utf);
    env->ReleaseStringUTFChars(js, utf);
    return buf;
}

// Poll until `zts_addr_is_assigned(net_id, family)` or timeout (ms). 0 = no timeout.
static int wait_for_addr(uint64_t net_id, unsigned int family, unsigned long timeout_ms)
{
    unsigned long elapsed = 0;
    while (! zts_addr_is_assigned(net_id, family)) {
        if (timeout_ms && elapsed >= timeout_ms) {
            return ZTS_ERR_NO_RESULT;
        }
        usleep(50 * 1000);
        elapsed += 50;
    }
    return ZTS_ERR_OK;
}

// ---------------------------------------------------------------------------
// JNI: com.example.ztjni.ZtNode
// ---------------------------------------------------------------------------

extern "C" JNIEXPORT jint JNICALL
Java_org_webrtc_zerochat_ZeroTierOne_nativeStart(JNIEnv* env, jclass, jstring jStoragePath)
{
    char path[1024] = { 0 };
    if (jStoragePath) {
        if (! copy_jstring(env, jStoragePath, path, sizeof(path))) {
            return ZTS_ERR_ARG;
        }
    }

    int rc = ZTS_ERR_OK;
    if (path[0]) {
        rc = zts_init_from_storage(path);
        if (rc != ZTS_ERR_OK) {
            LOGE("zts_init_from_storage(%s) failed: %d", path, rc);
            return rc;
        }
    }
    zts_init_set_event_handler(&on_zts_event);

    rc = zts_node_start();
    if (rc != ZTS_ERR_OK) {
        LOGE("zts_node_start() failed: %d", rc);
        return rc;
    }
    g_node_started = true;
    LOGI("node started (storage=%s)", path[0] ? path : "(in-memory)");
    return ZTS_ERR_OK;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_org_webrtc_zerochat_ZeroTierOne_nativeIsOnline(JNIEnv*, jclass)
{
    return g_node_started && zts_node_is_online() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jlong JNICALL
Java_org_webrtc_zerochat_ZeroTierOne_nativeGetNodeId(JNIEnv*, jclass)
{
    return (jlong)zts_node_get_id();
}

extern "C" JNIEXPORT jint JNICALL
Java_org_webrtc_zerochat_ZeroTierOne_nativeJoin(JNIEnv*, jclass, jlong jNetId)
{
    uint64_t net_id = (uint64_t) jNetId;
    int rc = zts_net_join(net_id);
    LOGI("zts_net_join(%llx) = %d", (unsigned long long)net_id, rc);
    return rc;
}

extern "C" JNIEXPORT jstring JNICALL
Java_org_webrtc_zerochat_ZeroTierOne_nativeWaitForAddr(JNIEnv* env, jclass, jlong jNetId,
                                                jint jFamily, jlong jTimeoutMs)
{
    uint64_t net_id = (uint64_t)jNetId;
    unsigned int family = (jFamily == 6) ? ZTS_AF_INET6 : ZTS_AF_INET;

    if (wait_for_addr(net_id, family, (unsigned long)jTimeoutMs) != ZTS_ERR_OK) {
        LOGW("timed out waiting for IPv%d on %llx", jFamily,
             (unsigned long long)net_id);
        return NULL;
    }
    char ipstr[ZTS_IP_MAX_STR_LEN] = { 0 };
    if (zts_addr_get_str(net_id, family, ipstr, ZTS_IP_MAX_STR_LEN) != ZTS_ERR_OK) {
        return NULL;
    }
    LOGI("assigned IPv%d on %llx: %s", jFamily, (unsigned long long)net_id, ipstr);
    return env->NewStringUTF(ipstr);
}

/**
 * Optional demo: open a TCP socket over the ZeroTier virtual network and
 * connect to `ip:port`. Call from a worker thread. Returns the socket fd
 * (>= 0) or a negative ZTS_ERR_* / -1 on failure. Close with nativeClose().
 */
extern "C" JNIEXPORT jint JNICALL
Java_org_webrtc_zerochat_ZeroTierOne_nativeTcpConnect(JNIEnv* env, jclass, jstring jIp,
                                               jint jPort)
{
    char ip[64] = { 0 };
    if (! copy_jstring(env, jIp, ip, sizeof(ip)) || jPort <= 0 || jPort > 65535) {
        return ZTS_ERR_ARG;
    }

    int fd = zts_bsd_socket(ZTS_AF_INET, ZTS_SOCK_STREAM, 0);
    if (fd < 0) {
        return fd;
    }

    struct zts_sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = ZTS_AF_INET;
    addr.sin_port = htobe16((uint16_t)jPort);
    if (zts_inet_pton(ZTS_AF_INET, ip, &addr.sin_addr) != 1) {
        zts_bsd_close(fd);
        return ZTS_ERR_ARG;
    }

    int rc = zts_bsd_connect(fd, (struct zts_sockaddr*)&addr, sizeof(addr));
    if (rc != ZTS_ERR_OK) {
        LOGE("connect to %s:%d failed: %d", ip, jPort, rc);
        zts_bsd_close(fd);
        return rc;
    }
    LOGI("connected to %s:%d (fd=%d)", ip, jPort, fd);
    return fd;
}

extern "C" JNIEXPORT jint JNICALL
Java_org_webrtc_zerochat_ZeroTierOne_nativeClose(JNIEnv*, jclass, jint jFd)
{
    return zts_bsd_close(jFd);
}

extern "C" JNIEXPORT jint JNICALL
Java_org_webrtc_zerochat_ZeroTierOne_nativeStop(JNIEnv*, jclass)
{
    g_node_online = false;
    g_node_started = false;
    return zts_node_stop();
}