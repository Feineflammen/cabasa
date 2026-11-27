#include <jni.h>
#include <aaudio/AAudio.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <memory>
#include <cerrno>
#include <cstdio>
#include <sched.h>
#include "MobileDsp.h"
namespace {
using Clock=std::chrono::steady_clock;
int64_t nowMs(){return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count();}
// Cores whose maximum clock is at least 75 % of the fastest core (skips the
// small efficiency cores). Empty set if sysfs is unreadable.
cpu_set_t fastCores(int& count){
    cpu_set_t set;CPU_ZERO(&set);long freq[32]={0};long best=0;count=0;
    for(int c=0;c<32;++c){char path[96];std::snprintf(path,sizeof path,"/sys/devices/system/cpu/cpu%d/cpufreq/cpuinfo_max_freq",c);
        if(FILE* f=std::fopen(path,"r")){if(std::fscanf(f,"%ld",&freq[c])!=1)freq[c]=0;std::fclose(f);}best=std::max(best,freq[c]);}
    for(int c=0;c<32;++c)if(best>0&&freq[c]*4>=best*3){CPU_SET(c,&set);++count;}
    return set;
}
struct Audio {
    AAudioStream* stream=nullptr;
    MobileDsp dsp;
    std::atomic<float> ax{0},ay{0},az{0},gy{0},pressure{.12f},sensitivity{3},volume{24},strike{0};
    std::atomic<int64_t> accelTime{0},gyroTime{0};
    std::atomic<int> error{0}, peakPermille{0}, lastLoad{0}, maxLoad{0}, bufferFrames{0};
    int burst=0, capacity=0, maxFrames=0, lastXRuns=0, fastCount=0;
    cpu_set_t fast{}; bool affinityTried=false; std::atomic<int> affinity{0}, cpu{-1};
    int channels=2,rate=48000;
    static aaudio_data_callback_result_t callback(AAudioStream* stream,void* user,void* data,int32_t frames){
        auto& s=*static_cast<Audio*>(user);auto t=Clock::now();const auto ms=nowMs();
        // Keep the realtime callback on the fast cores; migrating to an
        // efficiency core made single blocks take ~3x realtime.
        if(!s.affinityTried){s.affinityTried=true;
            s.affinity.store(s.fastCount>0?(sched_setaffinity(0,sizeof(cpu_set_t),&s.fast)==0?s.fastCount:-errno):0);}
        s.cpu.store(sched_getcpu(),std::memory_order_relaxed);
        MobileInput m;
        if(ms-s.accelTime.load(std::memory_order_acquire)<100){m.ax=s.ax.load();m.ay=s.ay.load();m.az=s.az.load();}
        if(ms-s.gyroTime.load(std::memory_order_acquire)<100)m.gyroY=s.gy.load();
        m.pressure=s.pressure.load();m.sensitivity=s.sensitivity.load();m.volume=s.volume.load();
        float hit=s.strike.exchange(0);if(hit>0)s.dsp.strike(hit);
        // Latency tuning as recommended for AAudio: grow the buffer by one burst
        // after each new underrun, up to ~60 ms, so CPU spikes are absorbed.
        if(s.burst>0){const int x=AAudioStream_getXRunCount(stream);
            if(x>s.lastXRuns){s.lastXRuns=x;const int cur=AAudioStream_getBufferSizeInFrames(stream);
                if(cur<s.maxFrames){const int got=AAudioStream_setBufferSizeInFrames(stream,std::min(s.maxFrames,cur+s.burst));if(got>0)s.bufferFrames.store(got,std::memory_order_relaxed);}}}
        auto* out=static_cast<float*>(data);s.dsp.render(out,frames,s.channels,m);
        float peak=0;for(int i=0;i<frames*s.channels;++i)peak=std::max(peak,std::abs(out[i]));
        s.peakPermille.store(int(1000*peak),std::memory_order_relaxed);
        auto elapsed=std::chrono::duration<double>(Clock::now()-t).count();
        const int load=frames>0?int(100*elapsed*s.rate/frames):0;
        s.lastLoad.store(load,std::memory_order_relaxed);
        if(load>s.maxLoad.load(std::memory_order_relaxed))s.maxLoad.store(load,std::memory_order_relaxed);
        return AAUDIO_CALLBACK_RESULT_CONTINUE;
    }
    static void onError(AAudioStream*,void* user,aaudio_result_t error){static_cast<Audio*>(user)->error.store(error);}
    bool start(int rings){
        AAudioStreamBuilder* b=nullptr;
        if(AAudio_createStreamBuilder(&b)!=AAUDIO_OK)return false;
        AAudioStreamBuilder_setDirection(b,AAUDIO_DIRECTION_OUTPUT);
        AAudioStreamBuilder_setPerformanceMode(b,AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
        AAudioStreamBuilder_setSharingMode(b,AAUDIO_SHARING_MODE_SHARED);
        AAudioStreamBuilder_setFormat(b,AAUDIO_FORMAT_PCM_FLOAT);
        AAudioStreamBuilder_setChannelCount(b,2);
        AAudioStreamBuilder_setUsage(b,AAUDIO_USAGE_MEDIA);
        AAudioStreamBuilder_setDataCallback(b,callback,this);
        AAudioStreamBuilder_setErrorCallback(b,onError,this);
        auto result=AAudioStreamBuilder_openStream(b,&stream);AAudioStreamBuilder_delete(b);
        if(result!=AAUDIO_OK||!stream)return false;
        rate=AAudioStream_getSampleRate(stream);channels=AAudioStream_getChannelCount(stream);
        if((channels!=1&&channels!=2)||AAudioStream_getFormat(stream)!=AAUDIO_FORMAT_PCM_FLOAT||!dsp.prepare(rate,rings))return false;
        burst=AAudioStream_getFramesPerBurst(stream);capacity=AAudioStream_getBufferCapacityInFrames(stream);
        maxFrames=std::max(burst,std::min(capacity>0?capacity:burst*4,rate*60/1000));
        if(burst>0){const int got=AAudioStream_setBufferSizeInFrames(stream,std::min(maxFrames,burst*4));bufferFrames.store(got>0?got:burst*4);}
        lastXRuns=0;
        fast=fastCores(fastCount);affinityTried=false;
        return AAudioStream_requestStart(stream)==AAUDIO_OK;
    }
    ~Audio(){if(stream){AAudioStream_requestStop(stream);AAudioStream_close(stream);stream=nullptr;}}
};
Audio* ptr(jlong h){return reinterpret_cast<Audio*>(h);}
}
extern "C" JNIEXPORT jlong JNICALL Java_de_cabasa_mobile_MainActivity_nativeStart(JNIEnv*,jclass,jint rings){
    try {auto p=std::make_unique<Audio>();if(!p->start(rings))return 0;return reinterpret_cast<jlong>(p.release());}catch(...){return 0;}
}
extern "C" JNIEXPORT void JNICALL Java_de_cabasa_mobile_MainActivity_nativeStop(JNIEnv*,jclass,jlong h){delete ptr(h);}
extern "C" JNIEXPORT void JNICALL Java_de_cabasa_mobile_MainActivity_nativeAcceleration(JNIEnv*,jclass,jlong h,jfloat x,jfloat y,jfloat z){if(auto* p=ptr(h)){p->ax.store(x);p->ay.store(y);p->az.store(z);p->accelTime.store(nowMs(),std::memory_order_release);}}
extern "C" JNIEXPORT void JNICALL Java_de_cabasa_mobile_MainActivity_nativeGyro(JNIEnv*,jclass,jlong h,jfloat y){if(auto* p=ptr(h)){p->gy.store(y);p->gyroTime.store(nowMs(),std::memory_order_release);}}
extern "C" JNIEXPORT void JNICALL Java_de_cabasa_mobile_MainActivity_nativeSettings(JNIEnv*,jclass,jlong h,jfloat pressure,jfloat sensitivity,jfloat volume){if(auto* p=ptr(h)){p->pressure.store(pressure);p->sensitivity.store(sensitivity);p->volume.store(volume);}}
extern "C" JNIEXPORT void JNICALL Java_de_cabasa_mobile_MainActivity_nativeStrike(JNIEnv*,jclass,jlong h){if(auto* p=ptr(h))p->strike.store(.7f);}
extern "C" JNIEXPORT jintArray JNICALL Java_de_cabasa_mobile_MainActivity_nativeStats(JNIEnv* env,jclass,jlong h){jint v[9]={0,0,0,0,0,0,0,0,0};if(auto* p=ptr(h)){v[0]=p->rate;v[1]=p->lastLoad.load();v[2]=AAudioStream_getXRunCount(p->stream);v[3]=p->error.load();v[4]=p->peakPermille.load();v[5]=p->maxLoad.exchange(0);v[6]=p->rate>0?p->bufferFrames.load()*1000/p->rate:0;v[7]=p->cpu.load();v[8]=p->affinity.load();}auto a=env->NewIntArray(9);if(a)env->SetIntArrayRegion(a,0,9,v);return a;}
