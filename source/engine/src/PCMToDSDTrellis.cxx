#include "engine/inc/PCMToDSDTrellis.h"

#include <algorithm>

//-------------------------------------------------------------------------------------------
namespace omega
{
namespace engine
{
//-------------------------------------------------------------------------------------------

PCMToDSDTrellis::PCMToDSDTrellis() : PCMToDSD(),
    m_outSamplesPerBlock(c_defaultOutSamplesPerBlock),
    m_mutex(),
    m_isFinalise(false),
    m_order(9),
    m_is32Lane(true),
#if defined(OMEGA_CUDA)
    m_sSArrayDevice(nullptr),
    m_sdmTrellisGPU(nullptr),
    m_startTrellisCUDA(),
    m_sdmTOutputGPU(nullptr),
    m_outputGPU(nullptr),
    m_inStageDevice(nullptr),
#endif
#if defined(OMEGA_MACOSX)
    m_sSArrayMetal(nullptr),
    m_sdmTrellisMetal(nullptr),
    m_sdmTOutputMetal(nullptr),
    m_startTrellisMetal(),
    m_inStageMetal(),
#endif
#if defined(OMEGA_VULKAN)
    m_sSArrayVulkan(nullptr),
    m_sdmTrellisVulkan(nullptr),
    m_sdmTOutputVulkan(nullptr),
    m_startTrellisVulkan(),
    m_inStageVulkan(),
#endif
    m_sSArrayHost(nullptr),
    m_sdmTrellisBlock(),
    m_outputCPU(nullptr),
    m_isPassFailed(false),
    m_recentInputs(),
    m_noRecentInputs(0)
{
    // The base class takes CUDA or the CPU.
    for(ComputeMethod method : { e_computeMethodMetal, e_computeMethodVulkan })
    {
        if(m_computeMethod == e_computeMethodCPU && isComputeMethodAvailable(method))
        {
            m_computeMethod = method;
        }
    }
}

//-------------------------------------------------------------------------------------------

PCMToDSDTrellis::PCMToDSDTrellis(PCMToDSD::ComputeMethod computeMethod) : PCMToDSD(computeMethod),
    m_outSamplesPerBlock(c_defaultOutSamplesPerBlock),
    m_mutex(),
    m_isFinalise(false),
    m_order(c_defaultTrellisOrder),
    m_is32Lane(true),
#if defined(OMEGA_CUDA)
    m_sSArrayDevice(nullptr),
    m_sdmTrellisGPU(nullptr),
    m_startTrellisCUDA(),
    m_sdmTOutputGPU(nullptr),
    m_outputGPU(nullptr),
    m_inStageDevice(nullptr),
#endif
#if defined(OMEGA_MACOSX)
    m_sSArrayMetal(nullptr),
    m_sdmTrellisMetal(nullptr),
    m_sdmTOutputMetal(nullptr),
    m_startTrellisMetal(),
    m_inStageMetal(),
#endif
#if defined(OMEGA_VULKAN)
    m_sSArrayVulkan(nullptr),
    m_sdmTrellisVulkan(nullptr),
    m_sdmTOutputVulkan(nullptr),
    m_startTrellisVulkan(),
    m_inStageVulkan(),
#endif
    m_sSArrayHost(nullptr),
    m_sdmTrellisBlock(),
    m_outputCPU(nullptr),
    m_isPassFailed(false),
    m_recentInputs(),
    m_noRecentInputs(0)
{
    // The base class does not know Metal and Vulkan and has chosen the CPU.
    if((computeMethod == e_computeMethodMetal || computeMethod == e_computeMethodVulkan) && isComputeMethodAvailable(computeMethod))
    {
        m_computeMethod = computeMethod;
    }
}

//-------------------------------------------------------------------------------------------

PCMToDSDTrellis::~PCMToDSDTrellis()
{
    PCMToDSDTrellis::done();
}

//-------------------------------------------------------------------------------------------

bool PCMToDSDTrellis::isComputeMethodAvailable(ComputeMethod method)
{
    if(method == e_computeMethodMetal)
    {
#if defined(OMEGA_MACOSX)
        return isSDMTrellisMetalAvailable() && FIRConvAddOverlapMetal_IsAvailable();
#else
        return false;
#endif
    }
    if(method == e_computeMethodVulkan)
    {
#if defined(OMEGA_VULKAN)
        return isSDMTrellisVulkanAvailable() && FIRConvAddOverlapVulkan_IsAvailable();
#else
        return false;
#endif
    }
    return PCMToDSD::isComputeMethodAvailable(method);
}

//-------------------------------------------------------------------------------------------

PCMToDSD::ComputeMethod PCMToDSDTrellis::computeMethod() const
{
    return m_computeMethod;
}

//-------------------------------------------------------------------------------------------

int PCMToDSDTrellis::inputRequired() const
{
    // Sized by the filter bank's upscale factor, not the DSD rate: above the base rate
    // the two differ (a 192 kHz source at DSD64 upscales 16 times), and sizing by the
    // DSD rate would count more trellis blocks per input block than the bank produces.
    int iSPerBlock = m_outSamplesPerBlock / upscaleFactor();
    int req = iSPerBlock * m_noBlocks;
    return req;
}

//-------------------------------------------------------------------------------------------

int PCMToDSDTrellis::blocksPerInput() const
{
    return (m_inputQueue->arraySize() * upscaleFactor()) / m_outSamplesPerBlock;
}

//-------------------------------------------------------------------------------------------
#if defined(OMEGA_CUDA)
//-------------------------------------------------------------------------------------------

// Defined in SDMTrellisCUDA.cu but not declared in its header. The output allocator of
// initSDMCUDA needs its exact value for the memory guard below.
int sdmTrellisCUDABlockOuputSize(SDMTrellisBlockDataCUDA *pBTrellis);

//-------------------------------------------------------------------------------------------

bool PCMToDSDTrellis::initSDMCUDA()
{
    SDMTrellisBlockDataCUDA trellisCPU;
    bool res = false;

    freeSDMCUDA();

    if(cudaMalloc(&m_sSArrayDevice, m_noBlocks * m_outSamplesPerBlock * sizeof(float)) == cudaSuccess)
    {
        if(initSDMTrellisBlockCUDA(m_dsdTimes, m_order, false, &trellisCPU, baseFrequency(m_inputFrequency)))
        {
            trellisCPU.prefBlockSamples = m_outSamplesPerBlock;
            sdmTrellisCUDACalcBlockSize(&trellisCPU, m_outSamplesPerBlock * m_noBlocks);
            m_sdmTrellisGPU = engine::allocateSDMTrellisCUDABlockData();
            if(m_sdmTrellisGPU != nullptr)
            {
                copySDMTrellisCUDABlockData(&trellisCPU, m_sdmTrellisGPU);
                m_startTrellisCUDA = trellisCPU.trellis;
                res = true;
            }
        }
        if(res)
        {
            res = false;
            // allocateSDMTrellisCUDABlockOuput asks the device for c_SDMTrellisMaxNoBlocks
            // buffers of sdmTrellisCUDABlockOuputSize bytes each. When one cudaMalloc fails
            // it stops and returns NULL without freeing the buffers it already got: the host
            // struct holding their pointers is never copied to the device, so the free path
            // cannot see them and they leak (a fault in SDMTrellisCUDA.cu, which is not a
            // file of this task). Check that the whole amount fits first, so the call is made
            // only when it cannot fail part way: a failing init then leaves nothing behind.
            size_t freeBytes = 0, totalBytes = 0;
            cudaMemGetInfo(&freeBytes, &totalBytes);
            const int outSize = sdmTrellisCUDABlockOuputSize(&trellisCPU);
            const size_t outBytes = (outSize > 0)
                ? sizeof(SDMTrellisBlockOutputCUDA)
                    + static_cast<size_t>(c_SDMTrellisMaxNoBlocks) * static_cast<size_t>(outSize)
                : 0;
            if(outBytes <= freeBytes)
            {
                m_sdmTOutputGPU = allocateSDMTrellisCUDABlockOuput(&trellisCPU, true);
                if(m_sdmTOutputGPU != nullptr)
                {
                    if(cudaMalloc(&m_outputGPU, (m_noBlocks * m_outSamplesPerBlock) / 8) == cudaSuccess)
                    {
                        res = true;
                    }
                }
            }
        }
    }
    return res;
}

//-------------------------------------------------------------------------------------------

void PCMToDSDTrellis::freeSDMCUDA()
{
    if(m_inStageDevice != nullptr)
    {
        cudaFree(m_inStageDevice);
        m_inStageDevice = nullptr;
    }
    if(m_sSArrayDevice != nullptr)
    {
        cudaFree(m_sSArrayDevice);
        m_sSArrayDevice = nullptr;
    }
    if(m_sdmTrellisGPU != nullptr)
    {
        freeSDMTrellisCUDABlockData(m_sdmTrellisGPU);
        m_sdmTrellisGPU = nullptr;
    }
    if(m_sdmTOutputGPU != nullptr)
    {
        freeSDMTrellisCUDABlockOutput(m_sdmTOutputGPU);
        m_sdmTOutputGPU = nullptr;
    }
    if(m_outputGPU != nullptr)
    {
        cudaFree(m_outputGPU);
        m_outputGPU = nullptr;
    }
}

//-------------------------------------------------------------------------------------------

bool PCMToDSDTrellis::upscaleCUDA(const std::vector<double *>& inputs)
{
    const int inSize = m_inputQueue->arraySize();
    const int batch = filterBatchCUDA();
    const int samplesPerInput = m_outSamplesPerBlock * blocksPerInput();
    const int noInputs = static_cast<int>(inputs.size());

    // The input blocks of this launch go through the filter bank together, in runs of up
    // to the filter batch: a run is staged contiguously in device memory, upscaled by the
    // whole bank with one pass per filter, and converted to single precision into its
    // place in the trellis input array.
    for(int idx = 0; idx < noInputs; idx += batch)
    {
        const int count = (std::min)(batch, noInputs - idx);
        for(int i = 0; i < count; i++)
        {
            cudaError_t err = cudaMemcpy(&m_inStageDevice[static_cast<size_t>(i) * inSize], inputs[idx + i], inSize * sizeof(double), cudaMemcpyHostToDevice);
            if(err != cudaSuccess)
            {
                fprintf(stderr, "PCMToDSDTrellis: input staging failed (%s)\n", cudaGetErrorString(err));
                return false;
            }
        }
        const double *X = processFilterBankBatchOnDeviceCUDA(m_inStageDevice, count);
        if(X == nullptr)
            return false;
        convertCUDADoubleToFloatNoSync(X, &m_sSArrayDevice[static_cast<size_t>(samplesPerInput) * idx], samplesPerInput * count);
    }
    return true;
}

//-------------------------------------------------------------------------------------------

bool PCMToDSDTrellis::runTrellisCUDA(int noBlocks)
{
    return runSDMTrellis_V2(m_sdmTrellisGPU, m_sSArrayDevice, m_sdmTOutputGPU, noBlocks, m_is32Lane);
}

//-------------------------------------------------------------------------------------------

bool PCMToDSDTrellis::findSplicesCUDA(int noBlocks)
{
    return sdmTrellisCUDAFindSplices(m_sdmTrellisGPU, m_sdmTOutputGPU, noBlocks);
}

//-------------------------------------------------------------------------------------------

bool PCMToDSDTrellis::packCUDA(int noBytes, std::vector<uint8_t *>& outputs)
{
    std::vector<uint8_t> outputCPUA((static_cast<size_t>(m_noBlocks) * m_outSamplesPerBlock) / 8);
    std::vector<uint8_t> outputCPUB((static_cast<size_t>(m_noBlocks) * m_outSamplesPerBlock) / 8);
    sdmTrellisCUDAPack(m_sdmTrellisGPU, m_sdmTOutputGPU, outputCPUA.data(), noBytes, isLSB());
    return sdmTrellisCUDAPackByBlock(m_sdmTrellisGPU, m_sdmTOutputGPU, m_outputGPU, noBytes, isLSB(), outputs,
        m_outputQueue->arraySize(), outputCPUB.data());
}

//-------------------------------------------------------------------------------------------

bool PCMToDSDTrellis::processSDMTrellisCUDA(std::vector<uint8_t *>& oPtrVector, int& noInputs, const char *&stage)
{
    const int req = inputRequired();
    const int bpi = blocksPerInput();
    std::vector<double *> inputs;
    int pos = 0;
    int nBlocks = 0;

    while(m_inputQueue->lengthOfQueue() > 0 && pos < req && nBlocks < m_noBlocks)
    {
        inputs.push_back(pullInput());
        pos += m_inputQueue->arraySize();
        nBlocks += bpi;
    }
    noInputs = static_cast<int>(inputs.size());

    stage = "the filter bank";
    const bool res = upscaleCUDA(inputs);
    for(size_t idx = 0; idx < inputs.size(); idx++)
    {
        m_inputQueue->free(inputs[idx]);
    }
    if(!res)
        return false;

    stage = "making room for the output";
    int outNoSamples = nBlocks * m_outSamplesPerBlock;
    nBlocks = sdmTrellisCUDACalcBlockSize(m_sdmTrellisGPU, outNoSamples);
    if(nBlocks < 0 || !reallocIfRequiredSDMTrellisCUDABlockOuput(m_sdmTrellisGPU, m_sdmTOutputGPU))
        return false;

    // A run that failed leaves its input and the state of the trellis as they were.
    stage = "the trellis";
    if(!runTrellisCUDA(nBlocks) && !runTrellisCUDA(nBlocks))
        return false;

    stage = "the splice search";
    if(!findSplicesCUDA(nBlocks))
        return false;

    stage = "packing";
    for(int idx = 0; idx < noInputs; idx++)
    {
        oPtrVector.push_back(m_outputQueue->get());
    }
    return packCUDA(outNoSamples / 8, oPtrVector);
}

//-------------------------------------------------------------------------------------------
#endif
//-------------------------------------------------------------------------------------------

bool PCMToDSDTrellis::initSDMCPU()
{
    bool res = false;
    // For the filter that chooses the joins.
    m_sdmTrellisBlock.setBaseFrequency(baseFrequency(m_inputFrequency));
    if(m_sdmTrellisBlock.init(m_dsdTimes, m_order, 31, m_noBlocks))
    {
        // A pass takes whole input blocks until it has at least m_noBlocks trellis blocks, so
        // it can end up with more of them when that is not a multiple of blocksPerInput():
        // 12 instead of 10 at DSD512, where an input block makes 4.
        const int bpi = (std::max)(blocksPerInput(), 1);
        const int maxBlocks = ((m_noBlocks + bpi - 1) / bpi) * bpi;
        const int noOutSamples = maxBlocks * m_outSamplesPerBlock;
        m_outputCPU = new uint8_t [noOutSamples >> 3];
        if(m_outputCPU != nullptr)
        {
            res = true;
        }
    }
    return res;
}

//-------------------------------------------------------------------------------------------

void PCMToDSDTrellis::freeSDMCPU()
{
    if(m_outputCPU != nullptr)
    {
        delete [] m_outputCPU;
        m_outputCPU = nullptr;
    }
}

//-------------------------------------------------------------------------------------------

double *PCMToDSDTrellis::pullInput()
{
    double *in = m_inputQueue->pull();
    if(!m_recentInputs.empty())
    {
        std::vector<double>& recent = m_recentInputs[m_noRecentInputs % m_recentInputs.size()];
        recent.assign(in, in + m_inputQueue->arraySize());
        m_noRecentInputs++;
    }
    return in;
}

//-------------------------------------------------------------------------------------------

bool PCMToDSDTrellis::upscaleCPU(const std::vector<double *>& inputs)
{
    const int noInputs = static_cast<int>(inputs.size());
    std::vector<int> indices;

    for(int idx = 0; idx < noInputs; idx++)
    {
        indices.push_back(idx);
    }
    for(int stage = 0; stage < m_filters.size(); stage++)
    {
        QSharedPointer<FIRConvolutionAddOverlapSIMDOctaveUpscale> pFilter = m_filters[stage].second;
        std::vector<double *> fInputs;

        for(int idx = 0; idx < noInputs; idx++)
        {
            double *in;
            if(stage == 0)
            {
                in = inputs[idx];
            }
            else
            {
                FIRFilterType type = m_filters.at(stage - 1).first;
                int blockSize = filterBlockSize(type);
                double *fBuffer = m_buffers.at(stage - 1).get();
                in = &fBuffer[idx * blockSize];
            }
            fInputs.push_back(in);
        }

        QtConcurrent::blockingMap(indices, [&](int& blockIdx) {
            pFilter->transformBlock(blockIdx, fInputs[blockIdx]);
        });

        pFilter->overlapAdd(m_buffers.at(stage).get(), noInputs);
    }
    return !m_filters.isEmpty();
}

//-------------------------------------------------------------------------------------------

bool PCMToDSDTrellis::runTrellisCPU(int noSamples)
{
    return m_sdmTrellisBlock.process(m_buffers.last().get(), noSamples, m_outputCPU, noSamples >> 3, isLSB()) == (noSamples >> 3);
}

//-------------------------------------------------------------------------------------------

bool PCMToDSDTrellis::processSDMTrellisCPU(std::vector<uint8_t *>& oPtrVector, int& noInputs, const char *&stage)
{
    std::vector<double *> inputs;

    int req = inputRequired();
    int pos = 0;
    int nBlocks = 0;

    // Two kinds of block: each input array (m_noInputSamples samples) is ONE filter bank
    // block, whose last stage output holds blocksPerInput() trellis blocks. noInputs
    // counts filter bank blocks, nBlocks counts trellis blocks. The same as the CUDA path.
    while(m_inputQueue->lengthOfQueue() > 0 && pos < req && nBlocks < m_noBlocks)
    {
        inputs.push_back(pullInput());
        pos += m_inputQueue->arraySize();
        nBlocks += blocksPerInput();
    }
    noInputs = static_cast<int>(inputs.size());

    stage = "the filter bank";
    const bool res = upscaleCPU(inputs);
    for(int idx = 0; idx < inputs.size(); idx++)
    {
        m_inputQueue->free(inputs[idx]);
    }
    if(!res)
        return false;

    stage = "the trellis";
    if(!runTrellisCPU(nBlocks * m_outSamplesPerBlock))
        return false;

    for(int idx = 0; idx < noInputs; idx++)
    {
        uint8_t *oBuffer = m_outputQueue->get();
        memcpy(oBuffer, &m_outputCPU[idx * m_outputQueue->arraySize()], m_outputQueue->arraySize());
        oPtrVector.push_back(oBuffer);
    }
    return true;
}

#if defined(OMEGA_MACOSX)
//-------------------------------------------------------------------------------------------

bool PCMToDSDTrellis::initSDMMetal()
{
    bool res = false;

    freeSDMMetal();

    m_sdmTrellisMetal = allocateSDMTrellisMetalBlockData();
    if(m_sdmTrellisMetal != nullptr && initSDMTrellisBlockMetal(m_dsdTimes, m_order, false, m_sdmTrellisMetal, baseFrequency(m_inputFrequency)))
    {
        const int noOutSamples = m_noBlocks * m_outSamplesPerBlock;
        m_sdmTrellisMetal->prefBlockSamples = m_outSamplesPerBlock;
        m_startTrellisMetal = m_sdmTrellisMetal->trellis;
        if(sdmTrellisMetalCalcBlockSize(m_sdmTrellisMetal, noOutSamples) == m_noBlocks)
        {
            m_sSArrayMetal = allocateSDMTrellisMetalInput(noOutSamples);
            m_sdmTOutputMetal = allocateSDMTrellisMetalBlockOutput(m_sdmTrellisMetal);
            m_inStageMetal.resize(static_cast<size_t>(m_filterBatchMetal) * m_inputQueue->arraySize());
            res = (m_sSArrayMetal != nullptr && m_sdmTOutputMetal != nullptr);
        }
    }
    return res;
}

//-------------------------------------------------------------------------------------------

void PCMToDSDTrellis::freeSDMMetal()
{
    freeSDMTrellisMetalInput(m_sSArrayMetal);
    m_sSArrayMetal = nullptr;
    freeSDMTrellisMetalBlockOutput(m_sdmTOutputMetal);
    m_sdmTOutputMetal = nullptr;
    freeSDMTrellisMetalBlockData(m_sdmTrellisMetal);
    m_sdmTrellisMetal = nullptr;
    m_inStageMetal.clear();
}

//-------------------------------------------------------------------------------------------
// The input blocks through the filter bank, in batches, into the input of the trellis.
//-------------------------------------------------------------------------------------------

bool PCMToDSDTrellis::upscaleMetal(const std::vector<double *>& inputs)
{
    const size_t inSize = m_inputQueue->arraySize();
    const size_t outSize = static_cast<size_t>(m_outSamplesPerBlock) * blocksPerInput();
    const int noInputs = static_cast<int>(inputs.size());

    // The GPU runs what it is given in order, so only the end of the last batch is waited for.
    for(int idx = 0; idx < noInputs; idx += m_filterBatchMetal)
    {
        if(!m_isRunning)
        {
            sdmTrellisMetalWaitForInput(m_sSArrayMetal);
            return false;
        }
        const int count = (std::min)(m_filterBatchMetal, noInputs - idx);
        for(int i = 0; i < count; i++)
        {
            const double *in = inputs[idx + i];
            float *stage = &m_inStageMetal[i * inSize];
            for(size_t n = 0; n < inSize; n++)
            {
                stage[n] = static_cast<float>(in[n]);
            }
        }
        const FIRConvMetalBuffer *X = processFilterBankBatchMetal(m_inStageMetal.data(), count);
        if(X == nullptr || !sdmTrellisMetalCopyFIRToInput(m_sSArrayMetal, X, idx * outSize, count * outSize))
        {
            sdmTrellisMetalWaitForInput(m_sSArrayMetal);
            return false;
        }
    }
    return sdmTrellisMetalWaitForInput(m_sSArrayMetal);
}

//-------------------------------------------------------------------------------------------

bool PCMToDSDTrellis::runTrellisMetal(int noBlocks)
{
    return runSDMTrellisMetal(m_sdmTrellisMetal, m_sSArrayMetal, m_sdmTOutputMetal, noBlocks,
        m_is32Lane ? e_sdmMetalPathsLow : e_sdmMetalPathsHigh, &m_isRunning);
}

//-------------------------------------------------------------------------------------------

bool PCMToDSDTrellis::findSplicesMetal(int noBlocks)
{
    return sdmTrellisMetalFindSplices(m_sdmTrellisMetal, m_sdmTOutputMetal, noBlocks);
}

//-------------------------------------------------------------------------------------------

bool PCMToDSDTrellis::packMetal(int noBytes, const std::vector<uint8_t *>& outputs)
{
    return sdmTrellisMetalPackByBlock(m_sdmTrellisMetal, m_sdmTOutputMetal, noBytes, isLSB(), outputs, m_outputQueue->arraySize(), nullptr);
}

//-------------------------------------------------------------------------------------------
// A pass, as on CUDA: input blocks -> filter bank -> trellis -> splices -> packed output blocks.
// Once m_isRunning is false it ends early, which is no failure.
//-------------------------------------------------------------------------------------------

bool PCMToDSDTrellis::processSDMTrellisMetal(std::vector<uint8_t *>& oPtrVector, int& noInputs, const char *&stage)
{
    const int bpi = blocksPerInput();
    std::vector<double *> inputs;
    int nBlocks = 0;

    while(m_inputQueue->lengthOfQueue() > 0 && nBlocks < m_noBlocks)
    {
        inputs.push_back(pullInput());
        nBlocks += bpi;
    }
    noInputs = static_cast<int>(inputs.size());

    stage = "the filter bank";
    const bool res = upscaleMetal(inputs);
    for(size_t idx = 0; idx < inputs.size(); idx++)
    {
        m_inputQueue->free(inputs[idx]);
    }
    if(!res || !m_isRunning)
        return false;

    stage = "making room for the output";
    const int outNoSamples = nBlocks * m_outSamplesPerBlock;
    nBlocks = sdmTrellisMetalCalcBlockSize(m_sdmTrellisMetal, outNoSamples);
    if(nBlocks < 0 || !reallocIfRequiredSDMTrellisMetalBlockOutput(m_sdmTrellisMetal, m_sdmTOutputMetal))
        return false;

    // A run that failed leaves its input and the state of the trellis as they were.
    stage = "the trellis";
    if(!runTrellisMetal(nBlocks) && (!m_isRunning || !runTrellisMetal(nBlocks)))
        return false;
    if(!m_isRunning)
        return false;

    stage = "the splice search";
    if(!findSplicesMetal(nBlocks) || !m_isRunning)
        return false;

    stage = "packing";
    for(int idx = 0; idx < noInputs; idx++)
    {
        oPtrVector.push_back(m_outputQueue->get());
    }
    return packMetal(outNoSamples / 8, oPtrVector);
}

//-------------------------------------------------------------------------------------------
#endif
#if defined(OMEGA_VULKAN)
//-------------------------------------------------------------------------------------------

bool PCMToDSDTrellis::initSDMVulkan()
{
    bool res = false;

    freeSDMVulkan();

    m_sdmTrellisVulkan = allocateSDMTrellisVulkanBlockData();
    if(m_sdmTrellisVulkan != nullptr && initSDMTrellisBlockVulkan(m_dsdTimes, m_order, false, m_sdmTrellisVulkan, baseFrequency(m_inputFrequency)))
    {
        const int noOutSamples = m_noBlocks * m_outSamplesPerBlock;
        m_sdmTrellisVulkan->prefBlockSamples = m_outSamplesPerBlock;
        m_startTrellisVulkan = m_sdmTrellisVulkan->trellis;
        if(sdmTrellisVulkanCalcBlockSize(m_sdmTrellisVulkan, noOutSamples) == m_noBlocks)
        {
            m_sSArrayVulkan = allocateSDMTrellisVulkanInput(noOutSamples);
            m_sdmTOutputVulkan = allocateSDMTrellisVulkanBlockOutput(m_sdmTrellisVulkan);
            m_inStageVulkan.resize(static_cast<size_t>(m_filterBatchVulkan) * m_inputQueue->arraySize());
            res = (m_sSArrayVulkan != nullptr && m_sdmTOutputVulkan != nullptr);
        }
    }
    return res;
}

//-------------------------------------------------------------------------------------------

void PCMToDSDTrellis::freeSDMVulkan()
{
    freeSDMTrellisVulkanInput(m_sSArrayVulkan);
    m_sSArrayVulkan = nullptr;
    freeSDMTrellisVulkanBlockOutput(m_sdmTOutputVulkan);
    m_sdmTOutputVulkan = nullptr;
    freeSDMTrellisVulkanBlockData(m_sdmTrellisVulkan);
    m_sdmTrellisVulkan = nullptr;
    m_inStageVulkan.clear();
}

//-------------------------------------------------------------------------------------------
// The input blocks through the filter bank, in batches, into the input of the trellis.
//-------------------------------------------------------------------------------------------

bool PCMToDSDTrellis::upscaleVulkan(const std::vector<double *>& inputs)
{
    const size_t inSize = m_inputQueue->arraySize();
    const size_t outSize = static_cast<size_t>(m_outSamplesPerBlock) * blocksPerInput();
    const int noInputs = static_cast<int>(inputs.size());

    // The GPU runs what it is given in order, so only the end of the last batch is waited for.
    for(int idx = 0; idx < noInputs; idx += m_filterBatchVulkan)
    {
        if(!m_isRunning)
        {
            sdmTrellisVulkanWaitForInput(m_sSArrayVulkan);
            return false;
        }
        const int count = (std::min)(m_filterBatchVulkan, noInputs - idx);
        for(int i = 0; i < count; i++)
        {
            const double *in = inputs[idx + i];
            float *stage = &m_inStageVulkan[i * inSize];
            for(size_t n = 0; n < inSize; n++)
            {
                stage[n] = static_cast<float>(in[n]);
            }
        }
        const FIRConvVulkanBuffer *X = processFilterBankBatchVulkan(m_inStageVulkan.data(), count);
        if(X == nullptr || !sdmTrellisVulkanCopyFIRToInput(m_sSArrayVulkan, X, idx * outSize, count * outSize))
        {
            sdmTrellisVulkanWaitForInput(m_sSArrayVulkan);
            return false;
        }
    }
    return sdmTrellisVulkanWaitForInput(m_sSArrayVulkan);
}

//-------------------------------------------------------------------------------------------

bool PCMToDSDTrellis::runTrellisVulkan(int noBlocks)
{
    return runSDMTrellisVulkan(m_sdmTrellisVulkan, m_sSArrayVulkan, m_sdmTOutputVulkan, noBlocks,
        m_is32Lane ? e_sdmVulkanPathsLow : e_sdmVulkanPathsHigh, &m_isRunning);
}

//-------------------------------------------------------------------------------------------

bool PCMToDSDTrellis::findSplicesVulkan(int noBlocks)
{
    return sdmTrellisVulkanFindSplices(m_sdmTrellisVulkan, m_sdmTOutputVulkan, noBlocks);
}

//-------------------------------------------------------------------------------------------

bool PCMToDSDTrellis::packVulkan(int noBytes, const std::vector<uint8_t *>& outputs)
{
    return sdmTrellisVulkanPackByBlock(m_sdmTrellisVulkan, m_sdmTOutputVulkan, noBytes, isLSB(), outputs, m_outputQueue->arraySize(), nullptr);
}

//-------------------------------------------------------------------------------------------
// A pass, as on CUDA: input blocks -> filter bank -> trellis -> splices -> packed output blocks.
// Once m_isRunning is false it ends early, which is no failure.
//-------------------------------------------------------------------------------------------

bool PCMToDSDTrellis::processSDMTrellisVulkan(std::vector<uint8_t *>& oPtrVector, int& noInputs, const char *&stage)
{
    const int bpi = blocksPerInput();
    std::vector<double *> inputs;
    int nBlocks = 0;

    while(m_inputQueue->lengthOfQueue() > 0 && nBlocks < m_noBlocks)
    {
        inputs.push_back(pullInput());
        nBlocks += bpi;
    }
    noInputs = static_cast<int>(inputs.size());

    stage = "the filter bank";
    const bool res = upscaleVulkan(inputs);
    for(size_t idx = 0; idx < inputs.size(); idx++)
    {
        m_inputQueue->free(inputs[idx]);
    }
    if(!res || !m_isRunning)
        return false;

    stage = "making room for the output";
    const int outNoSamples = nBlocks * m_outSamplesPerBlock;
    nBlocks = sdmTrellisVulkanCalcBlockSize(m_sdmTrellisVulkan, outNoSamples);
    if(nBlocks < 0 || !reallocIfRequiredSDMTrellisVulkanBlockOutput(m_sdmTrellisVulkan, m_sdmTOutputVulkan))
        return false;

    // A run that failed leaves its input and the state of the trellis as they were.
    stage = "the trellis";
    if(!runTrellisVulkan(nBlocks) && (!m_isRunning || !runTrellisVulkan(nBlocks)))
        return false;
    if(!m_isRunning)
        return false;

    stage = "the splice search";
    if(!findSplicesVulkan(nBlocks) || !m_isRunning)
        return false;

    stage = "packing";
    for(int idx = 0; idx < noInputs; idx++)
    {
        oPtrVector.push_back(m_outputQueue->get());
    }
    return packVulkan(outNoSamples / 8, oPtrVector);
}

//-------------------------------------------------------------------------------------------
#endif
//-------------------------------------------------------------------------------------------

void PCMToDSDTrellis::silentPass(std::vector<uint8_t *>& oPtrVector, int noInputs)
{
    while(static_cast<int>(oPtrVector.size()) < noInputs)
    {
        oPtrVector.push_back(m_outputQueue->get());
    }
    for(uint8_t *out : oPtrVector)
    {
        // Four ones and four zeros, whichever bit is the first.
        memset(out, 0x69, m_outputQueue->arraySize());
    }
}

//-------------------------------------------------------------------------------------------

bool PCMToDSDTrellis::restartStages()
{
    std::vector<const double *> recent;
    const size_t noRecent = (std::min)(m_noRecentInputs, m_recentInputs.size());

    for(size_t idx = m_noRecentInputs - noRecent; idx < m_noRecentInputs; idx++)
    {
        recent.push_back(m_recentInputs[idx % m_recentInputs.size()].data());
    }
    if(!restartFilterBank(recent))
        return false;
#if defined(OMEGA_CUDA)
    if(m_computeMethod == e_computeMethodCUDA)
    {
        return cudaMemcpy(&m_sdmTrellisGPU->trellis, &m_startTrellisCUDA, sizeof(SDMTrellisDataCUDA), cudaMemcpyHostToDevice) == cudaSuccess;
    }
#endif
#if defined(OMEGA_MACOSX)
    if(m_computeMethod == e_computeMethodMetal)
    {
        m_sdmTrellisMetal->trellis = m_startTrellisMetal;
    }
    else
#endif
#if defined(OMEGA_VULKAN)
    if(m_computeMethod == e_computeMethodVulkan)
    {
        m_sdmTrellisVulkan->trellis = m_startTrellisVulkan;
    }
    else
#endif
    {
        m_sdmTrellisBlock.reset();
    }
    return true;
}

//-------------------------------------------------------------------------------------------

int PCMToDSDTrellis::skipInputs()
{
    int noInputs = 0;
    for(int nBlocks = 0; m_inputQueue->lengthOfQueue() > 0 && nBlocks < m_noBlocks; nBlocks += blocksPerInput())
    {
        m_inputQueue->free(pullInput());
        noInputs++;
    }
    return noInputs;
}

//-------------------------------------------------------------------------------------------

void PCMToDSDTrellis::sdmTrellisMain()
{
    // Each pass takes at most one launch's worth of input. After finalise the passes go on
    // until the queue is empty: finalise can land while a pass is running, with more than a
    // launch's worth queued behind it, and a single pass would leave the rest unconverted
    // while pullInterleaved waits for it.
    while(m_isRunning)
    {
        int req = inputRequired();
        while(m_inputQueue->size() < req && !m_isFinalise && m_isRunning)
        {
            QThread::msleep(10);
        }
        if(!m_isRunning || (m_isFinalise && m_inputQueue->size() <= 0))
        {
            break;
        }

        if(m_inputQueue->size() > 0)
        {
            std::vector<uint8_t *> oPtrVector;
            const char *method = "CPU";
            const char *stage = "";
            int noInputs = 0;
            bool res;

            if(m_isPassFailed && !restartStages())
            {
                stage = "starting again";
                noInputs = skipInputs();
                res = false;
            }
            else
#if defined(OMEGA_CUDA)
            if(m_computeMethod == e_computeMethodCUDA)
            {
                res = processSDMTrellisCUDA(oPtrVector, noInputs, stage);
            }
            else
#endif
#if defined(OMEGA_MACOSX)
            if(m_computeMethod == e_computeMethodMetal)
            {
                res = processSDMTrellisMetal(oPtrVector, noInputs, stage);
            }
            else
#endif
#if defined(OMEGA_VULKAN)
            if(m_computeMethod == e_computeMethodVulkan)
            {
                res = processSDMTrellisVulkan(oPtrVector, noInputs, stage);
            }
            else
#endif
            {
                res = processSDMTrellisCPU(oPtrVector, noInputs, stage);
            }

            if(!res && !m_isRunning)
            {
                // Not a failure: the pass ended early because the object is about to go.
                for(uint8_t *out : oPtrVector)
                {
                    m_outputQueue->free(out);
                }
                break;
            }
            if(m_computeMethod == e_computeMethodCUDA)
            {
                method = "CUDA";
            }
            else if(m_computeMethod == e_computeMethodMetal)
            {
                method = "Metal";
            }
            else if(m_computeMethod == e_computeMethodVulkan)
            {
                method = "Vulkan";
            }
            if(!res)
            {
                silentPass(oPtrVector, noInputs);
                fprintf(stderr, "PCMToDSDTrellis: %s failed at %s, DSD%d, channel %d, %d blocks: %.2f s of silence\n", method, stage,
                    m_dsdTimes, m_channelIndex, noInputs * blocksPerInput(),
                    static_cast<double>(noInputs) * m_inputQueue->arraySize() / m_inputFrequency);
            }
            else if(m_isPassFailed)
            {
                fprintf(stderr, "PCMToDSDTrellis: %s works again, DSD%d, channel %d\n", method, m_dsdTimes, m_channelIndex);
            }
            m_isPassFailed = !res;

            for(int idx = 0; idx < oPtrVector.size(); idx++)
            {
                m_outputQueue->push(oPtrVector[idx]);
            }
            oPtrVector.clear();
        }
    }
    while(m_isRunning)
    {
        QThread::msleep(10);
    }
}

//-------------------------------------------------------------------------------------------

#if defined(OMEGA_WIN32)
DWORD WINAPI PCMToDSDTrellis::sdmTrellisThread(LPVOID arg)
#else
void *PCMToDSDTrellis::sdmTrellisThread(void *arg)
#endif
{
    PCMToDSDTrellis *pInstance = reinterpret_cast<PCMToDSDTrellis *>(arg);
    pInstance->sdmTrellisMain();
    return 0;
}

//-------------------------------------------------------------------------------------------

bool PCMToDSDTrellis::startThreads()
{
    bool res = false;

    m_isRunning = true;
#if defined(OMEGA_WIN32)
    DWORD ids[2];
    m_hThreads[0] = CreateThread(0, 0, PCMToDSDTrellis::sdmTrellisThread, reinterpret_cast<LPVOID>(this), 0, &ids[0]);
    if(m_hThreads[0] != NULL)
    {
        res = true;
    }
    m_hThreads[1] = NULL;
#else
    if(!pthread_create(&m_threadIDs[0], 0, PCMToDSDTrellis::sdmTrellisThread, this))
    {
        res = true;
    }
    m_threadIDs[1] = 0;
#endif
    return res;
}

//-------------------------------------------------------------------------------------------

void PCMToDSDTrellis::setDefaultForTrellis(int noChannels)
{
    int max32 = 0;

    m_order = c_defaultTrellisOrder;
#if defined(OMEGA_MACOSX)
    if(m_computeMethod == e_computeMethodMetal)
    {
        max32 = sdmTrellisMetalQueryBlockDimensions(noChannels, e_sdmMetalPathsHigh);
        defaultsForMetal(m_dsdTimes, noChannels, max32, sdmTrellisMetalRecommendedMemory(), m_noBlocks, m_outSamplesPerBlock, m_is32Lane);
        fprintf(stdout, "Trellis: Metal rate=%d order=%d outSamplesPerBlock=%d noBlocks=%d paths=%d max32=%d\n", m_dsdTimes, m_order,
            m_outSamplesPerBlock, m_noBlocks, m_is32Lane ? 16 : 32, max32);
        return;
    }
#endif
#if defined(OMEGA_VULKAN)
    if(m_computeMethod == e_computeMethodVulkan)
    {
        max32 = sdmTrellisVulkanQueryBlockDimensions(noChannels, e_sdmVulkanPathsHigh);
        // Asked once: it changes with what other programs use, and all channels must have the same number of blocks.
        static const size_t memory = sdmTrellisVulkanRecommendedMemory();
        defaultsForVulkan(m_dsdTimes, noChannels, max32, memory, m_noBlocks, m_outSamplesPerBlock, m_is32Lane);
        fprintf(stdout, "Trellis: Vulkan rate=%d order=%d outSamplesPerBlock=%d noBlocks=%d paths=%d max32=%d\n", m_dsdTimes, m_order,
            m_outSamplesPerBlock, m_noBlocks, m_is32Lane ? 16 : 32, max32);
        return;
    }
#endif
#if defined(OMEGA_CUDA)
    if(m_computeMethod == e_computeMethodCUDA)
    {
        max32 = sdmTrellisCUDAQueryBlockDimensions_V2(noChannels, true);
        switch(m_dsdTimes)
        {
            case 128:
                m_noBlocks = 64;
                m_is32Lane = (max32 < 256) ? true : false;
                break;
            case 256:
                m_noBlocks = 128;
                m_is32Lane = (max32 < 512) ? true : false;
                break;
            case 512:
                m_noBlocks = 512;
                m_is32Lane = (max32 < 1024) ? true : false;
                break;
            case 1024:
                m_noBlocks = 1024;
                m_is32Lane = true;
                break;
            case 64:
            default:
                m_noBlocks = 32;
                m_is32Lane = false;
                break;
        }
    }
    else
#endif
    {
        m_noBlocks = QThreadPool::globalInstance()->maxThreadCount() / noChannels;
        m_is32Lane = true;
    }
    m_outSamplesPerBlock = c_defaultOutSamplesPerBlock;
    if(m_dsdTimes == 256 || m_dsdTimes == 512)
    {
		m_outSamplesPerBlock = 2 * c_defaultOutSamplesPerBlock;
    }
    else if(m_dsdTimes == 1024)
    {
		m_outSamplesPerBlock = 4 * c_defaultOutSamplesPerBlock;
    }
    fprintf(stdout, "Trellis: rate=%d order=%d outSamplesPerBlock=%d noBlocks=%d is32Lane=%d max32=%d\n", m_dsdTimes, m_order,
        m_outSamplesPerBlock, m_noBlocks, (m_is32Lane) ? 1 : 0, max32);
}

#if defined(OMEGA_MACOSX)
//-------------------------------------------------------------------------------------------
// The numbers of blocks are multiples of blocksPerInput(), which is at most 4.
//-------------------------------------------------------------------------------------------

void PCMToDSDTrellis::defaultsForMetal(int dsdTimes, int noChannels, int blocksHigh, size_t memory, int& noBlocks,
    int& outSamplesPerBlock, bool& is32Lane)
{
    // blocksHigh must be this large for 32 paths, so that converting all channels takes at most
    // 60% of the time of the GPU: 192 * load / 0.6, with the load measured for stereo on an M1 Pro
    // with 16 cores, which has 192 (test speed_Chain). 0: always 16 paths.
    int minForHigh;

    switch(dsdTimes)
    {
        case 128:
            noBlocks = 64;
            outSamplesPerBlock = c_defaultOutSamplesPerBlock;
            minForHigh = 61;
            break;
        case 256:
            noBlocks = 128;
            outSamplesPerBlock = 2 * c_defaultOutSamplesPerBlock;
            minForHigh = 80;
            break;
        case 512:
            noBlocks = 256;
            outSamplesPerBlock = 2 * c_defaultOutSamplesPerBlock;
            minForHigh = 135;
            break;
        case 1024:
            noBlocks = 512;
            outSamplesPerBlock = 4 * c_defaultOutSamplesPerBlock;
            minForHigh = 0;
            break;
        case 64:
        default:
            noBlocks = 32;
            outSamplesPerBlock = c_defaultOutSamplesPerBlock;
            minForHigh = 39;
            break;
    }
    is32Lane = (minForHigh == 0 || blocksHigh < minForHigh);

    // The upscaled input of all channels gets at most a quarter of the memory.
    const size_t c_minBlocks = 64;
    const size_t perBlock = static_cast<size_t>(outSamplesPerBlock) * sizeof(float) * static_cast<size_t>((std::max)(noChannels, 1));
    while(static_cast<size_t>(noBlocks) > c_minBlocks && (static_cast<size_t>(noBlocks) * perBlock) > (memory / 4))
    {
        noBlocks >>= 1;
    }
}

//-------------------------------------------------------------------------------------------
#endif
#if defined(OMEGA_VULKAN)
//-------------------------------------------------------------------------------------------
// The numbers of blocks are multiples of blocksPerInput(), which is at most 8.
//-------------------------------------------------------------------------------------------

void PCMToDSDTrellis::defaultsForVulkan(int dsdTimes, int noChannels, int blocksHigh, size_t memory, int& noBlocks,
    int& outSamplesPerBlock, bool& is32Lane)
{
    // blocksHigh must be this large for 32 paths, so that converting all channels takes at most
    // 60% of the time of the GPU: 768 * load / 60, rounded up, with the load of the chosen shape
    // with 32 paths, measured for stereo on an RTX 2080 Super with 7.4 GB (test speed_Shapes,
    // the higher load of two runs); 768 is what the block query gives for two channels there.
    // 0: always 16 paths.
    int minForHigh;

    switch(dsdTimes)
    {
        case 128:
            noBlocks = 128;
            outSamplesPerBlock = c_defaultOutSamplesPerBlock / 2;
            minForHigh = 112;
            break;
        case 256:
            noBlocks = 256;
            outSamplesPerBlock = c_defaultOutSamplesPerBlock;
            minForHigh = 139;
            break;
        case 512:
            noBlocks = 512;
            outSamplesPerBlock = 2 * c_defaultOutSamplesPerBlock;
            minForHigh = 162;
            break;
        case 1024:
            noBlocks = 512;
            outSamplesPerBlock = 4 * c_defaultOutSamplesPerBlock;
            minForHigh = 328;
            break;
        case 64:
        default:
            noBlocks = 64;
            outSamplesPerBlock = c_defaultOutSamplesPerBlock / 2;
            minForHigh = 88;
            break;
    }
    is32Lane = (minForHigh == 0 || blocksHigh < minForHigh);

    // The upscaled input of all channels gets at most half of the memory. The filter banks and the
    // desktop need some as well.
    const size_t c_minBlocks = 64;
    const size_t perBlock = static_cast<size_t>(outSamplesPerBlock) * sizeof(float) * static_cast<size_t>((std::max)(noChannels, 1));
    while(static_cast<size_t>(noBlocks) > c_minBlocks && (static_cast<size_t>(noBlocks) * perBlock) > (memory / 2))
    {
        noBlocks >>= 1;
    }
}

//-------------------------------------------------------------------------------------------
#endif
//-------------------------------------------------------------------------------------------

bool PCMToDSDTrellis::initInterleaved(int inputFrequency, int dsdTimes, CodecDataType dataType, int channelIndex, int noChannels)
{
    bool res;

    res = PCMToDSD::initInterleavedBase(inputFrequency, dsdTimes, dataType, channelIndex, noChannels);
#if defined(OMEGA_MACOSX)
    if(m_computeMethod == e_computeMethodMetal)
    {
        if(res)
        {
            setDefaultForTrellis(noChannels);
            res = initSDMMetal();
        }
        if(!res)
        {
            fprintf(stderr, "PCMToDSDTrellis: Metal could not be set up for %d Hz to DSD%d, using the CPU\n", inputFrequency, dsdTimes);
            PCMToDSDTrellis::done();
            m_computeMethod = e_computeMethodCPU;
            res = PCMToDSD::initInterleavedBase(inputFrequency, dsdTimes, dataType, channelIndex, noChannels);
        }
    }
#endif
#if defined(OMEGA_VULKAN)
    if(m_computeMethod == e_computeMethodVulkan)
    {
        if(res)
        {
            setDefaultForTrellis(noChannels);
            res = initSDMVulkan();
        }
        if(!res)
        {
            fprintf(stderr, "PCMToDSDTrellis: Vulkan could not be set up for %d Hz to DSD%d, using the CPU\n", inputFrequency, dsdTimes);
            PCMToDSDTrellis::done();
            m_computeMethod = e_computeMethodCPU;
            res = PCMToDSD::initInterleavedBase(inputFrequency, dsdTimes, dataType, channelIndex, noChannels);
        }
    }
#endif
    if(!res)
        return false;

    if(m_computeMethod != e_computeMethodMetal && m_computeMethod != e_computeMethodVulkan)
    {
        setDefaultForTrellis(noChannels);
    }
#if defined(OMEGA_CUDA)
    if(m_computeMethod == e_computeMethodCUDA)
    {
        // The trellis buffers first, then the filter bank is sized to take every input
        // block of a trellis launch in one batch, or as many as a share of the device
        // memory still free allows.
        res = initSDMCUDA();
        if(res)
        {
            const int bpi = blocksPerInput();
            const int inputBlocks = (bpi > 0) ? ((m_noBlocks + bpi - 1) / bpi) : 1;
            const int batch = filterBatchForBudgetCUDA(inputBlocks);
            size_t freeBefore = 0, freeAfter = 0, total = 0;
            cudaMemGetInfo(&freeBefore, &total);
            res = setFilterBatchCUDA(batch);
            if(res)
            {
                const size_t stage = static_cast<size_t>(filterBatchCUDA()) * m_inputQueue->arraySize() * sizeof(double);
                res = (cudaMalloc(&m_inStageDevice, stage) == cudaSuccess);
                if(!res)
                {
                    m_inStageDevice = nullptr;
                }
            }
            cudaMemGetInfo(&freeAfter, &total);
            fprintf(stdout, "Trellis: filter bank batch=%d of %d input blocks per launch, %.0f MB, %.0f MB free\n", batch, inputBlocks,
                static_cast<double>(freeBefore - freeAfter) / (1024.0 * 1024.0), static_cast<double>(freeAfter) / (1024.0 * 1024.0));
        }
    }
    else
#endif
    if(m_computeMethod == e_computeMethodCPU)
    {
        res = initSDMCPU();
    }
    m_available -= reservedOutputBytes();

    // Each filter needs the block before the one it works on, so together the bank needs as many
    // blocks as it has filters.
    m_isPassFailed = false;
    m_noRecentInputs = 0;
    m_recentInputs.assign(noFilters(), std::vector<double>());

    if(res)
        res = startThreads();
    return res;
}

//-------------------------------------------------------------------------------------------

void PCMToDSDTrellis::done()
{
    PCMToDSD::done();
#if defined(OMEGA_CUDA)
    freeSDMCUDA();
#endif
#if defined(OMEGA_MACOSX)
    freeSDMMetal();
#endif
#if defined(OMEGA_VULKAN)
    freeSDMVulkan();
#endif
    freeSDMCPU();
}

//-------------------------------------------------------------------------------------------

void PCMToDSDTrellis::finalise()
{
    m_mutex.lock();
    if(m_inputBufferAmount > 0)
    {
        if(m_inputBufferAmount < m_noInputSamples)
        {
            memset(&m_inputBuffer[m_inputBufferAmount], 0, (m_noInputSamples - m_inputBufferAmount) * sizeof(sample_t));
            m_inputQueue->push(m_inputBuffer);
            m_inputBuffer = nullptr;
            m_inputBufferAmount = 0;
            m_available += m_outputQueue->arraySize();
        }
    }
    m_available += reservedOutputBytes();
    m_isFinalise = true;
    m_mutex.unlock();
}

//-------------------------------------------------------------------------------------------

int PCMToDSDTrellis::numberOfBlocks() const
{
    return m_noBlocks;
}

//-------------------------------------------------------------------------------------------

int PCMToDSDTrellis::outputSamplersPerBlock() const
{
    return m_outSamplesPerBlock;
}

//-------------------------------------------------------------------------------------------

// The output bytes held back from available() until finalise: requiredMultipler() trellis
// launches. The product is formed in 64 bits: at DSD1024 on CUDA (1024 blocks of 524288
// samples per launch) multiplier * inputRequired() * upscaleFactor() reaches 2^31 and more,
// which overflowed int (to 0 or negative). Nothing was then held back, and pullInterleaved
// waited forever for output the trellis only produces after finalise. The result, in bytes,
// fits int.

int PCMToDSDTrellis::reservedOutputBytes() const
{
    const int64_t bits = static_cast<int64_t>(requiredMultipler()) * static_cast<int64_t>(inputRequired()) * static_cast<int64_t>(upscaleFactor());
    return static_cast<int>(bits / 8);
}

//-------------------------------------------------------------------------------------------

int PCMToDSDTrellis::requiredMultipler() const
{
    if(m_dsdTimes < 512 || m_computeMethod == e_computeMethodMetal || m_computeMethod == e_computeMethodVulkan)
    {
        return 2;
    }
    else
    {
        return 4;
	}
}

//-------------------------------------------------------------------------------------------
} // namespace engine
} // namespace omega
//-------------------------------------------------------------------------------------------
