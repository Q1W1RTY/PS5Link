// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_SOCK_H
#define CHIAKI_SOCK_H

#include "common.h"
#include "log.h"

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifdef _WIN32
#include <winsock2.h>
typedef SOCKET chiaki_socket_t;
#define CHIAKI_SOCKET_IS_INVALID(s) ((s) == INVALID_SOCKET)
#define CHIAKI_INVALID_SOCKET INVALID_SOCKET
#define CHIAKI_SOCKET_CLOSE(s) closesocket(s)
#define CHIAKI_SOCKET_ERROR_FMT "%d"
#define CHIAKI_SOCKET_ERROR_VALUE (WSAGetLastError())
#define CHIAKI_SOCKET_EINPROGRESS (WSAGetLastError() == WSAEWOULDBLOCK)
#define CHIAKI_SOCKET_BUF_TYPE char*
#else
#include <unistd.h>
#include <errno.h>
typedef int chiaki_socket_t;
#define CHIAKI_SOCKET_IS_INVALID(s) ((s) < 0)
#define CHIAKI_INVALID_SOCKET (-1)
#define CHIAKI_SOCKET_CLOSE(s) close(s)
#define CHIAKI_SOCKET_ERROR_FMT "%s"
#define CHIAKI_SOCKET_ERROR_VALUE (strerror(errno))
#define CHIAKI_SOCKET_EINPROGRESS (errno == EINPROGRESS)
#define CHIAKI_SOCKET_BUF_TYPE void *
#endif

CHIAKI_EXPORT ChiakiErrorCode chiaki_socket_set_nonblock(chiaki_socket_t sock, bool nonblock);
CHIAKI_EXPORT void chiaki_socket_bypass_tun(chiaki_socket_t sock, const struct sockaddr *peer, ChiakiLog *log);
CHIAKI_EXPORT void chiaki_socket_log_route(chiaki_socket_t sock, const char *purpose, ChiakiLog *log);
CHIAKI_EXPORT bool chiaki_socket_resolve_direct_ipv4(const char *host, char *out_ip, size_t out_ip_len, ChiakiLog *log);
CHIAKI_EXPORT void *chiaki_curl_apply_direct_route(void *curl_handle, const char *url, ChiakiLog *log);
CHIAKI_EXPORT void chiaki_curl_free_direct_route(void *route_ctx);
CHIAKI_EXPORT ChiakiErrorCode chiaki_http_direct_request(bool is_post, const char *url, const char *auth_header,
	const char *content_type, const char *body, long timeout_ms, long *out_http_code,
	char **out_response, size_t *out_response_len, char *out_error, size_t out_error_len, ChiakiLog *log);
CHIAKI_EXPORT uint32_t chiaki_socket_apply_qos(chiaki_socket_t sock, ChiakiLog *log);
CHIAKI_EXPORT void chiaki_socket_remove_qos(chiaki_socket_t sock, uint32_t flow_id);

#ifdef __cplusplus
}
#endif

#endif //CHIAKI_SOCK_H
