/*
 * The chip as iOS's Wi-Fi connection en0 (part of wifi.c): network interface, IOKit objects that wifid looks for, answers to its
 * 802.11 requests.  Adapted from m0xnu's tools/xnushim/wifi.c (GPL-3.0), which is for a BCM4334 but the same iOS kernel.
 * iOS can look for networks (Run 194), join one with WPA2 (Run 202) and send and receive (Run 203).  No names or addresses go to the log.
 */
#define if_allocate   ((int (*)(const void *, void **))0x80141a89)
#define if_attach     ((int (*)(void *, const void *))0x80127be5)
#define if_flags      ((int (*)(void *, uint16_t, uint16_t))0x801421b5)
#define if_mtu        ((int (*)(void *, uint32_t))0x80142c95)
#define if_addrlen    ((int (*)(void *, uint8_t))0x80142cbd)
#define if_hdrlen     ((int (*)(void *, uint8_t))0x80142cd9)
#define if_baudrate   ((int (*)(void *, uint64_t))0x80142d11)
#define if_lladdr     ((int (*)(void *, const void *, uint32_t))0x80143e95)
#define ETHER_ADD     0x8013050du
#define ETHER_DEL     0x80130499u
#define ETHER_DEMUX   0x801307a1u
#define ETHER_FRAME   0x80130a19u
#define ETHER_MULTI   0x80130b29u
#define ether_ioctl   ((int (*)(void *, uint32_t, void *))0x80130b4d)
#define bpf_attach    ((int (*)(void *, uint32_t, uint32_t, void *, void *))0x80117499)
#define if_input      ((int (*)(void *, void *, const void *))0x80125755)
#define bpf_out       ((void (*)(void *, uint32_t, void *, void *, uint32_t))0x80117455)
#define bpf_in        ((void (*)(void *, uint32_t, void *, void *, uint32_t))0x8011746d)
#define mbuf_free     ((void (*)(void *))0x802ba901)
#define mbuf_alloc    ((int (*)(int, uint32_t, unsigned *, void **))0x802bb109)
#define mbuf_copy     ((int (*)(void *, uint32_t, uint32_t, void *))0x802baaad)
#define mbuf_data     ((uint8_t *(*)(void *))0x802ba009)
#define mbuf_setdata  ((int (*)(void *, void *, uint32_t))0x802ba029)
#define mbuf_adj      ((void (*)(void *, int))0x802baa09)
#define mbuf_len      ((uint32_t (*)(void *))0x802bac1d)                 /* of the whole packet */
#define mbuf_setlen   ((void (*)(void *, uint32_t))0x802bac21)
#define mbuf_setif    ((void (*)(void *, void *))0x802bac31)
#define mbuf_sethead  ((void (*)(void *, void *))0x802bac3d)
#define io_malloc     ((void *(*)(uint32_t))0x80327d4d)
#define copy_in       ((int (*)(uint32_t, void *, uint32_t))0x800c86b4)          /* these two are ARM code */
#define copy_out      ((int (*)(const void *, uint32_t, uint32_t))0x800c87a4)
#define kev_post      ((int (*)(void *))0x80293531)
#define os_alloc      ((void *(*)(const char *))0x8030656d)
#define os_number     ((void *(*)(uint64_t, uint32_t))0x80316e25)
#define os_string     ((void *(*)(const char *))0x8031a9a1)
#define os_data       ((void *(*)(const void *, uint32_t))0x803097ed)
#define svc_init      ((int (*)(void *, void *))0x8033240d)
#define svc_attach    ((int (*)(void *, void *))0x803326dd)
#define svc_register  ((void (*)(void *, uint32_t))0x80333001)
#define svc_prop      ((int (*)(void *, const char *, void *))0x8032e26d)
#define svc_bool      ((int (*)(void *, const char *, int))0x8032e2dd)
#define kext_load     ((int (*)(const char *))0x8031f819)
#define CTL_METACLASS 0x809cac09u       /* IO80211Controller::getMetaClass */
#define VT_WORDS      220u

#define entry_name    ((void (*)(void *, const char *, void *))0x8032e6a5)
#define publish_res   ((void (*)(const char *, void *))0x80333d61)
#define io_platform   (*(void *volatile *)0x804587c4)                   /* gIOPlatform */
extern uint32_t j3_cid[4];                      /* emmc.c */
extern void *volatile j3_display_service;       /* disp.c: a parent for the objects */

