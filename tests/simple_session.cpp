#include "include/ui/simple/Session.h"
#include "include/ui/simple/Recovery.h"
#include "include/engine/connection/SimpleStartIntent.h"

#define CHECK(condition) do { if (!(condition)) return __LINE__; } while (false)

int main() {
    using Session = Grandpa::Session;
    using Phase = Session::Phase;
    Session session;
    Session::Observation good{false, true, 7, 42, true, true};
    Session::Observation idle{true};
    CHECK(session.begin(1));
    CHECK(!session.begin(2));
    CHECK(session.dispatch(1, 7, 42));
    CHECK(!session.dispatch(1, 7, 42));
    session.observe(good);
    CHECK(session.phase() == Phase::Starting);
    CHECK(!session.started(1, 9, true));
    CHECK(session.started(1, 7, true));
    CHECK(!session.started(1, 7, false));
    for (int i = 0; i < 5; ++i) {
        auto wrong = good;
        if (i == 0) wrong.tun = false;
        if (i == 1) wrong.serverUsable = false;
        if (i == 2) wrong.route = 9;
        if (i == 3) wrong.profile = 8;
        if (i == 4) wrong.running = false;
        CHECK(session.unexpectedConnection(wrong) == (i == 0 || i == 2 || i == 3));
        session.observe(wrong);
        CHECK(session.phase() == Phase::Starting);
    }
    session.observe(good);
    CHECK(session.phase() == Phase::Online);
    auto offline = good;
    offline.serverUsable = false;
    session.observe(offline);
    CHECK(session.phase() == Phase::Recovering);
    session.observe(good);
    CHECK(session.phase() == Phase::Online);
    session.observe(idle);
    CHECK(session.phase() == Phase::Recovering);
    session.observe(good);
    CHECK(session.phase() == Phase::Online);
    session.stop();
    session.observe(good);
    CHECK(!session.wantsVpn() && !session.begin(2));
    session.observe(idle);
    CHECK(session.phase() == Phase::Off && session.begin(2));
    session.stop(true);
    session.observe(idle);
    CHECK(session.phase() == Phase::Failed && session.begin(3));
    CHECK(!session.dispatch(2, 7, 42));
    CHECK(session.dispatch(3, 7, 42));
    CHECK(!session.started(1, 7, true));
    session.observe(good);
    CHECK(session.phase() == Phase::Starting);
    CHECK(session.started(3, 7, false));
    session.observe(idle);
    CHECK(session.phase() == Phase::Failed);
    CHECK(session.begin(4) && session.dispatch(4, 7, 42));
    session.stop();
    CHECK(!session.started(4, 7, true));
    session.observe(idle);
    CHECK(session.phase() == Phase::Off);
    CHECK(session.begin(5) && session.dispatch(5, 7, 42));
    CHECK(session.started(5, 7, true));
    session.observe(good);
    auto wrongRoute = good;
    wrongRoute.route = 9;
    CHECK(session.unexpectedConnection(wrongRoute));
    session.stop(true);
    CHECK(!session.unexpectedConnection(wrongRoute));
    session.observe(idle);
    CHECK(session.phase() == Phase::Failed);

    // A missing Xray database is recoverable once per click, with a new start serial.
    Session geo;
    CHECK(geo.begin(10) && geo.dispatch(10, 7, 42));
    CHECK(!geo.waitForAssets(9, 7) && !geo.waitForAssets(10, 8));
    CHECK(geo.waitForAssets(10, 7));
    geo.observe(idle);
    CHECK(geo.phase() == Phase::Downloading && geo.wantsVpn() && !geo.accepted());
    CHECK(!geo.begin(11) && !geo.dispatch(10, 7, 42) && !geo.started(10, 7, true));
    CHECK(!geo.assetsReady(10) && geo.assetsReady(11));
    CHECK(geo.dispatch(11, 7, 42) && !geo.started(10, 7, false));
    CHECK(!geo.waitForAssets(11, 7));
    CHECK(geo.started(11, 7, true));
    geo.observe(good);
    CHECK(geo.phase() == Phase::Online);
    geo.stop();
    geo.observe(idle);
    CHECK(geo.begin(12) && geo.dispatch(12, 7, 42) && geo.waitForAssets(12, 7));
    geo.stop();
    CHECK(!geo.assetsReady(13));
    geo.observe(idle);
    CHECK(geo.phase() == Phase::Off && !geo.assetsReady(13));
    CHECK(geo.begin(13) && geo.dispatch(13, 7, 42) && geo.waitForAssets(13, 7));
    geo.stop(true);
    geo.observe(idle);
    CHECK(geo.phase() == Phase::Failed && !geo.assetsReady(14));

    using Recovery = Grandpa::Recovery;
    using Issue = Recovery::Issue;
    // A selector state alone is not proof of a successful probe. An exhausted
    // pool may still carry the previous selected member in the same snapshot.
    Recovery initial;
    Recovery::Sample first{.coreReady = true, .running = true, .fresh = true, .usable = true, .build = 1};
    initial.observe(first, 0);
    CHECK(initial.issue() != Issue::None);
    first.lastOkMs = 100;
    first.exhausted = true;
    initial.observe(first, 1);
    CHECK(initial.issue() == Issue::Pool);
    first.exhausted = false;
    initial.observe(first, 2);
    CHECK(initial.issue() == Issue::None);
    Recovery cached;
    cached.begin(200);
    first.networkChangedMs = 50; // Previous session's last interface event.
    cached.observe(first, 0);
    CHECK(cached.issue() == Issue::Server && cached.takeRecheck());
    cached.observe(first, 1000);
    CHECK(cached.issue() != Issue::None && !cached.takeRecheck());
    first.lastOkMs = 201;
    cached.observe(first, 2000);
    CHECK(cached.issue() == Issue::None);
    cached.subscriptionChanged(1);
    cached.begin(400);
    cached.observe(first, 0);
    CHECK(cached.issue() == Issue::Server && cached.takeRecheck());

    // Exercise every combination of running flags, including contradictory
    // reports while the engine is changing state.
    for (unsigned flags = 0; flags < 128; ++flags) {
        Session probe;
        CHECK(probe.begin(1) && probe.dispatch(1, 7, 42) && probe.started(1, 7, true));
        probe.observe({.idle = bool(flags & 1), .running = bool(flags & 2),
                       .profile = flags & 4 ? 7 : 6, .route = flags & 8 ? 42 : 43,
                       .tun = bool(flags & 16), .serverUsable = bool(flags & 32), .recovering = bool(flags & 64)});
        CHECK((probe.phase() == Phase::Online) == (flags == 62));
        probe.stop();
        probe.observe(good);
        CHECK(!probe.accepted() && probe.phase() == Phase::Stopping);
        probe.observe(idle);
        CHECK(probe.phase() == Phase::Off);
    }

    // A denied elevation request, a busy adapter or missing route all fail
    // before dispatch. Late preparation callbacks cannot revive the old run.
    Session preparation;
    CHECK(!preparation.begin(0) && preparation.begin(10));
    CHECK(!preparation.dispatch(10, -1, 42) && !preparation.dispatch(10, 7, -1));
    preparation.stop(true);
    preparation.observe(idle);
    CHECK(preparation.phase() == Phase::Failed && preparation.begin(11));
    CHECK(!preparation.dispatch(10, 7, 42) && preparation.dispatch(11, 7, 42));
    CHECK(!preparation.started(10, 7, true));

    Recovery recovery;
    Recovery::Sample sample{.coreReady = true, .running = true, .fresh = true, .usable = true,
                            .lastOkMs = 1000, .build = 1};
    recovery.observe(sample, 0);
    CHECK(recovery.issue() == Issue::None);
    // Losing the network with a cached successful probe must not select a dead pool.
    sample.offline = sample.exhausted = true;
    sample.networkChangedMs = 2000;
    recovery.observe(sample, 1000);
    recovery.observe(sample, 3600000);
    CHECK(recovery.issue() == Issue::Offline && !recovery.expired() && !recovery.takeRecheck());
    sample.offline = sample.exhausted = false;
    sample.networkChangedMs = 3000;
    recovery.observe(sample, 3601000);
    CHECK(recovery.issue() == Issue::Network && recovery.takeRecheck());
    recovery.observe(sample, 3602000);
    CHECK(recovery.issue() == Issue::Network && !recovery.takeRecheck());
    sample.lastOkMs = 3100;
    recovery.observe(sample, 3603000);
    CHECK(recovery.issue() == Issue::None);
    // Same-interface wake: no new OS interface event, and a response from before sleep.
    recovery.networkChanged(4000);
    recovery.observe(sample, 9000000);
    CHECK(recovery.issue() == Issue::Network && recovery.takeRecheck() && !recovery.expired());
    sample.lastOkMs = 4200;
    recovery.observe(sample, 9001000);
    CHECK(recovery.issue() == Issue::None);
    // Even a fresh probe is stale if the subscription replaced the selected profile.
    recovery.subscriptionChanged(1);
    recovery.observe(sample, 9002000);
    CHECK(recovery.issue() == Issue::Subscription);
    sample.build = 2;
    recovery.observe(sample, 9003000);
    CHECK(recovery.issue() == Issue::None);
    sample.coreReady = false;
    recovery.observe(sample, 9004000);
    CHECK(recovery.issue() == Issue::Service);
    sample.coreReady = true;
    sample.fresh = false;
    recovery.observe(sample, 9005000);
    CHECK(recovery.issue() == Issue::Service);
    sample.fresh = true;
    recovery.observe(sample, 9006000);
    CHECK(recovery.issue() == Issue::None);
    sample.usable = false;
    recovery.observe(sample, 9007000);
    CHECK(recovery.issue() == Issue::Server);
    sample.exhausted = true;
    recovery.observe(sample, 9027000);
    CHECK(recovery.issue() == Issue::Pool && !recovery.expired());
    recovery.observe(sample, 9126999);
    CHECK(!recovery.expired());
    recovery.observe(sample, 9127000);
    CHECK(recovery.issue() == Issue::Pool && recovery.expired());

    // When Windows reports local-only access a working tunnel is stronger evidence.
    sample.localOnly = true;
    recovery.observe(sample, 9500000);
    CHECK(recovery.issue() == Issue::Offline && !recovery.expired());
    sample.usable = true;
    sample.exhausted = false;
    recovery.observe(sample, 9501000);
    CHECK(recovery.issue() == Issue::None);
    CHECK(session.begin(6) && session.dispatch(6, 7, 42) && session.started(6, 7, true));
    offline.recovering = true;
    session.observe(offline);
    CHECK(session.phase() == Phase::Recovering);
    session.stop();
    CHECK(!session.accepted());
    session.observe(idle);
    session.observe(good);
    CHECK(session.phase() == Phase::Off && !session.wantsVpn());
    CHECK(!session.started(6, 7, true));

    Engine::SimpleStartIntent intent;
    CHECK(!intent.accept(7, 0, false));
    CHECK(intent.accept(7, 51, true));
    CHECK(intent.accept(7, 51, false));
    CHECK(intent.accept(7, 0, false)); // supervisor resumes after a crash
    CHECK(!intent.accept(9, 0, true)); // an individual member is never the target
    intent.clear();
    CHECK(!intent.accept(7, 0, false));
    CHECK(!intent.accept(7, 0, true));
    CHECK(!intent.accept(7, 51, false));
    CHECK(intent.accept(7, 52, true));
    CHECK(!intent.accept(7, 51, false));
    CHECK(intent.accept(7, 52, false));
    CHECK(!intent.accept(9, 51, true));
    CHECK(intent.accept(7, 0, false));
    intent.clear();
    CHECK(!intent.accept(7, 52, true));
    CHECK(intent.accept(7, 53, true));
    return 0;
}
