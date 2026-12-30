package rpc

import (
	"context"
	"slices"
	"sync"
	"time"

	"ThroneCore/gen"
	"ThroneCore/internal/autoselect"
	"ThroneCore/internal/probe"
	"ThroneCore/internal/speedrank"

	"github.com/sagernet/sing-box/protocol/group"
)

// Positional member tags may be reused by the next box. The epoch binds a comparison
// and its temporary preference to one instance, network and subscription revision.
type speedSession struct {
	mu        sync.Mutex
	epoch     int64
	cancel    context.CancelFunc
	owner     group.AutoSelectorGroup
	preferred string
	timer     *time.Timer
}

var selectorSpeed = speedSession{epoch: time.Now().UnixNano()}

func (s *speedSession) revision() int64 {
	s.mu.Lock()
	defer s.mu.Unlock()
	return s.epoch
}

// Called with the lock held. On teardown never reach back into a closing selector.
func (s *speedSession) clear(release bool) {
	s.epoch++
	if s.cancel != nil {
		s.cancel()
		s.cancel = nil
	}
	if s.timer != nil {
		s.timer.Stop()
		s.timer = nil
	}
	if release && s.owner != nil && s.owner.Status().Pinned == s.preferred {
		s.owner.SelectOutbound("")
	}
	s.owner, s.preferred = nil, ""
}

func (s *speedSession) reset(release bool) {
	s.mu.Lock()
	defer s.mu.Unlock()
	s.clear(release)
}

func (s *speedSession) check(epoch int64, deadline time.Time) {
	s.mu.Lock()
	defer s.mu.Unlock()
	if s.epoch != epoch || s.owner == nil {
		return
	}
	status := s.owner.Status()
	// Never re-pin a failed winner when it recovers. Normal health-based failover wins.
	if time.Now().Before(deadline) && !status.Suspended && status.Selected == s.preferred && status.Pinned == s.preferred {
		// Recheck the same latency and reliability thresholds as the original decision.
		status.Pinned = ""
		if len(comparisonPool(status).Shortlist()) > 1 {
			s.timer.Reset(2 * time.Second)
			return
		}
	}
	s.clear(true)
}

func comparisonPool(status group.AutoSelectorStatus) speedrank.Pool {
	if status.Suspended || status.Balance || status.Pinned != "" || status.Strategy == "priority" {
		return speedrank.Pool{}
	}
	pool := speedrank.Pool{Selected: status.Selected}
	for _, m := range status.Members {
		pool.Members = append(pool.Members, speedrank.Member{
			Tag: m.Tag, LatencyMS: m.AverageMs, Qualified: m.Qualified, State: m.State,
			Failures: m.Failures, Samples: m.Samples, RecentFailed: m.RecentFailed, RecentAnswered: m.RecentAnswered,
		})
	}
	return pool
}

func (s *speedSession) compare(in *gen.SpeedTestRequest) *gen.SpeedTestResponse {
	out := &gen.SpeedTestResponse{}
	epoch := in.GetSelectorEpoch()
	if !in.GetTestCurrent() || epoch != s.revision() {
		return out
	}
	box := currentBox()
	if box == nil {
		return out
	}
	for _, selector := range autoselect.Of(box.Outbound()) {
		if selector.Tag() != in.GetCompareSelector() {
			continue
		}
		s.run(probe.TestContext(), epoch, selector, func(ctx context.Context, tag string) speedrank.Measurement {
			measurement, result := probe.MeasureMember(ctx, box, tag)
			out.Results = append(out.Results, speedTestResultToProto(*result))
			return measurement
		})
		break
	}
	return out
}

func (s *speedSession) run(parent context.Context, epoch int64, selector group.AutoSelectorGroup,
	measure func(context.Context, string) speedrank.Measurement) {
	s.mu.Lock()
	if epoch != s.epoch || s.cancel != nil || s.owner != nil {
		s.mu.Unlock()
		return
	}
	ctx, cancel := context.WithTimeout(parent, 30*time.Second)
	s.cancel = cancel
	s.mu.Unlock()
	defer cancel()

	pool := func() speedrank.Pool { return comparisonPool(selector.Status()) }
	initial := pool().Selected
	winner := speedrank.Compare(ctx, pool, func(tag string) speedrank.Measurement { return measure(ctx, tag) })

	s.mu.Lock()
	defer s.mu.Unlock()
	if epoch != s.epoch {
		return
	}
	s.cancel = nil
	if winner == "" || ctx.Err() != nil {
		return
	}
	latest := pool()
	if latest.Selected != initial || !slices.Contains(latest.Shortlist(), winner) {
		return
	}
	// No database write or persisted pinnedID. SelectOutbound retains the core's failover logic.
	if !selector.SelectOutbound(winner) {
		return
	}
	s.owner, s.preferred = selector, winner
	deadline := time.Now().Add(10 * time.Minute)
	s.timer = time.AfterFunc(2*time.Second, func() { s.check(epoch, deadline) })
}
