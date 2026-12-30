#include "include/ui/simple/Setup.h"

#include <QPointer>

#include "include/configs/AutoSelectorPlan.h"
#include "include/configs/RuleSetMirror.h"
#include "include/database/GroupsRepo.h"
#include "include/database/ProfilesRepo.h"
#include "include/database/RoutesRepo.h"
#include "include/database/SimpleMode.h"
#include "include/engine/services/GroupService.h"
#include "include/engine/services/ProfileService.h"
#include "include/engine/services/RouteService.h"
#include "include/global/RunningProfiles.hpp"
#include "include/global/Utils.hpp"

namespace Grandpa {
    using Configs::SimpleMode::selectorSettings;

    static auto newSelector(int gid) {
        auto profile = Configs::ProfilesRepo::NewProfile("autoselector");
        if (auto *selector = profile->AutoSelector()) {
            selector->name = QStringLiteral("GrandpaVpn");
            selector->gids = {gid};
            selector->passive = true;
            selector->interruptOnSwitch = false;
        }
        return profile;
    }

    Setup::Setup() : ids_(Configs::SimpleMode::ids()) {}

    int Setup::subscription() const {
        const auto &groups = Configs::dataManager->groupsRepo;
        const int chosen = ids_.value("subscription", -1).toInt();
        int only = -1;
        int count = 0;
        for (const int id : groups->GetAllGroupIds()) {
            const auto group = groups->GetGroup(id);
            if (!group || group->archive || group->url.isEmpty() || group->Profiles().isEmpty()) continue;
            if (id == chosen) return id;
            only = id;
            ++count;
        }
        // Never silently switch between several subscriptions from the advanced UI.
        return count == 1 && chosen < 0 ? only : -1;
    }

    SubscriptionInfo Setup::info() const {
        const auto group = Configs::dataManager->groupsRepo->GetGroup(subscription());
        if (!group) return {};
        const auto &meta = group->sub_info;
        return {subscriptionUrl(group->url).host(), int(group->Profiles().size()), group->sub_last_update,
                meta.expire, meta.has_quota && meta.total > 0 ? meta.remaining() : -1};
    }

    bool Setup::sameSubscription(const QString &url) const {
        const auto group = Configs::dataManager->groupsRepo->GetGroup(subscription());
        return group && subscriptionUrl(group->url) == subscriptionUrl(url);
    }

    void Setup::stageSubscription(const QString &url, const std::function<void(int)> &done) {
        const auto parsed = subscriptionUrl(url);
        if (parsed.isEmpty()) {
            done(-1);
            return;
        }

        // Pin a subscription inherited from Advanced before adding a second group.
        const int current = Configs::dataManager->settingsRepo->simpleSubscription;
        if (current >= 0 && !ids_.contains("subscription")) {
            ids_.setValue("subscription", current);
            ids_.sync();
            if (ids_.status() != QSettings::NoError) {
                done(-1);
                return;
            }
        }
        // Do not schedule an unverified URL or import its routing settings.
        int gid = -1;
        if (Engine::GroupService::Add({.name = parsed.host(), .url = url.trimmed(), .autoUpdate = false}, &gid)) {
            done(-1);
            return;
        }
        const auto finish = [this, ids = QPointer<QSettings>(&ids_), gid, done](const Subscription::UpdateOutcome &result) {
            if (!ids || Configs::dataManager->settingsRepo->prepare_exit) return;
            const auto group = Configs::dataManager->groupsRepo->GetGroup(gid);
            if (!result.ok() || !group || group->Profiles().isEmpty()) {
                discard(gid);
                done(-1);
                return;
            }
            done(gid);
        };
        if (Engine::GroupService::Update(gid, finish)) {
            discard(gid);
            done(-1);
        }
    }

    void Setup::candidates(int gid, const std::function<void(const QList<int> &)> &done) {
        // Use the same eligibility rules as a real start. Planning may load thousands of profiles.
        runOnNewThread([ids = QPointer<QSettings>(&ids_), profile = newSelector(gid), done] {
            const auto pool = Configs::PlanAutoSelector(profile).pool;
            runOnUiThread([ids, pool, done] {
                if (ids && !Configs::dataManager->settingsRepo->prepare_exit) done(pool);
            });
        });
    }

