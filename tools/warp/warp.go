// Stremio Origin's built-in Cloudflare WARP: a free WARP device registered once (kept in <dir>/warp.json), a
// WireGuard tunnel to Cloudflare in user space (no root, no network setting on the TV changed) and a SOCKS5 proxy on
// 127.0.0.1 for the app alone. The app sends an addon's requests through it when the internet provider blocks that
// addon's address (core/netproxy.c). Built as libsbwarp.so (the TV loads it) or as a command, to try it on a computer:
//   go run . <dir> <port>
package main

/*
#include <stdlib.h>
*/
import "C"

import (
	"bytes"
	"crypto/rand"
	"encoding/base64"
	"encoding/binary"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"log"
	"net"
	"net/http"
	"net/netip"
	"os"
	"path/filepath"
	"strconv"
	"sync"
	"time"

	"golang.org/x/crypto/curve25519"
	"golang.zx2c4.com/wireguard/conn"
	"golang.zx2c4.com/wireguard/device"
	"golang.zx2c4.com/wireguard/tun/netstack"
)

const api = "https://api.cloudflareclient.com/v0a2158"

type account struct {
	Private  string `json:"private"`  // our key (base64)
	Peer     string `json:"peer"`     // Cloudflare's key (base64)
	Endpoint string `json:"endpoint"` // host:port
	V4       string `json:"v4"`
	V6       string `json:"v6"`
	ID       string `json:"id"`
	Token    string `json:"token"`
	Reserved []byte `json:"reserved"` // the three bytes WARP wants in each packet (from its client id)
}

func keypair() (priv, pub [32]byte, err error) {
	if _, err = rand.Read(priv[:]); err != nil {
		return
	}
	priv[0] &= 248
	priv[31] = (priv[31] & 127) | 64
	p, err := curve25519.X25519(priv[:], curve25519.Basepoint)
	copy(pub[:], p)
	return
}

func register(dir string) (*account, error) {
	path := filepath.Join(dir, "warp.json")
	if b, err := os.ReadFile(path); err == nil {
		var a account
		if json.Unmarshal(b, &a) == nil && a.Private != "" && a.Peer != "" {
			return &a, nil
		}
	}
	priv, pub, err := keypair()
	if err != nil {
		return nil, err
	}
	body, _ := json.Marshal(map[string]any{
		"key": base64.StdEncoding.EncodeToString(pub[:]), "install_id": "", "fcm_token": "",
		"tos": time.Now().UTC().Format("2006-01-02T15:04:05.000Z"), "model": "PC", "serial_number": "", "locale": "en_US",
	})
	req, _ := http.NewRequest("POST", api+"/reg", bytes.NewReader(body))
	req.Header.Set("Content-Type", "application/json; charset=UTF-8")
	req.Header.Set("User-Agent", "okhttp/3.12.1")
	req.Header.Set("CF-Client-Version", "a-6.30-2158")
	cl := &http.Client{Timeout: 20 * time.Second}
	res, err := cl.Do(req)
	if err != nil {
		return nil, fmt.Errorf("registering with Cloudflare WARP: %w", err)
	}
	defer res.Body.Close()
	rb, _ := io.ReadAll(res.Body)
	if res.StatusCode != 200 {
		return nil, fmt.Errorf("registering with Cloudflare WARP: HTTP %d", res.StatusCode)
	}
	var r struct {
		ID     string `json:"id"`
		Token  string `json:"token"`
		Config struct {
			ClientID string `json:"client_id"`
			Peers    []struct {
				PublicKey string `json:"public_key"`
				Endpoint  struct {
					Host string `json:"host"`
					V4   string `json:"v4"`
				} `json:"endpoint"`
			} `json:"peers"`
			Interface struct {
				Addresses struct {
					V4 string `json:"v4"`
					V6 string `json:"v6"`
				} `json:"addresses"`
			} `json:"interface"`
		} `json:"config"`
	}
	if err := json.Unmarshal(rb, &r); err != nil || len(r.Config.Peers) == 0 {
		return nil, errors.New("registering with Cloudflare WARP: an answer without a peer")
	}
	a := &account{Private: base64.StdEncoding.EncodeToString(priv[:]), Peer: r.Config.Peers[0].PublicKey,
		Endpoint: r.Config.Peers[0].Endpoint.Host, V4: r.Config.Interface.Addresses.V4, V6: r.Config.Interface.Addresses.V6, ID: r.ID, Token: r.Token}
	if cid, err := base64.StdEncoding.DecodeString(r.Config.ClientID); err == nil && len(cid) >= 3 {
		a.Reserved = cid[:3]
	}
	if a.Endpoint == "" {
		a.Endpoint = "engage.cloudflareclient.com:2408"
	}
	b, _ := json.Marshal(a)
	if err := os.WriteFile(path, b, 0600); err != nil {
		return nil, err
	}
	log.Printf("[warp] registered a free WARP device")
	return a, nil
}

