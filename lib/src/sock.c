// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <chiaki/sock.h>
#include <chiaki/time.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>

#ifdef _WIN32
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <string.h>
#include <wctype.h>
#include <curl/curl.h>
#include <json-c/json_object.h>
#include <json-c/json_tokener.h>

typedef struct ps5link_qos_version_t {
	USHORT MajorVersion;
	USHORT MinorVersion;
} Ps5LinkQosVersion;

typedef BOOL (WINAPI *FnQOSCreateHandle)(Ps5LinkQosVersion *Version, PHANDLE QOSHandle);
typedef BOOL (WINAPI *FnQOSAddSocketToFlow)(HANDLE QOSHandle, SOCKET Socket, struct sockaddr *DestAddr,
	DWORD TrafficType, DWORD Flags, PULONG FlowId);
typedef BOOL (WINAPI *FnQOSRemoveSocketFromFlow)(HANDLE QOSHandle, SOCKET Socket, ULONG FlowId, DWORD Flags);

static HANDLE ps5link_get_qwave_handle(FnQOSAddSocketToFlow *out_add_flow, FnQOSRemoveSocketFromFlow *out_remove_flow)
{
	static LONG init_state = 0; // 0=uninit, 1=initing, 2=done
	static HANDLE qos_handle = NULL;
	static FnQOSAddSocketToFlow add_flow_fn = NULL;
	static FnQOSRemoveSocketFromFlow remove_flow_fn = NULL;

	if(InterlockedCompareExchange(&init_state, 1, 0) == 0)
	{
		HMODULE lib = LoadLibraryExW(L"qwave.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
		if(lib)
		{
			FnQOSCreateHandle create_fn = (FnQOSCreateHandle)(void *)GetProcAddress(lib, "QOSCreateHandle");
			add_flow_fn = (FnQOSAddSocketToFlow)(void *)GetProcAddress(lib, "QOSAddSocketToFlow");
			remove_flow_fn = (FnQOSRemoveSocketFromFlow)(void *)GetProcAddress(lib, "QOSRemoveSocketFromFlow");
			if(create_fn && add_flow_fn)
			{
				Ps5LinkQosVersion ver = { 1, 0 };
				if(!create_fn(&ver, &qos_handle))
					qos_handle = NULL;
			}
		}
		InterlockedExchange(&init_state, 2);
	}
	else
	{
		while(InterlockedCompareExchange(&init_state, 2, 2) != 2)
			Sleep(0);
	}
	if(out_add_flow)
		*out_add_flow = add_flow_fn;
	if(out_remove_flow)
		*out_remove_flow = remove_flow_fn;
	return qos_handle;
}

static bool wcs_contains_ci(const WCHAR *haystack, const WCHAR *needle)
{
	if(!haystack || !needle)
		return false;
	const size_t nlen = wcslen(needle);
	if(nlen == 0)
		return true;
	for(const WCHAR *p = haystack; *p; ++p)
	{
		size_t i = 0;
		while(i < nlen && p[i] && towlower(p[i]) == towlower(needle[i]))
			++i;
		if(i == nlen)
			return true;
	}
	return false;
}

static bool adapter_is_virtual_or_tun(const IP_ADAPTER_ADDRESSES *aa)
{
	if(aa->IfType == IF_TYPE_PROP_VIRTUAL || aa->IfType == IF_TYPE_TUNNEL || aa->IfType == IF_TYPE_SOFTWARE_LOOPBACK)
		return true;
	static const WCHAR *const kVirtualNames[] = {
		L"wintun", L"tunnel", L"meta", L"clash", L"mihomo", L"sing-box", L"singbox",
		L"prizrak", L"nekoray", L"hiddify", L"v2ray", L"xray", L"amnezia",
		L"hyper-v", L"virtual", L"vmware", L"virtualbox", L"tap-", L"wireguard",
		L"zerotier", L"tailscale", L"radmin", L"hamachi", L"nordlynx", L"openvpn"
	};
	for(size_t i = 0; i < sizeof(kVirtualNames) / sizeof(kVirtualNames[0]); ++i)
	{
		if(wcs_contains_ci(aa->FriendlyName, kVirtualNames[i]) || wcs_contains_ci(aa->Description, kVirtualNames[i]))
			return true;
	}
	return false;
}

static bool adapter_is_fake_tun(const IP_ADAPTER_ADDRESSES *aa)
{
	if(aa->OperStatus != IfOperStatusUp)
		return false;
	if(aa->IfType == IF_TYPE_PROP_VIRTUAL || aa->IfType == IF_TYPE_TUNNEL || aa->IfType == IF_TYPE_OTHER)
	{
		if(wcs_contains_ci(aa->FriendlyName, L"meta") || wcs_contains_ci(aa->FriendlyName, L"clash")
			|| wcs_contains_ci(aa->FriendlyName, L"mihomo") || wcs_contains_ci(aa->FriendlyName, L"sing")
			|| wcs_contains_ci(aa->FriendlyName, L"prizrak") || wcs_contains_ci(aa->FriendlyName, L"nekoray")
			|| wcs_contains_ci(aa->FriendlyName, L"hiddify") || wcs_contains_ci(aa->FriendlyName, L"v2ray")
			|| wcs_contains_ci(aa->FriendlyName, L"xray")
			|| wcs_contains_ci(aa->Description, L"wintun") || wcs_contains_ci(aa->Description, L"meta")
			|| wcs_contains_ci(aa->Description, L"clash") || wcs_contains_ci(aa->Description, L"mihomo")
			|| wcs_contains_ci(aa->Description, L"sing") || wcs_contains_ci(aa->Description, L"prizrak"))
			return true;
	}
	for(const IP_ADAPTER_UNICAST_ADDRESS *ua = aa->FirstUnicastAddress; ua; ua = ua->Next)
	{
		if(ua->Address.lpSockaddr && ua->Address.lpSockaddr->sa_family == AF_INET)
		{
			const uint32_t ip = ntohl(((const struct sockaddr_in *)ua->Address.lpSockaddr)->sin_addr.s_addr);
			// 198.18.0.0/15 is standard Clash/Mihomo/sing-box/Prizrak Fake-IP TUN range
			if((ip & 0xfffe0000u) == 0xc6120000u)
				return true;
		}
	}
	return false;
}

static bool adapter_is_physical_ipv4_with_gateway(const IP_ADAPTER_ADDRESSES *aa)
{
	if(aa->OperStatus != IfOperStatusUp)
		return false;
	if(aa->IfType != IF_TYPE_ETHERNET_CSMACD && aa->IfType != IF_TYPE_IEEE80211)
		return false;
	if(adapter_is_virtual_or_tun(aa))
		return false;
	if(!aa->FirstGatewayAddress || !aa->IfIndex)
		return false;
	for(const IP_ADAPTER_GATEWAY_ADDRESS_LH *gw = aa->FirstGatewayAddress; gw; gw = gw->Next)
	{
		if(gw->Address.lpSockaddr && gw->Address.lpSockaddr->sa_family == AF_INET)
		{
			const struct sockaddr_in *sin = (const struct sockaddr_in *)gw->Address.lpSockaddr;
			if(sin->sin_addr.s_addr != 0)
				return true;
		}
	}
	return false;
}

static bool bypass_tun_env_enabled(void)
{
	char enable[2];
	return GetEnvironmentVariableA("PS5LINK_BYPASS_TUN", enable, sizeof(enable)) == 1 && enable[0] == '1';
}

static bool ipv4_is_fake_ip_be(DWORD addr_be)
{
	return (ntohl(addr_be) & 0xfffe0000u) == 0xc6120000u;
}

static bool ipv4_is_bypasable_unicast_be(DWORD addr_be)
{
	const uint32_t ip = ntohl(addr_be);
	if(ip == 0 || (ip >> 24) == 127 || ip >= 0xe0000000u)
		return false;
	if((ip & 0xfffe0000u) == 0xc6120000u)
		return false;
	return true;
}

static ULONG find_physical_ipv4_interface_for_route(ULONG routed_if, bool *out_bypassed_tun, bool *out_any_fake_tun,
	WCHAR *out_name, size_t out_chars)
{
	if(out_bypassed_tun)
		*out_bypassed_tun = false;
	if(out_any_fake_tun)
		*out_any_fake_tun = false;

	ULONG buf_len = 32768;
	IP_ADAPTER_ADDRESSES *addrs = (IP_ADAPTER_ADDRESSES *)malloc(buf_len);
	if(!addrs)
		return 0;
	const ULONG flags = GAA_FLAG_INCLUDE_GATEWAYS | GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST;
	ULONG ret = GetAdaptersAddresses(AF_INET, flags, NULL, addrs, &buf_len);
	if(ret == ERROR_BUFFER_OVERFLOW)
	{
		free(addrs);
		addrs = (IP_ADAPTER_ADDRESSES *)malloc(buf_len);
		if(!addrs)
			return 0;
		ret = GetAdaptersAddresses(AF_INET, flags, NULL, addrs, &buf_len);
	}
	if(ret != NO_ERROR)
	{
		free(addrs);
		return 0;
	}

	bool routed_is_fake_tun = false;
	bool routed_is_physical = false;
	bool any_fake_tun = false;
	WCHAR routed_name[128] = {0};
	ULONG best_if = 0;
	ULONG best_metric = 0xffffffffu;
	WCHAR best_name[128] = {0};

	for(const IP_ADAPTER_ADDRESSES *aa = addrs; aa; aa = aa->Next)
	{
		if(adapter_is_fake_tun(aa))
		{
			any_fake_tun = true;
			if(routed_if && aa->IfIndex == routed_if)
				routed_is_fake_tun = true;
		}
		if(!adapter_is_physical_ipv4_with_gateway(aa))
			continue;
		if(routed_if && aa->IfIndex == routed_if)
		{
			routed_is_physical = true;
			if(aa->FriendlyName)
			{
				wcsncpy(routed_name, aa->FriendlyName, 127);
				routed_name[127] = L'\0';
			}
		}
		// Prefer wired Ethernet over Wi-Fi if metrics tie
		const ULONG score = aa->Ipv4Metric * 2u + (aa->IfType == IF_TYPE_IEEE80211 ? 1u : 0u);
		if(score < best_metric)
		{
			best_metric = score;
			best_if = aa->IfIndex;
			if(aa->FriendlyName)
			{
				wcsncpy(best_name, aa->FriendlyName, 127);
				best_name[127] = L'\0';
			}
		}
	}
	free(addrs);

	if(out_any_fake_tun)
		*out_any_fake_tun = any_fake_tun;

	ULONG chosen_if = 0;
	const WCHAR *chosen_name = NULL;
	if(routed_if == 0)
	{
		chosen_if = best_if;
		chosen_name = best_name;
		if(out_bypassed_tun)
			*out_bypassed_tun = any_fake_tun;
	}
	else if(routed_is_fake_tun)
	{
		chosen_if = best_if;
		chosen_name = best_name;
		if(out_bypassed_tun)
			*out_bypassed_tun = (best_if != 0);
	}
	else if(routed_is_physical)
	{
		chosen_if = routed_if;
		chosen_name = routed_name;
		if(out_bypassed_tun)
			*out_bypassed_tun = false;
	}

	if(chosen_if && out_name && out_chars > 0 && chosen_name)
	{
		wcsncpy(out_name, chosen_name, out_chars - 1);
		out_name[out_chars - 1] = L'\0';
	}
	return chosen_if;
}

typedef struct direct_dns_cache_entry_t {
	char host[256];
	char ip[INET_ADDRSTRLEN];
	uint64_t expires_ms;
} DirectDnsCacheEntry;

#define DIRECT_DNS_CACHE_SIZE 64
static INIT_ONCE g_dns_cache_once = INIT_ONCE_STATIC_INIT;
static CRITICAL_SECTION g_dns_cache_cs;
static DirectDnsCacheEntry g_dns_cache[DIRECT_DNS_CACHE_SIZE];
static size_t g_dns_cache_next = 0;

static BOOL CALLBACK dns_cache_init_cb(PINIT_ONCE once, PVOID param, PVOID *ctx)
{
	(void)once; (void)param; (void)ctx;
	InitializeCriticalSection(&g_dns_cache_cs);
	memset(g_dns_cache, 0, sizeof(g_dns_cache));
	return TRUE;
}

static bool dns_cache_lookup(const char *host, char *out_ip, size_t out_ip_len)
{
	InitOnceExecuteOnce(&g_dns_cache_once, dns_cache_init_cb, NULL, NULL);
	const uint64_t now = chiaki_time_now_monotonic_ms();
	bool found = false;
	EnterCriticalSection(&g_dns_cache_cs);
	for(size_t i = 0; i < DIRECT_DNS_CACHE_SIZE; ++i)
	{
		if(g_dns_cache[i].host[0] && g_dns_cache[i].expires_ms > now && _stricmp(g_dns_cache[i].host, host) == 0)
		{
			snprintf(out_ip, out_ip_len, "%s", g_dns_cache[i].ip);
			found = true;
			break;
		}
	}
	LeaveCriticalSection(&g_dns_cache_cs);
	return found;
}

static void dns_cache_store(const char *host, const char *ip, uint64_t ttl_sec)
{
	InitOnceExecuteOnce(&g_dns_cache_once, dns_cache_init_cb, NULL, NULL);
	if(ttl_sec < 30)
		ttl_sec = 30;
	if(ttl_sec > 300)
		ttl_sec = 300;
	const uint64_t expires = chiaki_time_now_monotonic_ms() + ttl_sec * 1000ULL;
	EnterCriticalSection(&g_dns_cache_cs);
	size_t slot = DIRECT_DNS_CACHE_SIZE;
	for(size_t i = 0; i < DIRECT_DNS_CACHE_SIZE; ++i)
	{
		if(g_dns_cache[i].host[0] && _stricmp(g_dns_cache[i].host, host) == 0)
		{
			slot = i;
			break;
		}
	}
	if(slot == DIRECT_DNS_CACHE_SIZE)
	{
		slot = g_dns_cache_next;
		g_dns_cache_next = (g_dns_cache_next + 1) % DIRECT_DNS_CACHE_SIZE;
	}
	snprintf(g_dns_cache[slot].host, sizeof(g_dns_cache[slot].host), "%s", host);
	snprintf(g_dns_cache[slot].ip, sizeof(g_dns_cache[slot].ip), "%s", ip);
	g_dns_cache[slot].expires_ms = expires;
	LeaveCriticalSection(&g_dns_cache_cs);
}

typedef struct direct_http_buf_t {
	char *data;
	size_t size;
	size_t max_size;
} DirectHttpBuf;

static size_t direct_http_write_cb(void *ptr, size_t size, size_t nmemb, void *userdata)
{
	DirectHttpBuf *buf = (DirectHttpBuf *)userdata;
	if(!buf || size == 0 || nmemb == 0)
		return 0;
	if(nmemb > ((size_t)-1) / size)
		return 0;
	const size_t bytes = size * nmemb;
	if(buf->max_size && (bytes > buf->max_size || buf->size > buf->max_size - bytes))
		return 0;
	char *next = (char *)realloc(buf->data, buf->size + bytes + 1);
	if(!next)
		return 0;
	buf->data = next;
	memcpy(buf->data + buf->size, ptr, bytes);
	buf->size += bytes;
	buf->data[buf->size] = '\0';
	return bytes;
}

static curl_socket_t doh_pinned_open_socket(void *user, curlsocktype purpose, struct curl_sockaddr *address)
{
	if(purpose != CURLSOCKTYPE_IPCXN || address->family != AF_INET)
		return CURL_SOCKET_BAD;
	const ULONG phys_if = user ? *(const ULONG *)user : 0;
	chiaki_socket_t sock = socket(address->family, address->socktype, address->protocol);
	if(CHIAKI_SOCKET_IS_INVALID(sock))
		return CURL_SOCKET_BAD;
	if(phys_if)
	{
		const DWORD if_be = htonl(phys_if);
		setsockopt(sock, IPPROTO_IP, IP_UNICAST_IF, (const char *)&if_be, sizeof(if_be));
	}
	return sock;
}

static bool host_is_safe_dns_name(const char *host)
{
	if(!host || !host[0])
		return false;
	size_t len = 0;
	for(const char *p = host; *p; ++p)
	{
		const unsigned char c = (unsigned char)*p;
		const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
			|| (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_';
		if(!ok)
			return false;
		if(++len > 253)
			return false;
	}
	return true;
}

static bool doh_query_direct_ipv4(const char *host, ULONG phys_if, const WCHAR *if_name,
	char *out_ip, size_t out_ip_len, uint64_t *out_ttl, ChiakiLog *log)
{
	if(!host_is_safe_dns_name(host) || !phys_if)
		return false;

	typedef struct doh_endpoint_t {
		const char *sni_host;
		const char *ip;
		const char *path;
	} DohEndpoint;
	static const DohEndpoint kEndpoints[] = {
		{ "cloudflare-dns.com", "1.1.1.1", "/dns-query" },
		{ "cloudflare-dns.com", "1.0.0.1", "/dns-query" },
		{ "dns.google", "8.8.8.8", "/resolve" },
	};

	for(size_t i = 0; i < sizeof(kEndpoints) / sizeof(kEndpoints[0]); ++i)
	{
		CURL *curl = curl_easy_init();
		if(!curl)
			continue;

		char url[512];
		snprintf(url, sizeof(url), "https://%s%s?name=%s&type=A", kEndpoints[i].sni_host, kEndpoints[i].path, host);

		char resolve_entry[128];
		snprintf(resolve_entry, sizeof(resolve_entry), "%s:443:%s", kEndpoints[i].sni_host, kEndpoints[i].ip);
		struct curl_slist *resolve_list = curl_slist_append(NULL, resolve_entry);
		struct curl_slist *headers = curl_slist_append(NULL, "Accept: application/dns-json");
		DirectHttpBuf body = { NULL, 0, 65536 };

		curl_easy_setopt(curl, CURLOPT_URL, url);
		curl_easy_setopt(curl, CURLOPT_PROXY, "");
		curl_easy_setopt(curl, CURLOPT_IPRESOLVE, CURL_IPRESOLVE_V4);
		curl_easy_setopt(curl, CURLOPT_RESOLVE, resolve_list);
		curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
		curl_easy_setopt(curl, CURLOPT_OPENSOCKETFUNCTION, doh_pinned_open_socket);
		curl_easy_setopt(curl, CURLOPT_OPENSOCKETDATA, &phys_if);
		curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, direct_http_write_cb);
		curl_easy_setopt(curl, CURLOPT_WRITEDATA, &body);
		curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, 2500L);
		curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, 3500L);
		curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
		curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
		curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
		curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);

		const CURLcode res = curl_easy_perform(curl);
		long http_code = 0;
		if(res == CURLE_OK)
			curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);

		curl_easy_cleanup(curl);
		curl_slist_free_all(headers);
		curl_slist_free_all(resolve_list);

		bool resolved = false;
		if(res == CURLE_OK && http_code == 200 && body.data && body.size > 0)
		{
			json_object *root = json_tokener_parse(body.data);
			if(root)
			{
				json_object *answers = NULL;
				if(json_object_object_get_ex(root, "Answer", &answers) && answers && json_object_is_type(answers, json_type_array))
				{
					const size_t n = json_object_array_length(answers);
					for(size_t j = 0; j < n; ++j)
					{
						json_object *ans = json_object_array_get_idx(answers, j);
						json_object *jtype = NULL;
						json_object *jdata = NULL;
						json_object *jttl = NULL;
						if(!ans || !json_object_object_get_ex(ans, "type", &jtype) || json_object_get_int(jtype) != 1)
							continue;
						if(!json_object_object_get_ex(ans, "data", &jdata) || !jdata)
							continue;
						const char *ip_str = json_object_get_string(jdata);
						struct in_addr parsed;
						if(!ip_str || inet_pton(AF_INET, ip_str, &parsed) != 1)
							continue;
						if(!ipv4_is_bypasable_unicast_be(parsed.s_addr))
							continue;
						snprintf(out_ip, out_ip_len, "%s", ip_str);
						if(out_ttl)
						{
							uint64_t ttl = 120;
							if(json_object_object_get_ex(ans, "TTL", &jttl) && jttl)
							{
								const int64_t raw_ttl = json_object_get_int64(jttl);
								if(raw_ttl > 0)
									ttl = (uint64_t)raw_ttl;
							}
							*out_ttl = ttl;
						}
						resolved = true;
						break;
					}
				}
				json_object_put(root);
			}
		}
		free(body.data);

		if(resolved)
		{
			if(log)
			{
				char utf8_name[128] = {0};
				if(if_name && if_name[0])
					WideCharToMultiByte(CP_UTF8, 0, if_name, -1, utf8_name, (int)(sizeof(utf8_name) - 1), NULL, NULL);
				CHIAKI_LOGI(log, "PS5Link resolved %s -> %s directly via DoH (%s) on interface #%lu (%s)",
					host, out_ip, kEndpoints[i].ip, (unsigned long)phys_if, utf8_name[0] ? utf8_name : "physical");
			}
			return true;
		}
	}
	return false;
}

