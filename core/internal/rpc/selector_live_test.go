package rpc

import (
	"context"
	"errors"
	"fmt"
	"net"
	"slices"
	"testing"
	"time"

	"ThroneCore/gen"

	"github.com/sagernet/sing-box/adapter"
	"github.com/sagernet/sing-box/option"
	"github.com/sagernet/sing-box/protocol/group"
	"github.com/sagernet/sing/common/logger"
	M "github.com/sagernet/sing/common/metadata"
	"github.com/sagernet/sing/service"
	"google.golang.org/protobuf/proto"
)

func TestNetworkChangeInSelectorReply(t *testing.T) {
	// A recently healthy selector may still report a choice after the network was lost.
	// The UI needs both timestamps to reject that cached result.
	const before = int64(1800000000000)
	status := group.AutoSelectorStatus{Selected: "a", Members: []group.AutoSelectorMemberStatus{
		{Tag: "a", State: "ok", LastOK: time.UnixMilli(before)},
	}}
	for _, event := range []*egressEvent{nil, {before + 1, true}, {before + 2, false}} {
		encoded, err := proto.Marshal(selectorSnapshot(status, 42, event))
		if err != nil {
			t.Fatal(err)
		}
		var reply gen.AutoSelectorStatus
		if err := proto.Unmarshal(encoded, &reply); err != nil {
			t.Fatal(err)
		}
		if reply.GetSelectorEpoch() != 42 || reply.GetMembers()[0].GetLastOkMs() != before {
			t.Fatal("lost selector identity or probe timestamp")
		}
		if event == nil {
			if reply.GetNetworkOffline() || reply.GetNetworkChangedMs() != 0 {
				t.Fatal("invented outage")
			}
		} else if reply.GetNetworkChangedMs() != event.changedMs || reply.GetNetworkOffline() != event.offline {
			t.Fatal("lost network event")
		}
	}
}

type rankOutbound struct {
	adapter.Outbound
	tag     string
	manager *rankManager
}

func (o *rankOutbound) Tag() string     { return o.tag }
func (*rankOutbound) Network() []string { return []string{"tcp", "udp"} }

func (o *rankOutbound) DialContext(_ context.Context, _ string, _ M.Socksaddr) (net.Conn, error) {
	o.manager.dials = append(o.manager.dials, o.tag)
	if o.manager.failed == o.tag {
		return nil, errors.New("member unavailable")
	}
	client, server := net.Pipe()
	server.Close()
	return client, nil
}

type rankManager struct {
	adapter.OutboundManager
	dials  []string
	failed string
}

func (m *rankManager) Outbound(tag string) (adapter.Outbound, bool) {
	return &rankOutbound{tag: tag, manager: m}, true
}

func TestSelectorPoolSizes(t *testing.T) {
	for _, size := range []int{0, 1, 3, 500} {
		t.Run(fmt.Sprint(size), func(t *testing.T) {
			ctx, cancel := context.WithCancel(context.Background())
			defer cancel()
			ctx = service.ContextWith[adapter.OutboundManager](ctx, &rankManager{})
			var options option.AutoSelectorOutboundOptions
			for i := 0; i < size; i++ {
				tag := fmt.Sprintf("server-%03d", i)
				options.Outbounds = append(options.Outbounds, option.OutboundReference{Tag: tag})
				options.Warm = append(options.Warm, option.AutoSelectorWarmEntry{Tag: tag, RTT: 30, Age: 10})
			}
			outbound, err := group.NewAutoSelector(ctx, nil, logger.NOP(), "proxy", options)
			if err == nil {
				err = outbound.(*group.AutoSelector).Start(adapter.StartStateStart, nil)
			}
			if size == 0 {
				if err == nil {
					t.Fatal("empty selector accepted")
				}
				return
			}
			if err != nil {
				t.Fatal(err)
			}
			status := outbound.(*group.AutoSelector).Status()
			reply := autoSelectorStatusToProto(status)
			if len(reply.GetMembers()) != size || reply.GetSelected() == "" {
				t.Fatalf("got %d members, selected %q", len(reply.GetMembers()), reply.GetSelected())
			}
			if last := reply.GetMembers()[0].GetLastOkMs(); last <= 0 || last > time.Now().Add(-9*time.Second).UnixMilli() {
				t.Fatal("cached probe reported as a new result")
			}
			shortlist := comparisonPool(status).Shortlist()
			if size == 1 && len(shortlist) != 0 || size >= 3 && len(shortlist) != 3 {
				t.Fatalf("unexpected speed candidates %v", shortlist)
			}
		})
	}
}

// Start the actual sing-box selector with two known latencies. Only its transports are
// stubs. Skip StartStateStarted to keep background network probes out of the test.
func TestSpeedRankingChangesLiveSelector(t *testing.T) {
	ctx, cancel := context.WithCancel(context.Background())
	defer cancel()
	manager := &rankManager{}
	ctx = service.ContextWith[adapter.OutboundManager](ctx, manager)
	outbound, err := group.NewAutoSelector(ctx, nil, logger.NOP(), "proxy", option.AutoSelectorOutboundOptions{
		Outbounds:   []option.OutboundReference{{Tag: "a"}, {Tag: "b"}},
		DialRetries: 2,
		Warm:        []option.AutoSelectorWarmEntry{{Tag: "a", RTT: 30}, {Tag: "b", RTT: 35}},
	})
	if err != nil {
		t.Fatal(err)
	}
	selector := outbound.(*group.AutoSelector)
	if err := selector.Start(adapter.StartStateStart, nil); err != nil {
		t.Fatal(err)
	}
	if first := selector.Status(); first.Selected != "a" || first.MembersQualified != 2 {
		t.Fatalf("bad initial pool: %+v", first)
	}
	session := speedSession{epoch: 3}
	defer session.reset(true)
	session.run(ctx, 3, selector, fastB)
	after := autoSelectorStatusToProto(selector.Status())
	if after.GetSelected() != "b" || selector.Selected("tcp").Tag() != "b" || selector.Selected("udp").Tag() != "b" {
		t.Fatalf("selector did not use winner: %v", after)
	}
	dial := func() {
		conn, err := selector.DialContext(ctx, "tcp", M.ParseSocksaddr("example.invalid:443"))
		if err != nil {
			t.Fatal(err)
		}
		conn.Close()
	}
	dial()
	manager.failed = "b"
	dial()
	if !slices.Equal(manager.dials, []string{"b", "b", "a"}) || selector.Status().Selected != "a" {
		t.Fatalf("expected fallback after winning member failed, attempts %v, selected %s", manager.dials, selector.Status().Selected)
	}
	session.reset(true)
	if selector.Status().Pinned != "" {
		t.Fatal("preference was not released")
	}
}
