// Package speedrank compares only healthy, near-latency exits. Results live for one comparison.
package speedrank

import (
	"context"
	"math"
	"slices"
	"time"
)

type Member struct {
	Tag                          string
	LatencyMS                    int
	Qualified                    bool
	State                        string
	Failures, Samples            int
	RecentFailed, RecentAnswered int
}

type Pool struct {
	Selected string
	Members  []Member
}

// Members arrive in the selector's own health order. Always include the current exit as a control.
func (p Pool) Shortlist() []string {
	best := math.MaxInt
	var healthy []Member
	for _, m := range p.Members {
		if m.Tag == "" || m.State != "ok" || !m.Qualified || m.LatencyMS <= 0 ||
			m.Failures >= 2 && m.Failures*4 >= m.Samples ||
			m.RecentFailed >= 2 && m.RecentFailed*3 >= m.RecentAnswered {
			continue
		}
		best = min(best, m.LatencyMS)
		healthy = append(healthy, m)
	}
	if len(healthy) < 2 {
		return nil
	}
	limit := best + max(20, best/5)
	tags := []string{p.Selected}
	found := false
	for _, m := range healthy {
		if m.LatencyMS > limit {
			continue
		}
		if m.Tag == p.Selected {
			found = true
		} else if len(tags) < 3 && !slices.Contains(tags, m.Tag) {
			tags = append(tags, m.Tag)
		}
	}
	if !found || len(tags) < 2 {
		return nil
	}
	return tags
}

type Measurement struct {
	Tag            string
	BytesPerSecond int64
	At             time.Time
}

func (m Measurement) valid(tag string, now time.Time) bool {
	age := now.Sub(m.At)
	return m.Tag == tag && m.BytesPerSecond > 0 && age >= 0 && age <= 30*time.Second
}

func better(challenger, current Measurement, now time.Time) bool {
	return challenger.valid(challenger.Tag, now) && current.valid(current.Tag, now) &&
		float64(challenger.BytesPerSecond) >= 1.30*float64(current.BytesPerSecond)
}

// Compare samples sequentially to avoid competing for bandwidth. Confirm the lead in
// reverse order, and abandon the decision if the active exit or the shortlist changes.
func Compare(ctx context.Context, pool func() Pool, measure func(string) Measurement) string {
	tags := pool().Shortlist()
	if len(tags) < 2 {
		return ""
	}
	same := func() bool {
		if ctx.Err() != nil {
			return false
		}
		now := pool().Shortlist()
		if len(now) != len(tags) || now[0] != tags[0] {
			return false
		}
		for _, tag := range tags[1:] {
			if !slices.Contains(now, tag) {
				return false
			}
		}
		return true
	}
	read := func(tag string) Measurement {
		if !same() {
			return Measurement{}
		}
		m := measure(tag)
		if !m.valid(tag, time.Now()) {
			return Measurement{}
		}
		return m
	}
	current := read(tags[0])
	if current.Tag == "" {
		return ""
	}
	var winner Measurement
	for _, tag := range tags[1:] {
		sample := read(tag)
		if sample.BytesPerSecond > winner.BytesPerSecond {
			winner = sample
		}
	}
	if !better(winner, current, time.Now()) {
		return ""
	}
	second := read(winner.Tag)
	if second.Tag == "" {
		return ""
	}
	control := read(current.Tag)
	now := time.Now()
	if same() && better(winner, current, now) && better(second, control, now) {
		return winner.Tag
	}
	return ""
}
