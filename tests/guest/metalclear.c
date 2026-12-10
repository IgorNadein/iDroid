// SPDX-License-Identifier: GPL-3.0-or-later

/* Minimal Metal API test, using ObjC dispatch directly so no iOS SDK is needed. */
typedef unsigned long U;
typedef void *Obj;
typedef struct { double r,g,b,a; } Clear;
typedef struct { U x,y,z,w,h,d; } Region;
extern Obj MTLCreateSystemDefaultDevice(void);
extern Obj objc_getClass(const char *);
extern Obj sel_registerName(const char *);
extern void objc_msgSend(void);
extern void *objc_autoreleasePoolPush(void);
extern void objc_autoreleasePoolPop(void *);
extern int puts(const char *);
extern int printf(const char *, ...);
#define SEL(s) sel_registerName(s)
#define OBJ(o,s) ((Obj(*)(Obj,Obj))objc_msgSend)(o,SEL(s))
#define OBJ1(o,s,a) ((Obj(*)(Obj,Obj,Obj))objc_msgSend)(o,SEL(s),a)
#define SETOBJ(o,s,a) ((void(*)(Obj,Obj,Obj))objc_msgSend)(o,SEL(s),a)
#define UINT(o,s,a) ((void(*)(Obj,Obj,U))objc_msgSend)(o,SEL(s),a)
#define VOID(o,s) ((void(*)(Obj,Obj))objc_msgSend)(o,SEL(s))
int main(void) {
    void *pool=objc_autoreleasePoolPush();
    Obj dev=MTLCreateSystemDefaultDevice();
    if(!dev) { puts("FAIL: no Metal device"); return 1; }
    Obj name=OBJ(dev,"name");
    printf("Metal device: %s\n",(const char*)OBJ(name,"UTF8String"));
    Obj td=((Obj(*)(Obj,Obj,U,U,U,unsigned char))objc_msgSend)(objc_getClass("MTLTextureDescriptor"),SEL("texture2DDescriptorWithPixelFormat:width:height:mipmapped:"),70,4,4,0);
    if(!td) { puts("FAIL: no texture descriptor"); return 2; }
    UINT(td,"setUsage:",4); UINT(td,"setStorageMode:",0);
    Obj tex=OBJ1(dev,"newTextureWithDescriptor:",td);
    Obj queue=OBJ(dev,"newCommandQueue");
    if(!tex||!queue) { puts("FAIL: no texture or queue"); return 2; }
    Obj cb=OBJ(queue,"commandBuffer");
    Obj rp=OBJ(objc_getClass("MTLRenderPassDescriptor"),"renderPassDescriptor");
    Obj ca=((Obj(*)(Obj,Obj,U))objc_msgSend)(OBJ(rp,"colorAttachments"),SEL("objectAtIndexedSubscript:"),0);
    if(!cb||!rp||!ca) { puts("FAIL: no render pass"); return 2; }
    SETOBJ(ca,"setTexture:",tex); UINT(ca,"setLoadAction:",2); UINT(ca,"setStoreAction:",1);
    ((void(*)(Obj,Obj,Clear))objc_msgSend)(ca,SEL("setClearColor:"),(Clear){1,0,1,1});
    Obj enc=OBJ1(cb,"renderCommandEncoderWithDescriptor:",rp);
    if(!tex||!queue||!cb||!enc) { puts("FAIL: missing Metal object"); return 2; }
    VOID(enc,"endEncoding"); VOID(cb,"commit"); VOID(cb,"waitUntilCompleted");
    U status=((U(*)(Obj,Obj))objc_msgSend)(cb,SEL("status"));
    if(status!=4) { printf("FAIL: command buffer status %lu\n",status); return 3; }
    unsigned char pixels[64]={0};
    ((void(*)(Obj,Obj,void*,U,Region,U))objc_msgSend)(tex,SEL("getBytes:bytesPerRow:fromRegion:mipmapLevel:"),pixels,16,(Region){0,0,0,4,4,1},0);
    int bad=0;
    for(int i=0;i<64;i+=4) if(pixels[i]!=255||pixels[i+1]!=0||pixels[i+2]!=255||pixels[i+3]!=255) bad++;
    printf("Metal clear readback: %d/16 correct; first RGBA=%u,%u,%u,%u\n",16-bad,pixels[0],pixels[1],pixels[2],pixels[3]);
    objc_autoreleasePoolPop(pool);
    return bad?4:0;
}
