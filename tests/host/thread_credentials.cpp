// SPDX-License-Identifier: GPL-3.0-or-later

#include "../../kernel/thread_credentials.h"
#include <cassert>
#include <cstdio>
using namespace idroid::proc;
using idroid::darwin::EPERM_;

int main() {
  ThreadIdentity t;
  const Cred root{0,0,0,0,0,0};
  const Cred user{33,33,33,33,33,33};
  assert(kAuthIdNone==0xffffff9b);
  assert(t.assume(10,root,kAuthIdNone,kAuthIdNone)==EPERM_);
  assert(t.assume(10,root,33,44)==0 && t.assumed(10));
  assert(t.credentials.ruid==33 && t.credentials.euid==33 && t.credentials.svuid==33);
  assert(t.credentials.rgid==44 && t.credentials.egid==44 && t.credentials.svgid==44);
  assert(t.assume(10,root,34,34)==EPERM_ && t.credentials.euid==33);
  assert(!t.assumed(11)); // fork child acts as process
  assert(t.assume(11,root,kAuthIdNone,kAuthIdNone)==EPERM_);
  assert(t.assume(10,root,kAuthIdNone,33)==0 && !t.assumed(10));
  assert(t.assume(10,user,0,0)==EPERM_);
  assert(t.assume(10,user,kAuthIdNone,kAuthIdNone)==EPERM_);
  assert(t.assume(10,root,33,33)==0);
  assert(t.assume(10,user,kAuthIdNone,kAuthIdNone)==EPERM_ && t.assumed(10));
  assert(t.assume(10,root,kAuthIdNone,kAuthIdNone)==0);
  puts("Thread credentials: restore, root checks, no nesting and fork ownership passed");
}
