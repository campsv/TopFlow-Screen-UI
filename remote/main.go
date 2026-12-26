// SPDX-License-Identifier: MIT

// topflow-remote lets the owner's own devices reach this TopFlow from anywhere, over Tailscale.
//
//	topflow-remote DIR NAME LAN-ADDRESS PORT...
//
// It is a small tailnet node of its own (tsnet): no network interface, no routes, nothing for the devices at home.
// Of what the other devices ask for, only the given ports are taken, and each connection is passed on to the same
// port of the LAN address. Never to 127.0.0.1: the services trust that one without a password, this way they ask
// for it just as they ask a phone on the WiFi.
//
// topflow-linkd starts it and talks with it over the pipes: every line on stdout is the state as JSON; "logout" on
// stdin forgets the account and ends the program, and so does the end of stdin, without forgetting.
package main

import (
	"bufio"
	"context"
	"encoding/json"
	"fmt"
	"io"
	"log"
	"net"
	"os"
	"path/filepath"
	"strings"
	"sync"
	"time"

	_ "golang.org/x/crypto/x509roots/fallback" // the device's own list may be missing or old
	"tailscale.com/client/local"
	"tailscale.com/ipn"
	"tailscale.com/net/netns"
	"tailscale.com/tsnet"
)

const maxConns = 64

type state struct {
	State   string `json:"state"`             // starting, login, approve, on, off
	URL     string `json:"url,omitempty"`     // where to log in
	IP      string `json:"ip,omitempty"`      // this device's address in the tailnet
	Name    string `json:"name,omitempty"`    // and its full name
	User    string `json:"user,omitempty"`    // whose tailnet it is
	Expires int64  `json:"expires,omitempty"` // when it has to log in again, 0 never
	Why     string `json:"why,omitempty"`
}

var (
	outMu sync.Mutex
	last  state
)

func tell(s state) {
	outMu.Lock()
	defer outMu.Unlock()
	if s == last {
		return
	}
	last = s
	b, _ := json.Marshal(s)
	fmt.Printf("%s\n", b)
}

func main() {
	if len(os.Args) == 2 && os.Args[1] == "--version" {
		fmt.Println("topflow-remote 1")
		return
	}
	if len(os.Args) < 5 {
		log.Fatal("topflow-remote DIR NAME LAN-ADDRESS PORT...")
	}
	dir, name, lan, ports := os.Args[1], os.Args[2], net.ParseIP(os.Args[3]), os.Args[4:]
	if lan == nil || lan.IsLoopback() || lan.IsUnspecified() {
		log.Fatal("not a LAN address")
	}
	// Its own packets leave like any other program's here: no marks, no binding to an interface.
	netns.SetEnabled(false)

	s := &tsnet.Server{
		Dir:        dir,
		Hostname:   name,
		ControlURL: os.Getenv("TOPFLOW_REMOTE_CONTROL"), // the tests have a server of their own
		UserLogf:   func(string, ...any) {},             // it would write the login link into the log
		Logf:       func(string, ...any) {},
	}
	if os.Getenv("TOPFLOW_REMOTE_DEBUG") != "" {
		s.Logf = log.Printf
	}
	tell(state{State: "starting"})
	if err := s.Start(); err != nil {
		log.Fatalf("start: %v", err)
	}
	lc, err := s.LocalClient()
	if err != nil {
		log.Fatalf("client: %v", err)
	}
	slots := make(chan struct{}, maxConns)
	for _, p := range ports {
		ln, err := s.Listen("tcp", ":"+p)
		if err != nil {
			log.Fatalf("port %s: %v", p, err)
		}
		go serve(ln, net.JoinHostPort(lan.String(), p), slots)
	}
	go orders(s, lc, dir)
	watch(lc)
}

// orders waits for what topflow-linkd wants, or for its end. After a logout nothing of the account is left here, and
// topflow-linkd starts the program again as a new device.
func orders(s *tsnet.Server, lc *local.Client, dir string) {
	in := bufio.NewScanner(os.Stdin)
	for in.Scan() {
		if strings.TrimSpace(in.Text()) != "logout" {
			continue
		}
		ctx, cancel := context.WithTimeout(context.Background(), 15*time.Second)
		if err := lc.Logout(ctx); err != nil { // away from the network it stays in Tailscale's list until it is removed there
			log.Printf("logout: %v", err)
		}
		cancel()
		s.Close()
		if all, err := os.ReadDir(dir); err == nil {
			for _, f := range all {
				os.RemoveAll(filepath.Join(dir, f.Name()))
			}
		}
		os.Exit(0)
	}
	s.Close()
	os.Exit(0)
}

// watch reports the state for as long as the program runs. It asks every few seconds: that also shows an expiry
// that was changed on Tailscale's website.
func watch(lc *local.Client) {
	for {
		ctx, cancel := context.WithTimeout(context.Background(), 10*time.Second)
		st, err := lc.StatusWithoutPeers(ctx)
		cancel()
		if err != nil {
			log.Printf("status: %v", err)
			time.Sleep(3 * time.Second)
			continue
		}
		o := state{State: "starting"}
		switch st.BackendState {
		case ipn.NeedsLogin.String():
			o = state{State: "login", URL: st.AuthURL}
		case ipn.NeedsMachineAuth.String():
			o.State = "approve"
		case ipn.Stopped.String():
			o.State = "off"
		case ipn.Running.String():
			o.State = "on"
			for _, ip := range st.TailscaleIPs {
				if ip.Is4() {
					o.IP = ip.String()
				}
			}
			if st.Self != nil {
				o.Name = strings.TrimSuffix(st.Self.DNSName, ".")
				if st.Self.KeyExpiry != nil {
					o.Expires = st.Self.KeyExpiry.Unix()
				}
				if u, ok := st.User[st.Self.UserID]; ok {
					o.User = u.LoginName
				}
				if !st.Self.Online {
					o.Why = "offline"
				}
			}
		}
		tell(o)
		wait := 2 * time.Second
		if o.State == "on" {
			wait = 5 * time.Second
		}
		time.Sleep(wait)
	}
}

func serve(ln net.Listener, to string, slots chan struct{}) {
	for {
		c, err := ln.Accept()
		if err != nil {
			return // closed: the program is about to end
		}
		select {
		case slots <- struct{}{}:
			go func() {
				defer func() { <-slots }()
				pass(c, to)
			}()
		default:
			c.Close()
		}
	}
}

// pass moves the bytes both ways. The services answer one request per connection, so a silent one is over.
func pass(c net.Conn, to string) {
	defer c.Close()
	d, err := net.DialTimeout("tcp4", to, 5*time.Second)
	if err != nil {
		return
	}
	defer d.Close()
	done := make(chan struct{}, 2)
	move := func(dst, src net.Conn) {
		buf := make([]byte, 16<<10)
		for {
			src.SetReadDeadline(time.Now().Add(3 * time.Minute))
			n, err := src.Read(buf)
			if n > 0 {
				dst.SetWriteDeadline(time.Now().Add(time.Minute))
				if _, werr := dst.Write(buf[:n]); werr != nil {
					break
				}
			}
			if err != nil {
				if err == io.EOF {
					if h, ok := dst.(interface{ CloseWrite() error }); ok {
						h.CloseWrite()
						done <- struct{}{}
						return
					}
				}
				break
			}
		}
		c.Close()
		d.Close()
		done <- struct{}{}
	}
	go move(d, c)
	go move(c, d)
	<-done
	<-done
}