static struct wcn_aps *aps;
static struct wcn_logins *logins;
static uint32_t *ctl_vt;
static uint32_t if_info[16];
static void *en0;
static uint8_t mac[8];
static uint32_t net_state;              /* 1 en0 attached, 2 controller, 4 interface object, 8 family loaded, 16 device ID given */
static volatile uint32_t net_power = 1, scan_want, ap_next, asked_ios, asked_scan, given, unknown_req, table_lock;

static uint8_t join_req[JOIN_REQ];      /* iOS's last request to join; the key is wiped when it has been taken over */
static volatile uint32_t join_want, join_len, join_result, leave_want, link_up, link_auth, asked_join;
static volatile uint32_t join_due, scan_due;    /* iOS has not yet fetched the result: how often it may be told again */
static uint32_t post_late, kinds;       /* last message to iOS that needed another try; wcn_kind()s seen, 0x40 one was lost */
static volatile uint32_t tx_all, tx_lost, rx_all, rx_lost, busy_at;
static uint32_t linked_once;

/* Frames from iOS until the driver's thread sends them.  Any thread may put one in: it takes the next place, fills it and
 * sets len last. */
#define TX_SLOTS 256u                   /* a power of two */

/* Since Run 208, how the traffic goes; for libj3wifid.dylib's log, commpage + 0xca0 (wifi.c).  Numbers only. */
static struct traffic {
    uint32_t magic, tx_bytes, rx_bytes, tx_waits, tx_full, tx_bad, rx_nomem, rx_big;    /* waits for a place; lost: no place, send error or too old, no memory, too long */
    uint32_t deepest, blocks, most, trips, trip_ticks, signal, read_ticks, send_ticks;     /* most frames waiting; blocks read, most frames in one; TCP connections answered, all their times together; dBm; 1/32768 s */
} tr;
struct tx_ring {
    volatile uint32_t head, tail;
    struct { volatile uint32_t len; uint8_t f[NET_MAX + 2u]; } slot[TX_SLOTS];
    uint32_t block[(MSG_HEAD + 40u + NET_MAX + 3u) / 4u];               /* the message being made from one */
};
static struct tx_ring *tx;
static struct wcn_ap *cur;              /* the network that iOS is connected to */
static volatile int32_t live;           /* its signal as the chip measures it now, dBm; 0 = not known */

static void lock(void)
{
    while (__sync_lock_test_and_set(&table_lock, 1u))
        iosleep(1);
}
static void unlock(void) { __sync_lock_release(&table_lock); }

/* A message to the rest of iOS fails when there is no memory buffer at that moment (Run 202).  Those who listen need it, so
 * again; that some may get it twice does no harm. */
static void post(uint32_t *m)
{
    uint32_t i;
    for (i = 0; i < 25u && kev_post(m); i++) {
        post_late = m[3];
        iosleep(20);
    }
    if (i == 25u)
        kinds |= 0x40u;
}

static void post_80211(uint32_t code)
{
    static const char name[16] = "en0";
    uint32_t m[14], i;
    for (i = 0; i < 14u; i++)
        m[i] = 0;
    m[0] = 1;                           /* Apple, IEEE 802.11 class and subclass */
    m[1] = 6;
    m[2] = 1;
    m[3] = code;
    m[4] = sizeof(name);
    m[5] = (uint32_t)(uintptr_t)name;
    post(m);
}

/* The signal for the symbol in the status bar: message 39 with 92 bytes behind the name, as wifid's Apple80211 reads them (it drops
 * shorter ones): 1 = the signal counts, signal; noise, load of the channel and counters stay 0 = not known. */
static void post_signal(int32_t dbm)
{
    static const char name[16] = "en0";
    static uint32_t d[23];
    uint32_t m[14], i;
    for (i = 0; i < 14u; i++)
        m[i] = 0;
    d[0] = 1;
    d[1] = (uint32_t)dbm;
    m[0] = 1;
    m[1] = 6;
    m[2] = 1;
    m[3] = 39;
    m[4] = sizeof(name);
    m[5] = (uint32_t)(uintptr_t)name;
    m[6] = sizeof(d);
    m[7] = (uint32_t)(uintptr_t)d;
    (void)kev_post(m);                  /* the next one follows soon: no second try */
}

