#pragma once
#include "NativeSession.h"

namespace u220::startup {
using BootReason = NativeSession::BootReason;
using RomPreference = NativeSession::RomPreference;

constexpr bool readsDefault(BootReason reason, bool hasMemory) noexcept {
    return reason == BootReason::startupDefault ||
           (reason == BootReason::config && !hasMemory);
}

struct BootPolicy {
    bool restore = false;
    bool useSavedCards = false;
    RomPreference preference = RomPreference::unchanged;
};

constexpr BootPolicy bootPolicy(BootReason reason) noexcept {
    switch (reason) {
    case BootReason::userDefault:
    case BootReason::startupDefault:
        return {false, true};
    case BootReason::projectRestore:
    case BootReason::stateFile:
        return {true, true};
    case BootReason::standaloneResume:
        return {true, true, RomPreference::ifMissing};
    case BootReason::relink:
        return {true, true, RomPreference::replace};
    case BootReason::config:
        return {false, false, RomPreference::replace};
    case BootReason::cold:
    case BootReason::warm:
        return {};
    }
    return {};
}

} // namespace u220::startup