static bool parse_url_host_port(const char *url, char *out_host, size_t out_host_len, uint16_t *out_port)
{
	if(!url || !out_host || out_host_len < 2 || !out_port)
		return false;
	const char *scheme_end = strstr(url, "://");
	if(!scheme_end)
		return false;
	const size_t scheme_len = (size_t)(scheme_end - url);
	uint16_t default_port = 443;
	if((scheme_len == 4 && _strnicmp(url, "http", 4) == 0) || (scheme_len == 2 && _strnicmp(url, "ws", 2) == 0))
		default_port = 80;
	else if((scheme_len == 5 && _strnicmp(url, "https", 5) == 0) || (scheme_len == 3 && _strnicmp(url, "wss", 3) == 0))
		default_port = 443;
	else
		return false;

	const char *host_start = scheme_end + 3;
	if(*host_start == '[')
		return false; // IPv6 literal not handled for IPv4 direct pinning
	const char *authority_end = strpbrk(host_start, "/?#");
	if(!authority_end)
		authority_end = host_start + strlen(host_start);
	const char *at = memchr(host_start, '@', (size_t)(authority_end - host_start));
	if(at)
		host_start = at + 1;
	const char *colon = memchr(host_start, ':', (size_t)(authority_end - host_start));
	const char *host_end = colon ? colon : authority_end;
	const size_t host_len = (size_t)(host_end - host_start);
	if(host_len == 0 || host_len >= out_host_len)
		return false;
	memcpy(out_host, host_start, host_len);
	out_host[host_len] = '\0';

	uint16_t port = default_port;
	if(colon && colon + 1 < authority_end)
	{
		unsigned long p = strtoul(colon + 1, NULL, 10);
		if(p == 0 || p > 65535)
			return false;
		port = (uint16_t)p;
	}
	*out_port = port;
	return true;
}