// reservedBind puts WARP's three reserved bytes into every WireGuard packet sent (bytes 1-3 of the header)
type reservedBind struct {
	conn.Bind
	r [3]byte
}

func (b *reservedBind) Send(bufs [][]byte, ep conn.Endpoint) error {
	for _, p := range bufs {
		if len(p) > 3 {
			copy(p[1:4], b.r[:])
		}
	}
	return b.Bind.Send(bufs, ep)
}

// and takes them off every packet received (WireGuard reads the first four bytes as the message's type)
func (b *reservedBind) Open(port uint16) ([]conn.ReceiveFunc, uint16, error) {
	fns, p, err := b.Bind.Open(port)
	if err != nil {
		return fns, p, err
	}
	out := make([]conn.ReceiveFunc, len(fns))
	for i, fn := range fns {
		fn := fn
		out[i] = func(packets [][]byte, sizes []int, eps []conn.Endpoint) (int, error) {
			n, err := fn(packets, sizes, eps)
			for k := 0; k < n; k++ {
				if sizes[k] > 3 {
					packets[k][1], packets[k][2], packets[k][3] = 0, 0, 0
				}
			}
			return n, err
		}
	}
	return out, p, nil
}

func b64hex(s string) (string, error) {
	b, err := base64.StdEncoding.DecodeString(s)
	if err != nil || len(b) != 32 {
		return "", errors.New("a key that isn't one")
	}
	return hex.EncodeToString(b), nil
}

func resolveEndpoint(ep string) (string, error) {
	host, port, err := net.SplitHostPort(ep)
	if err != nil {
		return "", err
	}
	if ip := net.ParseIP(host); ip != nil {
		return ep, nil
	}
	ips, err := net.LookupIP(host)
	if err == nil {
		for _, ip := range ips {
			if ip.To4() != nil {
				return net.JoinHostPort(ip.String(), port), nil
			}
		}
	}
	return net.JoinHostPort("162.159.192.1", "2408"), nil // (WARP's well-known address, when the name doesn't resolve)
}

var (
	mu      sync.Mutex
	running bool
	lastErr string
)

func start(dir string, port int) error {
	a, err := register(dir)
	if err != nil {
		return err
	}
	var addrs []netip.Addr
	for _, s := range []string{a.V4, a.V6} {
		if ad, err := netip.ParseAddr(s); err == nil {
			addrs = append(addrs, ad)
		}
	}
	if len(addrs) == 0 {
		addrs = []netip.Addr{netip.MustParseAddr("172.16.0.2")}
	}
	tunDev, tnet, err := netstack.CreateNetTUN(addrs, []netip.Addr{netip.MustParseAddr("1.1.1.1"), netip.MustParseAddr("1.0.0.1")}, 1280)
	if err != nil {
		return err
	}
	var bind conn.Bind = conn.NewDefaultBind()
	if len(a.Reserved) == 3 {
		rb := &reservedBind{Bind: bind}
		copy(rb.r[:], a.Reserved)
		bind = rb
	}
	dev := device.NewDevice(tunDev, bind, device.NewLogger(loglevel(), "[warp] "))
	pk, err := b64hex(a.Private)
	if err != nil {
		return err
	}
	peer, err := b64hex(a.Peer)
	if err != nil {
		return err
	}
	ep, err := resolveEndpoint(a.Endpoint)
	if err != nil {
		return err
	}
	cfg := fmt.Sprintf("private_key=%s\npublic_key=%s\nendpoint=%s\nallowed_ip=0.0.0.0/0\nallowed_ip=::/0\npersistent_keepalive_interval=25\n", pk, peer, ep)
	if err := dev.IpcSet(cfg); err != nil {
		return err
	}
	if err := dev.Up(); err != nil {
		return err
	}
	ln, err := net.Listen("tcp", "127.0.0.1:"+strconv.Itoa(port))
	if err != nil {
		dev.Close()
		return err
	}
	log.Printf("[warp] the tunnel is up; the app's proxy on 127.0.0.1:%d", port)
	go func() {
		for {
			c, err := ln.Accept()
			if err != nil {
				return
			}
			go socks(c, tnet)
		}
	}()
	return nil
}

