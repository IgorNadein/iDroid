// SPDX-License-Identifier: GPL-3.0-or-later

// Exercise the real panel server using an injected transient scanout failure.
// Build on Android with hostlink.cpp; no iOS guest, no GPU and no app data.
#include "../../kernel/hostlink.h"
#include <arpa/inet.h>
#include <atomic>
#include <cassert>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <pthread.h>
#include <sys/socket.h>
#include <unistd.h>

namespace idroid {
int create_host_thread(pthread_t* t, const pthread_attr_t* a, void* (*f)(void*), void* arg) {
  return pthread_create(t, a, f, arg);
}
void logf(const char*, ...) {}
}

using namespace idroid::hostlink;
std::atomic<int> attempts{0};
std::atomic<bool> available{false};
std::atomic<unsigned> color{7};
uint8_t pixel[4]{};
bool lock_picture(Picture* p) {
  ++attempts;
  if (!available.load()) return false;
  pixel[0]=1; pixel[1]=2; pixel[2]=static_cast<uint8_t>(color.load()); pixel[3]=0;
  *p={pixel,1,1,4};
  return true;
}
void unlock_picture() {}
void read_all(int fd, void* dst, size_t size) {
  auto* p=static_cast<char*>(dst);
  while (size) {
    ssize_t n=recv(fd,p,size,0);
    if (n<0 && errno==EINTR) continue;
    assert(n>0);
    p+=n; size-=static_cast<size_t>(n);
  }
}
void read_power(int fd, bool on) {
  uint32_t h[4]; read_all(fd,h,sizeof h);
  assert(h[0]==0x57504449 && h[1]==static_cast<unsigned>(on));
}
void read_frame(int fd, unsigned red) {
  uint32_t h[4]; uint8_t rgba[4];
  read_all(fd,h,sizeof h); assert(h[0]==0x42464449 && h[1]==1 && h[2]==1);
  read_all(fd,rgba,sizeof rgba);
  assert(rgba[0]==red && rgba[1]==2 && rgba[2]==1 && rgba[3]==255);
}
int main() {
  g_port=27161;
  set_scanout(lock_picture,unlock_picture);
  changed();
  int fd=-1;
  sockaddr_in sa{}; sa.sin_family=AF_INET; sa.sin_port=htons(g_port); sa.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
  for(int i=0;i<100;++i) {
    fd=socket(AF_INET,SOCK_STREAM,0); assert(fd>=0);
    if(connect(fd,reinterpret_cast<sockaddr*>(&sa),sizeof sa)==0) break;
    close(fd);fd=-1;usleep(10000);
  }
  assert(fd>=0);
  timeval timeout{3,0}; setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof timeout);
  read_power(fd,true);
  for(int i=0;i<100 && !attempts.load();++i) usleep(10000);
  assert(attempts.load()>0);
  available=true;  // deliberately no changed() after the failure
  read_frame(fd,7);
  available=false;
  int prior=attempts.load();
  color=9; changed();
  for(int i=0;i<100 && attempts.load()==prior;++i) usleep(10000);
  assert(attempts.load()>prior);
  power(false);read_power(fd,false);
  prior=attempts.load();
  usleep(600000);
  assert(attempts.load()==prior);  // no retry polling while asleep
  available=true;power(true);read_power(fd,true);read_frame(fd,9);
  close(fd);
  puts("Panel retry: transient failure, final-frame recovery and sleep/wake passed");
}