/* the connection as the rest of iOS sees it: 13 = there, 12 = gone */
static void post_link(uint32_t code)
{
    static const struct { uint32_t family, unit; char name[16]; } en = { 2, 0, "en" };
    uint32_t m[14], i;
    for (i = 0; i < 14u; i++)
        m[i] = 0;
    m[0] = 1;                           /* Apple, network, data link */
    m[1] = 1;
    m[2] = 2;
    m[3] = code;
    m[4] = sizeof(en);
    m[5] = (uint32_t)(uintptr_t)&en;
    post(m);
}

struct a80211req {
    char name[16];
    int32_t type, val;
    uint32_t len, data;
};

static int give(struct a80211req *r, const uint32_t *d, uint32_t n)
{
    if (!r->data || !r->len)
        return 0;
    return copy_out(d, r->data, r->len < n ? r->len : n);
}

/* one network as wifid's Apple80211 reads it, 144 bytes */
static int give_ap(uint32_t to, const struct wcn_ap *a)
{
    uint32_t t[36], ie, room, i;
    uint8_t *b = (uint8_t *)t;
    if (copy_in(to, t, sizeof(t)))
        return 14;
    room = b[0x8a] | (uint32_t)b[0x8b] << 8;
    ie = t[0x8c / 4];
    for (i = 0; i < 36u; i++)
        t[i] = 0;
    t[0] = 1;
    t[1] = 1;
    t[2] = a->channel;
    t[3] = 0x0a;                        /* 2.4 GHz, 20 MHz */
    t[4] = 1u | (uint32_t)(-90 & 0xffff) << 16;                         /* the next are valid; noise (assumed) */
    t[5] = ((uint32_t)(a->rssi + 90) & 0xffffu) | (uint32_t)(uint16_t)a->rssi << 16;
    t[6] = (a->beacon ? a->beacon : 100u) | (uint32_t)a->cap << 16;
    for (i = 0; i < 6u; i++)
        b[0x1c + i] = a->bssid[i];
    b[0x22] = 4;                        /* rates */
    t[9] = 1;
    t[10] = 11;
    t[11] = 24;
    t[12] = 54;
    b[0x60] = a->ssid_len;
    for (i = 0; i < a->ssid_len; i++)
        b[0x61 + i] = a->ssid[i];
    i = ie && a->ie_len <= room ? a->ie_len : 0;
    if (i && copy_out(a->ies, ie, i))
        return 14;
    b[0x8a] = (uint8_t)i;
    b[0x8b] = (uint8_t)(i >> 8);
    t[0x8c / 4] = ie;
    return copy_out(t, to, sizeof(t));
}

/* a copy of the network that iOS is connected to; 0 = none */
static uint32_t current(struct wcn_ap *a)
{
    uint32_t up, i, k;
    lock();
    up = link_up;
    if (up) {
        for (k = 0; k < aps->n; k++) {  /* the last scan knows the signal better */
            for (i = 0; i < 6u && aps->ap[k].bssid[i] == cur->bssid[i]; i++)
                ;
            if (i == 6u)
                cur->rssi = aps->ap[k].rssi;
        }
        if (live)
            cur->rssi = (int16_t)live;
        *a = *cur;
    }
    unlock();
    return up;
}

