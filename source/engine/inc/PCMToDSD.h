//-------------------------------------------------------------------------------------------
#ifndef __OMEGA_ENGINE_PCMTODSD_H
#define __OMEGA_ENGINE_PCMTODSD_H
//-------------------------------------------------------------------------------------------

#include <vector>

#include <QVector>
#include <QPair>
#include <QSharedPointer>
#include <QMutex>
#include <QSemaphore>

#include "engine/inc/RData.h"
#include "engine/inc/FFTRadix2_R2C.h"
#include "engine/inc/FFTRadix2_C2R.h"
#include "engine/inc/FIRFilterDB.h"
#include "engine/inc/FIRConvolutionAddOverlapSIMD.h"
#include "engine/inc/DeltaSigmaModulator.h"
#include "engine/inc/FixedDataQueue.h"

#if defined(OMEGA_CUDA)
#include "engine/inc/FFTRadix2Cuda.h"
#include "engine/inc/FIRConvolutionAddOverlapCUDA.h"
#endif
#if defined(OMEGA_MACOSX)
#include "engine/inc/FIRConvolutionAddOverlapMetal.h"
#endif
#if defined(OMEGA_VULKAN)
#include "engine/inc/FIRConvolutionAddOverlapVulkan.h"
#endif

//-------------------------------------------------------------------------------------------
namespace omega
{
namespace engine
{
//-------------------------------------------------------------------------------------------

class ENGINE_EXPORT PCMToDSD
{
    public:
        typedef enum
        {
            e_computeMethodCPU = 0,
            e_computeMethodCUDA = 1,
            // Apple GPUs. PCMToDSDTrellis only: see its isComputeMethodAvailable.
            e_computeMethodMetal = 2,
            // Other GPUs. PCMToDSDTrellis only, as Metal.
            e_computeMethodVulkan = 3
        } ComputeMethod;

    public:
        PCMToDSD();
        PCMToDSD(ComputeMethod computeMethod);
        virtual ~PCMToDSD();

        static bool isComputeMethodAvailable(ComputeMethod method);
        static int baseFrequency(int freq);
#if defined(OMEGA_VULKAN)
        // The block size and the batch of every filter in the banks of the usual input frequencies
        // and DSD rates, each pair once. For omegaVulkanPrepareShaders.
        static QVector<QPair<int, int> > filterShapesVulkan();
#endif

        virtual bool init(int inputFrequency, int dsdTimes, bool isLSB);

        virtual bool initInterleaved(int inputFrequency, int dsdTimes, CodecDataType dataType, int channelIndex, int noChannels);

        virtual bool process(const double *in, uint8_t *out);

        virtual bool isLSB() const;
        virtual int noInputSamples() const;
        virtual int noOutputSamples() const;
        virtual int noOutputBytes() const;

        virtual int inputFrequency() const;
        virtual int outputFrequency() const;
        // The ratio of output to input samples, the power of two the filter bank upscales
        // by. This is less than the DSD rate for sources above the 44.1 / 48 kHz base: a
        // 192 kHz source at DSD64 (3.072 MHz) upscales 16 times, not 64.
        virtual int upscaleFactor() const;

        virtual int push(const sample_t *in, int noSamples);
        virtual int pull(uint8_t *out, int noBytes);

        virtual void finalise();

        // Each RData stores samples in sample_t (double) format with a size of 8 bytes
        // per sample. The number of samples for a given channel is reported by
        // RData.length() and RData::Part.length() for a given RData instance.
        // DSD data, dependant on dataType, is packed differently.
        // The noPCMSamples is the no of sample_t 8 byte long samples for a given channel.
        // e_SampleDSD8LSB & e_SampleDSD8MSB
        // Each byte contains 8 1-bit samples. Channel interleaving is done on a byte
        // per byte basis. For every 1 PCM samples then 8 DSD bytes (64 1-bit samples).
        // e_SampleInt24 & e_SampleInt32
        // Each 4-bytes is a single PCM encoded DSD packet containing 2-DSD byte samples (16-bits).
        // Uses MSB DSD byte encoding/
        // The Int24 sample is a 24-bit sample inside a 32-bit container.
        // The Int32 sample differs only by a logic shift << of 8 bytes.
        // For every 1 PCM sample_t of (8 bytes) there are 2 32-bit PCM samples each containing
        // 2 DSD-bytes making for a total of 4 DSD bytes per 1 PCM sample_t.
        // The return of pullInterleaved is out number of PCM sample_t samples filled with DSD data.
        virtual int pullInterleaved(sample_t *out, int noPCMSamples);

        // Reports the number DSD bytes that are available to pull
        virtual int available() const;
        // Reports the number of PCM sample_t that are available.
        // Conversion ratio dependant on the dataType.
        virtual int availablePCMSamples() const;

        virtual CodecDataType dataType() const;

    protected:
        ComputeMethod m_computeMethod;
        CodecDataType m_dataType;
        QVector<QPair<FIRFilterType, QSharedPointer<FIRConvolutionAddOverlapSIMDOctaveUpscale> > > m_filters;
        QVector<QSharedPointer<double> > m_buffers;
        DeltaSigmaModulator m_modulator;
        int m_inputFrequency;
        int m_dsdTimes;

#if defined(OMEGA_CUDA)
        QVector<QPair<FIRFilterType, FIRConvAddOverlapCuda_Data *> > m_filtersCUDA;
        QSharedPointer<double> m_fbOutput;
        // Most input blocks the CUDA filter bank takes in one call; 1 until setFilterBatchCUDA.
        int m_filterBatchCUDA;
#endif
#if defined(OMEGA_MACOSX)
        QVector<QPair<FIRFilterType, FIRConvAddOverlapMetal_Data *> > m_filtersMetal;
        // Most input blocks the Metal filter bank takes in one call.
        int m_filterBatchMetal;
#endif
#if defined(OMEGA_VULKAN)
        QVector<QPair<FIRFilterType, FIRConvAddOverlapVulkan_Data *> > m_filtersVulkan;
        // Most input blocks the Vulkan filter bank takes in one call.
        int m_filterBatchVulkan;
#endif