// a SOCKS5 server, CONNECT only, no login (it listens on 127.0.0.1 alone): names are looked up inside the tunnel
func socks(c net.Conn, tnet *netstack.Net) {
	defer c.Close()
	c.SetDeadline(time.Now().Add(30 * time.Second))
	h := make([]byte, 262)
	if _, err := io.ReadFull(c, h[:2]); err != nil || h[0] != 5 {
		return
	}
	if _, err := io.ReadFull(c, h[:h[1]]); err != nil {
		return
	}
	c.Write([]byte{5, 0})
	if _, err := io.ReadFull(c, h[:4]); err != nil || h[1] != 1 {
		c.Write([]byte{5, 7, 0, 1, 0, 0, 0, 0, 0, 0})
		return
	}
	var host string
	switch h[3] {
	case 1:
		if _, err := io.ReadFull(c, h[:4]); err != nil {
			return
		}
		host = net.IP(h[:4]).String()
	case 3:
		if _, err := io.ReadFull(c, h[:1]); err != nil {
			return
		}
		n := int(h[0])
		if _, err := io.ReadFull(c, h[:n]); err != nil {
			return
		}
		host = string(h[:n])
	case 4:
		if _, err := io.ReadFull(c, h[:16]); err != nil {
			return
		}
		host = net.IP(h[:16]).String()
	default:
		return
	}
	if _, err := io.ReadFull(c, h[:2]); err != nil {
		return
	}
	port := binary.BigEndian.Uint16(h[:2])
	up, err := tnet.Dial("tcp", net.JoinHostPort(host, strconv.Itoa(int(port))))
	if err != nil {
		c.Write([]byte{5, 4, 0, 1, 0, 0, 0, 0, 0, 0})
		return
	}
	defer up.Close()
	c.Write([]byte{5, 0, 0, 1, 0, 0, 0, 0, 0, 0})
	c.SetDeadline(time.Time{})
	done := make(chan struct{}, 2)
	go func() { io.Copy(up, c); done <- struct{}{} }()
	go func() { io.Copy(c, up); done <- struct{}{} }()
	<-done
}

// SbWarpStart starts WARP once (dir: where its device is kept; port: the proxy's on 127.0.0.1). 0 when it runs; the
// reason otherwise in SbWarpError. Blocking (the first time it registers): call it off the UI thread.
//
//export SbWarpStart
func SbWarpStart(dir *C.char, port C.int) C.int {
	mu.Lock()
	defer mu.Unlock()
	if running {
		return 0
	}
	if err := start(C.GoString(dir), int(port)); err != nil {
		lastErr = err.Error()
		log.Printf("[warp] %s", lastErr)
		return 1
	}
	running, lastErr = true, ""
	return 0
}

//export SbWarpError
func SbWarpError() *C.char { mu.Lock(); defer mu.Unlock(); return C.CString(lastErr) }

func main() {
	if len(os.Args) < 3 {
		fmt.Fprintln(os.Stderr, "usage: warp <dir> <port>")
		os.Exit(2)
	}
	p, _ := strconv.Atoi(os.Args[2])
	if err := start(os.Args[1], p); err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
	select {}
}

func loglevel() int {
	if os.Getenv("SB_WARP_DEBUG") != "" {
		return device.LogLevelVerbose
	}
	return device.LogLevelError
}
