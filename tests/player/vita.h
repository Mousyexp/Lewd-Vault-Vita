// The little of the Vita's system that src/media/video.c, src/core/net.c, cond.c and card.c use, for
// their tests on a PC (player_test.c, net_test.c, cond_test.c, card_test.c): what the SDK's headers
// declare (run.sh gives this file their names: psp2/audioout.h, vita2d.h...).
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <sys/stat.h>
#include <time.h>

typedef int SceUID;
typedef unsigned SceSize, SceUInt;
typedef int64_t SceOff;
typedef uintptr_t SceAvPlayerHandle; // (an address: wider here)

// ---- threads, time, memory, files ----
enum { SCE_KERNEL_CPU_MASK_USER_0 = 0x10000, SCE_KERNEL_CPU_MASK_USER_1 = 0x20000, SCE_KERNEL_CPU_MASK_USER_2 = 0x40000 };
enum { SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW = 1, SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_PHYCONT_NC_RW, SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_NC_RW, SCE_KERNEL_MEMBLOCK_TYPE_USER_RW };
enum { SCE_O_RDONLY = 1, SCE_O_WRONLY = 2, SCE_O_CREAT = 0x200, SCE_O_TRUNC = 0x400 };
typedef struct { unsigned size, attr, alignment; } SceKernelAllocMemBlockOpt;
typedef struct { int size, size_user, size_cdram, size_phycont; } SceKernelFreeMemorySizeInfo;
uint64_t sceKernelGetProcessTimeWide(void);
int sceKernelDelayThread(unsigned us);
int sceKernelGetThreadId(void);
int sceKernelChangeThreadCpuAffinityMask(SceUID t, int mask);
int sceKernelChangeThreadPriority(SceUID t, int prio);
SceUID sceKernelCreateThread(const char *name, int (*f)(SceSize, void *), int prio, int stack, int attr, int mask, void *opt);
int sceKernelStartThread(SceUID t, SceSize n, void *arg);
typedef struct { SceSize size; int currentPriority; } SceKernelThreadInfo;
int sceKernelGetThreadInfo(SceUID t, SceKernelThreadInfo *i);
int sceKernelExitDeleteThread(int r);
SceUID sceKernelCreateSema(const char *name, SceUInt attr, int val, int max, void *opt);
int sceKernelDeleteSema(SceUID s);
int sceKernelSignalSema(SceUID s, int n);
int sceKernelWaitSema(SceUID s, int n, SceUInt *us);
int sceKernelPollSema(SceUID s, int n);
SceUID sceKernelAllocMemBlock(const char *name, int type, unsigned size, SceKernelAllocMemBlockOpt *opt);
int sceKernelGetMemBlockBase(SceUID m, void **base);
int sceKernelFreeMemBlock(SceUID m);
SceUID sceKernelFindMemBlockByAddr(const void *p, unsigned n);
int sceKernelGetFreeMemorySize(SceKernelFreeMemorySizeInfo *i);
SceUID sceIoOpen(const char *path, int flags, int mode);
int sceIoClose(SceUID f);
int sceIoPread(SceUID f, void *buf, SceSize n, SceOff at);
int sceIoPwrite(SceUID f, const void *buf, SceSize n, SceOff at);
int sceIoRead(SceUID f, void *buf, SceSize n);
int sceIoWrite(SceUID f, const void *buf, SceSize n);
int sceIoSyncByFd(SceUID f, int flag);
SceOff sceIoLseek(SceUID f, SceOff at, int whence);
enum { SCE_SEEK_SET, SCE_SEEK_CUR, SCE_SEEK_END };
typedef struct { unsigned short year, month, day, hour, minute, second; unsigned microsecond; } SceDateTime;
// (the PC's own headers have st_ctime, st_atime and st_mtime as macros, st_ctim.tv_sec and so on: so here too)
typedef struct { SceDateTime tv_sec; } SceStatTime;
typedef struct { int st_mode; unsigned st_attr; SceOff st_size; SceStatTime st_ctim, st_atim, st_mtim; unsigned st_private[6]; } SceIoStat;
typedef struct { SceIoStat d_stat; char d_name[256]; void *d_private; int dummy; } SceIoDirent;
#define SCE_S_ISDIR(m) (((m) & 0170000) == 0010000)
SceUID sceIoDopen(const char *path);
int sceIoDread(SceUID d, SceIoDirent *e);
int sceIoDclose(SceUID d);
int sceIoRemove(const char *path);
int sceIoRmdir(const char *path);
int sceIoMkdir(const char *path, int mode);
int sceIoRename(const char *from, const char *to);
int sceIoGetstat(const char *path, SceIoStat *st);
typedef struct { SceOff max_size, free_size; int cluster_size; void *unk; } SceIoDevInfo;
int sceIoDevctl(const char *dev, unsigned cmd, const void *in, int inlen, void *out, int outlen);
int sceRtcGetTime_t(const SceDateTime *d, time_t *t);
enum { SCE_SYSMODULE_AVPLAYER, SCE_SYSMODULE_AVCDEC, SCE_SYSMODULE_NET };
int sceSysmoduleLoadModule(int m);

