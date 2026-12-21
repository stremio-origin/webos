/* DLNA / UPnP media servers: SSDP discovery on a worker thread, descriptions and SOAP Browse through core/net (their
   answers come back on the main thread). The XML is read with a few small helpers that match local names (any
   namespace prefix) and undo the entities; DIDL-Lite arrives escaped inside <Result> and is unescaped once first. */
#include "core/dlna.h"
#include "core/net.h"
#include "core/store.h"
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#define MAXSRV 16
#define MAXLOC 48
#define MAXJOB 8
#define PAGE 200
#define MAXENTRIES 4000

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static char found[MAXLOC][512]; static int nfound, nasked; /* LOCATIONs heard (worker adds, main thread asks for each) */
static int searching;
static DlnaServer srv[MAXSRV]; static int nsrv; static unsigned serial;

/* ---------------------------------------------------------------- XML helpers */
static void put_utf8(unsigned c, char *out, size_t cap, size_t *o) {
  char b[4]; int n;
  if (c < 0x80) { b[0] = (char)c; n = 1; }
  else if (c < 0x800) { b[0] = (char)(0xc0 | (c >> 6)); b[1] = (char)(0x80 | (c & 0x3f)); n = 2; }
  else if (c < 0x10000) { b[0] = (char)(0xe0 | (c >> 12)); b[1] = (char)(0x80 | ((c >> 6) & 0x3f)); b[2] = (char)(0x80 | (c & 0x3f)); n = 3; }
  else { b[0] = (char)(0xf0 | (c >> 18)); b[1] = (char)(0x80 | ((c >> 12) & 0x3f)); b[2] = (char)(0x80 | ((c >> 6) & 0x3f)); b[3] = (char)(0x80 | (c & 0x3f)); n = 4; }
  if (*o + (size_t)n < cap) { memcpy(out + *o, b, (size_t)n); *o += (size_t)n; }
}
/* s[0..n) with &lt; &gt; &amp; &quot; &apos; &#N; &#xH; undone (and CDATA kept as is) into out */
static size_t unescape(const char *s, size_t n, char *out, size_t cap) {
  size_t o = 0; if (!cap) return 0;
  for (size_t i = 0; i < n && o + 1 < cap;) {
    if (s[i] == '<' && n - i >= 9 && !memcmp(s + i, "<![CDATA[", 9)) { /* kept verbatim */
      size_t j = i + 9; while (j + 2 < n && memcmp(s + j, "]]>", 3)) j++;
      for (size_t k = i + 9; k < j && o + 1 < cap; k++) out[o++] = s[k];
      i = j + 3; continue; }
    if (s[i] != '&') { out[o++] = s[i++]; continue; }
    const char *e = memchr(s + i, ';', n - i > 12 ? 12 : n - i); if (!e) { out[o++] = s[i++]; continue; }
    size_t L = (size_t)(e - (s + i)) + 1; const char *t = s + i;
    if (!strncmp(t, "&lt;", 4)) out[o++] = '<'; else if (!strncmp(t, "&gt;", 4)) out[o++] = '>'; else if (!strncmp(t, "&amp;", 5)) out[o++] = '&';
    else if (!strncmp(t, "&quot;", 6)) out[o++] = '"'; else if (!strncmp(t, "&apos;", 6)) out[o++] = '\'';
    else if (t[1] == '#') { unsigned c = t[2] == 'x' || t[2] == 'X' ? (unsigned)strtoul(t + 3, NULL, 16) : (unsigned)strtoul(t + 2, NULL, 10); if (c) put_utf8(c, out, cap, &o); }
    else { for (size_t k = 0; k < L && o + 1 < cap; k++) out[o++] = t[k]; }
    i += L;
  }
  out[o] = 0; return o;
}
static int name_char(char c) { return c && c != ' ' && c != '\t' && c != '\r' && c != '\n' && c != '>' && c != '/'; }
/* the tag at p ('<' or "</") names `name` (any prefix before ':') */
static int tag_is(const char *p, const char *name) {
  const char *q = p + 1; if (*q == '/') q++;
  const char *r = q; while (name_char(*r)) r++;
  const char *loc = q; for (const char *c = q; c < r; c++) if (*c == ':') loc = c + 1;
  size_t L = strlen(name); return (size_t)(r - loc) == L && !strncmp(loc, name, L);
}
/* the next start tag `name` in [s, end), or NULL */
static const char *find_el(const char *s, const char *end, const char *name) {
  for (const char *p = s; p && p < end; p++) {
    p = memchr(p, '<', (size_t)(end - p)); if (!p) return NULL;
    if (p[1] == '/' || p[1] == '?' || p[1] == '!') continue;
    if (tag_is(p, name)) return p;
  }
  return NULL;
}
/* the end tag `name` from s, or NULL */
static const char *find_close(const char *s, const char *end, const char *name) {
  for (const char *p = s; p && p < end; p++) {
    p = memchr(p, '<', (size_t)(end - p)); if (!p) return NULL;
    if (p[1] == '/' && tag_is(p, name)) return p;
  }
  return NULL;
}
/* the start tag's end ('>'), quotes respected */
static const char *tag_end(const char *p, const char *end) { char q = 0; for (; p < end; p++) { if (q) { if (*p == q) q = 0; } else if (*p == '"' || *p == '\'') q = *p; else if (*p == '>') return p; } return NULL; }
/* the text of the first element `name` in [s, end) into out; 1 found */
static int el_text(const char *s, const char *end, const char *name, char *out, size_t cap) {
  out[0] = 0; const char *p = find_el(s, end, name); if (!p) return 0;
  const char *gt = tag_end(p, end); if (!gt) return 0; if (gt[-1] == '/') return 1;
  const char *c = find_close(gt + 1, end, name); if (!c) return 0;
  unescape(gt + 1, (size_t)(c - gt - 1), out, cap);
  /* trim */
  char *a = out; while (*a == ' ' || *a == '\n' || *a == '\r' || *a == '\t') a++; if (a != out) memmove(out, a, strlen(a) + 1);
  size_t l = strlen(out); while (l && (out[l - 1] == ' ' || out[l - 1] == '\n' || out[l - 1] == '\r' || out[l - 1] == '\t')) out[--l] = 0;
  return 1;
}
/* attribute `name` of the start tag at p */
static int el_attr(const char *p, const char *end, const char *name, char *out, size_t cap) {
  out[0] = 0; const char *gt = tag_end(p, end); if (!gt) return 0; size_t L = strlen(name);
  for (const char *a = p; a < gt; a++) {
    if ((a[0] == ' ' || a[0] == '\t' || a[0] == '\n' || a[0] == '\r') && (size_t)(gt - a) > L + 2 && !strncmp(a + 1, name, L)) {
      const char *v = a + 1 + L; while (*v == ' ') v++; if (*v != '=') continue; v++; while (*v == ' ') v++;
      char q = *v; if (q != '"' && q != '\'') continue; const char *e = memchr(v + 1, q, (size_t)(gt - v)); if (!e) return 0;
      unescape(v + 1, (size_t)(e - v - 1), out, cap); return 1; }
  }
  return 0;
}
static void xml_escape(const char *s, char *out, size_t cap) {
  size_t o = 0; for (; *s && o + 7 < cap; s++) {
    const char *r = *s == '&' ? "&amp;" : *s == '<' ? "&lt;" : *s == '>' ? "&gt;" : *s == '"' ? "&quot;" : *s == '\'' ? "&apos;" : NULL;
    if (r) { size_t l = strlen(r); memcpy(out + o, r, l); o += l; } else out[o++] = *s; }
  out[o] = 0;
}
/* rel against base (absolute, from the root, or beside the base's path) */
static void resolve(const char *base, const char *rel, char *out, size_t cap) {
  if (!strncasecmp(rel, "http://", 7) || !strncasecmp(rel, "https://", 8)) { snprintf(out, cap, "%s", rel); return; }
  const char *h = strstr(base, "://"); h = h ? h + 3 : base; const char *path = strchr(h, '/');
  size_t root = path ? (size_t)(path - base) : strlen(base);
  if (rel[0] == '/') { snprintf(out, cap, "%.*s%s", (int)root, base, rel); return; }
  const char *last = strrchr(path ? path : base + root, '/');
  if (path && last) snprintf(out, cap, "%.*s/%s", (int)(last - base), base, rel); else snprintf(out, cap, "%.*s/%s", (int)root, base, rel);
}
static void host_of(const char *url, char *out, size_t cap) {
  const char *h = strstr(url, "://"); h = h ? h + 3 : url; size_t n = strcspn(h, "/"); snprintf(out, cap, "%.*s", (int)n, h);
}

