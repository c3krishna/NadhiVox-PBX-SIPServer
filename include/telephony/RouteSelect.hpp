/********************** Version >>> Q100_V2.0_R1.0  <<< ***********************/
// RouteSelect.hpp — pick application/provider from called number + source IP.

#ifndef __SIPGW_ROUTE_SELECT_HPP
#define __SIPGW_ROUTE_SELECT_HPP

#include <string>
#include "Config.hpp"

namespace sipgw {

inline bool pattern_match(const std::string &pat, const std::string &value) {
    if (pat.empty() || pat == "*" || pat == "default") return true;
    if (!pat.empty() && pat[pat.size() - 1] == '*') {
        std::string prefix = pat.substr(0, pat.size() - 1);
        return value.size() >= prefix.size() &&
               value.compare(0, prefix.size(), prefix) == 0;
    }
    return pat == value;
}

inline int match_specificity(const std::string &m) {
    if (m.empty() || m == "*" || m == "default") return 0;
    if (!m.empty() && m[m.size() - 1] == '*') return (int)m.size() - 1;
    return (int)m.size() + 1000; // exact beats prefix
}

inline bool better_route(const RouteRule &a, const RouteRule &b) {
    int sa = match_specificity(a.match), sb = match_specificity(b.match);
    if (sa != sb) return sa > sb;
    return a.priority < b.priority;
}

struct RouteDecision {
    bool ok;
    std::string kind;   // application | provider
    std::string name;
    const ApplicationPeerConfig *app;
    const ServiceProviderConfig *provider;
    RouteDecision()
        : ok(false), app(NULL), provider(NULL) {}
};

// preferred_kind: "application" | "provider" | "" (any)
inline RouteDecision select_route(const Config &cfg,
                                  const std::string &called,
                                  const std::string &preferred_kind) {
    RouteDecision d;
    const RouteRule *best = NULL;
    for (size_t i = 0; i < cfg.routes.size(); ++i) {
        const RouteRule &r = cfg.routes[i];
        if (!r.enabled) continue;
        if (!preferred_kind.empty() && r.target_kind != preferred_kind)
            continue;
        if (!pattern_match(r.match, called)) continue;
        if (!best || better_route(r, *best))
            best = &r;
    }

    if (best) {
        d.kind = best->target_kind;
        d.name = best->target_name;
    } else {
        d.kind = preferred_kind.empty() ? "application" : preferred_kind;
        if (d.kind == "application") {
            d.name = cfg.default_application;
            if (d.name.empty() && !cfg.applications.empty())
                d.name = cfg.applications[0].name;
        } else {
            d.name = cfg.default_provider;
            if (d.name.empty() && !cfg.providers.empty())
                d.name = cfg.providers[0].sp_name;
        }
    }

    if (d.kind == "application") {
        d.app = cfg.find_application(d.name);
        d.ok = d.app != NULL;
    } else {
        d.provider = cfg.find_provider(d.name);
        d.ok = d.provider != NULL;
    }
    return d;
}

inline const ApplicationPeerConfig *
find_application_by_source_ip(const Config &cfg, const std::string &ip) {
    const ApplicationPeerConfig *best = NULL;
    for (size_t i = 0; i < cfg.applications.size(); ++i) {
        const ApplicationPeerConfig &a = cfg.applications[i];
        if (!a.present) continue;
        for (size_t j = 0; j < a.allowed_ips.size(); ++j) {
            if (a.allowed_ips[j] == ip) {
                if (!best || a.priority < best->priority)
                    best = &a;
                break;
            }
        }
    }
    return best;
}

} // namespace sipgw

#endif // __SIPGW_ROUTE_SELECT_HPP
