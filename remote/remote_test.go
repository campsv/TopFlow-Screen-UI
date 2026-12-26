// SPDX-License-Identifier: MIT
package main

// go test .   : a pretend Tailscale (testcontrol and a relay on this computer), the real program, and a second
// device in the same tailnet that tries to reach it. REMOTE_BIN: a program that is built already.

import (
	"bufio"
	"context"
	"encoding/json"
	"fmt"
	"io"
	"net"
	"net/http"
	"net/http/httptest"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
	"time"

	"tailscale.com/net/netns"
	"tailscale.com/tsnet"
	"tailscale.com/tstest/integration"
	"tailscale.com/tstest/integration/testcontrol"
	"tailscale.com/types/logger"
)

type prog struct {
	t     *testing.T
	cmd   *exec.Cmd
	in    io.WriteCloser
	lines chan state
}

func run(t *testing.T, bin, dir, control, lan string, ports ...string) *prog {
	p := &prog{t: t, cmd: exec.Command(bin, append([]string{dir, "topflow", lan}, ports...)...), lines: make(chan state, 100)}
	p.cmd.Env = append(os.Environ(), "TOPFLOW_REMOTE_CONTROL="+control)
	p.cmd.Stderr = os.Stderr
	p.in, _ = p.cmd.StdinPipe()
	out, _ := p.cmd.StdoutPipe()
	if err := p.cmd.Start(); err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { p.cmd.Process.Kill() })
	go func() {
		s := bufio.NewScanner(out)
		for s.Scan() {
			var v state
			if err := json.Unmarshal(s.Bytes(), &v); err != nil {
				t.Errorf("not JSON: %q", s.Text())
			}
			p.lines <- v
		}
		close(p.lines)
	}()
	return p
}

func (p *prog) until(what string, f func(state) bool) state {
	p.t.Helper()
	end := time.After(40 * time.Second)
	var seen []state
	for {
		select {
		case v, ok := <-p.lines:
			if !ok {
				p.t.Fatalf("%s: the program ended, seen %+v", what, seen)
			}
			seen = append(seen, v)
			if f(v) {
				return v
			}
		case <-end:
			p.t.Fatalf("%s: never came, seen %+v", what, seen)
		}
	}
}

func web(t *testing.T, addr, word string) (port string) {
	ln, err := net.Listen("tcp4", addr)
	if err != nil {
		t.Fatal(err)
	}
	s := &http.Server{Handler: http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if r.Method == "POST" {
			n, _ := io.Copy(io.Discard, r.Body)
			fmt.Fprintf(w, "%d", n)
			return
		}
		h, _, _ := net.SplitHostPort(r.RemoteAddr)
		fmt.Fprintf(w, "%s from %s", word, h)
	})}
	go s.Serve(ln)
	t.Cleanup(func() { s.Close() })
	_, port, _ = net.SplitHostPort(ln.Addr().String())
	return port
}

func lanAddr(t *testing.T) string {
	as, _ := net.InterfaceAddrs()
	for _, a := range as {
		if n, ok := a.(*net.IPNet); ok && n.IP.To4() != nil && !n.IP.IsLoopback() {
			return n.IP.String()
		}
	}
	t.Skip("this computer has no address of its own")
	return ""
}