/* ---------------------------------------------------------------- SSDP */
static const char *STS[] = { "urn:schemas-upnp-org:device:MediaServer:1", "urn:schemas-upnp-org:service:ContentDirectory:1", "ssdp:all" };
static void loc_heard(const char *loc) {
  pthread_mutex_lock(&mu);
  int have = 0; for (int i = 0; i < nfound; i++) if (!strcmp(found[i], loc)) have = 1;
  if (!have && nfound < MAXLOC) { snprintf(found[nfound++], sizeof found[0], "%s", loc); }
  pthread_mutex_unlock(&mu);
}
static void ssdp_send(int s, const struct sockaddr_in *to) {
  char m[400];
  for (int i = 0; i < 3; i++) {
    int n = snprintf(m, sizeof m, "M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nMAN: \"ssdp:discover\"\r\nMX: 2\r\nST: %s\r\nUSER-AGENT: webOS/1.0 UPnP/1.1 StremioOrigin/1.0\r\n\r\n", STS[i]);
    sendto(s, m, (size_t)n, 0, (const struct sockaddr *)to, sizeof *to);
  }
}
static void *ssdp_worker(void *arg) {
  char manual[96] = ""; if (arg) { snprintf(manual, sizeof manual, "%s", (char *)arg); free(arg); }
  int s = socket(AF_INET, SOCK_DGRAM, 0);
  if (s >= 0) {
    int one = 1; setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in b; memset(&b, 0, sizeof b); b.sin_family = AF_INET; b.sin_addr.s_addr = htonl(INADDR_ANY); b.sin_port = 0; bind(s, (struct sockaddr *)&b, sizeof b);
    unsigned char ttl = 4; setsockopt(s, IPPROTO_IP, IP_MULTICAST_TTL, &ttl, sizeof ttl);
    struct timeval tv = { 0, 300000 }; setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    struct sockaddr_in mc; memset(&mc, 0, sizeof mc); mc.sin_family = AF_INET; mc.sin_port = htons(1900); inet_pton(AF_INET, "239.255.255.250", &mc.sin_addr);
    struct sockaddr_in uni; memset(&uni, 0, sizeof uni); int hasUni = 0;
    if (manual[0]) { char ip[96]; snprintf(ip, sizeof ip, "%s", manual); char *c = strchr(ip, ':'); if (c) *c = 0;
      uni.sin_family = AF_INET; uni.sin_port = htons(1900); hasUni = inet_pton(AF_INET, ip, &uni.sin_addr) == 1; }
    for (int round = 0; round < 3; round++) {
      /* on every interface that is up (Wi-Fi and cable alike), then once more by the default route */
      struct ifaddrs *ifs = NULL, *f; int sent = 0;
      if (!getifaddrs(&ifs)) {
        for (f = ifs; f; f = f->ifa_next) {
          if (!f->ifa_addr || f->ifa_addr->sa_family != AF_INET || (f->ifa_flags & IFF_LOOPBACK) || !(f->ifa_flags & IFF_UP)) continue;
          struct in_addr a = ((struct sockaddr_in *)f->ifa_addr)->sin_addr;
          if (setsockopt(s, IPPROTO_IP, IP_MULTICAST_IF, &a, sizeof a) == 0) { ssdp_send(s, &mc); sent++; }
        }
        freeifaddrs(ifs);
      }
      if (!sent) ssdp_send(s, &mc);
      if (hasUni) ssdp_send(s, &uni);
      double until = (double)time(NULL) + (round == 2 ? 3 : 1.5);
      while ((double)time(NULL) < until) {
        char buf[2048]; ssize_t n = recvfrom(s, buf, sizeof buf - 1, 0, NULL, NULL); if (n <= 0) continue; buf[n] = 0;
        for (char *l = buf; l && *l;) {
          char *e = strstr(l, "\r\n"); if (e) *e = 0;
          if (!strncasecmp(l, "LOCATION:", 9)) { char *v = l + 9; while (*v == ' ') v++; if (!strncasecmp(v, "http", 4)) loc_heard(v); }
          l = e ? e + 2 : NULL;
        }
      }
    }
    close(s);
  }
  pthread_mutex_lock(&mu); searching = 0; pthread_mutex_unlock(&mu); serial++;
  fprintf(stderr, "[dlna] search done: %d answer(s)\n", nfound);
  return NULL;
}
static void on_desc(int st, const unsigned char *body, size_t len, void *ud) {
  char *loc = ud; (void)len;
  if (st == 200 && body) {
    const char *x = (const char *)body, *end = x + strlen(x);
    char base[512]; if (!el_text(x, end, "URLBase", base, sizeof base) || !base[0]) snprintf(base, sizeof base, "%s", loc);
    /* the ContentDirectory service, wherever it sits (the root device or an embedded one) */
    const char *sv = x; char ctrl[512] = "";
    while ((sv = find_el(sv, end, "service"))) {
      const char *se = find_close(sv, end, "service"); if (!se) break;
      char ty[160]; el_text(sv, se, "serviceType", ty, sizeof ty);
      if (strstr(ty, "ContentDirectory")) { char cu[512]; el_text(sv, se, "controlURL", cu, sizeof cu); if (cu[0]) resolve(base, cu, ctrl, sizeof ctrl); break; }
      sv = se;
    }
    if (ctrl[0]) {
      DlnaServer d; memset(&d, 0, sizeof d);
      el_text(x, end, "friendlyName", d.name, sizeof d.name); el_text(x, end, "modelName", d.model, sizeof d.model);
      snprintf(d.loc, sizeof d.loc, "%s", loc); snprintf(d.ctrl, sizeof d.ctrl, "%s", ctrl); host_of(loc, d.host, sizeof d.host);
      if (!d.name[0]) snprintf(d.name, sizeof d.name, "%s", d.host);
      int dup = -1; for (int i = 0; i < nsrv; i++) if (!strcmp(srv[i].ctrl, d.ctrl)) dup = i;
      if (dup >= 0) srv[dup] = d; else if (nsrv < MAXSRV) { srv[nsrv++] = d; fprintf(stderr, "[dlna] server: %s (%s) at %s\n", d.name, d.model, d.host); }
      serial++;
    }
  } else fprintf(stderr, "[dlna] description %s: HTTP %d\n", loc, st);
  free(loc);
}
static void start_search(const char *manual) {
  pthread_mutex_lock(&mu); if (searching) { pthread_mutex_unlock(&mu); return; } searching = 1; nfound = 0; nasked = 0; pthread_mutex_unlock(&mu); serial++;
  pthread_t t; char *arg = manual && *manual ? strdup(manual) : NULL;
  if (pthread_create(&t, NULL, ssdp_worker, arg)) { free(arg); pthread_mutex_lock(&mu); searching = 0; pthread_mutex_unlock(&mu); return; }
  pthread_detach(t);
}
void dlna_discover(void) { start_search(store_get("dlnaHost", "")); }
int dlna_searching(void) { pthread_mutex_lock(&mu); int s = searching; pthread_mutex_unlock(&mu); return s; }
int dlna_server_count(void) { return nsrv; }
const DlnaServer *dlna_server(int i) { return i >= 0 && i < nsrv ? &srv[i] : NULL; }
unsigned dlna_serial(void) { return serial; }
void dlna_add_manual(const char *where) {
  if (!where || !*where) return;
  if (!strncasecmp(where, "http", 4)) { net_get_timeout(where, 8000, on_desc, strdup(where)); return; } /* a description URL as it is */
  store_set("dlnaHost", where); /* an address: asked directly too, now and at every search */
  pthread_mutex_lock(&mu); int busy = searching; pthread_mutex_unlock(&mu);
  if (!busy) start_search(where);
}