typedef struct chiaki_curl_direct_route_t {
	struct curl_slist *resolve_list;
	ChiakiLog *log;
} ChiakiCurlDirectRoute;

static curl_socket_t curl_direct_open_socket(void *user, curlsocktype purpose, struct curl_sockaddr *address)
{
	ChiakiCurlDirectRoute *ctx = (ChiakiCurlDirectRoute *)user;
	if(purpose != CURLSOCKTYPE_IPCXN)
		return CURL_SOCKET_BAD;
	chiaki_socket_t sock = socket(address->family, address->socktype, address->protocol);
	if(CHIAKI_SOCKET_IS_INVALID(sock))
		return CURL_SOCKET_BAD;
	chiaki_socket_bypass_tun(sock, &address->addr, ctx ? ctx->log : NULL);
	return sock;
}
#endif

CHIAKI_EXPORT uint32_t chiaki_socket_apply_qos(chiaki_socket_t sock, ChiakiLog *log)
{
#ifdef _WIN32
	if(CHIAKI_SOCKET_IS_INVALID(sock))
		return 0;
	struct sockaddr_storage peer;
	int peer_len = sizeof(peer);
	const bool has_peer = getpeername(sock, (struct sockaddr *)&peer, &peer_len) == 0;
	if(!has_peer || peer.ss_family == AF_INET)
	{
		// Best-effort DSCP CS4 (Video, WMM AC_VI) fallback when user TOS is permitted.
		const DWORD tos = 0x80;
		setsockopt(sock, IPPROTO_IP, IP_TOS, (const char *)&tos, sizeof(tos));
	}
	FnQOSAddSocketToFlow add_flow = NULL;
	HANDLE qos = ps5link_get_qwave_handle(&add_flow, NULL);
	if(qos && add_flow && has_peer)
	{
		// QOSTrafficTypeAudioVideo = 3, QOS_NON_ADAPTIVE_FLOW = 2
		ULONG flow_id = 0;
		if(add_flow(qos, (SOCKET)sock, NULL, 3, 2, &flow_id))
		{
			if(log)
				CHIAKI_LOGI(log, "PS5Link enabled Windows qWave AudioVideo QoS flow #%lu", (unsigned long)flow_id);
			return (uint32_t)flow_id;
		}
	}
	return 0;
#else
	(void)sock;
	(void)log;
	return 0;
#endif
}