func TestRemote(t *testing.T) {
	netns.SetEnabled(false)
	bin := os.Getenv("REMOTE_BIN")
	if bin == "" {
		bin = filepath.Join(t.TempDir(), "topflow-remote")
		if b, err := exec.Command("bash", "build.sh", "host", bin).CombinedOutput(); err != nil {
			t.Fatalf("%v %s", err, b)
		}
	}
	control := &testcontrol.Server{DERPMap: integration.RunDERPAndSTUN(t, logger.Discard, "127.0.0.1"), RequireAuth: true, Logf: logger.Discard}
	control.HTTPTestServer = httptest.NewUnstartedServer(control)
	control.HTTPTestServer.Start()
	t.Cleanup(control.HTTPTestServer.Close)
	url, lan := control.HTTPTestServer.URL, lanAddr(t)

	open := web(t, lan+":0", "open")
	shut := web(t, lan+":0", "shut")            // on the LAN address, but not one of ours
	inside := web(t, "127.0.0.1:0", "inside")   // only for the device itself
	both := web(t, "127.0.0.1:"+open, "inside") // the same port, as seen from the device itself

	dir := t.TempDir()
	p := run(t, bin, dir, url, lan, open, "1")
	v := p.until("login link", func(s state) bool { return s.State == "login" && s.URL != "" })
	if !control.CompleteAuth(v.URL) {
		t.Fatalf("not a login link: %q", v.URL)
	}
	on := p.until("on", func(s state) bool { return s.State == "on" && s.IP != "" })
	t.Logf("on: %+v", on)

	peer := &tsnet.Server{Dir: t.TempDir(), Hostname: "phone", ControlURL: url, UserLogf: logger.Discard, Logf: logger.Discard}
	if err := peer.Start(); err != nil {
		t.Fatal(err)
	}
	defer peer.Close()
	lc, _ := peer.LocalClient()
	for i := 0; ; i++ {
		st, err := lc.Status(context.Background())
		if err == nil && st.AuthURL != "" {
			control.CompleteAuth(st.AuthURL)
		}
		if err == nil && st.BackendState == "Running" && len(st.Peer) > 0 {
			break
		}
		if i > 150 {
			t.Fatal("the phone did not get in")
		}
		time.Sleep(200 * time.Millisecond)
	}
	c := &http.Client{Timeout: 5 * time.Second, Transport: &http.Transport{DialContext: peer.Dial, DisableKeepAlives: true}}
	get := func(port string) string {
		r, err := c.Get("http://" + on.IP + ":" + port + "/")
		if err != nil {
			return "no"
		}
		defer r.Body.Close()
		b, _ := io.ReadAll(r.Body)
		return string(b)
	}
	got := "no"
	for i := 0; i < 5 && got == "no"; i++ {
		got = get(open)
	}
	if got != "open from "+lan {
		t.Errorf("our port: %q, want it to come from the LAN address and not from 127.0.0.1", got)
	}
	for name, port := range map[string]string{"another port of the LAN address": shut, "a port of the device itself": inside} {
		if g := get(port); g != "no" {
			t.Errorf("%s can be reached: %q", name, g)
		}
	}
	_ = both
	for _, to := range []string{lan + ":" + shut, "127.0.0.1:" + inside, lan + ":" + open} { // as a way through to the network behind it
		ctx, cancel := context.WithTimeout(context.Background(), 2*time.Second)
		if d, err := lc.DialTCP(ctx, on.IP, 1); err == nil {
			d.SetDeadline(time.Now().Add(time.Second))
			if n, _ := d.Read(make([]byte, 1)); n > 0 {
				t.Errorf("port 1 answers for %s", to)
			}
			d.Close()
		}
		cancel()
	}
	big := 20 << 20 // an upgrade package goes this way too
	r, err := c.Post("http://"+on.IP+":"+open+"/", "application/octet-stream", io.LimitReader(zero{}, int64(big)))
	if err != nil {
		c.Timeout = 30 * time.Second
		r, err = c.Post("http://"+on.IP+":"+open+"/", "application/octet-stream", io.LimitReader(zero{}, int64(big)))
	}
	if err != nil {
		t.Errorf("20 MB: %v", err)
	} else {
		b, _ := io.ReadAll(r.Body)
		if string(b) != fmt.Sprint(big) {
			t.Errorf("20 MB: %s arrived", b)
		}
	}

	// ended with its input, and back without a new login
	p.in.Close()
	done := make(chan error, 1)
	go func() { done <- p.cmd.Wait() }()
	select {
	case err := <-done:
		if err != nil {
			t.Errorf("end: %v", err)
		}
	case <-time.After(15 * time.Second):
		t.Error("it did not end with its input")
	}
	p = run(t, bin, dir, url, lan, open)
	if again := p.until("on again", func(s state) bool { return s.State == "on" && s.IP != "" }); again.IP != on.IP {
		t.Errorf("another address after a restart: %s, was %s", again.IP, on.IP)
	}
	if f, err := os.Stat(filepath.Join(dir, "tailscaled.state")); err != nil || f.Mode().Perm()&0o077 != 0 {
		t.Errorf("the key can be read by others: %v %v", f, err)
	}
	fmt.Fprintln(p.in, "logout")
	p.cmd.Wait()
	if left, _ := os.ReadDir(dir); len(left) > 0 {
		t.Errorf("left after the logout: %v", left)
	}
	p = run(t, bin, dir, url, lan, open)
	p.until("a new link after the logout", func(s state) bool { return s.State == "login" && s.URL != "" && s.URL != v.URL })
}