/* ---------------------------------------------------------------- Browse */
typedef struct { unsigned tok; int server; char obj[256]; DlnaEntry *list; int n, cap, start; DlnaCb cb; void *ud; } Job;
static Job jobs[MAXJOB]; static unsigned nextTok = 1;
static Job *job_of(unsigned tok) { for (int i = 0; i < MAXJOB; i++) if (jobs[i].tok == tok && tok) return &jobs[i]; return NULL; }
static double hms(const char *s) { int h = 0, m = 0; double sec = 0; if (sscanf(s, "%d:%d:%lf", &h, &m, &sec) == 3) return h * 3600 + m * 60 + sec; return 0; }
static void ask_page(Job *j);
static void job_end(Job *j, int ok) {
  DlnaCb cb = j->cb; void *ud = j->ud; DlnaEntry *l = j->list; int n = j->n; memset(j, 0, sizeof *j);
  if (cb) cb(ok, l, n, ud); else free(l);
}
/* one <container> or <item> of the DIDL into e */
static void read_entry(const char *p, const char *end, int container, DlnaEntry *e) {
  memset(e, 0, sizeof *e); e->container = container; e->children = -1;
  el_attr(p, end, "id", e->id, sizeof e->id);
  if (container) { char c[16]; if (el_attr(p, end, "childCount", c, sizeof c)) e->children = atoi(c); }
  el_text(p, end, "title", e->title, sizeof e->title);
  el_text(p, end, "class", e->cls, sizeof e->cls);
  el_text(p, end, "albumArtURI", e->art, sizeof e->art);
  if (container) return;
  /* the first resource reached over HTTP (servers list the original first, transcoded copies after) */
  const char *r = p; while ((r = find_el(r, end, "res"))) {
    char pi[256]; el_attr(r, end, "protocolInfo", pi, sizeof pi);
    if (!strncasecmp(pi, "http-get", 8)) {
      const char *gt = tag_end(r, end); const char *c = gt ? find_close(gt + 1, end, "res") : NULL; if (!c) break;
      unescape(gt + 1, (size_t)(c - gt - 1), e->url, sizeof e->url);
      { char *a = e->url; while (*a == ' ' || *a == '\n' || *a == '\r' || *a == '\t') a++; if (a != e->url) memmove(e->url, a, strlen(a) + 1); size_t l = strlen(e->url); while (l && (e->url[l-1] == ' ' || e->url[l-1] == '\n' || e->url[l-1] == '\r')) e->url[--l] = 0; }
      const char *m1 = strchr(pi, ':'), *m2 = m1 ? strchr(m1 + 1, ':') : NULL, *m3 = m2 ? strchr(m2 + 1, ':') : NULL;
      if (m2 && m3) snprintf(e->mime, sizeof e->mime, "%.*s", (int)(m3 - m2 - 1), m2 + 1);
      char v[48]; if (el_attr(r, end, "duration", v, sizeof v)) e->dur = hms(v); if (el_attr(r, end, "size", v, sizeof v)) e->size = atof(v);
      break; }
    r++;
  }
}
static void on_browse(int st, const unsigned char *body, size_t len, void *ud) {
  (void)len; Job *j = job_of((unsigned)(uintptr_t)ud); if (!j) return; /* cancelled */
  if (st != 200 || !body) { fprintf(stderr, "[dlna] browse %s: HTTP %d\n", j->obj, st); job_end(j, 0); return; }
  const char *x = (const char *)body, *end = x + strlen(x);
  const char *rp = find_el(x, end, "Result"), *rg = rp ? tag_end(rp, end) : NULL, *rc = rg ? find_close(rg + 1, end, "Result") : NULL;
  char num[32]; int ret = el_text(x, end, "NumberReturned", num, sizeof num) ? atoi(num) : 0, total = el_text(x, end, "TotalMatches", num, sizeof num) ? atoi(num) : 0;
  if (rc) {
    size_t n = (size_t)(rc - rg - 1); char *didl = malloc(n + 1);
    if (didl) {
      unescape(rg + 1, n, didl, n + 1); const char *d = didl, *de = didl + strlen(didl);
      for (const char *p = d; p && p < de;) {
        const char *pc = find_el(p, de, "container"), *pi = find_el(p, de, "item");
        const char *q = pc && (!pi || pc < pi) ? pc : pi; if (!q) break; int cont = q == pc;
        const char *qe = find_close(q, de, cont ? "container" : "item"); const char *gt = tag_end(q, de);
        if (gt && gt[-1] == '/') qe = gt + 1;
        if (!qe) qe = de;
        if (j->n >= j->cap) { int nc = j->cap ? j->cap * 2 : 64; DlnaEntry *nl = realloc(j->list, sizeof *nl * (size_t)nc); if (!nl) break; j->list = nl; j->cap = nc; }
        read_entry(q, qe, cont, &j->list[j->n]); if (j->list[j->n].title[0]) j->n++;
        p = qe + 1;
      }
      free(didl);
    }
  }
  j->start += ret;
  if (ret > 0 && j->start < total && j->n < MAXENTRIES) { ask_page(j); return; }
  job_end(j, 1);
}
static void ask_page(Job *j) {
  const DlnaServer *s = dlna_server(j->server); if (!s) { job_end(j, 0); return; }
  char oid[600]; xml_escape(j->obj, oid, sizeof oid);
  char body[1400]; snprintf(body, sizeof body,
    "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
    "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\"><s:Body>"
    "<u:Browse xmlns:u=\"urn:schemas-upnp-org:service:ContentDirectory:1\"><ObjectID>%s</ObjectID><BrowseFlag>BrowseDirectChildren</BrowseFlag>"
    "<Filter>*</Filter><StartingIndex>%d</StartingIndex><RequestedCount>%d</RequestedCount><SortCriteria></SortCriteria></u:Browse></s:Body></s:Envelope>",
    oid, j->start, PAGE);
  net_post_hdr_t(s->ctrl, body, "text/xml; charset=\"utf-8\"", "SOAPACTION: \"urn:schemas-upnp-org:service:ContentDirectory:1#Browse\"", 20000, on_browse, (void *)(uintptr_t)j->tok);
}
unsigned dlna_browse(int server, const char *objId, DlnaCb cb, void *ud) {
  Job *j = NULL; for (int i = 0; i < MAXJOB; i++) if (!jobs[i].tok) { j = &jobs[i]; break; }
  if (!j || !dlna_server(server)) { if (cb) cb(0, NULL, 0, ud); return 0; }
  memset(j, 0, sizeof *j); j->tok = nextTok++; if (!nextTok) nextTok = 1; j->server = server; snprintf(j->obj, sizeof j->obj, "%s", objId && *objId ? objId : "0"); j->cb = cb; j->ud = ud;
  unsigned t = j->tok; ask_page(j); return t;
}
void dlna_cancel(unsigned tok) { Job *j = job_of(tok); if (j) { free(j->list); memset(j, 0, sizeof *j); } }
void dlna_tick(void) {
  /* each LOCATION heard: its description, once */
  for (;;) {
    char loc[512] = "";
    pthread_mutex_lock(&mu); if (nasked < nfound) snprintf(loc, sizeof loc, "%s", found[nasked++]); pthread_mutex_unlock(&mu);
    if (!loc[0]) break;
    int known = 0; for (int i = 0; i < nsrv; i++) if (!strcmp(srv[i].loc, loc)) known = 1;
    if (!known) net_get_timeout(loc, 8000, on_desc, strdup(loc));
  }
}
