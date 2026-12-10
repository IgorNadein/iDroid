// SPDX-License-Identifier: GPL-3.0-or-later

// Real panel TCP server with a recording digitizer sink. No guest needed.
#include "../../kernel/hostlink.h"
#include <arpa/inet.h>
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <pthread.h>
#include <sys/socket.h>
#include <unistd.h>
#include <vector>

namespace idroid {
int create_host_thread(pthread_t* t, const pthread_attr_t* a, void* (*f)(void*), void* arg) {
  return pthread_create(t, a, f, arg);
}
void logf(const char*, ...) {}
}
using namespace idroid::hostlink;
std::mutex mu;
std::condition_variable cv;
std::vector<Input> events;
void sink(const Input& in) {
  std::lock_guard<std::mutex> l(mu);
  events.push_back(in);
  cv.notify_all();
}
Input event(size_t i) {
  std::unique_lock<std::mutex> l(mu);
  assert(cv.wait_for(l, std::chrono::seconds(3), [&]{return events.size()>i;}));
  return events[i];
}
void touch_event(size_t i, unsigned slot, unsigned phase) {
  auto in=event(i);assert(in.kind==Input::kTouch && in.a==slot && in.b==phase);
}
int connect_client() {
  sockaddr_in sa{}; sa.sin_family=AF_INET; sa.sin_port=htons(g_port); sa.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
  for(int i=0;i<100;++i) {
    int fd=socket(AF_INET,SOCK_STREAM,0); assert(fd>=0);
    if(connect(fd,reinterpret_cast<sockaddr*>(&sa),sizeof sa)==0) return fd;
    close(fd); usleep(10000);
  }
  assert(false); return -1;
}
void packet(int fd, uint32_t (&w)[5]) {
  assert(send(fd,w,sizeof w,0)==sizeof w);
}
void touch(int fd,unsigned id,unsigned phase,float x=.25f,float y=.5f) {
  uint32_t w[5]={0x43544449,id,phase,0,0};
  memcpy(w+3,&x,4);memcpy(w+4,&y,4);packet(fd,w);
}
void key(int fd,unsigned down) {
  uint32_t w[5]={0x594b4449,0xc,0x30,down,0};packet(fd,w);
}
int main() {
  g_port=27162;set_input_sink(sink);start();
  int a=connect_client(),b=connect_client();
  touch(a,0,0);touch_event(0,0,0);
  touch(b,0,0);touch_event(1,1,0);  // same wire ID, different contact
  touch(a,0,1,.75f,.8f);touch_event(2,0,1);
  key(a,1);assert(event(3).kind==Input::kKey && event(3).b==1);
  // Disconnect mid-swipe with a held power key. The other client's
  // contact must survive. Release uses the last known coordinates.
  close(a);
  touch_event(4,0,2);assert(event(4).x==.75f && event(4).y==.8f);
  assert(event(5).kind==Input::kKey && event(5).b==0);
  touch(b,0,1);touch_event(6,1,1);
  int c=connect_client();
  touch(c,0,1); // orphan move, ignored
  touch(c,0,0);touch_event(7,0,0);
  touch(c,0,0); // duplicate down, ignored
  touch(c,0,2);touch_event(8,0,2);
  close(c);
  touch(b,0,2);touch_event(9,1,2);
  close(b);
  usleep(100000);
  {std::lock_guard<std::mutex> l(mu);assert(events.size()==10);}
  puts("Panel input: independent clients, disconnect release, reconnect and held key passed");
}
