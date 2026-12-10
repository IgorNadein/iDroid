// SPDX-License-Identifier: GPL-3.0-or-later

// Adapted from upstream b9134e3 by Everett: Darwin's settid restore contract.
#pragma once
#include <cstdint>
#include "darwin.h"

namespace idroid::proc {

struct Cred {
  uint32_t ruid, euid, svuid, rgid, egid, svgid;
};
inline constexpr uint32_t kAuthIdNone = UINT32_MAX - 100;

struct ThreadIdentity {
  int32_t owner = 0;
  Cred credentials{};

  bool assumed(int32_t pid) const { return owner && owner == pid; }

  int assume(int32_t pid, const Cred& process, uint32_t uid, uint32_t gid) {
    // Check the process, never the assumed thread's credentials.
    if (process.euid != 0) return darwin::EPERM_;
    if (uid == kAuthIdNone) {
      if (!assumed(pid)) return darwin::EPERM_;
      owner = 0;
      return 0;
    }
    if (assumed(pid)) return darwin::EPERM_;
    credentials = {uid, uid, uid, gid, gid, gid};
    owner = pid;
    return 0;
  }
};

}  // namespace idroid::proc