static int get_80211(struct a80211req *r)
{
    struct wcn_ap a;
    uint32_t t[56], i;
    for (i = 0; i < 56u; i++)
        t[i] = 0;
    t[0] = 1;                           /* most answers start with version 1 */
    switch (r->type) {
    case 1:                             /* name of the network */
        if (!current(&a))
            return 6;
        if (r->len > a.ssid_len)
            r->len = a.ssid_len;
        return r->data && r->len ? copy_out(a.ssid, r->data, r->len) : 0;
    case 9:                             /* its address */
        if (!current(&a))
            return 57;                  /* not connected */
        return r->data && r->len >= 6u ? copy_out(a.bssid, r->data, 6) : 0;
    case 103:                           /* all about it */
        if (!current(&a))
            return 57;
        if (!r->data || r->len < 144u)
            return 22;
        a.ie_len = (uint16_t)wcn_known_logins(a.ies, a.ie_len);
        return give_ap(r->data, &a);
    case 2:                             /* kind of login */
        t[1] = 1;
        t[2] = link_up ? link_auth : 1u;
        return give(r, t, 12);
    case 4:                             /* channel */
        t[1] = 1;
        t[2] = current(&a) ? a.channel : 1u;
        t[3] = 0x0a;
        return give(r, t, 16);
    case 5: case 18: case 32: case 37: case 50: case 57:
        r->val = 0;
        return 0;
    case 13:                            /* state: 4 = connected */
        r->val = link_up ? 4 : 0;
        return 0;
    case 54:
    case 15:                            /* ordinary station */
        r->val = 1;
        return 0;
    case 28:                            /* region: 2 = Europe */
        r->val = 2;
        return 0;
    case 21:                            /* result of joining */
        r->val = (int32_t)join_result;
        if (r->val != 0xffff)
            join_due = 0;
        return 0;
    case 6:
        return give(r, t, 12);
    case 7:                             /* sending power, dBm */
        t[1] = 15;
        t[2] = 1;
        return give(r, t, 12);
    case 8:
        t[1] = 1;
        t[2] = 54;
        return give(r, t, 24);
    case 11:                            /* next network of the last scan */
        scan_due = 0;
        if (!r->data || r->len < 144u)
            return 22;
        lock();
        i = ap_next < aps->n;
        if (i)
            a = aps->ap[ap_next++];
        unlock();
        if (!i)
            return 5;                   /* what wifid takes as the end of the list */
        a.ie_len = (uint16_t)wcn_known_logins(a.ies, a.ie_len);
        given++;
        return give_ap(r->data, &a);
    case 12:                            /* what the card can do */
        t[0] = 0x0fe76fu;
        return give(r, t, 224);
    case 14:                            /* b, g, n */
        t[1] = 0x1e;
        t[2] = 0x14;
        return give(r, t, 12);
    case 16:                            /* signal, noise */
    case 17:
        t[1] = t[2] = 1;
        t[3] = t[7] = r->type == 16 && current(&a) ? (uint32_t)(int32_t)a.rssi : (uint32_t)-90;
        return give(r, t, 52);
    case 19:
        t[1] = 1;
        t[2] = net_power;
        return give(r, t, 24);
    case 27:                            /* channels 1 to 13 */
        t[1] = 13;
        for (i = 0; i < 13u; i++) {
            t[2 + 3 * i] = 1;
            t[3 + 3 * i] = i + 1u;
            t[4 + 3 * i] = 0x0a;
        }
        return give(r, t, 164);
    case 29:
        return give(r, t, 16);
    case 39:
        t[1] = 4;
        t[2] = 1;
        t[3] = 11;
        t[4] = 24;
        t[5] = 54;
        return give(r, t, 68);
    case 43:                            /* driver, chip */
    case 44:
        t[1] = 6;
        t[2] = 'S' | 'C' << 8 | '2' << 16 | (uint32_t)'3' << 24;
        t[3] = '3' | '1' << 8;
        return give(r, t, 15);
    case 51:                            /* country */
        t[0] = 'G' | 'B' << 8;
        return give(r, t, 3);
    case 106:                           /* signal limits */
        if (!r->data || r->len < 16u)
            return 22;
        t[1] = (uint32_t)-95;
        t[2] = (uint32_t)-35;
        t[3] = (uint32_t)-85;
        return give(r, t, 16);
    }
    unknown_req = (uint32_t)r->type & 0x7fffu;
    return 45;                          /* not supported; for 96 it has to be so */
}

static int set_80211(struct a80211req *r)
{
    uint32_t t[3];
    switch (r->type) {
    case 19:                            /* Wi-Fi switch */
        if (!r->data || r->len < 12u)
            return 22;
        if (copy_in(r->data, t, 12))
            return 14;
        net_power = !!t[2];
        if (!net_power) {
            lock();
            aps->n = 0;
            unlock();
            leave_want = 1;
        }
        post_80211(1);
        return 0;
    case 10:                            /* look for networks: the driver's own thread does it */
    case 86:
        asked_scan++;
        scan_due = 0;
        scan_want = 1;
        return 0;
    case 20: {                          /* join: the driver's own thread does it */
        uint8_t q[JOIN_REQ];
        uint32_t i;
        if (!r->data || r->len < JOIN_REQ)
            return 22;
        if (copy_in(r->data, q, sizeof(q)))
            return 14;
        lock();
        for (i = 0; i < JOIN_REQ; i++)
            join_req[i] = q[i];
        join_len = r->len;
        join_result = 0xffffu;          /* under way */
        join_due = 0;
        join_want = 1;
        asked_join++;
        unlock();
        wcn_wipe(q, sizeof(q));
        return 0;
    }
    case 22:                            /* leave */
        lock();
        if (join_want) {                /* asked for and not begun: over */
            join_want = 0;
            join_result = 9;
            join_due = 20;
        }
        leave_want = 1;
        unlock();
        return 0;
    case 5: case 18: case 51:
        return 0;
    }
    unknown_req = 0x8000u | ((uint32_t)r->type & 0x7fffu);
    return 45;
}

