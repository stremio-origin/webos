/* (Stremio Claude) Settings > Proxy: a proxy of the person's own, for addons the internet provider blocks.
   Kept for the whole account on this TV (store_root); the address comes from the phone page (core/httpd.c "/proxy") */
#pragma once
void        netproxy_load(void);            /* at start, after net_init: what was kept, and the phone page's handler */
int         netproxy_submit(const char *addr); /* any thread (it tries the proxy: seconds): tidied and checked, then kept by netproxy_take; 0 when not a proxy or it didn't answer */
int         netproxy_take(void);            /* main thread: an address sent from the phone kept (1 when one came) */
const char *netproxy_addr(void);            /* "" when none */
const char *netproxy_mode(void);            /* "auto" (only when blocked), "always" or "off" */
void        netproxy_set_mode(const char *mode);
void        netproxy_clear(void);
unsigned    netproxy_generation(void);      /* changes when an address is kept */
/* Cloudflare WARP built in (libsbwarp.so): on by default; while on, it is the proxy (an address of their own aside) */
int         netproxy_warp(void);            /* wanted */
int         netproxy_warp_state(void);      /* 0 not started, 1 starting, 2 running, 3 failed */
const char *netproxy_warp_error(void);      /* why it failed */
void        netproxy_set_warp(int on);