// ---- the network (net_test.c) ----
typedef struct { void *memory; int size, flags; } SceNetInitParam;
enum { SCE_NETCTL_STATE_CONNECTED = 3 };
int sceNetInit(SceNetInitParam *p);
int sceNetCtlInit(void);
int sceNetCtlInetGetState(int *state);
typedef struct { unsigned rssi_percentage; } SceNetCtlInfo;
enum { SCE_NETCTL_INFO_GET_RSSI_PERCENTAGE = 8 };
int sceNetCtlInetGetInfo(int code, SceNetCtlInfo *info);

// ---- the sound ----
enum { SCE_AUDIO_OUT_PORT_TYPE_MAIN, SCE_AUDIO_OUT_PORT_TYPE_BGM, SCE_AUDIO_OUT_MODE_MONO = 0, SCE_AUDIO_OUT_MODE_STEREO = 1 };
enum { SCE_AUDIO_VOLUME_FLAG_L_CH = 1, SCE_AUDIO_VOLUME_FLAG_R_CH = 2, SCE_AUDIO_VOLUME_0DB = 32768 };
int sceAudioOutOpenPort(int type, int len, int freq, int mode);
int sceAudioOutSetVolume(int port, int ch, int *vol);
int sceAudioOutSetConfig(int port, SceSize len, int freq, int mode);
int sceAudioOutOutput(int port, const void *buf);
int sceAudioOutReleasePort(int port);

// ---- the GPU ----
typedef struct { uint8_t *data; int fmt, w, h, stride; } SceGxmTexture;
typedef struct SceGxmContext SceGxmContext;
enum { SCE_GXM_TEXTURE_FORMAT_A8B8G8R8, SCE_GXM_TEXTURE_FORMAT_YVU420P2_CSC0, SCE_GXM_TEXTURE_FORMAT_YVU420P2_CSC1, SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_ADDR_CLAMP, SCE_GXM_MEMORY_ATTRIB_READ = 1, SCE_GXM_MEMORY_ATTRIB_WRITE = 2 };
enum { SCE_GXM_YUV_PROFILE_BT601_STANDARD, SCE_GXM_YUV_PROFILE_BT709_STANDARD, SCE_GXM_YUV_PROFILE_BT601_FULL_RANGE, SCE_GXM_YUV_PROFILE_BT709_FULL_RANGE };
int sceGxmTextureInitLinear(SceGxmTexture *t, const void *p, int fmt, unsigned w, unsigned h, unsigned mips);
static inline unsigned sceGxmTextureGetWidth(const SceGxmTexture *t) { return (unsigned)t->w; }
static inline unsigned sceGxmTextureGetHeight(const SceGxmTexture *t) { return (unsigned)t->h; }
int sceGxmTextureSetMinFilter(SceGxmTexture *t, int f);
int sceGxmTextureSetMagFilter(SceGxmTexture *t, int f);
int sceGxmTextureSetUAddrMode(SceGxmTexture *t, int m);
int sceGxmTextureSetVAddrMode(SceGxmTexture *t, int m);
int sceGxmSetYuvProfile(SceGxmContext *c, unsigned index, int profile);
int sceGxmMapMemory(void *p, SceSize n, int attr);
int sceGxmUnmapMemory(void *p);
typedef struct { SceGxmTexture gxm_tex; } vita2d_texture;
void vita2d_wait_rendering_done(void);
SceGxmContext *vita2d_get_context(void);

