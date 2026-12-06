//-------------------------------------------------------------------------------------------
#ifndef __OMEGA_ENGINE_PCMTODSDTRELLIS_H
#define __OMEGA_ENGINE_PCMTODSDTRELLIS_H
//-------------------------------------------------------------------------------------------

#include "engine/inc/PCMToDSD.h"
#include "engine/inc/SDMTrellisBlock.h"
#if defined(OMEGA_CUDA)
#include "engine/inc/SDMTrellisCUDA.h"
#endif

//-------------------------------------------------------------------------------------------
namespace omega
{
namespace engine
{
//-------------------------------------------------------------------------------------------

/*
PCMtoDSDTrellis employs the new SDMTrellisBlock or its CUDA variation sdmCUDATrellis. The
algorithm is designed to be run as a series of blocks with each its own Viberti SDM Trellis.
Each trellis must be run over a sufficiently large enough number of samples including their
warmup and overlays.

DSD64_32Lane
Blackwell 5090
Complete. Rate=64 NumBlks=64, DSD/sec=40603136.49352057, PCM/sec=634424.00771126
RunTime=2.06600000, NumSamples=8388608, NumPCM=131072
Amphere Orin Nano
Complete. Rate=64 NumBlks=64, DSD/sec=10602386.24872112, PCM/sec=165662.28513627
RunTime=7.91200000, NumSamples=8388608, NumPCM=131072

DSD64_64Lane
Blackwell 5090
Complete. Rate=64 NumBlks=32, DSD/sec=16974115.74168028, PCM/sec=265220.55846375
RunTime=2.47100000, NumSamples=4194304, NumPCM=65536
Complete. Rate=64 NumBlks=64, DSD/sec=30142321.23549113, PCM/sec=470973.76930455
RunTime=2.78300000, NumSamples=8388608, NumPCM=131072
Amphere Orin Nano
Complete. Rate=64 NumBlks=32, DSD/sec=5488489.92410899, PCM/sec=85757.65506420
RunTime=7.64200000, NumSamples=4194304, NumPCM=65536

DSD128_32Lane
Blackwell 5090
Complete. Rate=128 NumBlks=64, DSD/sec=38199489.98184986, PCM/sec=298433.51548320
RunTime=2.19600000, NumSamples=8388608, NumPCM=65536
Amphere Orin Nano
Complete. Rate=128 NumBlks=64, DSD/sec=10051052.00107519, PCM/sec=78523.84375840
RunTime=8.34600000, NumSamples=8388608, NumPCM=65536

DSD128_64Lane
Blackwell 5090
Complete. Rate=128 NumBlks=64, DSD/sec=28301646.42451646, PCM/sec=221106.61269153
RunTime=2.96400000, NumSamples=8388608, NumPCM=65536
Amphere Orin Nano
Complete. Rate=128 NumBlks=32, DSD/sec=5097598.44440681, PCM/sec=39824.98784693
RunTime=8.22800000, NumSamples=4194304, NumPCM=32768

DSD256_32Lane
Blackwell 5090
Complete. Rate=256 NumBlks=128, DSD/sec=55151926.36183638, PCM/sec=215437.21235092
RunTime=3.04200000, NumSamples=16777216, NumPCM=65536
Amphere Orin Nano
Complete. Rate=256 NumBlks=128, DSD/sec=12017202.20603667, PCM/sec=46942.19611733
RunTime=13.96100000, NumSamples=16777216, NumPCM=65536

DSD256_64Lane
Blackwell 5090
Complete. Rate=256 NumBlks=128, DSD/sec=55151926.36183638, PCM/sec=215437.21235092
RunTime=3.04200000, NumSamples=16777216, NumPCM=65536
Amphere Orin Nano
Complete. Rate=256 NumBlks=32, DSD/sec=4458231.29260174, PCM/sec=17414.96598673
RunTime=9.40800000, NumSamples=4194304, NumPCM=16384
Complete. Rate=256 NumBlks=128, DSD/sec=6222772.15239274, PCM/sec=24307.70372028
RunTime=26.96100000, NumSamples=16777216, NumPCM=65536

DSD512_32Lane
Blackwell 5090
Complete. Rate=512 NumBlks=256, DSD/sec=73007902.52177390, PCM/sec=142593.55961284
RunTime=4.59600000, NumSamples=33554432, NumPCM=65536

DSD512_64Lane
Blackwell 5090
Complete. Rate=1024 NumBlks=1024, DSD/sec=106606614.77489163, PCM/sec=104108.02224111
RunTime=12.59000000, NumSamples=134217728, NumPCM=131072

DSD1024_32Lane
Blackwell 5090
Complete. Rate=1024 NumBlks=256, DSD/sec=58163342.00181147, PCM/sec=56800.13867364
RunTime=5.76900000, NumSamples=33554432, NumPCM=32768

DSD1024_64Lane
Blackwell 5090
Complete. Rate=1024 NumBlks=1024, DSD/sec=70533253.45489350, PCM/sec=68880.13032704
RunTime=19.02900000, NumSamples=134217728, NumPCM=131072


*/

class ENGINE_EXPORT PCMToDSDTrellis : public PCMToDSD
{
    public:
        static const int c_defaultOutSamplesPerBlock = 64 * 2048;
        static const int c_defaultTrellisOrder = 9;

