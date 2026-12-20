// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "PcmBuffer.hpp"
#include <aspl/Driver.hpp>

namespace easy {

// Supplied by the plug-in factory, never by a HAL client.
struct IdentityChecks {
    std::uint32_t (*readerUID)(pid_t);
    Source (*verifiedWriter)(pid_t);
};

std::shared_ptr<aspl::Device> makeMicrophone(
    const std::shared_ptr<aspl::Context>& context, IdentityChecks checks);
IdentityChecks systemChecks();

} // namespace easy