CHIAKI_EXPORT void chiaki_socket_remove_qos(chiaki_socket_t sock, uint32_t flow_id)
{
#ifdef _WIN32
	if(!flow_id || CHIAKI_SOCKET_IS_INVALID(sock))
		return;
	FnQOSRemoveSocketFromFlow remove_flow = NULL;
	HANDLE qos = ps5link_get_qwave_handle(NULL, &remove_flow);
	if(qos && remove_flow)
		remove_flow(qos, (SOCKET)sock, (ULONG)flow_id, 0);
#else
	(void)sock;
	(void)flow_id;
#endif
}

CHIAKI_EXPORT void chiaki_socket_bypass_tun(chiaki_socket_t sock, const struct sockaddr *peer, ChiakiLog *log)
{
#ifdef _WIN32
	if(!peer || peer->sa_family != AF_INET || CHIAKI_SOCKET_IS_INVALID(sock))
		return;
	if(!bypass_tun_env_enabled())
		return;

	const DWORD address = ((const struct sockaddr_in *)peer)->sin_addr.s_addr;
	WCHAR if_name[128] = {0};
	DWORD routed_if = 0;
	ULONG if_index = 0;
	bool bypassed_tun = false;
	if(ipv4_is_bypasable_unicast_be(address) && GetBestInterface(address, &routed_if) == NO_ERROR)
		if_index = find_physical_ipv4_interface_for_route(routed_if, &bypassed_tun, NULL, if_name, 128);

	// Windows sets IP_UNICAST_IF in network byte order and returns it in host order.
	const DWORD if_be = htonl(if_index);
	DWORD previous = 0;
	int previous_len = sizeof(previous);
	if(getsockopt(sock, IPPROTO_IP, IP_UNICAST_IF, (char *)&previous, &previous_len) == 0 && previous == if_index)
		return;
	if(setsockopt(sock, IPPROTO_IP, IP_UNICAST_IF, (const char *)&if_be, sizeof(if_be)) == 0 && if_index)
	{
		if(log)
		{
			char utf8_name[128] = {0};
			WideCharToMultiByte(CP_UTF8, 0, if_name, -1, utf8_name, (int)(sizeof(utf8_name) - 1), NULL, NULL);
			utf8_name[sizeof(utf8_name) - 1] = '\0';
			CHIAKI_LOGI(log, "PS5Link %s direct physical interface #%lu (%s)",
				bypassed_tun ? "bypassed local TUN via" : "pinned socket to",
				(unsigned long)if_index, utf8_name[0] ? utf8_name : "physical");
		}
	}
#else
	(void)sock;
	(void)peer;
	(void)log;
#endif
}