type zero struct{}

func (zero) Read(b []byte) (int, error) { clear(b); return len(b), nil }

// LINKD: topflow-linkd built for this computer. The whole way: the switch, the login, and what somebody in the
// tailnet gets without the token.
func TestLinkd(t *testing.T) {
	linkd, bin := os.Getenv("LINKD"), os.Getenv("REMOTE_BIN")
	if linkd == "" || bin == "" {
		t.Skip("needs LINKD and REMOTE_BIN")
	}
	netns.SetEnabled(false)
	control := &testcontrol.Server{DERPMap: integration.RunDERPAndSTUN(t, logger.Discard, "127.0.0.1"), RequireAuth: true, Logf: logger.Discard}
	control.HTTPTestServer = httptest.NewUnstartedServer(control)
	control.HTTPTestServer.Start()
	t.Cleanup(control.HTTPTestServer.Close)
	url, lan, home := control.HTTPTestServer.URL, lanAddr(t), t.TempDir()
	os.Mkdir(filepath.Join(home, "bin"), 0o755)
	b, err := os.ReadFile(bin)
	if err != nil {
		t.Fatal(err)
	}
	os.WriteFile(filepath.Join(home, "bin", "topflow-remote"), b, 0o755)
	cmd := exec.Command(linkd, "9470")
	cmd.Env = append(os.Environ(), "LINK_HOME="+home, "LINK_DIR="+home, "REMOTE_LAN="+lan, "TOPFLOW_REMOTE_CONTROL="+url, "LINK_LAN_ALL=1", "LINK_DATAD=1", "LINK_DATAD_LAN=1")
	if err := cmd.Start(); err != nil {
		t.Fatal(err)
	}
	defer func() { cmd.Process.Kill(); cmd.Wait() }()
	local := func(method, path, body string) (v struct{ State, URL, IP, Why string }) {
		req, _ := http.NewRequest(method, "http://127.0.0.1:9470"+path, strings.NewReader(body))
		r, err := http.DefaultClient.Do(req)
		if err == nil {
			json.NewDecoder(r.Body).Decode(&v)
			r.Body.Close()
		}
		return v
	}
	time.Sleep(time.Second)
	local("POST", "/remote/set", `{"on":true}`)
	ip := ""
	for i := 0; i < 100 && ip == ""; i++ {
		v := local("GET", "/remote", "")
		if v.URL != "" {
			control.CompleteAuth(v.URL)
		}
		if v.State == "on" {
			ip = v.IP
		}
		time.Sleep(300 * time.Millisecond)
	}
	if ip == "" {
		t.Fatalf("not on: %+v", local("GET", "/remote", ""))
	}
	control.RequireAuth = false
	peer := &tsnet.Server{Dir: t.TempDir(), Hostname: "phone", ControlURL: url, UserLogf: logger.Discard, Logf: logger.Discard}
	ctx, cancel := context.WithTimeout(context.Background(), 30*time.Second)
	defer cancel()
	if _, err := peer.Up(ctx); err != nil {
		t.Fatal(err)
	}
	defer peer.Close()
	c := &http.Client{Timeout: 5 * time.Second, Transport: &http.Transport{DialContext: peer.Dial, DisableKeepAlives: true}}
	for path, want := range map[string]int{"/remote/hello?n=" + strings.Repeat("a", 32): 200, "/version": 401, "/remote": 401, "/sms": 401, "/dev": 401} {
		code := 0
		for i := 0; i < 5 && code == 0; i++ {
			if r, err := c.Get("http://" + ip + ":9470" + path); err == nil {
				code = r.StatusCode
				r.Body.Close()
			}
		}
		if code != want {
			t.Errorf("%s from outside: %d, want %d", path, code, want)
		}
	}
	if r, err := c.Post("http://"+ip+":9470/quit", "application/json", nil); err == nil && r.StatusCode != 401 {
		t.Errorf("/quit from outside: %d", r.StatusCode)
	}
}
