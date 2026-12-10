// SPDX-License-Identifier: GPL-3.0-or-later

// mach_vm_copy must preserve shared destination backing and aliases.
typedef unsigned long U;
typedef unsigned int Port;
extern Port mach_task_self_;
extern int mach_vm_copy(Port, U, U, U);
extern void *mmap(void *, U, int, int, int, long);
extern int munmap(void *, U);
extern int mkstemp(char *);
extern int ftruncate(int, long);
extern long pread(int, void *, U, long);
extern int close(int);
extern int unlink(const char *);
extern int printf(const char *, ...);
extern void *memset(void *, int, U);
int main(void) {
    const U n = 256 * 1024;
    char path[] = "/private/var/tmp/idroid-vmcopy-XXXXXX";
    int fd = mkstemp(path);
    if (fd < 0 || ftruncate(fd,n)) return 10;
    unlink(path);
    unsigned char *src=mmap(0,n,3,0x1002,-1,0);
    unsigned char *dst=mmap(0,n,3,1,fd,0);
    unsigned char *alias=mmap(0,n,3,1,fd,0);
    unsigned char *priv=mmap(0,n,3,0x1002,-1,0);
    if (src==(void*)-1 || dst==(void*)-1 || alias==(void*)-1 || priv==(void*)-1) return 11;
    memset(src,0x5a,n);
    int kr=mach_vm_copy(mach_task_self_,(U)src,n,(U)priv);
    if(kr || priv[0]!=0x5a || priv[n-1]!=0x5a) return 12;
    // The source is now eligible for the immutable snapshot fast path.
    kr=mach_vm_copy(mach_task_self_,(U)src,n,(U)dst);
    unsigned char first=0,last=0;
    int file_ok=pread(fd,&first,1,0)==1 && pread(fd,&last,1,n-1)==1 && first==0x5a && last==0x5a;
    int aliases_ok=alias[0]==0x5a && alias[n-1]==0x5a;
    dst[3]=0x7b;
    int write_ok=alias[3]==0x7b;
    printf("vm_copy: kr=%d file=%d aliases=%d subsequent_write=%d private=%d\n",kr,file_ok,aliases_ok,write_ok,priv[3]==0x5a);
    // Also cover the first large copy, before a source snapshot exists.
    unsigned char *fresh=mmap(0,n,3,0x1002,-1,0);
    if(fresh==(void*)-1) return 13;
    memset(fresh,0xa6,n);
    int kr2=mach_vm_copy(mach_task_self_,(U)fresh,n,(U)dst);
    int direct_ok=kr2==0 && alias[0]==0xa6 && alias[n-1]==0xa6 && pread(fd,&first,1,0)==1 && first==0xa6;
    printf("vm_copy fresh source: %s\n",direct_ok?"ok":"FAIL");
    munmap(src,n);munmap(priv,n);munmap(dst,n);munmap(alias,n);munmap(fresh,n);close(fd);
    return kr || !file_ok || !aliases_ok || !write_ok || !direct_ok;
}