        int m_available;
        // Number of channels in multiplexed input passed to push
        int m_noChannels;
        // Channel index of input samples
        int m_channelIndex;
        // number of input samples per block
        int m_noInputSamples;
        // number of samples that the input has been filled up with
        int m_inputBufferAmount;
        // the current input buffer which is filled and then passed onto the input queue
        double *m_inputBuffer;
        int m_outputBufferAmount;
        uint8_t *m_outputBuffer;
        // the input queue. push puts blocks on the input queue. the filter bank thread
        // consumes items from the input queue.
        QSharedPointer<FixedDataQueue<double> > m_inputQueue;
        QSharedPointer<FixedDataQueue<double> > m_dsmQueue;
        QSharedPointer<FixedDataQueue<uint8_t> > m_outputQueue;

        volatile bool m_isRunning;
        int m_markerInc;

#if defined(OMEGA_WIN32)
        HANDLE m_hThreads[2];
#else
        pthread_t m_threadIDs[2];
#endif
        mutable QMutex m_mutex;

        // The number of trellis blocks that are to be processed together
        int m_noBlocks;

        virtual bool initInterleavedBase(int inputFrequency, int dsdTimes, CodecDataType dataType, int channelIndex, int noChannels);
        virtual void done();

        virtual int noSteps(int freq, int N) const;
        virtual FIRFilterType filterForFrequency(int freq) const;
        virtual int filterIndexOfType(FIRFilterType type) const;
        // The filters from inputFrequency to dsdTimes, in order. None if there is no such conversion.
        virtual QVector<FIRFilterType> filterTypesOfBank(int inputFrequency, int dsdTimes) const;

        virtual int noFilters() const;
        virtual FIRFilterType filterTypeAtIndex(int idx) const;
        virtual int numberOfDSDBytesInAPCMSample() const;

        virtual void processFilterBankCPU(const double *in, double *out);
#if defined(OMEGA_CUDA)
        virtual bool processFilterBankCUDA(const double *in, double *out);
        // The bank over noBlocks consecutive input blocks, contiguous in device memory, at
        // most filterBatchCUDA() of them. Returns the output in device memory owned by the
        // last filter, NULL on failure.
        virtual const double *processFilterBankBatchOnDeviceCUDA(const double *in, int noBlocks);
        virtual int filterBatchCUDA() const;
        // The largest batch up to wanted whose filter bank memory fits a share of what the
        // device has free, the share allowing for the other channels' banks.
        virtual int filterBatchForBudgetCUDA(int wanted) const;
        // Recreates the CUDA filter bank (made by init) for batches of up to maxBatch blocks.
        virtual bool setFilterBatchCUDA(int maxBatch);
        // Makes the filters again for the same batch. On failure some are missing (NULL) and the
        // bank must not be used until another call makes them all.
        virtual bool remakeFilterBankCUDA();
#endif
        // Makes the filters of the bank anew, after a failure that can have left anything in what
        // they carry from block to block, and feeds them recent, the last input blocks, the oldest
        // first. With noFilters() of them the output goes on as if nothing had happened.
        virtual bool restartFilterBank(const std::vector<const double *>& recent);
#if defined(OMEGA_MACOSX)
        // Makes the Metal filter bank, in place of the one there is, if any. That one stays if
        // it fails.
        virtual bool initFilterBankMetal(const QVector<FIRFilterType>& types);
        virtual void freeFilterBankMetal();
        // The bank over noBlocks consecutive input blocks in host memory, at most
        // m_filterBatchMetal of them. Does not wait for the GPU. The output belongs to the
        // last filter. NULL on failure.
        virtual const FIRConvMetalBuffer *processFilterBankBatchMetal(const float *in, int noBlocks);
#endif
#if defined(OMEGA_VULKAN)
        // The input blocks that the bank of these filters takes in one call.
        virtual int filterBatchForBudgetVulkan(const QVector<FIRFilterType>& types) const;
        // Makes the Vulkan filter bank, in place of the one there is, if any. That one stays if
        // it fails.
        virtual bool initFilterBankVulkan(const QVector<FIRFilterType>& types);
        virtual void freeFilterBankVulkan();
        // The bank over noBlocks consecutive input blocks in host memory, at most
        // m_filterBatchVulkan of them. Does not wait for the GPU. The output belongs to the
        // last filter. NULL on failure.
        virtual const FIRConvVulkanBuffer *processFilterBankBatchVulkan(const float *in, int noBlocks);
#endif

        virtual bool startThreads();
        virtual void stopThreads();

#if defined(OMEGA_WIN32)
        static DWORD WINAPI filterBankThread(LPVOID arg);
        static DWORD WINAPI deltaSigmaThread(LPVOID arg);
#else
        static void *filterBankThread(void *arg);
        static void *deltaSigmaThread(void *arg);
#endif

        virtual void filterBankMain();
        virtual void deltaSigmaMain();

        virtual int filterBlockSize(FIRFilterType type) const;
};

//-------------------------------------------------------------------------------------------
} // namespace engine
} // namespace omega
//-------------------------------------------------------------------------------------------
#endif
//-------------------------------------------------------------------------------------------