    void Setup::discard(int gid) {
        // Only called for a group created by stageSubscription, never for a previous selection.
        if (gid >= 0 && gid != Configs::dataManager->settingsRepo->simpleSubscription)
            Engine::GroupService::Delete(gid);
    }

    bool Setup::activate(int gid) {
        const auto group = Configs::dataManager->groupsRepo->GetGroup(gid);
        if (!group || group->archive || group->Profiles().isEmpty()) return false;
        group->skip_auto_update = false;
        group->sub_options.update_interval = 360;
        group->sub_options.respect_server_interval = true;
        if (Engine::GroupService::Save(group)) return false;

        const auto previous = ids_.value("subscription");
        ids_.setValue("subscription", gid);
        ids_.sync();
        if (ids_.status() != QSettings::NoError) {
            if (previous.isValid()) ids_.setValue("subscription", previous);
            else ids_.remove("subscription");
            ids_.sync();
            return false;
        }
        Configs::dataManager->settingsRepo->simpleSubscription = gid;
        return true;
    }

    int Setup::ensureRoute() {
        const QString link = Configs::bundled_route_profile(QString(Configs::routeProfilesUrl) + "Bypass_Russia");
        if (link.isEmpty()) return -1;
        QString error, warnings;
        bool legacy = false;
        auto route = Configs::RouteProfile::FromShareInput(link.trimmed(), &error, &warnings, &legacy);
        if (!route || legacy || !error.isEmpty() || !warnings.isEmpty() || route->isRaw ||
            route->defaultOutboundID != Configs::proxyID) return -1;
        bool ruDomains = false, ruAddresses = false;
        for (const auto &rule : route->Rules) {
            if (!rule || rule->disabled || rule->outboundID != Configs::directID) continue;
            ruDomains |= rule->rule_set.contains("geosite-ru");
            ruAddresses |= rule->rule_set.contains("geoip-ru");
        }
        if (!ruDomains || !ruAddresses) return -1;
        const auto existing = Configs::dataManager->routesRepo->GetRouteProfile(ids_.value("route", -1).toInt());
        route->name = QStringLiteral("GrandpaVpn · Bypass Russia");
        if (existing && existing->name == route->name && !existing->isRemote && existing->source_gid < 0 &&
            existing->SameRouting(*route)) return existing->id;

        // Preserve manual edits. A changed bundled preset gets a new route.
        if (Engine::RouteService::Add(route)) return -1;
        ids_.setValue("route", route->id);
        return route->id;
    }

    Target Setup::prepare() {
        const int gid = subscription();
        if (gid < 0) return {};
        const int route = ensureRoute();
        if (route < 0) return {};
        auto *db = Configs::dataManager;
        int groupId = ids_.value("group", -1).toInt();
        const auto group = db->groupsRepo->GetGroup(groupId);
        if (!group || group->name != QStringLiteral("GrandpaVpn") || group->archive || group->auto_clear_unavailable ||
            !group->url.isEmpty() || group->route_id != route ||
            group->front_proxy_id >= 0 || group->landing_proxy_id >= 0) {
            if (Engine::GroupService::Add({.name = "GrandpaVpn", .routeId = route}, &groupId)) return {};
            ids_.setValue("group", groupId);
        }
        if (Configs::RouteIdFor(groupId) != route) return {};

        auto profile = newSelector(gid);
        auto *selector = profile->AutoSelector();
        if (!selector) return {};

        const auto existing = db->profilesRepo->GetProfile(ids_.value("selector", -1).toInt());
        auto *saved = existing ? existing->AutoSelector() : nullptr;
        if (saved && existing->gid == groupId && existing->handshake_via < 0 && existing->endpoint == Configs::EndpointSource{} &&
            selectorSettings(saved->ExportToJson()) == selectorSettings(selector->ExportToJson())) {
            profile = existing;
        } else {
            if (Engine::ProfileService::Add(profile, groupId)) return {};
            ids_.setValue("selector", profile->id);
        }
        ids_.setValue("subscription", gid);
        ids_.sync();
        return {profile->id, route, gid};
    }
}