static int en0_ioctl(void *ifp, uint32_t cmd, void *data)
{
    if (cmd == 0xc0286938u && data) {   /* SIOCGIFMEDIA: Wi-Fi; status: valid, connected */
        uint32_t *m = data, one = 0x80u, room = m[8], to = m[9];
        m[4] = 0x80u;
        m[5] = 0;
        m[6] = link_up ? 3u : 1u;
        m[7] = 0x80u;
        m[8] = 1;
        return room && to ? copy_out(&one, to, 4) : 0;
    }
    if ((cmd == 0xc02069c9u || cmd == 0x802069c8u) && data) {
        asked_ios++;
        return cmd == 0xc02069c9u ? get_80211(data) : set_80211(data);
    }
    return ether_ioctl(ifp, cmd, data);
}

/* How long the way to a server and back takes: from the first frame of a TCP connection (SYN) to its answer (SYN and ACK).  Only our port
 * number is kept, for eight connections at a time; no addresses.  Several threads may send: a wrong pair costs one bad value at most. */
static void trip(const uint8_t *f, uint32_t n, uint32_t in)
{
    static volatile struct { uint32_t port, at; } wait[8];
    static volatile uint32_t next;
    uint32_t o, port, i, t;
    if (n < 54u || f[12] != 8u || f[13] || f[14] >> 4 != 4u || f[23] != 6u)
        return;                         /* IPv4 and TCP only */
    o = 14u + (f[14] & 15u) * 4u;
    if (o < 34u || o + 20u > n || (f[o + 13u] & 0x12u) != (in ? 0x12u : 2u))
        return;
    port = in ? (uint32_t)f[o + 2u] << 8 | f[o + 3u] : (uint32_t)f[o] << 8 | f[o + 1u];
    for (i = 0; i < 8u; i++)
        if (wait[i].port == port) {
            if (in) {
                t = ticks() - wait[i].at;
                wait[i].port = 0;
                if (t < 10u * 32768u) {
                    tr.trips++;
                    tr.trip_ticks += t;
                }
            }
            return;                     /* sent again: the first time counts */
        }
    if (!in) {
        i = __sync_fetch_and_add(&next, 1u) & 7u;
        wait[i].at = ticks();
        wait[i].port = port;
    }
}

static int en0_output(void *ifp, void *m)
{
    uint32_t n, h, tries = 0;
    if (!m)
        return 0;
    n = mbuf_len(m);
    if (!link_up || n < 14u || n > NET_MAX) {
        mbuf_free(m);
        return 0;
    }
    bpf_out(ifp, 1, m, 0, 0);
    for (;;) {
        h = tx->head;
        if (h - tx->tail >= TX_SLOTS) { /* let iOS wait for a moment: a lost frame costs far more */
            if (tries++ < 10u && link_up) {
                __sync_fetch_and_add(&tr.tx_waits, 1u);
                iosleep(2);
                continue;
            }
            tx_lost++;
            __sync_fetch_and_add(&tr.tx_full, 1u);
            mbuf_free(m);
            return 0;
        }
        if (__sync_bool_compare_and_swap(&tx->head, h, h + 1u))
            break;
    }
    if (h + 1u - tx->tail > tr.deepest)
        tr.deepest = h + 1u - tx->tail;
    h %= TX_SLOTS;
    if (mbuf_copy(m, 0, n, tx->slot[h].f))
        n = 1;                          /* nothing to send, but the place has to be given back */
    trip(tx->slot[h].f, n, 0);
    __sync_synchronize();
    tx->slot[h].len = n;                /* from here on the driver's thread may send it and use the place again */
    mbuf_free(m);
    return 0;
}

