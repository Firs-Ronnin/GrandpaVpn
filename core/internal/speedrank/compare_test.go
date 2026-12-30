package speedrank

import (
	"context"
	"slices"
	"testing"
	"time"
)

func healthy(tag string, latency int) Member {
	return Member{Tag: tag, State: "ok", Qualified: true, LatencyMS: latency}
}

func TestShortlist(t *testing.T) {
	bad := healthy("dead", 10)
	bad.State = "dead"
	unstable := healthy("unstable", 11)
	unstable.RecentFailed = 3
	unqualified := healthy("untested", 9)
	unqualified.Qualified = false
	pool := Pool{"current", []Member{bad, unstable, unqualified,
		healthy("fast", 40), healthy("near", 60), healthy("extra", 50), healthy("current", 52)}}
	if tags := pool.Shortlist(); !slices.Equal(tags, []string{"current", "fast", "near"}) {
		t.Fatalf("unexpected shortlist: %v", tags)
	}
	pool.Members = []Member{healthy("current", 45), healthy("far", 66)}
	if got := pool.Shortlist(); len(got) != 0 {
		t.Fatal(got)
	}
	pool.Members = pool.Members[:1]
	poolFn := func() Pool { return pool }
	if winner := Compare(context.Background(), poolFn, func(string) Measurement {
		t.Fatal("unnecessary download for one exit")
		return Measurement{}
	}); winner != "" {
		t.Fatal(winner)
	}
}

func TestCompare(t *testing.T) {
	for _, test := range []struct {
		name  string
		rates []int64
		want  string
		order string
	}{
		{"stable", []int64{100, 145, 260, 201, 125}, "c", "abcca"},
		{"small fluctuation", []int64{100, 129, 114}, "", "abc"},
		{"spike", []int64{100, 500, 110, 120, 100}, "", "abcba"},
		{"control unavailable", []int64{0}, "", "a"},
		{"no usable sample", []int64{100, 0, 0}, "", "abc"},
		{"confirmation failed", []int64{100, 500, 110, 0}, "", "abcb"},
		{"control disappeared", []int64{100, 500, 110, 210, 0}, "", "abcba"},
	} {
		t.Run(test.name, func(t *testing.T) {
			pool := Pool{"a", []Member{healthy("a", 30), healthy("b", 35), healthy("c", 32)}}
			order := ""
			winner := Compare(context.Background(), func() Pool { return pool }, func(tag string) Measurement {
				if len(order) >= len(test.rates) {
					t.Fatalf("extra test for %q", tag)
				}
				rate := test.rates[len(order)]
				order += tag
				return Measurement{tag, rate, time.Now()}
			})
			if winner != test.want || order != test.order {
				t.Fatalf("winner %q, order %q", winner, order)
			}
		})
	}
}

func TestDiscardInvalidComparison(t *testing.T) {
	for _, reason := range []string{"expired", "tag mismatch", "cancelled", "failover", "membership"} {
		t.Run(reason, func(t *testing.T) {
			ctx, cancel := context.WithCancel(context.Background())
			defer cancel()
			pool := Pool{"a", []Member{healthy("a", 40), healthy("b", 41)}}
			calls := 0
			winner := Compare(ctx, func() Pool { return pool }, func(tag string) Measurement {
				calls++
				m := Measurement{tag, 100, time.Now()}
				if tag == "b" {
					m.BytesPerSecond = 1000
				}
				if calls == 2 {
					switch reason {
					case "expired":
						m.At = m.At.Add(-time.Minute)
					case "tag mismatch":
						m.Tag = "c"
					case "cancelled":
						cancel()
					case "failover":
						pool.Selected = "b"
					case "membership":
						pool.Members[1].Tag = "c"
					}
				}
				return m
			})
			if calls != 2 || winner != "" {
				t.Fatalf("calls=%d winner=%q", calls, winner)
			}
		})
	}
}
