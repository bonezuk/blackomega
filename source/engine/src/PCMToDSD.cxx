#include "engine/inc/PCMToDSD.h"
#include "engine/inc/FormatType.h"

#include <QThreadPool>

#if defined(OMEGA_CUDA)
#include <cuda_runtime.h>
#endif

#if !defined(OMEGA_WIN32)
#include <pthread.h>
#endif

//-------------------------------------------------------------------------------------------
namespace omega
{
namespace engine
{
//-------------------------------------------------------------------------------------------

typedef struct
{
    FIRFilterType type;
    int blockSize;
    int times;
} DSDFilterInfo;

#if defined(OMEGA_MACOSX)
// The memory for the Metal filter bank of one channel. A larger batch is hardly faster: 32 blocks
// at DSD64 instead of the 8 that fit save 0.2% of real time.
constexpr size_t c_filterBankMemoryMetal = static_cast<size_t>(256) << 20;
// The input blocks to spread evenly over the batches.
constexpr int c_filterBankBlocksMetal = 32;
#endif
#if defined(OMEGA_VULKAN)
// The memory for the Vulkan filter bank of one channel.
constexpr size_t c_filterBankMemoryVulkan = static_cast<size_t>(256) << 20;
// The input blocks to spread evenly over the batches.
constexpr int c_filterBankBlocksVulkan = 32;
#endif

const DSDFilterInfo c_filterDescriptions[12] = {
    { e_lpHalf_DSD0_5, 1024, 0 }, // 0
    { e_lpHalf_DSD1, 2048, 1 },   // 1
    { e_lpQuarter_DSD2, 4096, 2 }, // 2
    { e_lpQuarter_DSD4, 8192, 4 }, // 3
    { e_lpQuarter_DSD8, 16384, 8 }, // 4
    { e_lpQuarter_DSD16, 32768, 16 }, // 5
    { e_lpQuarter_DSD32, 65536, 32 }, // 6
    { e_lpQuarter_DSD64, 131072, 64 }, // 7
    { e_lpQuarter_DSD128, 262144, 128 }, // 8
    { e_lpQuarter_DSD256, 524288, 256 }, // 9
    { e_lpQuarter_DSD512, 1048576, 512 }, // 10
    { e_lpQuarter_DSD1024, 2097152, 1024 } // 11
};

//-------------------------------------------------------------------------------------------

PCMToDSD::PCMToDSD(): m_computeMethod(e_computeMethodCPU),
    m_dataType(e_SampleDSD8LSB),
    m_filters(),
    m_buffers(),
    m_modulator(),
    m_inputFrequency(0),
    m_dsdTimes(0),
#if defined(OMEGA_CUDA)
    m_filtersCUDA(),
    m_fbOutput(),
    m_filterBatchCUDA(1),
#endif
#if defined(OMEGA_MACOSX)
    m_filtersMetal(),
    m_filterBatchMetal(1),
#endif
#if defined(OMEGA_VULKAN)
    m_filtersVulkan(),
    m_filterBatchVulkan(1),
#endif
    m_available(0),
    m_noChannels(1),
    m_channelIndex(0),
    m_noInputSamples(0),
    m_inputBufferAmount(0),
    m_inputBuffer(NULL),
    m_outputBufferAmount(0),
    m_outputBuffer(NULL),
    m_inputQueue(),
    m_dsmQueue(),
    m_outputQueue(),
    m_isRunning(false),
    m_markerInc(0),
    m_noBlocks(4)
{
    if(isComputeMethodAvailable(e_computeMethodCUDA))
    {
        m_computeMethod = e_computeMethodCUDA;
    }
    for(int idx = 0; idx < 2; idx++)
    {
#if defined(OMEGA_WIN32)
        m_hThreads[idx] = NULL;
#else
        m_threadIDs[idx] = 0;
#endif
    }
    m_noBlocks = QThreadPool::globalInstance()->maxThreadCount();
}

//-------------------------------------------------------------------------------------------

PCMToDSD::PCMToDSD(ComputeMethod computeMethod) : m_computeMethod(computeMethod),
    m_dataType(e_SampleDSD8LSB),
    m_filters(),
    m_buffers(),
    m_modulator(),
    m_inputFrequency(0),
    m_dsdTimes(0),
#if defined(OMEGA_CUDA)
	m_filtersCUDA(),
	m_fbOutput(),
	m_filterBatchCUDA(1),
#endif
#if defined(OMEGA_MACOSX)
    m_filtersMetal(),
    m_filterBatchMetal(1),
#endif
#if defined(OMEGA_VULKAN)
    m_filtersVulkan(),
    m_filterBatchVulkan(1),
#endif
	m_available(0),
	m_noChannels(1),
	m_channelIndex(0),
	m_noInputSamples(0),
	m_inputBufferAmount(0),
	m_inputBuffer(NULL),
	m_outputBufferAmount(0),
	m_outputBuffer(NULL),
	m_inputQueue(),
	m_dsmQueue(),
	m_outputQueue(),
	m_isRunning(false),
    m_markerInc(0),
    m_noBlocks(4)
{
    if(!isComputeMethodAvailable(computeMethod))
    {
        m_computeMethod = e_computeMethodCPU;
    }
	for(int idx = 0; idx < 2; idx++)
	{
#if defined(OMEGA_WIN32)
		m_hThreads[idx] = NULL;
#else
		m_threadIDs[idx] = 0;
#endif
	}
    m_noBlocks = QThreadPool::globalInstance()->maxThreadCount();
}

//-------------------------------------------------------------------------------------------

PCMToDSD::~PCMToDSD()
{
    PCMToDSD::done();
}

//-------------------------------------------------------------------------------------------

bool PCMToDSD::isComputeMethodAvailable(ComputeMethod method)
{
    bool isAvailable = false;

    if(method == e_computeMethodCPU)
    {
        isAvailable = true;
    }
#if defined(OMEGA_CUDA)
    else if(method == e_computeMethodCUDA)
    {
        if(initCUDAOmega() >= 0)
        {
            isAvailable = true;
        }
    }
#endif
    return isAvailable;
}

//-------------------------------------------------------------------------------------------

int PCMToDSD::filterIndexOfType(FIRFilterType type) const
{
    int idx;

    switch(type)
    {
        case e_lpHalf_DSD0_5:
            idx = 0;
            break;
        case e_lpHalf_DSD1:
            idx = 1;
            break;
        case e_lpHalf_DSD2:
        case e_lpQuarter_DSD2:
            idx = 2;
            break;
        case e_lpHalf_DSD4:
        case e_lpQuarter_DSD4:
            idx = 3;
            break;
        case e_lpHalf_DSD8:
        case e_lpQuarter_DSD8:
            idx = 4;
            break;
        case e_lpQuarter_DSD16:
            idx = 5;
            break;
        case e_lpQuarter_DSD32:
            idx = 6;
            break;
        case e_lpQuarter_DSD64:
            idx = 7;
            break;
        case e_lpQuarter_DSD128:
            idx = 8;
            break;
        case e_lpQuarter_DSD256:
            idx = 9;
            break;
        case e_lpQuarter_DSD512:
            idx = 10;
            break;
        case e_lpQuarter_DSD1024:
            idx = 11;
            break;
        default:
            idx = -1;
            break;
    }
    return idx;
}

//-------------------------------------------------------------------------------------------

void PCMToDSD::done()
{
    stopThreads();

    if(m_inputBuffer != NULL)
    {
        m_inputQueue->free(m_inputBuffer);
        m_inputBuffer = 0;
    }
    m_inputBufferAmount = 0;
    if(m_outputBuffer != NULL)
    {
        m_outputQueue->free(m_outputBuffer);
        m_outputBuffer = 0;
    }
    m_outputBufferAmount = 0;
    
    m_inputQueue.clear();
    m_dsmQueue.clear();
    m_outputQueue.clear();

    m_filters.clear();
    m_buffers.clear();
#if defined(OMEGA_CUDA)
    for(auto &filter : m_filtersCUDA)
    {
        FIRConvAddOverlapCUDA_Free(filter.second);
    }
	m_filtersCUDA.clear();
    m_fbOutput.clear();
    m_filterBatchCUDA = 1;
#endif
#if defined(OMEGA_MACOSX)
    freeFilterBankMetal();
#endif
#if defined(OMEGA_VULKAN)
    freeFilterBankVulkan();
#endif
}

//-------------------------------------------------------------------------------------------

QVector<FIRFilterType> PCMToDSD::filterTypesOfBank(int inputFrequency, int dsdTimes) const
{
    QVector<FIRFilterType> filters;
    const FIRFilterType startType = filterForFrequency(inputFrequency);
    int idx = filterIndexOfType(startType);
    if(idx >= 0 && c_filterDescriptions[idx].times < dsdTimes)
    {
        filters.append(startType);
        for(idx++; idx < 12 && c_filterDescriptions[idx].times <= dsdTimes; idx++)
        {
            filters.append(c_filterDescriptions[idx].type);
        }
    }
    return filters;
}

//-------------------------------------------------------------------------------------------

bool PCMToDSD::init(int inputFrequency, int dsdTimes, bool isLSB)
{
    bool res;

    int steps = noSteps(inputFrequency, dsdTimes);
    if(steps < 0)
		return false;

    int idx;
    QVector<FIRFilterType> filters = filterTypesOfBank(inputFrequency, dsdTimes);
    if(filters.isEmpty())
        return false;

#if defined(OMEGA_MACOSX)
    if(m_computeMethod == e_computeMethodMetal)
    {
        res = initFilterBankMetal(filters);
        filters.clear();
    }
    else
#endif
#if defined(OMEGA_VULKAN)
    if(m_computeMethod == e_computeMethodVulkan)
    {
        res = initFilterBankVulkan(filters);
        filters.clear();
    }
    else
#endif
    {
        res = !filters.isEmpty();
    }
    for(auto ppI = filters.begin(); ppI != filters.end() && res; ppI++)
    {
        int coeffLen;
        const FIRFilterType& type = *ppI;

        res = false;
        idx = filterIndexOfType(type);
        if(idx >= 0 && idx <12)
        {            
            double *coeff = getFIRFilterFromDB(type, coeffLen);

            if(coeff != NULL)
            {
                if(m_computeMethod == e_computeMethodCPU)
                {
                    QSharedPointer<FIRConvolutionAddOverlapSIMDOctaveUpscale> pFilter(new FIRConvolutionAddOverlapSIMDOctaveUpscale());
                    if(pFilter->init(coeff, coeffLen, c_filterDescriptions[idx].blockSize, m_noBlocks))
                    {
                        m_filters.append(qMakePair(type, pFilter));
                        res = true;
                    }
                }
#if defined(OMEGA_CUDA)
                else if(m_computeMethod == e_computeMethodCUDA)
                {
                    FIRConvAddOverlapCuda_Data *pFilter = FIRConvAddOverlapCUDA_InitBatch(coeff, coeffLen, c_filterDescriptions[idx].blockSize, m_filterBatchCUDA);
                    if(pFilter != NULL)
                    {
                        m_filtersCUDA.append(qMakePair(type, pFilter));
                        res = true;
                    }
                }
#endif
                delete [] coeff;
            }
        }
    }
    if(res)
    {
        if(m_computeMethod == e_computeMethodCPU)
        {
            for(const auto& filter : m_filters)
            {
                idx = filterIndexOfType(filter.first);
                QSharedPointer<double> pBuffer(new double [c_filterDescriptions[idx].blockSize * m_noBlocks]);
                m_buffers.append(pBuffer);
            }
        }
#if defined(OMEGA_CUDA)
        else if(m_computeMethod == e_computeMethodCUDA)
        {
            idx = filterIndexOfType(m_filtersCUDA.at(m_filtersCUDA.size() - 1).first);
            QSharedPointer<double> pBuffer(new double [c_filterDescriptions[idx].blockSize]);
            m_fbOutput = pBuffer;
        }
#endif
        else if(m_computeMethod != e_computeMethodMetal && m_computeMethod != e_computeMethodVulkan)
        {
            res = false;
        }

        m_modulator.init(isLSB);
        m_dataType = (isLSB) ? e_SampleDSD8LSB : e_SampleDSD8MSB;
        m_noChannels = 1;
        m_markerInc = 0;

        m_inputFrequency = inputFrequency;
        m_dsdTimes = dsdTimes;
    }
    return res;
}

//-------------------------------------------------------------------------------------------

int PCMToDSD::noSteps(int freq, int dsdTimes) const
{
	int base = baseFrequency(freq);
    if(base <= 0)
		return -1;
	int outputFrequency = base * dsdTimes;
	int count = 0;

    while(freq < outputFrequency)
    {
		freq <<= 1;
        count++;
    }
	return count;
}

//-------------------------------------------------------------------------------------------

int PCMToDSD::baseFrequency(int freq)
{
    int bFreq = 0;

    if(freq < 44100)
    {
        if(!(44100 % freq))
        {
            bFreq = 44100;
        }
        else if(!(48000 % freq))
        {
            bFreq = 48000;
        }
    }
    else
    {
        if(!(freq % 44100))
        {
            bFreq = 44100;
        }
        else if(!(freq % 48000))
        {
            bFreq = 48000;
        }
    }
    return bFreq;
}

//-------------------------------------------------------------------------------------------

FIRFilterType PCMToDSD::filterForFrequency(int freq) const
{
    FIRFilterType type = e_NoFilter;

    if(freq == 11025 || freq == 12000)
    {
        type = e_lpHalf_DSD0_5;
    }
    else if(freq == 22050 || freq == 24000)
    {
        type = e_lpHalf_DSD1;
    }
    else if(freq == 44100 || freq == 48000)
    {
        type = e_lpHalf_DSD2;
    }
    else if(freq == 88200 || freq == 96000)
    {
        type = e_lpHalf_DSD4;
    }
    else if(freq == 176400 || freq == 192000)
    {
        type = e_lpHalf_DSD8;
    }
    else if(freq == 352800 || freq == 384000)
    {
        type = e_lpQuarter_DSD16;
    }
    else if(freq == 705600 || freq == 768000)
    {
        type = e_lpQuarter_DSD32;
    }
    return type;
}

//-------------------------------------------------------------------------------------------

bool PCMToDSD::process(const double *in, uint8_t *out)
{
    double *X;

#if defined(OMEGA_CUDA)
    if(m_computeMethod == e_computeMethodCUDA)
    {
        X = m_fbOutput.get();
        if(!processFilterBankCUDA(in, X))
        {
            X = NULL;
        }
    }
    else
#endif
    if(m_computeMethod != e_computeMethodCPU)
    {
        // Metal and Vulkan are for PCMToDSDTrellis, which has no use for this.
        return false;
    }
    else
    {
        X = m_buffers.at(m_filters.size() - 1).get();
        processFilterBankCPU(in, X);
    }
    if(X == NULL)
    {
        return false;
    }
    m_modulator.process(X, out, noOutputSamples());
    return true;
}

//-------------------------------------------------------------------------------------------

void PCMToDSD::processFilterBankCPU(const double *in, double *out)
{
    int idx;
    const double *x;
    double *X;

    for(idx = 0; idx < m_filters.size(); idx++)
    {
        x = (idx == 0) ? in : m_buffers.at(idx - 1).get();
        X = (idx < m_filters.size() - 1) ? m_buffers.at(idx).get() : out;
        m_filters.at(idx).second->process(x, X);
    }
}

//-------------------------------------------------------------------------------------------
#if defined(OMEGA_CUDA)
//-------------------------------------------------------------------------------------------

bool PCMToDSD::processFilterBankCUDA(const double *in, double *out)
{
    int idx;
    const double *X;

    X = in;
    for(idx = 0; idx < m_filtersCUDA.size(); idx++)
    {
        X = FIRConvAddOverlapCUDA_OctaveUpscale_Process_Device(X, m_filtersCUDA.at(idx).second, (!idx) ? true : false);
        if(X == NULL)
            return false;
    }
    if(cudaMemcpy(out, X, sizeof(double) * noOutputSamples(), cudaMemcpyDeviceToHost) != cudaSuccess)
        return false;
    return true;
}

//-------------------------------------------------------------------------------------------

const double *PCMToDSD::processFilterBankBatchOnDeviceCUDA(const double *in, int noBlocks)
{
    const double *X = in;

    if(noBlocks < 1 || noBlocks > m_filterBatchCUDA)
        return NULL;
    for(int idx = 0; idx < m_filtersCUDA.size() && X != NULL; idx++)
    {
        X = FIRConvAddOverlapCUDA_OctaveUpscale_ProcessBatch_Device(X, noBlocks, m_filtersCUDA.at(idx).second, false);
    }
    return X;
}

//-------------------------------------------------------------------------------------------

int PCMToDSD::filterBatchCUDA() const
{
    return m_filterBatchCUDA;
}

//-------------------------------------------------------------------------------------------

int PCMToDSD::filterBatchForBudgetCUDA(int wanted) const
{
    QVector<int> firSizes, outputSizes;

    for(const auto& filter : m_filtersCUDA)
    {
        firSizes.append(filter.second->M);
        outputSizes.append(filter.second->L);
    }
    if(firSizes.isEmpty())
        return 1;
    // Each channel's bank gets a sixteenth of the device's memory, or half of what is free
    // if that is less: enough for a full launch's worth of blocks at the lower DSD rates,
    // and at the higher rates a batch of 512K-point and larger transforms already keeps
    // the GPU busy, so there is little to gain from a bigger one.
    size_t freeBytes = 0, totalBytes = 0;
    if(cudaMemGetInfo(&freeBytes, &totalBytes) != cudaSuccess)
        return 1;
    const size_t budget = qMin(totalBytes / static_cast<size_t>(16 * ((m_noChannels > 0) ? m_noChannels : 1)), freeBytes / 2);
    return FIRConvAddOverlapCUDA_BatchForBudget(firSizes.constData(), outputSizes.constData(), firSizes.size(), wanted, budget);
}

//-------------------------------------------------------------------------------------------

bool PCMToDSD::setFilterBatchCUDA(int maxBatch)
{
    if(maxBatch < 1 || m_filtersCUDA.isEmpty())
        return false;
    if(maxBatch == m_filterBatchCUDA)
        return true;

    QVector<QPair<FIRFilterType, FIRConvAddOverlapCuda_Data *> > filters;
    bool res = true;

    for(int i = 0; i < m_filtersCUDA.size() && res; i++)
    {
        int coeffLen;
        const FIRFilterType type = m_filtersCUDA.at(i).first;
        const int blockSize = m_filtersCUDA.at(i).second->L;
        double *coeff = getFIRFilterFromDB(type, coeffLen);

        res = false;
        if(coeff != NULL)
        {
            FIRConvAddOverlapCuda_Data *pFilter = FIRConvAddOverlapCUDA_InitBatch(coeff, coeffLen, blockSize, maxBatch);
            if(pFilter != NULL)
            {
                filters.append(qMakePair(type, pFilter));
                res = true;
            }
            delete [] coeff;
        }
    }

    if(res)
    {
        for(auto& filter : m_filtersCUDA)
        {
            FIRConvAddOverlapCUDA_Free(filter.second);
        }
        m_filtersCUDA = filters;
        m_filterBatchCUDA = maxBatch;
    }
    else
    {
        for(auto& filter : filters)
        {
            FIRConvAddOverlapCUDA_Free(filter.second);
        }
    }
    return res;
}

//-------------------------------------------------------------------------------------------
#endif
#if defined(OMEGA_CUDA)
//-------------------------------------------------------------------------------------------

bool PCMToDSD::remakeFilterBankCUDA()
{
    // All of the old ones go first: there may be no memory for two banks.
    for(auto& filter : m_filtersCUDA)
    {
        if(filter.second != NULL)
        {
            FIRConvAddOverlapCUDA_Free(filter.second);
            filter.second = NULL;
        }
    }
    for(auto& filter : m_filtersCUDA)
    {
        int coeffLen;
        double *coeff = getFIRFilterFromDB(filter.first, coeffLen);
        if(coeff == NULL)
            return false;
        filter.second = FIRConvAddOverlapCUDA_InitBatch(coeff, coeffLen, filterBlockSize(filter.first), m_filterBatchCUDA);
        delete [] coeff;
        if(filter.second == NULL)
            return false;
    }
    return !m_filtersCUDA.isEmpty();
}

//-------------------------------------------------------------------------------------------
#endif
//-------------------------------------------------------------------------------------------

bool PCMToDSD::restartFilterBank(const std::vector<const double *>& recent)
{
#if defined(OMEGA_MACOSX)
    if(m_computeMethod == e_computeMethodMetal)
    {
        QVector<FIRFilterType> types;
        for(int idx = 0; idx < m_filtersMetal.size(); idx++)
        {
            types.append(m_filtersMetal.at(idx).first);
        }
        if(!initFilterBankMetal(types))
            return false;
        for(const double *in : recent)
        {
            const std::vector<float> x(in, in + noInputSamples());
            if(processFilterBankBatchMetal(x.data(), 1) == NULL)
                return false;
        }
        return true;
    }
#endif
#if defined(OMEGA_VULKAN)
    if(m_computeMethod == e_computeMethodVulkan)
    {
        QVector<FIRFilterType> types;
        for(int idx = 0; idx < m_filtersVulkan.size(); idx++)
        {
            types.append(m_filtersVulkan.at(idx).first);
        }
        if(!initFilterBankVulkan(types))
            return false;
        for(const double *in : recent)
        {
            const std::vector<float> x(in, in + noInputSamples());
            if(processFilterBankBatchVulkan(x.data(), 1) == NULL)
                return false;
        }
        return true;
    }
#endif
#if defined(OMEGA_CUDA)
    if(m_computeMethod == e_computeMethodCUDA)
    {
        if(!remakeFilterBankCUDA())
            return false;
        for(const double *in : recent)
        {
            // Waits for the device, and so finds its errors.
            if(!processFilterBankCUDA(in, m_fbOutput.get()))
                return false;
        }
        return true;
    }
#endif
    if(m_computeMethod != e_computeMethodCPU || m_filters.isEmpty())
        return false;

    QVector<QPair<FIRFilterType, QSharedPointer<FIRConvolutionAddOverlapSIMDOctaveUpscale> > > filters;
    for(int idx = 0; idx < m_filters.size(); idx++)
    {
        int coeffLen;
        const FIRFilterType type = m_filters.at(idx).first;
        double *coeff = getFIRFilterFromDB(type, coeffLen);
        if(coeff == NULL)
            return false;
        QSharedPointer<FIRConvolutionAddOverlapSIMDOctaveUpscale> pFilter(new FIRConvolutionAddOverlapSIMDOctaveUpscale());
        const bool res = pFilter->init(coeff, coeffLen, filterBlockSize(type), m_noBlocks);
        delete [] coeff;
        if(!res)
            return false;
        filters.append(qMakePair(type, pFilter));
    }
    m_filters = filters;
    for(const double *in : recent)
    {
        processFilterBankCPU(in, m_buffers.last().get());
    }
    return true;
}

#if defined(OMEGA_MACOSX)
//-------------------------------------------------------------------------------------------

bool PCMToDSD::initFilterBankMetal(const QVector<FIRFilterType>& types)
{
    QVector<int> firSizes, outputSizes;
    for(const auto& type : types)
    {
        const int blockSize = filterBlockSize(type);
        firSizes.append(blockSize + 1);
        outputSizes.append(blockSize);
    }
    const int batch = FIRConvAddOverlapMetal_BatchForBudget(firSizes.constData(), outputSizes.constData(), firSizes.size(),
        c_filterBankBlocksMetal, c_filterBankMemoryMetal);

    QVector<QPair<FIRFilterType, FIRConvAddOverlapMetal_Data *> > filters;
    bool res = !types.isEmpty();
    for(int i = 0; i < types.size() && res; i++)
    {
        int coeffLen;
        double *coeff = getFIRFilterFromDB(types.at(i), coeffLen);

        res = false;
        if(coeff != NULL)
        {
            FIRConvAddOverlapMetal_Data *pFilter = FIRConvAddOverlapMetal_InitBatch(coeff, coeffLen, outputSizes.at(i), batch);
            if(pFilter != NULL)
            {
                filters.append(qMakePair(types.at(i), pFilter));
                res = true;
            }
            delete [] coeff;
        }
    }
    if(res)
    {
        m_filtersMetal.swap(filters);
        m_filterBatchMetal = batch;
    }
    // The bank there was, or as much as there is of the new one.
    for(auto& filter : filters)
    {
        FIRConvAddOverlapMetal_Free(filter.second);
    }
    return res;
}

//-------------------------------------------------------------------------------------------

void PCMToDSD::freeFilterBankMetal()
{
    for(auto& filter : m_filtersMetal)
    {
        FIRConvAddOverlapMetal_Free(filter.second);
    }
    m_filtersMetal.clear();
    m_filterBatchMetal = 1;
}

//-------------------------------------------------------------------------------------------

const FIRConvMetalBuffer *PCMToDSD::processFilterBankBatchMetal(const float *in, int noBlocks)
{
    if(in == NULL || noBlocks < 1 || noBlocks > m_filterBatchMetal || m_filtersMetal.isEmpty())
        return NULL;
    const FIRConvMetalBuffer *X = FIRConvAddOverlapMetal_OctaveUpscale_ProcessBatch_HostToDevice(in, noBlocks, m_filtersMetal.at(0).second);
    for(int idx = 1; idx < m_filtersMetal.size() && X != NULL; idx++)
    {
        X = FIRConvAddOverlapMetal_OctaveUpscale_ProcessBatch_Device(X, noBlocks, m_filtersMetal.at(idx).second);
    }
    return X;
}

//-------------------------------------------------------------------------------------------
#endif
#if defined(OMEGA_VULKAN)
//-------------------------------------------------------------------------------------------

int PCMToDSD::filterBatchForBudgetVulkan(const QVector<FIRFilterType>& types) const
{
    QVector<int> firSizes, outputSizes;
    for(const auto& type : types)
    {
        const int blockSize = filterBlockSize(type);
        firSizes.append(blockSize + 1);
        outputSizes.append(blockSize);
    }
    int batch = FIRConvAddOverlapVulkan_BatchForBudget(firSizes.constData(), outputSizes.constData(), firSizes.size(),
        c_filterBankBlocksVulkan, c_filterBankMemoryVulkan);
    // A power of 2, as the input blocks of a pass are: a smaller batch at the end of each pass would
    // need FFTs of its own.
    while(batch & (batch - 1))
    {
        batch &= batch - 1;
    }
    return batch;
}

//-------------------------------------------------------------------------------------------

QVector<QPair<int, int> > PCMToDSD::filterShapesVulkan()
{
    const PCMToDSD bank(e_computeMethodCPU);
    QVector<QPair<int, int> > shapes;

    // Those of 48 kHz and its multiples are the same.
    for(int dsdTimes : { 64, 128, 256, 512, 1024 })
    {
        for(int inputFrequency : { 44100, 88200, 176400, 352800 })
        {
            const QVector<FIRFilterType> types = bank.filterTypesOfBank(inputFrequency, dsdTimes);
            const int batch = bank.filterBatchForBudgetVulkan(types);
            for(const auto& type : types)
            {
                const QPair<int, int> shape(bank.filterBlockSize(type), batch);
                if(!shapes.contains(shape))
                {
                    shapes.append(shape);
                }
            }
        }
    }
    return shapes;
}

//-------------------------------------------------------------------------------------------

bool PCMToDSD::initFilterBankVulkan(const QVector<FIRFilterType>& types)
{
    const int batch = filterBatchForBudgetVulkan(types);

    QVector<QPair<FIRFilterType, FIRConvAddOverlapVulkan_Data *> > filters;
    bool res = !types.isEmpty();
    for(int i = 0; i < types.size() && res; i++)
    {
        int coeffLen;
        double *coeff = getFIRFilterFromDB(types.at(i), coeffLen);

        res = false;
        if(coeff != NULL)
        {
            FIRConvAddOverlapVulkan_Data *pFilter = FIRConvAddOverlapVulkan_InitBatch(coeff, coeffLen, filterBlockSize(types.at(i)), batch);
            if(pFilter != NULL)
            {
                filters.append(qMakePair(types.at(i), pFilter));
                res = true;
            }
            delete [] coeff;
        }
    }
    if(res)
    {
        m_filtersVulkan.swap(filters);
        m_filterBatchVulkan = batch;
    }
    // The bank there was, or as much as there is of the new one.
    for(auto& filter : filters)
    {
        FIRConvAddOverlapVulkan_Free(filter.second);
    }
    return res;
}

//-------------------------------------------------------------------------------------------

void PCMToDSD::freeFilterBankVulkan()
{
    for(auto& filter : m_filtersVulkan)
    {
        FIRConvAddOverlapVulkan_Free(filter.second);
    }
    m_filtersVulkan.clear();
    m_filterBatchVulkan = 1;
}

//-------------------------------------------------------------------------------------------

const FIRConvVulkanBuffer *PCMToDSD::processFilterBankBatchVulkan(const float *in, int noBlocks)
{
    if(in == NULL || noBlocks < 1 || noBlocks > m_filterBatchVulkan || m_filtersVulkan.isEmpty())
        return NULL;
    const FIRConvVulkanBuffer *X = FIRConvAddOverlapVulkan_OctaveUpscale_ProcessBatch_HostToDevice(in, noBlocks, m_filtersVulkan.at(0).second);
    for(int idx = 1; idx < m_filtersVulkan.size() && X != NULL; idx++)
    {
        X = FIRConvAddOverlapVulkan_OctaveUpscale_ProcessBatch_Device(X, noBlocks, m_filtersVulkan.at(idx).second);
    }
    return X;
}

//-------------------------------------------------------------------------------------------
#endif
//-------------------------------------------------------------------------------------------

bool PCMToDSD::isLSB() const
{
    return m_modulator.isLSB();
}

//-------------------------------------------------------------------------------------------

int PCMToDSD::noFilters() const
{
    int num = 0;
#if defined(OMEGA_CUDA)
    if(m_computeMethod == e_computeMethodCUDA)
    {
        num = m_filtersCUDA.size();
    }
    else
#endif
#if defined(OMEGA_MACOSX)
    if(m_computeMethod == e_computeMethodMetal)
    {
        num = m_filtersMetal.size();
    }
    else
#endif
#if defined(OMEGA_VULKAN)
    if(m_computeMethod == e_computeMethodVulkan)
    {
        num = m_filtersVulkan.size();
    }
    else
#endif
    {
        num = m_filters.size();
    }
    return num;
}

//-------------------------------------------------------------------------------------------

FIRFilterType PCMToDSD::filterTypeAtIndex(int idx) const
{
    FIRFilterType type = e_NoFilter;

#if defined(OMEGA_CUDA)
    if(m_computeMethod == e_computeMethodCUDA)
    {
        if(idx >= 0 && idx < m_filtersCUDA.size())
        {
            type = m_filtersCUDA.at(idx).first;
        }
    }
    else
#endif
#if defined(OMEGA_MACOSX)
    if(m_computeMethod == e_computeMethodMetal)
    {
        if(idx >= 0 && idx < m_filtersMetal.size())
        {
            type = m_filtersMetal.at(idx).first;
        }
    }
    else
#endif
#if defined(OMEGA_VULKAN)
    if(m_computeMethod == e_computeMethodVulkan)
    {
        if(idx >= 0 && idx < m_filtersVulkan.size())
        {
            type = m_filtersVulkan.at(idx).first;
        }
    }
    else
#endif
    {
        if(idx >= 0 && idx < m_filters.size())
        {
            type = m_filters.at(idx).first;
        }
    }
    return type;
}

//-------------------------------------------------------------------------------------------

int PCMToDSD::noInputSamples() const
{
    int num = -1;
    FIRFilterType type;
    
    type = filterTypeAtIndex(0);
    if(type != e_NoFilter)
    {
        int idx = filterIndexOfType(type);
        if(idx >= 0)
        {
            num = c_filterDescriptions[idx].blockSize >> 1;
        }
    }
    return num;
}

//-------------------------------------------------------------------------------------------

int PCMToDSD::noOutputSamples() const
{
    int num = -1;

    FIRFilterType type;
    
    type = filterTypeAtIndex(noFilters() - 1);
    if(type != e_NoFilter)
    {
        int idx = filterIndexOfType(type);
        if(idx >= 0)
        {
            num = c_filterDescriptions[idx].blockSize;
        }
    }
    return num;
}

//-------------------------------------------------------------------------------------------

int PCMToDSD::noOutputBytes() const
{
    return noOutputSamples() >> 3;
}

//-------------------------------------------------------------------------------------------

int PCMToDSD::inputFrequency() const
{
    return m_inputFrequency;
}

//-------------------------------------------------------------------------------------------

int PCMToDSD::outputFrequency() const
{
    return baseFrequency(m_inputFrequency) * m_dsdTimes;
}

//-------------------------------------------------------------------------------------------

int PCMToDSD::upscaleFactor() const
{
    int steps = noSteps(m_inputFrequency, m_dsdTimes);
    return (steps > 0) ? (1 << steps) : 1;
}

//-------------------------------------------------------------------------------------------
#if defined(OMEGA_WIN32)
//-------------------------------------------------------------------------------------------

DWORD WINAPI PCMToDSD::filterBankThread(LPVOID arg)
{
    PCMToDSD *pInstance = reinterpret_cast<PCMToDSD *>(arg);
    pInstance->filterBankMain();
    return 0;
}

DWORD WINAPI PCMToDSD::deltaSigmaThread(LPVOID arg)
{
    PCMToDSD *pInstance = reinterpret_cast<PCMToDSD *>(arg);
    pInstance->deltaSigmaMain();
    return 0;
}

//-------------------------------------------------------------------------------------------
#else
//-------------------------------------------------------------------------------------------

void *PCMToDSD::filterBankThread(void *arg)
{
    PCMToDSD *pInstance = reinterpret_cast<PCMToDSD *>(arg);
    pInstance->filterBankMain();
    return 0;
}

void *PCMToDSD::deltaSigmaThread(void *arg)
{
    PCMToDSD *pInstance = reinterpret_cast<PCMToDSD *>(arg);
    pInstance->deltaSigmaMain();
    return 0;
}

//-------------------------------------------------------------------------------------------
#endif
//-------------------------------------------------------------------------------------------

int PCMToDSD::available() const
{
    m_mutex.lock();
    int avail = m_available;
    if(avail < 0)
    {
        avail = 0;
    }
    if(m_outputBuffer != NULL)
    {
        avail += m_outputQueue->arraySize() - m_outputBufferAmount;
    }
    m_mutex.unlock();
    return avail;
}

//-------------------------------------------------------------------------------------------

int PCMToDSD::numberOfDSDBytesInAPCMSample() const
{
    int num;

    if(m_dataType == e_SampleDSD8LSB || m_dataType == e_SampleDSD8MSB)
    {
        num = sizeof(sample_t);
    }
    else
    {
        num = 2;
    }
    return num;
}

//-------------------------------------------------------------------------------------------

int PCMToDSD::availablePCMSamples() const
{
    return available() / numberOfDSDBytesInAPCMSample();
}

//-------------------------------------------------------------------------------------------

CodecDataType PCMToDSD::dataType() const
{
    return m_dataType;
}

//-------------------------------------------------------------------------------------------

int PCMToDSD::push(const sample_t *in, int noSamples)
{
    if(in == NULL || noSamples <= 0)
        return 0;

    if(m_inputBuffer == NULL)
    {
        m_inputBuffer = m_inputQueue->get();
        m_inputBufferAmount = 0;
    }

    int pos = 0;
    while(pos < noSamples * m_noChannels)
    {
        m_inputBuffer[m_inputBufferAmount] = in[pos + m_channelIndex];
        m_inputBufferAmount++;
        pos += m_noChannels;

        if(m_inputBufferAmount >= m_noInputSamples)
        {
            m_inputQueue->push(m_inputBuffer);
            m_inputBuffer = m_inputQueue->get();
            m_inputBufferAmount = 0;
            m_mutex.lock();
            m_available += m_outputQueue->arraySize();
            m_mutex.unlock();
        }
    }
    return (pos / m_noChannels);
}

//-------------------------------------------------------------------------------------------

int PCMToDSD::pull(uint8_t *out, int noBytes)
{
    if(out == NULL || noBytes <= 0)
        return 0;
    
    int pos = 0;
    while(available() > 0 && pos < noBytes)
    {
        if(m_outputBuffer == NULL)
        {
            m_outputBuffer = m_outputQueue->pull();
            m_outputBufferAmount = 0;
            m_mutex.lock();
            m_available -= m_outputQueue->arraySize();
            m_mutex.unlock();
        }

        int amountI = m_outputQueue->arraySize() - m_outputBufferAmount;
        int amountO = noBytes - pos;
        int amount = (amountI < amountO) ? amountI : amountO;
        memcpy(&out[pos], &m_outputBuffer[m_outputBufferAmount], amount * sizeof(uint8_t));
        m_outputBufferAmount += amount;
        pos += amount;

        if(m_outputBufferAmount >=  m_outputQueue->arraySize())
        {
            m_outputQueue->free(m_outputBuffer);
            m_outputBuffer = NULL;
        }
    }
    return pos;
}

//-------------------------------------------------------------------------------------------

void PCMToDSD::filterBankMain()
{
    double *in, *out;

    while(m_isRunning)
    {
        in = m_inputQueue->pull(50);
        if(in != NULL)
        {
            out = m_dsmQueue->get();

#if defined(OMEGA_CUDA)
            if(m_computeMethod == e_computeMethodCUDA)
            {
                // The call must not be made inside Q_ASSERT, which compiles to nothing in release.
                bool res = processFilterBankCUDA(in, out);
                Q_ASSERT(res);
                if(!res)
                {
                    memset(out, 0, sizeof(double) * noOutputSamples());
                }
            }
            else
#endif
            {
                processFilterBankCPU(in, out);
            }

            m_dsmQueue->push(out);
            m_inputQueue->free(in);
        }
    }
}

//-------------------------------------------------------------------------------------------

void PCMToDSD::deltaSigmaMain()
{
    uint8_t *out;
    double *in;

    while(m_isRunning)
    {
        in = m_dsmQueue->pull(50);
        if(in != NULL)
        {
            out = m_outputQueue->get();
            m_modulator.process(in, out, noOutputSamples());
            m_outputQueue->push(out);
            m_dsmQueue->free(in);
        }
    }
}

//-------------------------------------------------------------------------------------------

bool PCMToDSD::startThreads()
{
    bool res = false;

    stopThreads();

    m_isRunning = true;
#if defined(OMEGA_WIN32)
    DWORD ids[2];
    m_hThreads[0] = CreateThread(0, 0, PCMToDSD::filterBankThread, reinterpret_cast<LPVOID>(this), 0, &ids[0]);
    if(m_hThreads[0] != NULL)
    {
        m_hThreads[1] = CreateThread(0, 0, PCMToDSD::deltaSigmaThread, reinterpret_cast<LPVOID>(this), 0, &ids[1]);
        if(m_hThreads[1] != NULL)
        {
            res = true;
        }
    }
#else
    if(!pthread_create(&m_threadIDs[0], 0, PCMToDSD::filterBankThread, this))
    {
        if(!pthread_create(&m_threadIDs[1], 0, PCMToDSD::deltaSigmaThread, this))
        {
            res = true;
        }
    }
#endif
    return res;
}

//-------------------------------------------------------------------------------------------

void PCMToDSD::stopThreads()
{
    m_isRunning = false;
#if defined(OMEGA_WIN32)
    for(int idx = 0; idx < 2; idx++)
    {
        if(m_hThreads[idx] != NULL)
        {
            WaitForSingleObject(m_hThreads[idx], INFINITE);
            CloseHandle(m_hThreads[idx]);
            m_hThreads[idx] = NULL;
        }
    }
#else
    for(int idx = 0; idx < 2; idx++)
    {
        if(m_threadIDs[idx] != 0)
        {
            pthread_join(m_threadIDs[idx], NULL);
            m_threadIDs[idx] = 0;
        }
    }
#endif
}

//-------------------------------------------------------------------------------------------

bool PCMToDSD::initInterleavedBase(int inputFrequency, int dsdTimes, CodecDataType dataType, int channelIndex, int noChannels)
{
    if(dataType == e_SampleFloat || dataType == e_SampleInt16)
        return false;
    
    m_noBlocks = QThreadPool::globalInstance()->maxThreadCount() / noChannels;

    bool isLSB = (dataType == e_SampleDSD8LSB) ? true : false;
    if(!init(inputFrequency, dsdTimes, isLSB))
        return false;
    
    m_dataType = dataType;
    m_available = 0;
    m_noChannels = noChannels;
    m_channelIndex = channelIndex;
    m_noInputSamples = noInputSamples();
    m_inputBufferAmount = 0;
    m_inputBuffer = NULL;
    m_outputBufferAmount = 0;
    m_outputBuffer = NULL;

    QSharedPointer<FixedDataQueue<double> > inputQueue(new FixedDataQueue<double>(m_noInputSamples));
    m_inputQueue = inputQueue;
    QSharedPointer<FixedDataQueue<double> > dcmQueue(new FixedDataQueue<double>(noOutputSamples()));
    m_dsmQueue = dcmQueue;
    QSharedPointer<FixedDataQueue<uint8_t> > outputQueue(new FixedDataQueue<uint8_t>(noOutputBytes()));
    m_outputQueue = outputQueue;

    return true;
}

//-------------------------------------------------------------------------------------------

bool PCMToDSD::initInterleaved(int inputFrequency, int dsdTimes, CodecDataType dataType, int channelIndex, int noChannels)
{
    if(!PCMToDSD::initInterleavedBase(inputFrequency, dsdTimes, dataType, channelIndex, noChannels))
        return false;

    if(!startThreads())
        return false;

    return true;
}

//-------------------------------------------------------------------------------------------

int PCMToDSD::pullInterleaved(sample_t *out, int noPCMSamples)
{
    if(out == NULL || noPCMSamples <= 0)
        return 0;

    int pos = 0;
    while(availablePCMSamples() > 0 && pos < noPCMSamples)
    {
        if(m_outputBuffer == NULL)
        {
            m_outputBuffer = m_outputQueue->pull();
            m_outputBufferAmount = 0;
            m_mutex.lock();
            m_available -= m_outputQueue->arraySize();
            m_mutex.unlock();
        }

        if(m_dataType == e_SampleDSD8LSB || m_dataType == e_SampleDSD8MSB)
        {
            uint8_t *o = reinterpret_cast<uint8_t *>(&out[pos * m_noChannels]);
			o += sizeof(sample_t) * m_channelIndex;
            while(pos < noPCMSamples && m_outputBufferAmount < m_outputQueue->arraySize())
            {
                for(int idx = 0; idx < sizeof(sample_t); idx++)
                {
                    o[idx] = m_outputBuffer[m_outputBufferAmount];                    
                    m_outputBufferAmount++;
                }
                pos++;
                o += sizeof(sample_t) * m_noChannels;
            }
        }
        else
        {
            uint32_t *oInt = reinterpret_cast<uint32_t *>(out);
            uint32_t *o = reinterpret_cast<uint32_t *>(&oInt[pos * m_noChannels]);
            while(pos < noPCMSamples && m_outputBufferAmount < m_outputQueue->arraySize())
            {
                uint32_t s = (m_markerInc & 0x01) ? 0xfffa0000 : 0x00050000;
                uint8_t a0 = m_outputBuffer[m_outputBufferAmount + 0];
                uint8_t a1 = m_outputBuffer[m_outputBufferAmount + 1];
                s |= ((static_cast<uint32_t>(a0) << 8) & 0x0000ff00) | (static_cast<uint32_t>(a1) & 0x000000ff);
                if(m_dataType == e_SampleInt32)
                {
                    s <<= 8;
                }
                o[m_channelIndex] = s;
                o += m_noChannels;
                m_outputBufferAmount += 2;
                m_markerInc++;
                pos++;
            }
        }

        if(m_outputBufferAmount >=  m_outputQueue->arraySize())
        {
            m_outputQueue->free(m_outputBuffer);
            m_outputBuffer = NULL;
        }
    }
    return pos;
}

//-------------------------------------------------------------------------------------------

void PCMToDSD::finalise()
{}

//-------------------------------------------------------------------------------------------

int PCMToDSD::filterBlockSize(FIRFilterType type) const
{
    return c_filterDescriptions[filterIndexOfType(type)].blockSize;
}

//-------------------------------------------------------------------------------------------
} // namespace engine
} // namespace omega
//-------------------------------------------------------------------------------------------