/* a frame from the chip for iOS */
static void en0_input(const volatile uint32_t *p, uint32_t o, uint32_t n)
{
    unsigned parts = 1, tries = 0;
    uint8_t *d;
    void *m = 0;
    if (!link_up || !en0)
        return;
    if (n > NET_MAX) {
        rx_lost++;
        tr.rx_big++;
        return;
    }
    while (mbuf_alloc(1, n + 2u, &parts, &m) || !m) {
        m = 0;
        parts = 1;
        if (tries++ == 3u) {
            rx_lost++;
            tr.rx_nomem++;
            return;
        }
        iosleep(1);
    }
    tr.rx_bytes += n;
    d = mbuf_data(m) + 2;               /* so that the IP head behind the 14 bytes is at a whole word */
    wcn_copy(d, p, o, n);
    if (wcn_same(d + 6, mac, 6)) {      /* our own broadcast, sent round by the network */
        mbuf_free(m);
        return;
    }
    trip(d, n, 1);
    kinds |= wcn_kind(d, n);
    if (mbuf_setdata(m, d, n)) {
        rx_lost++;
        mbuf_free(m);
        return;
    }
    mbuf_setlen(m, n);
    mbuf_setif(m, en0);
    bpf_in(en0, 1, m, 0, 0);
    mbuf_sethead(m, d);
    mbuf_adj(m, 14);
    rx_all++;
    (void)if_input(en0, m, 0);          /* takes the packet in any case */
}

static void en0_detach(void *ifp) { (void)ifp; }

static void os_free(void *o) { (*(void (**)(void *))(*(uintptr_t *)o + 0x14u))(o); }
static void prop(void *svc, const char *k, void *v)
{
    if (v) {
        (void)svc_prop(svc, k, v);
        os_free(v);
    }
}

/* A property of the device itself (IOPlatformExpertDevice), where Settings > About looks */
static void *device(void)
{
    void *pe = io_platform;
    return pe ? (*(void *(**)(void *))(*(uintptr_t *)pe + 0x1ccu))(pe) : 0;     /* getProvider */
}
static void device_prop(const char *k, void *v)
{
    void *dev = device();
    if (dev && v)
        (*(int (**)(void *, const char *, void *))(*(uintptr_t *)dev + 0x60u))(dev, k, v);
}

/* wifid looks for an IO80211Interface whose parent is an IO80211Controller */
static void net_iokit(void)
{
    void *ctl, *ifc, *chip;
    uint32_t i;
    if (!j3_display_service || kext_load("com.apple.iokit.IO80211Family"))
        return;
    net_state |= 8u;
    chip = os_alloc("IOService");       /* where MobileGestalt looks for the address */
    if (!chip || !svc_init(chip, 0))
        return;
    entry_name(chip, "wlan", 0);
    prop(chip, "local-mac-address", os_data(mac, 6));
    if (!svc_attach(chip, j3_display_service))
        return;
    svc_register(chip, 0);              /* else a search by name does not find it */
    ctl = os_alloc("IOService");
    if (!ctl || !svc_init(ctl, 0))
        return;
    for (i = 0; i < VT_WORDS; i++)      /* an IOService that says it is an IO80211Controller */
        ctl_vt[i] = (*(const uint32_t **)ctl)[i];
    ctl_vt[7] = CTL_METACLASS;
    *(uint32_t **)ctl = ctl_vt;
    if (!svc_attach(ctl, chip))
        return;
    prop(ctl, "IOModel", os_string("SC2331"));
    prop(ctl, "IOVendor", os_string("Spreadtrum"));
    prop(ctl, "IOMACAddress", os_data(mac, 6));     /* SCNetworkInterface, and so About, reads it here */
    svc_register(ctl, 0);
    net_state |= 2u;

    ifc = os_alloc("IO80211Interface");
    if (!ifc || !svc_init(ifc, 0))
        return;
    if_info[1] = 6;                     /* what IONetworkInterface reads: type, MTU, flags, lengths */
    if_info[2] = 1500;
    if_info[3] = 0x8843u;
    if_info[5] = 6;
    if_info[6] = 14;
    *(void **)((uintptr_t)ifc + 0x54u) = en0;
    *(void **)((uintptr_t)ifc + 0x98u) = if_info;
    prop(ifc, "BSD Name", os_string("en0"));
    prop(ifc, "IOInterfaceNamePrefix", os_string("en"));
    prop(ifc, "IOInterfaceUnit", os_number(0, 32));
    prop(ifc, "IOInterfaceType", os_number(6, 32));
    prop(ifc, "IOMediaAddressLength", os_number(6, 32));
    prop(ifc, "IOMaxTransferUnit", os_number(1500, 32));
    prop(ifc, "IOMACAddress", os_data(mac, 6));
    (void)svc_bool(ifc, "IOPrimaryInterface", 1);
    (void)svc_bool(ifc, "IOBuiltin", 1);
    (void)svc_bool(ifc, "IO80211InterfaceWiFiPrimary", 1);
    if (!svc_attach(ifc, ctl))
        return;
    svc_register(ifc, 0);
    net_state |= 4u;
}