// ---- the H.264 hardware ----
enum { SCE_VIDEODEC_TYPE_HW_AVCDEC = 0x1001, SCE_AVCDEC_PIXELFORMAT_RGBA8888 = 0, SCE_AVCDEC_PIXELFORMAT_YUV420_PACKED_RASTER = 0x20 };
typedef struct { uint32_t size, horizontal, vertical, numOfRefFrames, numOfStreams; } SceVideodecQueryInitInfoHwAvcdec;
typedef struct { uint32_t horizontal, vertical, numOfRefFrames; } SceAvcdecQueryDecoderInfo;
typedef struct { uint32_t frameMemSize; } SceAvcdecDecoderInfo;
typedef struct { void *pBuf; uint32_t size; } SceAvcdecBuf;
typedef struct { uint32_t handle; SceAvcdecBuf frameBuf; } SceAvcdecCtrl;
typedef struct { uint32_t upper, lower; } SceVideodecTimeStamp;
typedef struct { SceVideodecTimeStamp pts, dts; SceAvcdecBuf es; } SceAvcdecAu;
typedef struct {
  uint32_t size;
  struct { uint32_t pixelType, framePitch, frameWidth, frameHeight; void *pPicture[2]; } frame;
  struct { SceVideodecTimeStamp pts; } info;
} SceAvcdecPicture;
typedef struct { uint32_t numOfOutput, numOfElm; SceAvcdecPicture **pPicture; } SceAvcdecArrayPicture;
int sceVideodecInitLibrary(int codec, const SceVideodecQueryInitInfoHwAvcdec *i);
int sceVideodecTermLibrary(int codec);
int sceAvcdecQueryDecoderMemSize(int codec, const SceAvcdecQueryDecoderInfo *q, SceAvcdecDecoderInfo *d);
int sceAvcdecCreateDecoder(int codec, SceAvcdecCtrl *c, const SceAvcdecQueryDecoderInfo *q);
int sceAvcdecDeleteDecoder(SceAvcdecCtrl *c);
int sceAvcdecDecode(SceAvcdecCtrl *c, const SceAvcdecAu *au, SceAvcdecArrayPicture *out);

// ---- the system's own player: not here (it never opens anything) ----
enum { SCE_FALSE, SCE_TRUE, SCE_AVPLAYER_VIDEO = 0, SCE_AVPLAYER_AUDIO };
typedef struct {
  struct { void *objectPointer; void *(*allocate)(void *, uint32_t, uint32_t); void (*deallocate)(void *, void *); void *(*allocateTexture)(void *, uint32_t, uint32_t); void (*deallocateTexture)(void *, void *); } memoryReplacement;
  struct { void *objectPointer; int (*open)(void *, const char *); int (*close)(void *); int (*readOffset)(void *, uint8_t *, uint64_t, uint32_t); uint64_t (*size)(void *); } fileReplacement;
  struct { void *objectPointer; void (*eventCallback)(void *, int32_t, int32_t, void *); } eventReplacement;
  int basePriority, numOutputVideoFrameBuffers, autoStart;
} SceAvPlayerInitData;
typedef struct { int type; uint64_t duration; } SceAvPlayerStreamInfo;
typedef struct { uint8_t *pData; union { struct { unsigned width, height; } video; struct { unsigned sampleRate, channelCount, size; } audio; } details; uint64_t timeStamp; } SceAvPlayerFrameInfo;
SceAvPlayerHandle sceAvPlayerInit(SceAvPlayerInitData *i);
int sceAvPlayerAddSource(SceAvPlayerHandle h, const char *path);
int sceAvPlayerSetLooping(SceAvPlayerHandle h, int on);
int sceAvPlayerGetStreamInfo(SceAvPlayerHandle h, uint32_t k, SceAvPlayerStreamInfo *i);
int sceAvPlayerStart(SceAvPlayerHandle h);
int sceAvPlayerStop(SceAvPlayerHandle h);
int sceAvPlayerClose(SceAvPlayerHandle h);
int sceAvPlayerIsActive(SceAvPlayerHandle h);
int sceAvPlayerGetAudioData(SceAvPlayerHandle h, SceAvPlayerFrameInfo *f);
int sceAvPlayerGetVideoData(SceAvPlayerHandle h, SceAvPlayerFrameInfo *f);
uint64_t sceAvPlayerCurrentTime(SceAvPlayerHandle h);
int sceAvPlayerJumpToTime(SceAvPlayerHandle h, uint64_t ms);
int sceAvPlayerPause(SceAvPlayerHandle h);
int sceAvPlayerResume(SceAvPlayerHandle h);
int sceAvPlayerSetTrickSpeed(SceAvPlayerHandle h, int pct);
