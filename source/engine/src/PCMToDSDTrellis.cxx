#include "engine/inc/PCMToDSDTrellis.h"

//-------------------------------------------------------------------------------------------
namespace omega
{
namespace engine
{
//-------------------------------------------------------------------------------------------

PCMToDSDTrellis::PCMToDSDTrellis() : PCMToDSD(),
    m_noBlocks(4),
    m_outSamplesPerBlock(c_defaultOutSamplesPerBlock),
    m_mutex(),
    m_isFinalise(false),
    m_order(9),
#if defined(OMEGA_CUDA)
    m_sSArrayDevice(nullptr),
    m_sdmTrellisGPU(nullptr),
    m_sdmTOutputGPU(nullptr),
    m_is32Lane(true),
    m_outputGPU(nullptr),
#endif
    m_sSArrayHost(nullptr),
    m_sdmTrellisBlock(),
    m_outputCPU(nullptr)
{}

//-------------------------------------------------------------------------------------------

PCMToDSDTrellis::PCMToDSDTrellis(PCMToDSD::ComputeMethod computeMethod) : PCMToDSD(computeMethod),
    m_noBlocks(4),
    m_outSamplesPerBlock(c_defaultOutSamplesPerBlock),
    m_mutex(),
    m_isFinalise(false),
    m_order(c_defaultTrellisOrder),
#if defined(OMEGA_CUDA)
    m_sSArrayDevice(nullptr),
    m_sdmTrellisGPU(nullptr),
    m_sdmTOutputGPU(nullptr),
    m_is32Lane(true),
    m_outputGPU(nullptr),
#endif
    m_sSArrayHost(nullptr),
    m_sdmTrellisBlock(),
    m_outputCPU(nullptr)
{}

//-------------------------------------------------------------------------------------------

PCMToDSDTrellis::~PCMToDSDTrellis()
{
    PCMToDSDTrellis::done();
}

//-------------------------------------------------------------------------------------------

int PCMToDSDTrellis::inputRequired() const
{
    int iSPerBlock = m_outSamplesPerBlock / m_dsdTimes;
    int req = iSPerBlock * m_noBlocks;
    return req;
}

//-------------------------------------------------------------------------------------------

int PCMToDSDTrellis::blocksPerInput() const
{
    return (m_inputQueue->arraySize() * m_dsdTimes) / m_outSamplesPerBlock;
}

//-------------------------------------------------------------------------------------------
#if defined(OMEGA_CUDA)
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
                res = true;
            }
        }
        if(res)
        {
            res = false;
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
    return res;
}

//-------------------------------------------------------------------------------------------