/* An iPhone's kernel takes IOPlatformUUID from its NVRAM controller, which this phone does not have.  Without it
 * gethostuuid() never returns: configd waited there since the first runs, so it had no list of interfaces, and wifid found
 * no en0 in it (Runs 194, 195).  As IOPlatformExpert::registerNVRAMController does it. */
static void give_host_id(void)
{
    static const char model[32] = "SM-J320FN";
    char id[37];
    void *s;
    if (!device() || !(j3_cid[0] | j3_cid[1] | j3_cid[2] | j3_cid[3]))
        return;
    host_id(j3_cid, id);
    s = os_string(id);
    if (!s)
        return;
    device_prop("IOPlatformUUID", s);
    publish_res("IOPlatformUUID", s);
    os_free(s);
    s = os_data(model, sizeof(model));  /* only what About shows; iOS itself still sees an iPhone4,1 */
    device_prop("model-number", s);
    if (s)
        os_free(s);
    net_state |= 0x10u;
}

/* the phone's own serial number for Settings > About; never logged */
static void give_serial(char *sn)
{
    void *s;
    sn[23] = 0;
    s = sn[0] ? os_string(sn) : 0;
    device_prop("IOPlatformSerialNumber", s);
    if (s)
        os_free(s);
}

/* memory first, before the chip is touched */
static int net_memory(void)
{
    if (!aps)
        aps = io_malloc(sizeof(*aps));
    if (!ctl_vt)
        ctl_vt = io_malloc(VT_WORDS * 4u);
    if (!cur)
        cur = io_malloc(sizeof(*cur));
    if (!logins)
        logins = io_malloc(sizeof(*logins));
    if (!tx) {
        tx = io_malloc(sizeof(*tx));
        if (tx)
            wcn_wipe(tx, sizeof(*tx));
    }
    if (!aps || !ctl_vt || !cur || !logins || !tx)
        return -1;
    logins->n = 0;
    aps->n = 0;
    return 0;
}

static uint32_t net_attach(void)
{
    static const uint8_t all[6] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };
    static const char uid[] = "j3-sc2331-en0";
    uint32_t p[19], sdl[5], i;          /* struct ifnet_init_params, struct sockaddr_dl */
    uint8_t *b = (uint8_t *)sdl;
    void *ifp = 0;
    for (i = 0; i < 19u; i++)
        p[i] = 0;
    p[0] = (uint32_t)(uintptr_t)uid;
    p[1] = sizeof(uid) - 1u;
    p[2] = (uint32_t)(uintptr_t)"en";
    p[4] = 2;                           /* Ethernet family and type */
    p[5] = 6;
    p[6] = (uint32_t)(uintptr_t)en0_output;
    p[7] = ETHER_DEMUX;
    p[8] = ETHER_ADD;
    p[9] = ETHER_DEL;
    p[10] = ETHER_MULTI;
    p[11] = ETHER_FRAME;
    p[12] = (uint32_t)(uintptr_t)&net_state;
    p[13] = (uint32_t)(uintptr_t)en0_ioctl;
    p[15] = (uint32_t)(uintptr_t)en0_detach;
    p[17] = (uint32_t)(uintptr_t)all;
    p[18] = 6;
    if (if_allocate(p, &ifp) || !ifp)
        return 100u;
    (void)if_mtu(ifp, 1500);
    (void)if_addrlen(ifp, 6);
    (void)if_hdrlen(ifp, 14);
    (void)if_baudrate(ifp, 54000000ull);
    (void)if_flags(ifp, 0x8843u, 0xffffu);      /* up, broadcast, running, simplex, multicast */
    for (i = 0; i < 5u; i++)
        sdl[i] = 0;
    b[0] = 20;
    b[1] = 18;
    b[4] = 6;
    b[6] = 6;
    for (i = 0; i < 6u; i++)
        b[8 + i] = mac[i];
    if (if_attach(ifp, sdl))
        return 101u;
    en0 = ifp;
    net_state |= 1u;
    (void)if_lladdr(ifp, mac, 6);
    (void)bpf_attach(ifp, 1, 14, 0, 0);
    net_iokit();
    return 0;
}
