// Package routecheck checks the files in the Windows ZIP before publication.
// It never opens a socket or changes the host routing table.
package routecheck

import (
	"bytes"
	"context"
	"encoding/base64"
	"encoding/json"
	"os"
	"path/filepath"
	"strings"
	"testing"

	"github.com/sagernet/sing-box/adapter"
	"github.com/sagernet/sing-box/common/srs"
	"github.com/sagernet/sing-box/route/rule"
	M "github.com/sagernet/sing/common/metadata"
)

type preset struct {
	Kind    string
	Default string `json:"default_outbound"`
	Rules   []struct {
		Action, Outbound string
		Disabled         bool
		Sets             []string `json:"rule_set"`
	}
}

func TestBypassRussia(t *testing.T) {
	dir := os.Getenv("GRANDPAVPN_RULESETS")
	if dir == "" {
		t.Skip("requires packaged rule sets")
	}
	read := func(name string) []byte {
		data, err := os.ReadFile(filepath.Join(dir, name))
		if err != nil {
			t.Fatal(err)
		}
		return data
	}
	encoded, ok := strings.CutPrefix(strings.TrimSpace(string(read("Bypass_Russia"))), "throne://route/")
	if !ok {
		t.Fatal("missing route link")
	}
	encoded = strings.NewReplacer("-", "+", "_", "/").Replace(strings.TrimRight(encoded, "="))
	data, err := base64.RawStdEncoding.DecodeString(encoded)
	if err != nil {
		t.Fatal(err)
	}
	var p preset
	if err = json.Unmarshal(data, &p); err != nil {
		t.Fatal(err)
	}
	if p.Kind != "throne-route-profile" || p.Default != "proxy" {
		t.Fatal("expected a routing profile with proxy fallback")
	}

	// Keep exception priority explicit, even if the current data sets do not overlap.
	expected := map[string]string{
		"geoip-ru": "direct", "geosite-ru": "direct", "geosite-category-ru": "direct",
		"geosite-ru-available-only-inside": "direct", "geosite-ru-blocked": "proxy",
	}
	sets := map[string][]adapter.HeadlessRule{}
	positions := map[string]int{}
	for i, r := range p.Rules {
		if r.Disabled {
			continue
		}
		for _, tag := range r.Sets {
			if expected[tag] == "" || expected[tag] != r.Outbound || r.Action != "route" || sets[tag] != nil {
				t.Fatalf("unexpected routing for %q at rule %d", tag, i)
			}
			positions[tag] = i
			binary, err := srs.Read(bytes.NewReader(read(tag+".srs")), false)
			if err != nil {
				t.Fatalf("%s: %v", tag, err)
			}
			for _, item := range binary.Options.Rules {
				matcher, err := rule.NewHeadlessRule(context.Background(), item)
				if err != nil {
					t.Fatalf("%s: %v", tag, err)
				}
				sets[tag] = append(sets[tag], matcher)
			}
		}
	}
	for tag := range expected {
		if len(sets[tag]) == 0 {
			t.Fatalf("missing or empty set %s", tag)
		}
	}
	for _, tag := range []string{"geoip-ru", "geosite-ru", "geosite-category-ru"} {
		if positions[tag] <= positions["geosite-ru-blocked"] {
			t.Fatal("blocked-site exception must precede the general bypass")
		}
	}

	// Only the preset's public destination rule sets are evaluated here.
	// The local-network rule, DNS and actual TUN capture require a Windows session.
	lookup := func(host string) string {
		for _, r := range p.Rules {
			if r.Disabled {
				continue
			}
			for _, tag := range r.Sets {
				for _, matcher := range sets[tag] {
					if matcher.Match(&adapter.InboundContext{Destination: M.ParseSocksaddrHostPort(host, 443)}) {
						return r.Outbound
					}
				}
			}
		}
		return p.Default
	}
	for host, want := range map[string]string{
		"yandex.ru": "direct", "77.88.55.55": "direct", "example.org": "proxy",
		"1.1.1.1": "proxy", "2001:4860:4860::8888": "proxy",
	} {
		if got := lookup(host); got != want {
			t.Errorf("%s: got %s, expected %s", host, got, want)
		}
	}
}