void PCMToDSDTrellis::freeSDMCUDA()
{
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

bool PCMToDSDTrellis::processSDMTrellisCUDA(std::vector<uint8_t *>& oPtrVector)
{
    int req = inputRequired();
    int outCount = 0;
    int pos = 0;
    int nBlocks = 0;
    while(m_inputQueue->lengthOfQueue() > 0 && pos < req && nBlocks < m_noBlocks)
    {
        double *in = m_inputQueue->pull();
        const double *X = in;
        for(int idx = 0; idx < m_filtersCUDA.size(); idx++)
        {
            X = FIRConvAddOverlapCUDA_OctaveUpscale_Process_Device(X, m_filtersCUDA.at(idx).second, (!idx) ? true : false);
            if(X == nullptr)
                return false;
        }
        int noSamples = m_outSamplesPerBlock * blocksPerInput();
        float *oBlk = &m_sSArrayDevice[m_outSamplesPerBlock * nBlocks];
        convertCUDADoubleToFloatNoSync(X, oBlk, noSamples);
        m_inputQueue->free(in);
        pos += m_inputQueue->arraySize();
        nBlocks += blocksPerInput();
        outCount++;
    }

    int outNoSamples = nBlocks * m_outSamplesPerBlock;
    nBlocks = sdmTrellisCUDACalcBlockSize(m_sdmTrellisGPU, outNoSamples);
    if(nBlocks < 0)
        return false;
    if(!reallocIfRequiredSDMTrellisCUDABlockOuput(m_sdmTrellisGPU, m_sdmTOutputGPU))
        return false;
    
    if(!runSDMTrellis(m_sdmTrellisGPU, m_sSArrayDevice, m_sdmTOutputGPU, nBlocks, m_is32Lane))
        return false;
    if(!sdmTrellisCUDAFindSplices(m_sdmTrellisGPU, m_sdmTOutputGPU, nBlocks))
        return false;

    for(int idx = 0; idx < outCount; idx++)
    {
        uint8_t *oBuffer = m_outputQueue->get();
        if(oBuffer == nullptr)
            return false;
        oPtrVector.push_back(oBuffer);
    }

    uint8_t *outputCPUA = new uint8_t [ (m_noBlocks * m_outSamplesPerBlock) / 8 ];
    uint8_t *outputCPUB = new uint8_t [ (m_noBlocks * m_outSamplesPerBlock) / 8 ];
    sdmTrellisCUDAPack(m_sdmTrellisGPU, m_sdmTOutputGPU, outputCPUA, outNoSamples / 8, isLSB());

    if(!sdmTrellisCUDAPackByBlock(m_sdmTrellisGPU, m_sdmTOutputGPU, m_outputGPU, outNoSamples / 8, 
        isLSB(), oPtrVector, m_outputQueue->arraySize(), outputCPUB))
        return false;

    delete [] outputCPUA;
    delete [] outputCPUB;
    return true;
}

//-------------------------------------------------------------------------------------------
#endif
//-------------------------------------------------------------------------------------------

bool PCMToDSDTrellis::initSDMCPU()
{
    bool res = false;
    if(m_sdmTrellisBlock.init(m_dsdTimes, m_order, 31, m_noBlocks))
    {
        const int noOutSamples = m_noBlocks * m_outSamplesPerBlock;
        m_sSArrayHost = new double [noOutSamples];
        m_outputCPU = new uint8_t [noOutSamples >> 3];
        if(m_sSArrayHost != nullptr)
        {
            res = true;
        }
    }
    return res;
}

//-------------------------------------------------------------------------------------------

void PCMToDSDTrellis::freeSDMCPU()
{
    if(m_sSArrayHost != nullptr)
    {
        delete [] m_sSArrayHost;
        m_sSArrayHost = nullptr;
    }
}

//-------------------------------------------------------------------------------------------

bool PCMToDSDTrellis::processSDMTrellisCPU(std::vector<uint8_t *>& oPtrVector)
{
    int req = inputRequired();
    int outCount = 0;
    int pos = 0;
    int nBlocks = 0;
    while(m_inputQueue->lengthOfQueue() > 0 && pos < req && nBlocks < m_noBlocks)
    {
        double *in = m_inputQueue->pull();
        const double *X = in;
        int noSamples = m_outSamplesPerBlock * blocksPerInput();
        double *oBlk = &m_sSArrayHost[m_outSamplesPerBlock * nBlocks];
        processFilterBankCPU(in, oBlk);
        m_inputQueue->free(in);
        pos += m_inputQueue->arraySize();
        nBlocks += blocksPerInput();
        outCount++;
    }

    int outNoSamples = pos * m_outSamplesPerBlock * blocksPerInput();
    int outDSDBytes = m_sdmTrellisBlock.process(m_sSArrayHost, outNoSamples, m_outputCPU, outNoSamples >> 3, isLSB());

    for(int idx = 0; idx < outCount; idx++)
    {
        uint8_t *oBuffer = m_outputQueue->get();
        if(oBuffer != nullptr)
            return false;
        memcpy(oBuffer, &m_outputCPU[idx * m_outputQueue->arraySize()], m_outputQueue->arraySize());
        oPtrVector.push_back(oBuffer);
    }
    return true;
}

//-------------------------------------------------------------------------------------------

void PCMToDSDTrellis::sdmTrellisMain()
{
    while(m_isRunning && !m_isFinalise)
    {
        int req = inputRequired();
        while(m_inputQueue->size() < req && !m_isFinalise && m_isRunning)
        {
            QThread::msleep(10);
        }
        
        if(m_isRunning && m_inputQueue->size() > 0)
        {
            std::vector<uint8_t *> oPtrVector;
#if defined(OMEGA_CUDA)
            if(m_computeMethod == e_computeMethodCUDA)
            {
                processSDMTrellisCUDA(oPtrVector);
            }
            else
#endif
            {
                processSDMTrellisCPU(oPtrVector);
            }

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
#else
    if(!pthread_create(&m_threadIDs[0], 0, PCMToDSDTrellis::sdmTrellisThread, this))
    {
        res = true;
    }
#endif
    m_hThreads[1] = NULL;
    return res;
}

//-------------------------------------------------------------------------------------------

void PCMToDSDTrellis::setDefaultForTrellis(int noChannels)
{
#if defined(OMEGA_CUDA)
    if(m_computeMethod == e_computeMethodCUDA)
    {
        int max32 = sdmTrellisCUDAQueryBlockDimensions(noChannels, true);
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
    }
    m_order = c_defaultTrellisOrder;
    m_outSamplesPerBlock = c_defaultOutSamplesPerBlock;
    if(m_dsdTimes == 256 || m_dsdTimes == 512)
    {
		m_outSamplesPerBlock = 2 * c_defaultOutSamplesPerBlock;
    }
    else if(m_dsdTimes == 1024)
    {
		m_outSamplesPerBlock = 4 * c_defaultOutSamplesPerBlock;
    }
    fprintf(stdout, "Trellis: rate=%d order=%d outSamplesPerBlock=%d noBlocks=%d is32Lane=%d\n", m_dsdTimes, m_order,
        m_outSamplesPerBlock, m_noBlocks, (m_is32Lane) ? 1 : 0);
}

//-------------------------------------------------------------------------------------------

bool PCMToDSDTrellis::initInterleaved(int inputFrequency, int dsdTimes, CodecDataType dataType, int channelIndex, int noChannels)
{
    bool res;

    res = PCMToDSD::initInterleavedBase(inputFrequency, dsdTimes, dataType, channelIndex, noChannels);
    if(!res)
        return false;

    setDefaultForTrellis(noChannels);
#if defined(OMEGA_CUDA)
    if(m_computeMethod == e_computeMethodCUDA)
    {
        res = initSDMCUDA();
    }
#endif
    else
    {
        res = initSDMCPU();
    }
    m_available -= (requiredMultipler() * inputRequired() * m_dsdTimes) / 8;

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
    m_available += (requiredMultipler() * inputRequired() * m_dsdTimes) / 8;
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

int PCMToDSDTrellis::requiredMultipler() const
{
    if(m_dsdTimes < 512)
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
