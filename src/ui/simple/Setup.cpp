#include "include/ui/simple/Setup.h"

#include <QPointer>

#include "include/configs/RuleSetMirror.h"
#include "include/database/GroupsRepo.h"
#include "include/database/ProfilesRepo.h"
#include "include/database/RoutesRepo.h"
#include "include/database/SimpleMode.h"
#include "include/engine/services/GroupService.h"
#include "include/engine/services/ProfileService.h"
#include "include/engine/services/RouteService.h"
#include "include/global/RunningProfiles.hpp"

namespace Grandpa {
    using Configs::SimpleMode::selectorSettings;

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

    void Setup::addSubscription(const QString &url, const std::function<void(bool)> &done) {
        const auto parsed = subscriptionUrl(url);
        if (parsed.isEmpty()) {
            done(false);
            return;
        }

        // Do not schedule an unverified URL or import its routing settings.
        int gid = -1;
        if (Engine::GroupService::Add({.name = parsed.host(), .url = url.trimmed(), .autoUpdate = false}, &gid)) {
            done(false);
            return;
        }
        const auto finish = [ids = QPointer<QSettings>(&ids_), gid, done](const Subscription::UpdateOutcome &result) {
            if (!ids || Configs::dataManager->settingsRepo->prepare_exit) return;
            const auto group = Configs::dataManager->groupsRepo->GetGroup(gid);
            if (!result.ok() || !group || group->Profiles().isEmpty()) {
                // Only this fresh, empty group is ours to remove.
                if (group && group->Profiles().isEmpty()) Engine::GroupService::Delete(gid);
                done(false);
                return;
            }
            group->skip_auto_update = false;
            group->sub_options.update_interval = 360;
            group->sub_options.respect_server_interval = true;
            if (Engine::GroupService::Save(group)) {
                done(false);
                return;
            }
            ids->setValue("subscription", gid);
            ids->sync();
            Configs::dataManager->settingsRepo->simpleSubscription = gid;
            done(true);
        };
        if (Engine::GroupService::Update(gid, finish)) {
            Engine::GroupService::Delete(gid);
            done(false);
        }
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

        auto profile = Configs::ProfilesRepo::NewProfile("autoselector");
        auto *selector = profile->AutoSelector();
        if (!selector) return {};
        selector->name = QStringLiteral("GrandpaVpn");
        selector->gids = {gid};
        selector->passive = true;
        selector->interruptOnSwitch = false;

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
