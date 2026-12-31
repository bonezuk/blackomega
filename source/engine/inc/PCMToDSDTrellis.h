//-------------------------------------------------------------------------------------------
#ifndef __OMEGA_ENGINE_PCMTODSDTRELLIS_H
#define __OMEGA_ENGINE_PCMTODSDTRELLIS_H
//-------------------------------------------------------------------------------------------

#include "engine/inc/PCMToDSD.h"
#include "engine/inc/SDMTrellisBlockSIMD.h"
#if defined(OMEGA_CUDA)
#include "engine/inc/SDMTrellisCUDA.h"
#endif
#if defined(OMEGA_MACOSX)
#include "engine/inc/SDMTrellisMetal.h"
#endif
#if defined(OMEGA_VULKAN)
#include "engine/inc/SDMTrellisVulkan.h"
#endif

//-------------------------------------------------------------------------------------------
namespace omega
{
namespace engine
{
//-------------------------------------------------------------------------------------------

/*
PCMtoDSDTrellis employs the new SDMTrellisBlock or its CUDA variation sdmCUDATrellis. The
algorithm is designed to be run as a series of blocks with each its own Viterbi SDM Trellis.
Each trellis must be run over a sufficiently large enough number of samples including their
warmup and overlays.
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

        // As that of PCMToDSD, and Metal and Vulkan as well.
        static bool isComputeMethodAvailable(ComputeMethod method);
        ComputeMethod computeMethod() const;

        virtual bool initInterleaved(int inputFrequency, int dsdTimes, CodecDataType dataType, int channelIndex, int noChannels);

        // Finalize is called when all the input has been passed into the instance
        virtual void finalise();

        // The number of input samples required to start multi-block processing across the input
        virtual int inputRequired() const;
        virtual int blocksPerInput() const;
        virtual int numberOfBlocks() const;
        virtual int outputSamplersPerBlock() const;

    protected:
        // The number of output 1-bit DSD samples processed by each block
        int m_outSamplesPerBlock;
        // Mutex lock in accessing shared data values
        QMutex m_mutex;
        // Used to signal that input has run to completion and to process the remaining
        // input on the queue.
        volatile bool m_isFinalise;
        // Order of trellis state machine
        int m_order;
        // Use the 32 (true) or 64 (false) candidate version.
        bool m_is32Lane;

#if defined(OMEGA_CUDA)
        // Upscaled sample array, as 32-bit floats.
        // size = m_noBlocks * m_outSamplesPerBlock
        float *m_sSArrayDevice;
        SDMTrellisBlockDataCUDA *m_sdmTrellisGPU;
        // The state before the first pass.
        SDMTrellisDataCUDA m_startTrellisCUDA;
        SDMTrellisBlockOutputCUDA *m_sdmTOutputGPU;
        uint8_t *m_outputGPU;
        // Staging for the input blocks of one filter bank batch, filterBatchCUDA() blocks of
        // noInputSamples() doubles, contiguous as the batched filters want them.
        double *m_inStageDevice;
#endif
#if defined(OMEGA_MACOSX)
        // The upscaled samples of a pass, the trellis and its output, all in GPU memory.
        SDMTrellisInputMetal *m_sSArrayMetal;
        SDMTrellisBlockDataMetal *m_sdmTrellisMetal;
        SDMTrellisBlockOutputMetal *m_sdmTOutputMetal;
        // The state before the first pass.
        SDMTrellisDataMetal m_startTrellisMetal;
        // The input of one filter bank batch.
        std::vector<float> m_inStageMetal;
#endif
#if defined(OMEGA_VULKAN)
        // The upscaled samples of a pass, the trellis and its output, all in GPU memory.
        SDMTrellisInputVulkan *m_sSArrayVulkan;
        SDMTrellisBlockDataVulkan *m_sdmTrellisVulkan;
        SDMTrellisBlockOutputVulkan *m_sdmTOutputVulkan;
        // The state before the first pass.
        SDMTrellisDataVulkan m_startTrellisVulkan;
        // The input of one filter bank batch.
        std::vector<float> m_inStageVulkan;
#endif
        double *m_sSArrayHost;
        SDMTrellisBlockSIMD m_sdmTrellisBlock;
        uint8_t *m_outputCPU;

        // The last pass failed.
        bool m_isPassFailed;
        // The last input blocks, for restartFilterBank. The next one goes to
        // m_noRecentInputs modulo the size.
        std::vector<std::vector<double> > m_recentInputs;
        size_t m_noRecentInputs;

        virtual void done();

        virtual bool initSDMCPU();
        virtual void freeSDMCPU();
        // A pass, of each method. noInputs is the number of input blocks it took from the queue, also
        // when it fails, and stage is then the stage that failed.
        virtual bool processSDMTrellisCPU(std::vector<uint8_t *>& oPtrVector, int& noInputs, const char *&stage);
        // The stages of a pass on the CPU: into the last of m_buffers, and from there to m_outputCPU.
        virtual bool upscaleCPU(const std::vector<double *>& inputs);
        virtual bool runTrellisCPU(int noSamples);

        // What goes out for a pass that failed: as many bytes as it owes, but silent. Before the next
        // pass restartStages makes the filter bank anew and sets the trellis back to its start.
        // skipInputs takes the input of a pass from the queue without a use for it.
        virtual void silentPass(std::vector<uint8_t *>& oPtrVector, int noInputs);
        virtual bool restartStages();
        virtual int skipInputs();
        // Every pull from the input queue goes through this, which keeps the last blocks.
        virtual double *pullInput();

#if defined(OMEGA_CUDA)
        virtual bool initSDMCUDA();
        virtual void freeSDMCUDA();
        virtual bool processSDMTrellisCUDA(std::vector<uint8_t *>& oPtrVector, int& noInputs, const char *&stage);
        // The stages of a pass. An error of the filter bank can show up as late as in runTrellisCUDA.
        virtual bool upscaleCUDA(const std::vector<double *>& inputs);
        virtual bool runTrellisCUDA(int noBlocks);
        virtual bool findSplicesCUDA(int noBlocks);
        virtual bool packCUDA(int noBytes, std::vector<uint8_t *>& outputs);
#endif
#if defined(OMEGA_MACOSX)
        virtual bool initSDMMetal();
        virtual void freeSDMMetal();
        virtual bool processSDMTrellisMetal(std::vector<uint8_t *>& oPtrVector, int& noInputs, const char *&stage);
        // The stages of a pass. Each waits for the GPU and returns false if it failed.
        virtual bool upscaleMetal(const std::vector<double *>& inputs);
        virtual bool runTrellisMetal(int noBlocks);
        virtual bool findSplicesMetal(int noBlocks);
        virtual bool packMetal(int noBytes, const std::vector<uint8_t *>& outputs);
#endif
#if defined(OMEGA_VULKAN)
        virtual bool initSDMVulkan();
        virtual void freeSDMVulkan();
        virtual bool processSDMTrellisVulkan(std::vector<uint8_t *>& oPtrVector, int& noInputs, const char *&stage);
        // The stages of a pass. Each waits for the GPU and returns false if it failed.
        virtual bool upscaleVulkan(const std::vector<double *>& inputs);
        virtual bool runTrellisVulkan(int noBlocks);
        virtual bool findSplicesVulkan(int noBlocks);
        virtual bool packVulkan(int noBytes, const std::vector<uint8_t *>& outputs);
#endif
        virtual void sdmTrellisMain();
#if defined(OMEGA_WIN32)
        static DWORD WINAPI sdmTrellisThread(LPVOID arg);
#else
        static void *sdmTrellisThread(void *arg);
#endif
        virtual bool startThreads();

        virtual void setDefaultForTrellis(int noChannels);
#if defined(OMEGA_MACOSX)
        // The blocks of a pass and the number of paths with Metal. blocksHigh is what
        // sdmTrellisMetalQueryBlockDimensions(noChannels, e_sdmMetalPathsHigh) gives, and memory
        // is sdmTrellisMetalRecommendedMemory(). is32Lane is true for 16 paths.
        static void defaultsForMetal(int dsdTimes, int noChannels, int blocksHigh, size_t memory, int& noBlocks,
            int& outSamplesPerBlock, bool& is32Lane);
#endif
#if defined(OMEGA_VULKAN)
        // The blocks of a pass and the number of paths with Vulkan. blocksHigh is what
        // sdmTrellisVulkanQueryBlockDimensions(noChannels, e_sdmVulkanPathsHigh) gives, and memory
        // is sdmTrellisVulkanRecommendedMemory(). is32Lane is true for 16 paths.
        static void defaultsForVulkan(int dsdTimes, int noChannels, int blocksHigh, size_t memory, int& noBlocks,
            int& outSamplesPerBlock, bool& is32Lane);
#endif
        virtual int requiredMultipler() const;
        int reservedOutputBytes() const;
};

//-------------------------------------------------------------------------------------------
} // namespace engine
} // namespace omega
//-------------------------------------------------------------------------------------------
#endif
//-------------------------------------------------------------------------------------------
