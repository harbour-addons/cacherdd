package main

import (
	"bytes"
	"encoding/hex"
	"errors"
	"io"
	"net"
	"strings"
	"testing"
)

func TestProbe(t *testing.T) {
	for _, mode := range []string{"success", "login rejected", "truncated", "wrong sequence", "wrong result", "too large"} {
		t.Run(mode, func(t *testing.T) {
			a, b := net.Pipe()
			done := make(chan error, 1)
			go func() { done <- check(a, "TEST", "u", "p") }()
			defer b.Close()
			for seq, op := range []string{"HS", "CN", "K\xc2", "K\xc2", "DC"} {
				var h [14]byte
				if _, err := io.ReadFull(b, h[:]); err != nil {
					t.Fatal(err)
				}
				if string(h[12:]) != op || le.Uint32(h[4:]) != uint32(seq) {
					t.Fatal("unexpected command")
				}
				body := make([]byte, le.Uint32(h[:]))
				if _, err := io.ReadFull(b, body); err != nil {
					t.Fatal(err)
				}
				if seq == 4 {
					break
				}
				if seq == 2 || seq == 3 {
					name := []string{"RddJustATrip", "RddDateTime"}[seq-2]
					if !bytes.Equal(body, fields("Vouch.XhbRdd", name, 1, 1)) {
						t.Fatal("wrong arguments")
					}
				}
				payload := [][]byte{{69, 0, 1, 0}, fields("ok"), fields(1), fields("20261217")}[seq]
				h[12], h[13] = 0, 0
				if seq == 2 && mode == "wrong result" {
					payload = fields(0)
				}
				le.PutUint32(h[:], uint32(len(payload)))
				if seq == 1 && mode == "login rejected" {
					le.PutUint16(h[12:], 417)
					b.Write(h[:])
					break
				}
				if seq == 2 && mode == "wrong sequence" {
					h[4] = 9
					b.Write(h[:])
					break
				}
				if seq == 2 && mode == "too large" {
					le.PutUint32(h[:], 1<<30)
					b.Write(h[:])
					break
				}
				if seq == 3 && mode == "truncated" {
					b.Write(h[:])
					b.Write(payload[:2])
					b.Close()
					break
				}
				for _, v := range append(h[:], payload...) {
					if _, err := b.Write([]byte{v}); err != nil {
						t.Fatal(err)
					}
				}
				if seq == 2 && mode == "wrong result" {
					break
				}
			}
			err := <-done
			if (err == nil) != (mode == "success") {
				t.Fatal(mode, err)
			}
			if mode == "login rejected" && !strings.Contains(err.Error(), "417") {
				t.Fatal(err)
			}
			if mode == "truncated" && !errors.Is(err, io.ErrUnexpectedEOF) {
				t.Fatal(err)
			}
		})
	}
}
func TestClassPacket(t *testing.T) {
	got := hex.EncodeToString(fields("Vouch.XhbRdd", "RddJustATrip", 1, 1))
	if got != "0e01566f7563682e5868625264640e015264644a7573744154726970030401030401" {
		t.Fatal(got)
	}
}
func TestRejectRemotePlain(t *testing.T) {
	t.Setenv("AF_CACHE_ADDR", "192.0.2.1:1972")
	t.Setenv("AF_CACHE_LOCAL_PLAIN", "YES")
	if err := run(); err == nil || !strings.Contains(err.Error(), "loopback") {
		t.Fatal(err)
	}
}