CHIAKI_EXPORT bool chiaki_socket_resolve_direct_ipv4(const char *host, char *out_ip, size_t out_ip_len, ChiakiLog *log)
{
#ifdef _WIN32
	if(!host || !host[0] || !out_ip || out_ip_len < INET_ADDRSTRLEN)
		return false;
	if(!bypass_tun_env_enabled())
		return false;

	struct in_addr literal;
	if(inet_pton(AF_INET, host, &literal) == 1)
	{
		if(!ipv4_is_bypasable_unicast_be(literal.s_addr))
			return false;
		snprintf(out_ip, out_ip_len, "%s", host);
		return true;
	}

	if(dns_cache_lookup(host, out_ip, out_ip_len))
		return true;

	// Fast path: if system DNS already returns a real non-Fake-IP IPv4, use it directly.
	struct addrinfo hints;
	memset(&hints, 0, sizeof(hints));
	hints.ai_family = AF_INET;
	hints.ai_socktype = SOCK_STREAM;
	struct addrinfo *res = NULL;
	bool saw_fake_ip = false;
	if(getaddrinfo(host, NULL, &hints, &res) == 0 && res)
	{
		for(struct addrinfo *ai = res; ai; ai = ai->ai_next)
		{
			if(ai->ai_family != AF_INET || !ai->ai_addr)
				continue;
			const struct sockaddr_in *sin = (const struct sockaddr_in *)ai->ai_addr;
			if(ipv4_is_fake_ip_be(sin->sin_addr.s_addr))
			{
				saw_fake_ip = true;
				continue;
			}
			if(ipv4_is_bypasable_unicast_be(sin->sin_addr.s_addr))
			{
				char ip_buf[INET_ADDRSTRLEN] = {0};
				if(inet_ntop(AF_INET, &sin->sin_addr, ip_buf, sizeof(ip_buf)))
				{
					freeaddrinfo(res);
					dns_cache_store(host, ip_buf, 60);
					snprintf(out_ip, out_ip_len, "%s", ip_buf);
					return true;
				}
			}
		}
		freeaddrinfo(res);
	}

	bool any_fake_tun = false;
	WCHAR if_name[128] = {0};
	const ULONG phys_if = find_physical_ipv4_interface_for_route(0, NULL, &any_fake_tun, if_name, 128);
	if(!phys_if || (!saw_fake_ip && !any_fake_tun))
		return false;

	uint64_t ttl_sec = 120;
	if(doh_query_direct_ipv4(host, phys_if, if_name, out_ip, out_ip_len, &ttl_sec, log))
	{
		dns_cache_store(host, out_ip, ttl_sec);
		return true;
	}
	return false;
#else
	(void)host; (void)out_ip; (void)out_ip_len; (void)log;
	return false;
#endif
}

