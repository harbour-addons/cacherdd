// Experimental read-only interoperability check. Protocol adapted from
// caretdev/go-irisnative 97ff78d (Apache-2.0). See NOTICE for changes.
package main

import (
	"crypto/tls"
	"encoding/binary"
	"errors"
	"fmt"
	"io"
	"math/bits"
	"net"
	"os"
	"strconv"
	"time"
	"unicode/utf16"
)

var le = binary.LittleEndian
var malformed = errors.New("unsupported or incomplete server response")

type session struct {
	net.Conn
	seq uint32
}

// Only encode the short ASCII, binary and nonnegative integer arguments
// needed by this probe. No arbitrary class names or queries from the CLI.
func fields(args ...any) []byte {
	var b []byte
	for _, arg := range args {
		var data []byte
		tag := byte(1)
		switch v := arg.(type) {
		case string:
			data = []byte(v)
		case []byte:
			data = v
		case int:
			tag = 4
			if v < 0 {
				panic("negative probe constant")
			}
			for ; v > 0; v >>= 8 {
				data = append(data, byte(v))
			}
		default:
			panic("unsupported probe constant")
		}
		if len(data) > 253 {
			panic("oversized probe constant")
		}
		b = append(b, byte(len(data)+2), tag)
		b = append(b, data...)
	}
	return b
}

// This protocol transformation provides no transport encryption.
func loginBytes(s string) []byte {
	out := make([]byte, len(s))
	for i := 0; i < len(s); i++ {
		j := len(s) - 1 - i
		out[j] = bits.RotateLeft8((s[i]^0xa7)+byte(j), 5)
	}
	return out
}

func (s *session) call(op string, data []byte) ([]byte, error) {
	if err := s.SetDeadline(time.Now().Add(10 * time.Second)); err != nil {
		return nil, err
	}
	var h [14]byte
	le.PutUint32(h[:], uint32(len(data)))
	le.PutUint32(h[4:], s.seq)
	copy(h[12:], op)
	packet := append(h[:], data...)
	n, err := s.Write(packet)
	if err != nil {
		return nil, err
	}
	if n != len(packet) {
		return nil, io.ErrShortWrite
	}
	if op == "DC" {
		return nil, nil
	}
	if _, err = io.ReadFull(s, h[:]); err != nil {
		return nil, err
	}
	size := le.Uint32(h[:])
	if size > 1024*1024 || le.Uint32(h[4:]) != s.seq || le.Uint32(h[8:]) != 0 {
		return nil, malformed
	}
	s.seq++
	if status := le.Uint16(h[12:]); status != 0 {
		return nil, fmt.Errorf("server status %d", status)
	}
	reply := make([]byte, size)
	_, err = io.ReadFull(s, reply)
	return reply, err
}

func scalar(b []byte) (string, error) {
	if len(b) < 2 || int(b[0]) != len(b) {
		return "", malformed
	}
	p := b[2:]
	switch b[1] {
	case 1:
		return string(p), nil
	case 2:
		if len(p)%2 != 0 {
			return "", malformed
		}
		w := make([]uint16, len(p)/2)
		for i := range w {
			w[i] = le.Uint16(p[i*2:])
		}
		return string(utf16.Decode(w)), nil
	case 4:
		if len(p) > 8 {
			return "", malformed
		}
		var v uint64
		for i := len(p) - 1; i >= 0; i-- {
			v = v<<8 | uint64(p[i])
		}
		return strconv.FormatUint(v, 10), nil
	}
	return "", malformed
}

func check(c net.Conn, namespace, user, password string) error {
	defer c.Close()
	for _, field := range []string{namespace, user, password} {
		if len(field) == 0 || len(field) > 253 {
			return errors.New("set namespace, user and password (1–253 ASCII bytes each)")
		}
		for _, r := range field {
			if r < 32 || r > 126 {
				return errors.New("probe only supports printable ASCII login parameters")
			}
		}
	}
	s := session{Conn: c}
	hs, err := s.call("HS", []byte{69, 0})
	if err != nil {
		return fmt.Errorf("handshake: %w", err)
	}
	if len(hs) < 4 || le.Uint16(hs) == 0 || le.Uint16(hs) > 69 || le.Uint16(hs[2:]) > 1 {
		return malformed
	}
	result, err := s.call("CN", fields(namespace, loginBytes(user), loginBytes(password), "go", "client", "cachego", "", "go", "", 1, 0, 37))
	if err != nil {
		return fmt.Errorf("login: %w", err)
	}
	if len(result) < 2 {
		return malformed
	}
	for _, name := range []string{"RddJustATrip", "RddDateTime"} {
		b, err := s.call("\x4b\xc2", fields("Vouch.XhbRdd", name, 1, 1))
		if err != nil {
			return fmt.Errorf("%s: %w", name, err)
		}
		value, err := scalar(b)
		if err != nil {
			return fmt.Errorf("%s: %w", name, err)
		}
		if name == "RddJustATrip" {
			if value != "1" {
				return errors.New("unexpected RddJustATrip result")
			}
		} else if _, err = time.Parse("20060102", value); err != nil {
			return errors.New("expected server date in YYYYMMDD format")
		}
	}
	_, err = s.call("DC", nil)
	return err
}

func run() error {
	addr := os.Getenv("AF_CACHE_ADDR")
	host, _, err := net.SplitHostPort(addr)
	if err != nil || host == "" {
		return errors.New("set AF_CACHE_ADDR to host:port")
	}
	d := &net.Dialer{Timeout: 10 * time.Second}
	var c net.Conn
	if os.Getenv("AF_CACHE_LOCAL_PLAIN") == "YES" {
		if !net.ParseIP(host).IsLoopback() {
			return errors.New("plaintext requires a loopback IP")
		}
		c, err = d.Dial("tcp", addr)
	} else {
		c, err = tls.DialWithDialer(d, "tcp", addr, &tls.Config{MinVersion: tls.VersionTLS12, ServerName: host})
	}
	if err != nil {
		return err
	}
	return check(c, os.Getenv("AF_TEST_NAMESPACE"), os.Getenv("AF_TEST_USER"), os.Getenv("AF_TEST_PASSWORD"))
}
func main() {
	if err := run(); err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
	fmt.Println("Both CacheRDD class calls returned the expected results.")
}
