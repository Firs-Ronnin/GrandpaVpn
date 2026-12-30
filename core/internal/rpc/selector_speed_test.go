package rpc

import (
	"context"
	"testing"
	"time"

	"ThroneCore/internal/speedrank"
	"github.com/sagernet/sing-box/protocol/group"
)

// Only the interface used by the real group is stubbed. Run the same preference and expiry logic as the live RPC.
type comparisonSelector struct {
	group.AutoSelectorGroup
	status     group.AutoSelectorStatus
	selections []string
}

func (s *comparisonSelector) Status() group.AutoSelectorStatus { return s.status }
func (s *comparisonSelector) SelectOutbound(tag string) bool {
	s.selections = append(s.selections, tag)
	s.status.Pinned = tag
	if tag != "" {
		s.status.Selected = tag
	}
	return true
}

func newComparisonSelector() *comparisonSelector {
	return &comparisonSelector{status: group.AutoSelectorStatus{Selected: "a", Members: []group.AutoSelectorMemberStatus{
		{Tag: "a", Qualified: true, State: "ok", AverageMs: 30},
		{Tag: "b", Qualified: true, State: "ok", AverageMs: 35},
	}}}
}

func fastB(_ context.Context, tag string) speedrank.Measurement {
	rate := int64(100)
	if tag == "b" {
		rate = 300
	}
	return speedrank.Measurement{Tag: tag, BytesPerSecond: rate, At: time.Now()}
}

func TestSpeedPreference(t *testing.T) {
	for _, reason := range []string{"expired", "failed", "high latency", "network", "manual", "teardown"} {
		t.Run(reason, func(t *testing.T) {
			session := speedSession{epoch: 7}
			defer session.reset(false)
			selector := newComparisonSelector()
			session.run(context.Background(), 7, selector, fastB)
			session.mu.Lock()
			if session.timer != nil {
				session.timer.Stop()
			}
			session.mu.Unlock()
			if selector.status.Pinned != "b" || selector.status.Selected != "b" {
				t.Fatal("did not select the faster member")
			}
			expected := ""
			switch reason {
			case "expired":
				session.check(7, time.Now().Add(-time.Second))
			case "high latency":
				selector.status.Members[1].AverageMs = 180
				session.check(7, time.Now().Add(time.Minute))
			case "failed":
				selector.status.Members[1].State = "dead"
				selector.status.Selected = "a"
				session.check(7, time.Now().Add(time.Minute))
			case "network":
				session.reset(true)
			case "manual":
				selector.status.Pinned = "a"
				expected = "a"
				session.check(7, time.Now().Add(time.Minute))
			case "teardown":
				session.reset(false)
				expected = "b" // the closing instance should not be touched
			}
			if selector.status.Pinned != expected || session.revision() == 7 {
				t.Fatalf("after %s: %v", reason, selector.selections)
			}
			session.run(context.Background(), 7, selector, func(context.Context, string) speedrank.Measurement {
				t.Fatal("stale epoch accepted")
				return speedrank.Measurement{}
			})
		})
	}
}

func TestSpeedResetDuringComparison(t *testing.T) {
	session := speedSession{epoch: 7}
	selector := newComparisonSelector()
	defer session.reset(false)
	calls := 0
	session.run(context.Background(), 7, selector, func(ctx context.Context, tag string) speedrank.Measurement {
		calls++
		if calls == 4 {
			session.reset(true)
			if ctx.Err() == nil {
				t.Fatal("network change did not cancel the comparison")
			}
		}
		return fastB(ctx, tag)
	})
	if calls != 4 || len(selector.selections) != 0 {
		t.Fatal("applied stale comparison")
	}
}

func TestSpeedPreservesManualChoice(t *testing.T) {
	session := speedSession{epoch: 7}
	selector := newComparisonSelector()
	selector.status.Pinned = "a"
	session.run(context.Background(), 7, selector, func(context.Context, string) speedrank.Measurement {
		t.Fatal("tested pinned group")
		return speedrank.Measurement{}
	})
	if len(selector.selections) != 0 {
		t.Fatal("overrode a manual choice")
	}
}