CHIAKI_EXPORT void *chiaki_curl_apply_direct_route(void *curl_handle, const char *url, ChiakiLog *log)
{
#ifdef _WIN32
	CURL *curl = (CURL *)curl_handle;
	if(!curl || !url || !bypass_tun_env_enabled())
		return NULL;

	char host[256] = {0};
	uint16_t port = 0;
	if(!parse_url_host_port(url, host, sizeof(host), &port))
		return NULL;

	char real_ip[INET_ADDRSTRLEN] = {0};
	if(!chiaki_socket_resolve_direct_ipv4(host, real_ip, sizeof(real_ip), log))
		return NULL;

	// Verify we actually have a direct physical route for this IP (don't break explicit non-fake VPNs).
	struct in_addr parsed;
	if(inet_pton(AF_INET, real_ip, &parsed) != 1)
		return NULL;
	DWORD routed_if = 0;
	if(GetBestInterface(parsed.s_addr, &routed_if) != NO_ERROR)
		return NULL;
	if(find_physical_ipv4_interface_for_route(routed_if, NULL, NULL, NULL, 0) == 0)
		return NULL;

	ChiakiCurlDirectRoute *ctx = (ChiakiCurlDirectRoute *)calloc(1, sizeof(ChiakiCurlDirectRoute));
	if(!ctx)
		return NULL;
	ctx->log = log;

	char resolve_entry[320];
	snprintf(resolve_entry, sizeof(resolve_entry), "%s:%u:%s", host, (unsigned)port, real_ip);
	ctx->resolve_list = curl_slist_append(NULL, resolve_entry);
	if(!ctx->resolve_list)
	{
		free(ctx);
		return NULL;
	}

	curl_easy_setopt(curl, CURLOPT_PROXY, "");
	curl_easy_setopt(curl, CURLOPT_IPRESOLVE, CURL_IPRESOLVE_V4);
	curl_easy_setopt(curl, CURLOPT_RESOLVE, ctx->resolve_list);
	curl_easy_setopt(curl, CURLOPT_OPENSOCKETFUNCTION, curl_direct_open_socket);
	curl_easy_setopt(curl, CURLOPT_OPENSOCKETDATA, ctx);
	return ctx;
#else
	(void)curl_handle; (void)url; (void)log;
	return NULL;
#endif
}