    public:
        PCMToDSDTrellis();
        PCMToDSDTrellis(PCMToDSD::ComputeMethod computeMethod);
        virtual ~PCMToDSDTrellis();

        virtual bool initInterleaved(int inputFrequency, int dsdTimes, CodecDataType dataType, int channelIndex, int noChannels);

        // Finalize is called when all the input has been passed into the instance
        virtual void finalise();

        // The number of input samples required to start multi-block processing across the input
        virtual int inputRequired() const;
        virtual int blocksPerInput() const;
        virtual int numberOfBlocks() const;
        virtual int outputSamplersPerBlock() const;

    protected:
        // The number of trellis blocks that are to be processed together
        int m_noBlocks;
        // The number of output 1-bit DSD samples processed by each block
        int m_outSamplesPerBlock;
        // Mutex lock in accessing shared data values
        QMutex m_mutex;
        // Used to signal that input has run to completion and to process the remaining
        // input on the queue.
        volatile bool m_isFinalise;
        // Order of trellis state machine
        int m_order;

#if defined(OMEGA_CUDA)
        // Upscaled sample array, as 32-bit floats.
        // size = m_noBlocks * m_outSamplesPerBlock
        float *m_sSArrayDevice;
        SDMTrellisBlockDataCUDA *m_sdmTrellisGPU;
        SDMTrellisBlockOutputCUDA *m_sdmTOutputGPU;
        bool m_is32Lane;
        uint8_t *m_outputGPU;
        // Staging for the input blocks of one filter bank batch, filterBatchCUDA() blocks of
        // noInputSamples() doubles, contiguous as the batched filters want them.
        double *m_inStageDevice;
#endif
        double *m_sSArrayHost;
        SDMTrellisBlock<float> m_sdmTrellisBlock;
        uint8_t *m_outputCPU;

        virtual void done();

        virtual bool initSDMCPU();
        virtual void freeSDMCPU();
        virtual bool processSDMTrellisCPU(std::vector<uint8_t *>& oPtrVector);

#if defined(OMEGA_CUDA)
        virtual bool initSDMCUDA();
        virtual void freeSDMCUDA();
        virtual bool processSDMTrellisCUDA(std::vector<uint8_t *>& oPtrVector);
#endif
        virtual void sdmTrellisMain();
#if defined(OMEGA_WIN32)
        static DWORD WINAPI sdmTrellisThread(LPVOID arg);
#else
        static void *sdmTrellisThread(void *arg);
#endif
        virtual bool startThreads();

        virtual void setDefaultForTrellis(int noChannels);
        virtual int requiredMultipler() const;
};

//-------------------------------------------------------------------------------------------
} // namespace engine
} // namespace omega
//-------------------------------------------------------------------------------------------
#endif
//-------------------------------------------------------------------------------------------