CHIAKI_EXPORT void chiaki_curl_free_direct_route(void *route_ctx)
{
#ifdef _WIN32
	ChiakiCurlDirectRoute *ctx = (ChiakiCurlDirectRoute *)route_ctx;
	if(!ctx)
		return;
	if(ctx->resolve_list)
		curl_slist_free_all(ctx->resolve_list);
	free(ctx);
#else
	(void)route_ctx;
#endif
}

CHIAKI_EXPORT ChiakiErrorCode chiaki_http_direct_request(bool is_post, const char *url, const char *auth_header,
	const char *content_type, const char *body, long timeout_ms, long *out_http_code,
	char **out_response, size_t *out_response_len, char *out_error, size_t out_error_len, ChiakiLog *log)
{
#ifdef _WIN32
	if(out_http_code)
		*out_http_code = 0;
	if(out_response)
		*out_response = NULL;
	if(out_response_len)
		*out_response_len = 0;
	if(out_error && out_error_len > 0)
		out_error[0] = '\0';

	if(!url || !url[0])
		return CHIAKI_ERR_INVALID_DATA;

	CURL *curl = curl_easy_init();
	if(!curl)
		return CHIAKI_ERR_MEMORY;

	void *direct_route = chiaki_curl_apply_direct_route(curl, url, log);
	struct curl_slist *headers = NULL;
	if(auth_header && auth_header[0])
	{
		const size_t len = strlen("Authorization: ") + strlen(auth_header) + 1;
		char *h = (char *)malloc(len);
		if(h)
		{
			snprintf(h, len, "Authorization: %s", auth_header);
			headers = curl_slist_append(headers, h);
			free(h);
		}
	}
	if(content_type && content_type[0])
	{
		const size_t len = strlen("Content-Type: ") + strlen(content_type) + 1;
		char *h = (char *)malloc(len);
		if(h)
		{
			snprintf(h, len, "Content-Type: %s", content_type);
			headers = curl_slist_append(headers, h);
			free(h);
		}
	}

	DirectHttpBuf resp = { NULL, 0, 4 * 1024 * 1024 };
	curl_easy_setopt(curl, CURLOPT_URL, url);
	if(headers)
		curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
	if(is_post)
	{
		curl_easy_setopt(curl, CURLOPT_POST, 1L);
		curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body ? body : "");
		curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, body ? (long)strlen(body) : 0L);
	}
	curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, direct_http_write_cb);
	curl_easy_setopt(curl, CURLOPT_WRITEDATA, &resp);
	curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, timeout_ms > 0 ? timeout_ms : 10000L);
	curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, timeout_ms > 0 && timeout_ms < 5000L ? timeout_ms : 5000L);
	curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
	curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
	curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);

	const CURLcode res = curl_easy_perform(curl);
	long http_code = 0;
	if(res == CURLE_OK)
		curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);
	if(out_http_code)
		*out_http_code = http_code;

	curl_easy_cleanup(curl);
	chiaki_curl_free_direct_route(direct_route);
	if(headers)
		curl_slist_free_all(headers);

	if(res != CURLE_OK)
	{
		free(resp.data);
		if(out_error && out_error_len > 0)
			snprintf(out_error, out_error_len, "%s", curl_easy_strerror(res));
		return res == CURLE_OPERATION_TIMEDOUT ? CHIAKI_ERR_TIMEOUT : CHIAKI_ERR_NETWORK;
	}

	if(out_response)
		*out_response = resp.data;
	else
		free(resp.data);
	if(out_response_len)
		*out_response_len = resp.size;
	return CHIAKI_ERR_SUCCESS;
#else
	(void)is_post; (void)url; (void)auth_header; (void)content_type; (void)body;
	(void)timeout_ms; (void)out_http_code; (void)out_response; (void)out_response_len;
	(void)out_error; (void)out_error_len; (void)log;
	return CHIAKI_ERR_UNKNOWN;
#endif
}

CHIAKI_EXPORT void chiaki_socket_log_route(chiaki_socket_t sock, const char *purpose, ChiakiLog *log)
{
#ifdef _WIN32
	if(!log || CHIAKI_SOCKET_IS_INVALID(sock))
		return;
	SOCKADDR_INET local = {0};
	int len = sizeof(local);
	if(getsockname(sock, (struct sockaddr *)&local, &len) != 0)
	{
		CHIAKI_LOGI(log, "Route %s: local socket address unavailable", purpose);
		return;
	}

	DWORD pinned = 0;
	len = sizeof(pinned);
	if(local.si_family == AF_INET)
		getsockopt(sock, IPPROTO_IP, IP_UNICAST_IF, (char *)&pinned, &len);
	else if(local.si_family == AF_INET6)
		getsockopt(sock, IPPROTO_IPV6, IPV6_UNICAST_IF, (char *)&pinned, &len);
	else
		return;

	ULONG source_interface = 0;
	PMIB_UNICASTIPADDRESS_TABLE addresses = NULL;
	if(GetUnicastIpAddressTable(local.si_family, &addresses) == NO_ERROR)
	{
		for(ULONG i = 0; i < addresses->NumEntries; i++)
		{
			const MIB_UNICASTIPADDRESS_ROW *row = &addresses->Table[i];
			const bool match = local.si_family == AF_INET
				? local.Ipv4.sin_addr.s_addr == row->Address.Ipv4.sin_addr.s_addr
				: memcmp(&local.Ipv6.sin6_addr, &row->Address.Ipv6.sin6_addr, sizeof(local.Ipv6.sin6_addr)) == 0
					&& (!local.Ipv6.sin6_scope_id || local.Ipv6.sin6_scope_id == row->InterfaceIndex);
			if(!match)
				continue;
			if(source_interface && source_interface != row->InterfaceIndex)
			{
				source_interface = 0;
				break;
			}
			source_interface = row->InterfaceIndex;
		}
		FreeMibTable(addresses);
	}

	NET_LUID luid;
	WCHAR alias[IF_MAX_STRING_SIZE + 1];
	char name[4 * (IF_MAX_STRING_SIZE + 1)] = "unknown";
	if(source_interface && ConvertInterfaceIndexToLuid(source_interface, &luid) == NO_ERROR
		&& ConvertInterfaceLuidToAlias(&luid, alias, sizeof(alias) / sizeof(alias[0])) == NO_ERROR)
		WideCharToMultiByte(CP_UTF8, 0, alias, -1, name, sizeof(name), NULL, NULL);
	const uint16_t local_port = local.si_family == AF_INET
		? ntohs(local.Ipv4.sin_port)
		: ntohs(local.Ipv6.sin6_port);
	SOCKADDR_INET peer = {0};
	int peer_len = sizeof(peer);
	uint16_t peer_port = 0;
	if(getpeername(sock, (struct sockaddr *)&peer, &peer_len) == 0)
	{
		if(peer.si_family == AF_INET)
			peer_port = ntohs(peer.Ipv4.sin_port);
		else if(peer.si_family == AF_INET6)
			peer_port = ntohs(peer.Ipv6.sin6_port);
	}
	CHIAKI_LOGI(log, "Route %s: IPv%d, local port %u -> remote port %u, source interface #%lu (%s), pinned interface #%lu (0 = system)",
		purpose, local.si_family == AF_INET ? 4 : 6,
		(unsigned)local_port, (unsigned)peer_port,
		(unsigned long)source_interface, name, (unsigned long)pinned);
#else
	(void)sock;
	(void)purpose;
	(void)log;
#endif
}

CHIAKI_EXPORT ChiakiErrorCode chiaki_socket_set_nonblock(chiaki_socket_t sock, bool nonblock)
{
#ifdef _WIN32
	u_long nbio = nonblock ? 1 : 0;
	if(ioctlsocket(sock, FIONBIO, &nbio) != NO_ERROR)
		return CHIAKI_ERR_UNKNOWN;
#else
	int flags = fcntl(sock, F_GETFL, 0);
	if(flags == -1)
		return CHIAKI_ERR_UNKNOWN;
	flags = nonblock ? (flags | O_NONBLOCK) : (flags & ~O_NONBLOCK);
	if(fcntl(sock, F_SETFL, flags) == -1)
		return CHIAKI_ERR_UNKNOWN;
#endif
	return CHIAKI_ERR_SUCCESS;
}
