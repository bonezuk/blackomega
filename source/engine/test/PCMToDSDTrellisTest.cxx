#include "gtest/gtest.h"
#if defined(OMEGA_MACOSX)
#include <mach/mach.h>
#include <malloc/malloc.h>
#endif
#if defined(OMEGA_LINUX)
#include <malloc.h>
#endif
#if defined(OMEGA_VULKAN)
#include "engine/inc/OmegaVulkanShaders.h"
#endif

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

#include <QElapsedTimer>
#include <QThread>

#include "engine/inc/Codec.h"
#include "engine/inc/RData.h"
#include "engine/inc/PCMToDSDTrellis.h"
#include "engine/inc/PCMUpscale.h"
#include "engine/test/SDMTestUtils.h"
#include "track/model/test/TrackDBTestEnviroment.h"

using namespace omega;

//-------------------------------------------------------------------------------------------
#if defined(OMEGA_CUDA)
//-------------------------------------------------------------------------------------------

// Defined in SDMTrellisCUDA.cu but not declared in its header: the guarded output
// allocation of testPCMToDSDTrellisCodecRun needs its exact size.
namespace omega
{
namespace engine
{
int sdmTrellisCUDABlockOuputSize(SDMTrellisBlockDataCUDA *pBTrellis);
}
}

//-------------------------------------------------------------------------------------------

void testPCMToDSDTrellisCodecRun(const int dsdTimes, engine::PCMToDSD::ComputeMethod computeMethod)
{
	const int c_trellisOrder = engine::PCMToDSDTrellis::c_defaultTrellisOrder;
    const int c_prefBlockSamples = engine::PCMToDSDTrellis::c_defaultOutSamplesPerBlock;

    if(initCUDAOmega() < 0)
        GTEST_SKIP() << "No CUDA device available";

    track::model::TrackDBTestEnviroment *testEnv = track::model::TrackDBTestEnviroment::instance();
    QString sourceFileName = common::DiskOps::mergeName(testEnv->getDBDirectory(), "kiss2sec_org.wav");
	    
    ASSERT_TRUE(common::DiskOps::exist(sourceFileName));
    engine::Codec *codec = engine::Codec::get(sourceFileName);
    ASSERT_TRUE(codec != nullptr);
    ASSERT_TRUE(codec->init());
    ASSERT_EQ(codec->noChannels(), 2);

    engine::PCMUpscale upscaleL;
    ASSERT_TRUE(upscaleL.init(codec->frequency(), dsdTimes));
    engine::PCMUpscale upscaleR;
    ASSERT_TRUE(upscaleR.init(codec->frequency(), dsdTimes));
    const int inputBlockSize = upscaleL.noInputSamples();

	const int OrigSamplingRate = codec->frequency();
	int BaseSamplingRate;
	if (OrigSamplingRate % 44100 == 0) {
		BaseSamplingRate = 44100;
	}
	else {
		BaseSamplingRate = 48000;
	}
    const int DSD_SamplingRate = BaseSamplingRate * dsdTimes;

    engine::PCMToDSDTrellis trellisL(computeMethod);
    ASSERT_TRUE(trellisL.initInterleaved(codec->frequency(), dsdTimes, engine::e_SampleDSD8LSB, 0, 2));
    engine::PCMToDSDTrellis trellisR(computeMethod);
    ASSERT_TRUE(trellisR.initInterleaved(codec->frequency(), dsdTimes, engine::e_SampleDSD8LSB, 1, 2));
    const int c_noBlocks = trellisL.numberOfBlocks();

    // Every buffer below is freed when the guard leaves scope, on every exit path: an
    // ASSERT in the middle of the test must not leave the GPU and host buffers of a
    // failing run behind for the tests that follow.
    struct CodecRunBuffers
    {
        uint8_t *out = nullptr;
        uint8_t *outL = nullptr;
        uint8_t *outR = nullptr;
        uint8_t *expectL = nullptr;
        uint8_t *expectR = nullptr;
        tfloat64 *inL = nullptr;
        tfloat64 *inR = nullptr;
        tfloat32 *upLBlock = nullptr;
        tfloat32 *upRBlock = nullptr;
        engine::SDMTrellisBlockDataCUDA *pTrellisGPU_L = nullptr;
        engine::SDMTrellisBlockDataCUDA *pTrellisGPU_R = nullptr;
        engine::SDMTrellisBlockOutputCUDA *pOutVGPU_L = nullptr;
        engine::SDMTrellisBlockOutputCUDA *pOutVGPU_R = nullptr;
        ~CodecRunBuffers()
        {
            if(upLBlock != nullptr)
                freeCUDAMemory(upLBlock);
            if(upRBlock != nullptr)
                freeCUDAMemory(upRBlock);
            if(inL != nullptr)
                delete [] inL;
            if(inR != nullptr)
                delete [] inR;
            if(out != nullptr)
                delete [] out;
            if(outL != nullptr)
                delete [] outL;
            if(outR != nullptr)
                delete [] outR;
            if(expectL != nullptr)
                delete [] expectL;
            if(expectR != nullptr)
                delete [] expectR;
            if(pTrellisGPU_L != nullptr)
                freeSDMTrellisCUDABlockData(pTrellisGPU_L);
            if(pTrellisGPU_R != nullptr)
                freeSDMTrellisCUDABlockData(pTrellisGPU_R);
            if(pOutVGPU_L != nullptr)
                freeSDMTrellisCUDABlockOutput(pOutVGPU_L);
            if(pOutVGPU_R != nullptr)
                freeSDMTrellisCUDABlockOutput(pOutVGPU_R);
        }
    };
    CodecRunBuffers buffers;
    uint8_t *&out = buffers.out;
    uint8_t *&outL = buffers.outL;
    uint8_t *&outR = buffers.outR;
    uint8_t *&expectL = buffers.expectL;
    uint8_t *&expectR = buffers.expectR;
    tfloat64 *&inL = buffers.inL;
    tfloat64 *&inR = buffers.inR;
    tfloat32 *&upLBlock = buffers.upLBlock;
    tfloat32 *&upRBlock = buffers.upRBlock;
    engine::SDMTrellisBlockDataCUDA *&pTrellisGPU_L = buffers.pTrellisGPU_L;
    engine::SDMTrellisBlockDataCUDA *&pTrellisGPU_R = buffers.pTrellisGPU_R;
    engine::SDMTrellisBlockOutputCUDA *&pOutVGPU_L = buffers.pOutVGPU_L;
    engine::SDMTrellisBlockOutputCUDA *&pOutVGPU_R = buffers.pOutVGPU_R;

    // allocateSDMTrellisCUDABlockOuput asks the device for c_SDMTrellisMaxNoBlocks buffers
    // of sdmTrellisCUDABlockOuputSize bytes each. When one cudaMalloc fails it stops and
    // returns NULL without freeing the buffers it already got: the host struct holding
    // their pointers is never copied to the device, so the free path cannot see them and
    // they leak (a fault in SDMTrellisCUDA.cu, which is not a file of this task). Check
    // that the whole amount fits first, so the call is made only when it cannot fail part
    // way; the test then sees the same NULL it saw before, without the leak.
    auto allocateOutputGuarded = [](engine::SDMTrellisBlockDataCUDA *pTrellis) -> engine::SDMTrellisBlockOutputCUDA *
    {
        size_t freeBytes = 0, totalBytes = 0;
        cudaMemGetInfo(&freeBytes, &totalBytes);
        const int outSize = engine::sdmTrellisCUDABlockOuputSize(pTrellis);
        const size_t outBytes = (outSize > 0)
            ? sizeof(engine::SDMTrellisBlockOutputCUDA)
                + static_cast<size_t>(engine::c_SDMTrellisMaxNoBlocks) * static_cast<size_t>(outSize)
            : 0;
        if(outBytes > freeBytes)
            return nullptr;
        return allocateSDMTrellisCUDABlockOuput(pTrellis, true);
    };

    engine::SDMTrellisBlockDataCUDA trellisCPU_L;
    memset(&trellisCPU_L, 0, sizeof(engine::SDMTrellisBlockDataCUDA));
    ASSERT_TRUE(engine::initSDMTrellisBlockCUDA(dsdTimes, c_trellisOrder, false, &trellisCPU_L, BaseSamplingRate));
    pTrellisGPU_L = engine::allocateSDMTrellisCUDABlockData();
    trellisCPU_L.prefBlockSamples = trellisL.outputSamplersPerBlock();
    engine::sdmTrellisCUDACalcBlockSize(&trellisCPU_L, trellisCPU_L.prefBlockSamples * c_noBlocks);
    pOutVGPU_L = allocateOutputGuarded(&trellisCPU_L);
    engine::copySDMTrellisCUDABlockData(&trellisCPU_L, pTrellisGPU_L);

    engine::SDMTrellisBlockDataCUDA trellisCPU_R;
    memset(&trellisCPU_R, 0, sizeof(engine::SDMTrellisBlockDataCUDA));
    ASSERT_TRUE(engine::initSDMTrellisBlockCUDA(dsdTimes, c_trellisOrder, false, &trellisCPU_R, BaseSamplingRate));
    pTrellisGPU_R = engine::allocateSDMTrellisCUDABlockData();
    trellisCPU_R.prefBlockSamples = trellisR.outputSamplersPerBlock();
    engine::sdmTrellisCUDACalcBlockSize(&trellisCPU_R, trellisCPU_R.prefBlockSamples * c_noBlocks);
    pOutVGPU_R = allocateOutputGuarded(&trellisCPU_R);
    engine::copySDMTrellisCUDABlockData(&trellisCPU_R, pTrellisGPU_R);

    // The upscale factor is the filter bank's, not the DSD rate: a 192 kHz source at DSD64
    // upscales 16 times.
    const int upscaleFactor = upscaleL.noOutputSamples() / upscaleL.noInputSamples();
    const size_t totalNoInputSamples = static_cast<size_t>(static_cast<double>(codec->frequency()) * static_cast<double>(codec->length()));
    const size_t totalNoOutputSamples = totalNoInputSamples * upscaleFactor;
    size_t totalNoOutputBlockSamples = totalNoOutputSamples / upscaleL.noOutputSamples();
    if(totalNoOutputSamples % upscaleL.noOutputSamples())
        totalNoOutputBlockSamples++;
    totalNoOutputBlockSamples *= upscaleL.noOutputSamples();
    size_t totalNoOutputBlockDSDBytes = totalNoOutputBlockSamples / 8;

    // The interleaved pull buffer grows to the largest pull: after finalise the trellis
    // releases all the output it held back, more than one launch's worth.
    int outCapacity = 0;
    auto ensureOut = [&out, &outCapacity](int noSamples)
    {
        if(noSamples > outCapacity)
        {
            delete [] out;
            outCapacity = noSamples;
            out = new uint8_t [2 * sizeof(sample_t) * outCapacity];
        }
    };
    outL = new uint8_t [totalNoOutputBlockDSDBytes];
    outR = new uint8_t [totalNoOutputBlockDSDBytes];
    expectL = new uint8_t [totalNoOutputBlockDSDBytes];
    expectR = new uint8_t [totalNoOutputBlockDSDBytes];
    engine::RData data(inputBlockSize, codec->noChannels(), codec->noChannels());

    const int numberOfUpscalePerOp = (trellisCPU_L.prefBlockSamples * c_noBlocks) / upscaleL.noOutputSamples();
    inL = new tfloat64 [inputBlockSize];
    inR = new tfloat64 [inputBlockSize];
    upLBlock = reinterpret_cast<tfloat32 *>(allocateCUDAMemory(numberOfUpscalePerOp * upscaleL.noOutputSamples() * sizeof(tfloat32)));
    ASSERT_TRUE(upLBlock != NULL);
    upRBlock = reinterpret_cast<tfloat32 *>(allocateCUDAMemory(numberOfUpscalePerOp * upscaleR.noOutputSamples() * sizeof(tfloat32)));
    ASSERT_TRUE(upRBlock != NULL);

    size_t amount = 0;
    bool loop = true;
    while(loop && amount < totalNoOutputBlockDSDBytes)
    {
        loop = codec->next(data);
        if(data.noParts() > 0)
        {
            trellisL.push(data.partData(0), data.part(0).length());
            trellisR.push(data.partData(0), data.part(0).length());
        }
        data.reset();
        ASSERT_EQ(trellisL.available(), trellisR.available());
        int avail = trellisL.available() / sizeof(sample_t);
        if(avail > 0)
        {
            ASSERT_LE(amount + avail, totalNoOutputBlockDSDBytes);
            ensureOut(avail);
            trellisL.pullInterleaved(reinterpret_cast<sample_t *>(out), avail);
            trellisR.pullInterleaved(reinterpret_cast<sample_t *>(out), avail);
            for(int idx = 0; idx < avail; idx++)
            {
                for(int j = 0; j < sizeof(sample_t); j++)
                {
					outL[amount + (idx << 3) + j] = out[(((idx << 1) + 0) << 3) + j];
					outR[amount + (idx << 3) + j] = out[(((idx << 1) + 1) << 3) + j];
                }
            }
            amount += avail * sizeof(sample_t);
        }
    }
    trellisL.finalise();
    trellisR.finalise();
    ASSERT_EQ(trellisL.available(), trellisR.available());
    int avail = trellisL.available() / sizeof(sample_t);
    if(avail > 0)
    {
        ASSERT_LE(amount + avail, totalNoOutputBlockDSDBytes);
        ensureOut(avail);
        trellisL.pullInterleaved(reinterpret_cast<sample_t *>(out), avail);
        trellisR.pullInterleaved(reinterpret_cast<sample_t *>(out), avail);
		for(int idx = 0; idx < avail; idx++)
		{
			for(int j = 0; j < sizeof(sample_t); j++)
			{
				outL[amount + (idx << 3) + j] = out[(((idx << 1) + 0) << 3) + j];
				outR[amount + (idx << 3) + j] = out[(((idx << 1) + 1) << 3) + j];
			}
		}
		amount += avail * sizeof(sample_t);
    }

    common::TimeStamp startTs(0.0);
    ASSERT_TRUE(codec->seek(startTs));

    int blockIdx = 0;
    size_t amountExpect = 0;
    loop = true;
    while(loop && amountExpect < totalNoOutputBlockDSDBytes)
    {
        loop = codec->next(data);
        if(data.noParts() > 0)
        {
            EXPECT_EQ(data.noParts(), 1);
            sample_t *x = data.partData(0);
            
            int idx;
            for(idx = 0; idx < data.part(0).length(); idx++)
            {
                inL[idx] = x[(idx << 1) + 0];
                inR[idx] = x[(idx << 1) + 1];
            }
            while(idx < inputBlockSize)
            {
                inL[idx] = 0.0;
                inR[idx] = 0.0;
                idx++;
            }

            int outLenL, outLenR;
            const float *upL = upscaleL.upscaleSingleOnDevice(inL, inputBlockSize, outLenL);
            ASSERT_FALSE(upL == NULL);
            ASSERT_EQ(outLenL, upscaleL.noOutputSamples());
            const float *upR = upscaleR.upscaleSingleOnDevice(inR, inputBlockSize, outLenR);
            ASSERT_FALSE(upR == NULL);
            ASSERT_EQ(outLenR, upscaleL.noOutputSamples());

            ASSERT_TRUE(copyCUDAMemory(&upLBlock[blockIdx * upscaleL.noOutputSamples()], upL, upscaleL.noOutputSamples() * sizeof(tfloat32)));
            ASSERT_TRUE(copyCUDAMemory(&upRBlock[blockIdx * upscaleR.noOutputSamples()], upR, upscaleR.noOutputSamples() * sizeof(tfloat32)));
            blockIdx++;
        }
        data.reset();

        if(blockIdx >= numberOfUpscalePerOp || (!loop && blockIdx > 1))
        {
            // Trellis block partitioning works in 1-bit DSD samples, the packed output in bytes.
            int noDSDSamples = upscaleL.noOutputSamples() * blockIdx;
            int noOutSamples = noDSDSamples / 8;

            ASSERT_LE(amountExpect + noOutSamples, totalNoOutputBlockDSDBytes);

            engine::copySDMTrellisCUDABlockData(pTrellisGPU_L, &trellisCPU_L);
            engine::sdmTrellisCUDACalcBlockSize(&trellisCPU_L, noDSDSamples);
            engine::copySDMTrellisCUDABlockData(&trellisCPU_L, pTrellisGPU_L);
            ASSERT_TRUE(engine::reallocIfRequiredSDMTrellisCUDABlockOuput(&trellisCPU_L, pOutVGPU_L));
            ASSERT_TRUE(engine::runSDMTrellis(pTrellisGPU_L, upLBlock, pOutVGPU_L, trellisCPU_L.noBlocks, true));
            ASSERT_TRUE(engine::sdmTrellisCUDAFindSplices(pTrellisGPU_L, pOutVGPU_L, trellisCPU_L.noBlocks));
            ASSERT_TRUE(engine::sdmTrellisCUDAPack(pTrellisGPU_L, pOutVGPU_L, &expectL[amountExpect], noOutSamples, true));

            engine::copySDMTrellisCUDABlockData(pTrellisGPU_R, &trellisCPU_R);
            engine::sdmTrellisCUDACalcBlockSize(&trellisCPU_R, noDSDSamples);
            engine::copySDMTrellisCUDABlockData(&trellisCPU_R, pTrellisGPU_R);
            ASSERT_TRUE(engine::reallocIfRequiredSDMTrellisCUDABlockOuput(&trellisCPU_R, pOutVGPU_R));
            ASSERT_TRUE(engine::runSDMTrellis(pTrellisGPU_R, upRBlock, pOutVGPU_R, trellisCPU_R.noBlocks, true));
            ASSERT_TRUE(engine::sdmTrellisCUDAFindSplices(pTrellisGPU_R, pOutVGPU_R, trellisCPU_R.noBlocks));
            ASSERT_TRUE(engine::sdmTrellisCUDAPack(pTrellisGPU_R, pOutVGPU_R, &expectR[amountExpect], noOutSamples, true));

            amountExpect += noOutSamples;
            blockIdx = 0;
        }
    }

    EXPECT_EQ(amount, amountExpect);
    EXPECT_TRUE(engine::sdmTestDSDStreamsEquivalent(outL, expectL, static_cast<int>(amount), dsdTimes));
    EXPECT_TRUE(engine::sdmTestDSDStreamsEquivalent(outR, expectR, static_cast<int>(amount), dsdTimes));

    // The buffers are freed by the CodecRunBuffers guard on every exit path.
    delete codec;
}

//-------------------------------------------------------------------------------------------

TEST(PCMToDSDTrellis, runCodecOnTrellis_DSD64_CUDA)
{
    testPCMToDSDTrellisCodecRun(64, engine::PCMToDSD::ComputeMethod::e_computeMethodCUDA);
}

TEST(PCMToDSDTrellis, runCodecOnTrellis_DSD128_CUDA)
{
    testPCMToDSDTrellisCodecRun(128, engine::PCMToDSD::ComputeMethod::e_computeMethodCUDA);
}

TEST(PCMToDSDTrellis, runCodecOnTrellis_DSD256_CUDA)
{
    testPCMToDSDTrellisCodecRun(256, engine::PCMToDSD::ComputeMethod::e_computeMethodCUDA);
}

TEST(PCMToDSDTrellis, runCodecOnTrellis_DSD512_CUDA)
{
    // Two DSD512 trellises do not fit this PC's GPU; the user decided to skip it 2026-12-31.
    GTEST_SKIP() << "Not enough GPU memory for two DSD512 trellises on this PC";
    testPCMToDSDTrellisCodecRun(512, engine::PCMToDSD::ComputeMethod::e_computeMethodCUDA);
}

//-------------------------------------------------------------------------------------------

TEST(PCMToDSDTrellis, runCodecOnTrellis_DSD64_CPU)
{
    testPCMToDSDTrellisCodecRun(64, engine::PCMToDSD::ComputeMethod::e_computeMethodCPU);
}

TEST(PCMToDSDTrellis, runCodecOnTrellis_DSD128_CPU)
{
    testPCMToDSDTrellisCodecRun(128, engine::PCMToDSD::ComputeMethod::e_computeMethodCPU);
}

TEST(PCMToDSDTrellis, runCodecOnTrellis_DSD256_CPU)
{
	testPCMToDSDTrellisCodecRun(256, engine::PCMToDSD::ComputeMethod::e_computeMethodCPU);
}

TEST(PCMToDSDTrellis, runCodecOnTrellis_DSD512_CPU)
{
	testPCMToDSDTrellisCodecRun(512, engine::PCMToDSD::ComputeMethod::e_computeMethodCPU);
}

//-------------------------------------------------------------------------------------------
#endif
//-------------------------------------------------------------------------------------------

void testPCMToDSDTrellisCodecProfileRun(const int dsdTimes, engine::PCMToDSD::ComputeMethod computeMethod)
{
	const int c_trellisOrder = engine::PCMToDSDTrellis::c_defaultTrellisOrder;
    const int c_prefBlockSamples = engine::PCMToDSDTrellis::c_defaultOutSamplesPerBlock;

#if defined(OMEGA_CUDA)
    if(computeMethod == engine::PCMToDSD::ComputeMethod::e_computeMethodCUDA && initCUDAOmega() < 0)
        GTEST_SKIP() << "No CUDA device available";
#endif

    track::model::TrackDBTestEnviroment *testEnv = track::model::TrackDBTestEnviroment::instance();
    QString sourceFileName = common::DiskOps::mergeName(testEnv->getDBDirectory(), "kiss2sec_org.wav");
	//QString sourceFileName = "D:\\Development\\Temp\\dsd\\chopin1.wav";
    ASSERT_TRUE(common::DiskOps::exist(sourceFileName));
    engine::Codec *codec = engine::Codec::get(sourceFileName);
    ASSERT_TRUE(codec != nullptr);
    ASSERT_TRUE(codec->init());
    ASSERT_EQ(codec->noChannels(), 2);

    engine::PCMToDSDTrellis trellisL(computeMethod);
    ASSERT_TRUE(trellisL.initInterleaved(codec->frequency(), dsdTimes, engine::e_SampleDSD8LSB, 0, 2));
    engine::PCMToDSDTrellis trellisR(computeMethod);
    ASSERT_TRUE(trellisR.initInterleaved(codec->frequency(), dsdTimes, engine::e_SampleDSD8LSB, 1, 2));
    const int c_noBlocks = trellisL.numberOfBlocks();

    engine::PCMUpscale upscaleL;
	ASSERT_TRUE(upscaleL.init(codec->frequency(), dsdTimes));
	const size_t totalNoInputSamples = static_cast<size_t>(static_cast<double>(codec->frequency()) * static_cast<double>(codec->length()));
	const size_t totalNoOutputSamples = totalNoInputSamples * dsdTimes;
	size_t totalNoOutputBlockSamples = totalNoOutputSamples / upscaleL.noOutputSamples();
	if(totalNoOutputSamples % upscaleL.noOutputSamples())
		totalNoOutputBlockSamples++;
	totalNoOutputBlockSamples *= upscaleL.noOutputSamples();
	size_t totalNoOutputBlockDSDBytes = totalNoOutputBlockSamples / 8;
    const int inputBlockSize = upscaleL.noInputSamples();

    engine::RData data(inputBlockSize, codec->noChannels(), codec->noChannels());

    size_t amount = 0;
    bool loop = true;
    while(loop && amount < totalNoOutputBlockDSDBytes)
    {
        loop = codec->next(data);
        if(data.noParts() > 0)
        {
            trellisL.push(data.partData(0), data.part(0).length());
            trellisR.push(data.partData(0), data.part(0).length());
        }
        data.reset();
        ASSERT_EQ(trellisL.available(), trellisR.available());
        int avail = trellisL.available() / sizeof(sample_t);
        if(avail > 0)
        {
            uint8_t *out = new uint8_t [2 * sizeof(sample_t) * avail];
            trellisL.pullInterleaved(reinterpret_cast<sample_t *>(out), avail);
            trellisR.pullInterleaved(reinterpret_cast<sample_t *>(out), avail);
            delete [] out;
        }
    }
    trellisL.finalise();
    trellisR.finalise();
    ASSERT_EQ(trellisL.available(), trellisR.available());
    int avail = trellisL.available() / sizeof(sample_t);
    if(avail > 0)
    {
        uint8_t *out = new uint8_t [2 * sizeof(sample_t) * avail];
        trellisL.pullInterleaved(reinterpret_cast<sample_t *>(out), avail);
        trellisR.pullInterleaved(reinterpret_cast<sample_t *>(out), avail);
        delete [] out;
    }
}

//-------------------------------------------------------------------------------------------
#if defined(OMEGA_CUDA)

TEST(PCMToDSDTrellis, profileRunCodecOnTrellis_DSD64_CUDA)
{
    testPCMToDSDTrellisCodecProfileRun(64, engine::PCMToDSD::ComputeMethod::e_computeMethodCUDA);
}

#endif
//-------------------------------------------------------------------------------------------
// The joins in the conversion. A tone goes through the whole conversion at a given input
// rate, the DSD is demodulated back to the base rate and measured against the tone it
// should be. A join that is not right, between filter blocks, trellis blocks or launches,
// leaves a residual far above the modulator's noise in the windows around it, at a fixed
// period. The worst windows are printed with their times and their offsets into a trellis
// block. A clean conversion measures about -100dB overall and -85dB to -88dB in the worst
// windows, at the block joins, at every rate. When the trellis sized its blocks by the DSD
// rate instead of the filter bank's upscale factor (fixed 2026-12-06), 96kHz measured -36dB
// at every launch, a click every 0.68s, and 192kHz no tone at all.
//-------------------------------------------------------------------------------------------

namespace
{

constexpr double c_sinePi = 3.14159265358979323846;
constexpr int c_sineLPSections = 4;

// 8th order Butterworth low pass, 4 biquads, as SDMTestUtils uses for the audio band.
class SineTestLowPass
{
    public:
        SineTestLowPass(double cutoff, double fs)
        {
            const double w0 = 2.0 * c_sinePi * cutoff / fs;
            const double cw = cos(w0);
            for(int k = 0; k < c_sineLPSections; k++)
            {
                double Q = 1.0 / (2.0 * cos(static_cast<double>(2 * k + 1) * c_sinePi / (4.0 * c_sineLPSections)));
                double alpha = sin(w0) / (2.0 * Q);
                double a0 = 1.0 + alpha;
                m_b0[k] = ((1.0 - cw) / 2.0) / a0;
                m_b1[k] = (1.0 - cw) / a0;
                m_b2[k] = ((1.0 - cw) / 2.0) / a0;
                m_a1[k] = (-2.0 * cw) / a0;
                m_a2[k] = (1.0 - alpha) / a0;
                m_z[2 * k] = 0.0;
                m_z[2 * k + 1] = 0.0;
            }
        }

        double step(double x)
        {
            for(int k = 0; k < c_sineLPSections; k++)
            {
                double y = m_b0[k] * x + m_z[2 * k];
                m_z[2 * k] = m_b1[k] * x - m_a1[k] * y + m_z[2 * k + 1];
                m_z[2 * k + 1] = m_b2[k] * x - m_a2[k] * y;
                x = y;
            }
            return x;
        }

    private:
        double m_b0[c_sineLPSections], m_b1[c_sineLPSections], m_b2[c_sineLPSections];
        double m_a1[c_sineLPSections], m_a2[c_sineLPSections];
        double m_z[2 * c_sineLPSections];
};

double sineTestDB(double rms)
{
    return (rms > 1.0e-15) ? 20.0 * log10(rms) : -300.0;
}

// The bits, the first in bit 0 of each byte, down to one sample per dsdTimes of them.
std::vector<double> sineTestDemodulate(const std::vector<uint8_t>& dsd, int dsdTimes, int dsdRate)
{
    SineTestLowPass lp(20000.0, static_cast<double>(dsdRate));
    std::vector<double> y;
    long long bitIdx = 0;
    for(size_t i = 0; i < dsd.size(); i++)
    {
        for(int k = 0; k < 8; k++)
        {
            double v = lp.step(((dsd[i] >> k) & 1) ? 1.0 : -1.0);
            if((bitIdx % dsdTimes) == 0)
            {
                y.push_back(v);
            }
            bitIdx++;
        }
    }
    return y;
}

struct SineTestResult
{
    // Residual of a window of 1ms. The worst window is the first.
    struct Win { double rms; int start; };
    std::vector<Win> wins;
    double signalRMS;
    double residualRMS;
    double medianRMS;
};

// Fits the tone between the two samples, past the filter and trellis warm up, and measures what
// is left without it.
SineTestResult sineTestAnalyse(const std::vector<double>& y, int baseRate, double tone, int fitStart, int fitEnd)
{
    double I = 0.0, Q = 0.0;
    for(int n = fitStart; n < fitEnd; n++)
    {
        double t = static_cast<double>(n) / static_cast<double>(baseRate);
        I += y[n] * cos(2.0 * c_sinePi * tone * t);
        Q += y[n] * sin(2.0 * c_sinePi * tone * t);
    }
    const double N = static_cast<double>(fitEnd - fitStart);
    const double a = 2.0 * I / N, b = 2.0 * Q / N;
    const double signalRMS = sqrt((a * a + b * b) / 2.0);

    // Residual, overall and in 1ms windows.
    const int window = baseRate / 1000;
    std::vector<SineTestResult::Win> wins;
    double sumAll = 0.0, sumWin = 0.0;
    int noWin = 0, winStart = fitStart;
    for(int n = fitStart; n < fitEnd; n++)
    {
        double t = static_cast<double>(n) / static_cast<double>(baseRate);
        double r = y[n] - (a * cos(2.0 * c_sinePi * tone * t) + b * sin(2.0 * c_sinePi * tone * t));
        sumAll += r * r;
        sumWin += r * r;
        noWin++;
        if(noWin == window)
        {
            SineTestResult::Win w;
            w.rms = sqrt(sumWin / static_cast<double>(window));
            w.start = winStart;
            wins.push_back(w);
            sumWin = 0.0;
            noWin = 0;
            winStart = n + 1;
        }
    }
    const double residualRMS = sqrt(sumAll / N);
    std::sort(wins.begin(), wins.end(), [](const SineTestResult::Win& p, const SineTestResult::Win& q) { return p.rms > q.rms; });

    // Median window level, as the floor the worst windows are measured against.
    const double medianRMS = wins[wins.size() / 2].rms;

    SineTestResult result;
    result.wins = wins;
    result.signalRMS = signalRMS;
    result.residualRMS = residualRMS;
    result.medianRMS = medianRMS;
    return result;
}

}

void testPCMToDSDTrellisSineResidual(int inputFrequency, int dsdTimes, double amplitude, double seconds, double worstLimitDB,
    engine::PCMToDSD::ComputeMethod computeMethod = engine::PCMToDSD::ComputeMethod::e_computeMethodCUDA, double residualLimitDB = 0.0)
{

#if defined(OMEGA_CUDA)
    if(computeMethod == engine::PCMToDSD::ComputeMethod::e_computeMethodCUDA && initCUDAOmega() < 0)
        GTEST_SKIP() << "No CUDA device available";
#endif

    const double c_tone = 1000.0;
    engine::PCMToDSDTrellis trellis(computeMethod);
    ASSERT_TRUE(trellis.initInterleaved(inputFrequency, dsdTimes, engine::e_SampleDSD8LSB, 0, 1));
    const int dsdRate = trellis.outputFrequency();
    const int baseRate = dsdRate / dsdTimes;
    const int blockBits = trellis.outputSamplersPerBlock();

    std::vector<uint8_t> dsd;
    std::vector<uint8_t> pullBuf;
    auto pullAll = [&]()
    {
        int avail = trellis.available() / sizeof(sample_t);
        if(avail > 0)
        {
            pullBuf.resize(static_cast<size_t>(avail) * sizeof(sample_t));
            int got = trellis.pullInterleaved(reinterpret_cast<sample_t *>(pullBuf.data()), avail);
            dsd.insert(dsd.end(), pullBuf.begin(), pullBuf.begin() + static_cast<size_t>(got) * sizeof(sample_t));
        }
    };

    const int noInput = static_cast<int>(seconds * inputFrequency);
    const int chunk = 2048;
    std::vector<sample_t> x(chunk);
    for(int pos = 0; pos < noInput; pos += chunk)
    {
        int n = ((noInput - pos) < chunk) ? (noInput - pos) : chunk;
        for(int i = 0; i < n; i++)
        {
            x[i] = amplitude * sin(2.0 * c_sinePi * c_tone * static_cast<double>(pos + i) / static_cast<double>(inputFrequency));
        }
        trellis.push(x.data(), n);
        pullAll();
    }
    trellis.finalise();
    pullAll();

    // Demodulate to one sample per dsdTimes bits, the base rate.
    const std::vector<double> y = sineTestDemodulate(dsd, dsdTimes, dsdRate);
    ASSERT_GT(static_cast<int>(y.size()), 2 * baseRate);

    const SineTestResult result = sineTestAnalyse(y, baseRate, c_tone, baseRate, static_cast<int>(y.size()) - baseRate / 10);
    const std::vector<SineTestResult::Win>& wins = result.wins;
    const double signalRMS = result.signalRMS, residualRMS = result.residualRMS, medianRMS = result.medianRMS;

    fprintf(stdout, "sine %d Hz at %d Hz in, DSD%d (%d Hz): %d bits, signal %.1f dB, residual %.1f dB, median window %.1f dB\n",
        static_cast<int>(c_tone), inputFrequency, dsdTimes, dsdRate, static_cast<int>(dsd.size() * 8), sineTestDB(signalRMS),
        sineTestDB(residualRMS), sineTestDB(medianRMS));
    const int noPrint = (wins.size() < 12) ? static_cast<int>(wins.size()) : 12;
    for(int i = 0; i < noPrint; i++)
    {
        const long long bit = static_cast<long long>(wins[i].start) * dsdTimes;
        fprintf(stdout, "  worst %2d: t=%.4f s  %.1f dB  bit %lld  block %lld offset %lld\n", i, 
            static_cast<double>(wins[i].start) / static_cast<double>(baseRate), sineTestDB(wins[i].rms), bit, bit / blockBits, bit % blockBits);
    }
    EXPECT_LT(sineTestDB(wins[0].rms), worstLimitDB);
    if(residualLimitDB < 0.0)
    {
        EXPECT_LT(sineTestDB(residualRMS), residualLimitDB);
    }
}

//-------------------------------------------------------------------------------------------
#if defined(OMEGA_CUDA)
//-------------------------------------------------------------------------------------------

TEST(PCMToDSDTrellis, sineResidual_44k1_DSD64_CUDA)
{
    testPCMToDSDTrellisSineResidual(44100, 64, 0.5, 4.0, -75.0);
}

TEST(PCMToDSDTrellis, sineResidual_48k_DSD64_CUDA)
{
    testPCMToDSDTrellisSineResidual(48000, 64, 0.5, 4.0, -75.0);
}

TEST(PCMToDSDTrellis, sineResidual_192k_DSD64_CUDA)
{
    testPCMToDSDTrellisSineResidual(192000, 64, 0.5, 4.0, -75.0);
}

TEST(PCMToDSDTrellis, sineResidual_96k_DSD64_CUDA)
{
    testPCMToDSDTrellisSineResidual(96000, 64, 0.5, 4.0, -75.0);
}

TEST(PCMToDSDTrellis, sineResidual_44k1_DSD128_CUDA)
{
	testPCMToDSDTrellisSineResidual(44100, 128, 0.5, 4.0, -75.0);
}

TEST(PCMToDSDTrellis, sineResidual_48k_DSD128_CUDA)
{
	testPCMToDSDTrellisSineResidual(48000, 128, 0.5, 4.0, -75.0);
}

TEST(PCMToDSDTrellis, sineResidual_192k_DSD128_CUDA)
{
	testPCMToDSDTrellisSineResidual(192000, 128, 0.5, 4.0, -75.0);
}

TEST(PCMToDSDTrellis, sineResidual_96k_DSD128_CUDA)
{
	testPCMToDSDTrellisSineResidual(96000, 128, 0.5, 4.0, -75.0);
}

TEST(PCMToDSDTrellis, sineResidual_44k1_DSD256_CUDA)
{
	testPCMToDSDTrellisSineResidual(44100, 256, 0.5, 4.0, -75.0);
}

TEST(PCMToDSDTrellis, sineResidual_48k_DSD256_CUDA)
{
	testPCMToDSDTrellisSineResidual(48000, 256, 0.5, 4.0, -75.0);
}

TEST(PCMToDSDTrellis, sineResidual_192k_DSD256_CUDA)
{
	testPCMToDSDTrellisSineResidual(192000, 256, 0.5, 4.0, -75.0);
}

TEST(PCMToDSDTrellis, sineResidual_96k_DSD256_CUDA)
{
	testPCMToDSDTrellisSineResidual(96000, 256, 0.5, 4.0, -75.0);
}

TEST(PCMToDSDTrellis, sineResidual_44k1_DSD512_CUDA)
{
	testPCMToDSDTrellisSineResidual(44100, 512, 0.5, 4.0, -75.0);
}

TEST(PCMToDSDTrellis, sineResidual_48k_DSD512_CUDA)
{
	testPCMToDSDTrellisSineResidual(48000, 512, 0.5, 4.0, -75.0);
}

TEST(PCMToDSDTrellis, sineResidual_192k_DSD512_CUDA)
{
	testPCMToDSDTrellisSineResidual(192000, 512, 0.5, 4.0, -75.0);
}

TEST(PCMToDSDTrellis, sineResidual_96k_DSD512_CUDA)
{
	testPCMToDSDTrellisSineResidual(96000, 512, 0.5, 4.0, -75.0);
}

TEST(PCMToDSDTrellis, sineResidual_44k1_DSD1024_CUDA)
{
	testPCMToDSDTrellisSineResidual(44100, 1024, 0.5, 4.0, -75.0);
}

TEST(PCMToDSDTrellis, sineResidual_48k_DSD1024_CUDA)
{
	testPCMToDSDTrellisSineResidual(48000, 1024, 0.5, 4.0, -75.0);
}

TEST(PCMToDSDTrellis, sineResidual_192k_DSD1024_CUDA)
{
	testPCMToDSDTrellisSineResidual(192000, 1024, 0.5, 4.0, -75.0);
}

TEST(PCMToDSDTrellis, sineResidual_96k_DSD1024_CUDA)
{
	testPCMToDSDTrellisSineResidual(96000, 1024, 0.5, 4.0, -75.0);
}

//-------------------------------------------------------------------------------------------
#endif
//-------------------------------------------------------------------------------------------
// The CPU path: above DSD64 one filter bank block holds several trellis blocks
// (blocksPerInput() > 1), which the CPU path once mis-counted.
//-------------------------------------------------------------------------------------------

TEST(PCMToDSDTrellis, sineResidual_44k1_DSD64_CPU)
{
    testPCMToDSDTrellisSineResidual(44100, 64, 0.5, 4.0, -75.0, engine::PCMToDSD::ComputeMethod::e_computeMethodCPU);
}

TEST(PCMToDSDTrellis, sineResidual_48k_DSD64_CPU)
{
	testPCMToDSDTrellisSineResidual(48000, 64, 0.5, 4.0, -75.0, engine::PCMToDSD::ComputeMethod::e_computeMethodCPU);
}

TEST(PCMToDSDTrellis, sineResidual_192k_DSD64_CPU)
{
	testPCMToDSDTrellisSineResidual(192000, 64, 0.5, 4.0, -75.0, engine::PCMToDSD::ComputeMethod::e_computeMethodCPU);
}

TEST(PCMToDSDTrellis, sineResidual_96k_DSD64_CPU)
{
	testPCMToDSDTrellisSineResidual(96000, 64, 0.5, 4.0, -75.0, engine::PCMToDSD::ComputeMethod::e_computeMethodCPU);
}

TEST(PCMToDSDTrellis, sineResidual_44k1_DSD128_CPU)
{
    testPCMToDSDTrellisSineResidual(44100, 128, 0.5, 4.0, -75.0, engine::PCMToDSD::ComputeMethod::e_computeMethodCPU);
}

TEST(PCMToDSDTrellis, sineResidual_48k_DSD128_CPU)
{
	testPCMToDSDTrellisSineResidual(48000, 128, 0.5, 4.0, -75.0, engine::PCMToDSD::ComputeMethod::e_computeMethodCPU);
}

TEST(PCMToDSDTrellis, sineResidual_192k_DSD128_CPU)
{
	testPCMToDSDTrellisSineResidual(192000, 128, 0.5, 4.0, -75.0, engine::PCMToDSD::ComputeMethod::e_computeMethodCPU);
}

TEST(PCMToDSDTrellis, sineResidual_96k_DSD128_CPU)
{
	testPCMToDSDTrellisSineResidual(96000, 128, 0.5, 4.0, -75.0, engine::PCMToDSD::ComputeMethod::e_computeMethodCPU);
}

TEST(PCMToDSDTrellis, sineResidual_44k1_DSD256_CPU)
{
	testPCMToDSDTrellisSineResidual(44100, 256, 0.5, 4.0, -75.0, engine::PCMToDSD::ComputeMethod::e_computeMethodCPU);
}

TEST(PCMToDSDTrellis, sineResidual_48k_DSD256_CPU)
{
	testPCMToDSDTrellisSineResidual(48000, 256, 0.5, 4.0, -75.0, engine::PCMToDSD::ComputeMethod::e_computeMethodCPU);
}

TEST(PCMToDSDTrellis, sineResidual_192k_DSD256_CPU)
{
	testPCMToDSDTrellisSineResidual(192000, 256, 0.5, 4.0, -75.0, engine::PCMToDSD::ComputeMethod::e_computeMethodCPU);
}

TEST(PCMToDSDTrellis, sineResidual_96k_DSD256_CPU)
{
	testPCMToDSDTrellisSineResidual(96000, 256, 0.5, 4.0, -75.0, engine::PCMToDSD::ComputeMethod::e_computeMethodCPU);
}

TEST(PCMToDSDTrellis, sineResidual_44k1_DSD512_CPU)
{
	testPCMToDSDTrellisSineResidual(44100, 512, 0.5, 4.0, -75.0, engine::PCMToDSD::ComputeMethod::e_computeMethodCPU);
}

TEST(PCMToDSDTrellis, sineResidual_48k_DSD512_CPU)
{
	testPCMToDSDTrellisSineResidual(48000, 512, 0.5, 4.0, -75.0, engine::PCMToDSD::ComputeMethod::e_computeMethodCPU);
}

TEST(PCMToDSDTrellis, sineResidual_192k_DSD512_CPU)
{
	testPCMToDSDTrellisSineResidual(192000, 512, 0.5, 4.0, -75.0, engine::PCMToDSD::ComputeMethod::e_computeMethodCPU);
}

TEST(PCMToDSDTrellis, sineResidual_96k_DSD512_CPU)
{
	testPCMToDSDTrellisSineResidual(96000, 512, 0.5, 4.0, -75.0, engine::PCMToDSD::ComputeMethod::e_computeMethodCPU);
}

TEST(PCMToDSDTrellis, sineResidual_44k1_DSD1024_CPU)
{
	testPCMToDSDTrellisSineResidual(44100, 1024, 0.5, 4.0, -75.0, engine::PCMToDSD::ComputeMethod::e_computeMethodCPU);
}

TEST(PCMToDSDTrellis, sineResidual_48k_DSD1024_CPU)
{
	testPCMToDSDTrellisSineResidual(48000, 1024, 0.5, 4.0, -75.0, engine::PCMToDSD::ComputeMethod::e_computeMethodCPU);
}

TEST(PCMToDSDTrellis, sineResidual_192k_DSD1024_CPU)
{
	testPCMToDSDTrellisSineResidual(192000, 1024, 0.5, 4.0, -75.0, engine::PCMToDSD::ComputeMethod::e_computeMethodCPU);
}

TEST(PCMToDSDTrellis, sineResidual_96k_DSD1024_CPU)
{
	testPCMToDSDTrellisSineResidual(96000, 1024, 0.5, 4.0, -75.0, engine::PCMToDSD::ComputeMethod::e_computeMethodCPU);
}

//-------------------------------------------------------------------------------------------
// The frequency that a rate is a multiple of. The CPU path did not tell its trellis, which then
// chose the joins of the 48 kHz rates with the filter for 44.1 kHz.
//-------------------------------------------------------------------------------------------

class PCMToDSDTrellisBaseFrequency : public engine::PCMToDSDTrellis
{
	public:
		PCMToDSDTrellisBaseFrequency() : engine::PCMToDSDTrellis(engine::PCMToDSD::e_computeMethodCPU) {}
		int trellisBaseFrequency() const { return m_sdmTrellisBlock.baseFrequency(); }
};

TEST(PCMToDSDTrellis, baseFrequency_CPU)
{
	const struct { int input, base; } c_rates[] = { { 44100, 44100 }, { 88200, 44100 }, { 176400, 44100 },
		{ 48000, 48000 }, { 96000, 48000 }, { 192000, 48000 } };
	for(const auto& rate : c_rates)
	{
		PCMToDSDTrellisBaseFrequency trellis;
		ASSERT_TRUE(trellis.initInterleaved(rate.input, 64, engine::e_SampleDSD8LSB, 0, 1));
		EXPECT_EQ(trellis.trellisBaseFrequency(), rate.base) << rate.input;
	}
}

//-------------------------------------------------------------------------------------------
// One converter per channel, fed from one interleaved buffer as the player does, both at work at
// the same time. seconds of a tone per channel, 1000 Hz, 1500 Hz and so on.
//-------------------------------------------------------------------------------------------

// Pull all that is available of every channel into streams of bytes.
static void trellisTestPull(std::vector<QSharedPointer<engine::PCMToDSDTrellis> >& convs, std::vector<std::vector<uint8_t> >& streams)
{
	const int noChannels = static_cast<int>(convs.size());
	const bool isDSD8 = (convs[0]->dataType() == engine::e_SampleDSD8LSB || convs[0]->dataType() == engine::e_SampleDSD8MSB);
	const int frame = isDSD8 ? 8 : 4;
	int avail = convs[0]->availablePCMSamples();
	for(const auto& conv : convs)
	{
		avail = (std::min)(avail, conv->availablePCMSamples());
	}
	if(avail <= 0)
	{
		return;
	}
	std::vector<uint8_t> out(static_cast<size_t>(avail) * noChannels * frame);
	for(int ch = 0; ch < noChannels; ch++)
	{
		ASSERT_EQ(convs[ch]->pullInterleaved(reinterpret_cast<sample_t *>(out.data()), avail), avail);
	}
	for(int ch = 0; ch < noChannels; ch++)
	{
		for(int i = 0; i < avail; i++)
		{
			const uint8_t *x = &out[((static_cast<size_t>(i) * noChannels) + ch) * frame];
			streams[ch].insert(streams[ch].end(), x, x + frame);
		}
	}
}

static std::vector<sample_t> trellisTestTones(int frequency, int noSamples, int noChannels)
{
	std::vector<sample_t> x(static_cast<size_t>(noSamples) * noChannels);
	for(int ch = 0; ch < noChannels; ch++)
	{
		const double step = 2.0 * c_sinePi * (1000.0 + (500.0 * ch)) / static_cast<double>(frequency);
		for(int i = 0; i < noSamples; i++)
		{
			x[(static_cast<size_t>(i) * noChannels) + ch] = 0.5 * sin(step * static_cast<double>(i));
		}
	}
	return x;
}

static void trellisTestConvert(engine::PCMToDSD::ComputeMethod method, const std::vector<sample_t>& x, int frequency, int dsdTimes,
	engine::CodecDataType dataType, int noChannels, std::vector<std::vector<uint8_t> >& streams)
{
	std::vector<QSharedPointer<engine::PCMToDSDTrellis> > convs;
	streams.assign(noChannels, std::vector<uint8_t>());
	for(int ch = 0; ch < noChannels; ch++)
	{
		QSharedPointer<engine::PCMToDSDTrellis> conv(new engine::PCMToDSDTrellis(method));
		ASSERT_TRUE(conv->initInterleaved(frequency, dsdTimes, dataType, ch, noChannels));
		ASSERT_EQ(conv->computeMethod(), method);
		convs.push_back(conv);
	}
	const int noSamples = static_cast<int>(x.size()) / noChannels;
	const int c_chunk = 2048;
	for(int pos = 0; pos < noSamples; pos += c_chunk)
	{
		for(auto& conv : convs)
		{
			conv->push(&x[static_cast<size_t>(pos) * noChannels], (std::min)(c_chunk, noSamples - pos));
		}
		trellisTestPull(convs, streams);
	}
	for(auto& conv : convs)
	{
		conv->finalise();
	}
	trellisTestPull(convs, streams);
	for(auto& conv : convs)
	{
		EXPECT_EQ(conv->available(), 0);
	}
}

static void testTrellisStereo(engine::PCMToDSD::ComputeMethod method, int frequency, int dsdTimes)
{
	const int c_noChannels = 2;
	std::vector<std::vector<uint8_t> > streams;
	trellisTestConvert(method, trellisTestTones(frequency, 3 * frequency, c_noChannels), frequency, dsdTimes, engine::e_SampleDSD8LSB,
		c_noChannels, streams);
	ASSERT_FALSE(::testing::Test::HasFatalFailure());
	const int baseRate = engine::PCMToDSD::baseFrequency(frequency);
	for(int ch = 0; ch < c_noChannels; ch++)
	{
		const std::vector<double> y = sineTestDemodulate(streams[ch], dsdTimes, baseRate * dsdTimes);
		ASSERT_GT(static_cast<int>(y.size()), 2 * baseRate);
		// A trace of the other channel would be left in the residual.
		const SineTestResult result = sineTestAnalyse(y, baseRate, 1000.0 + (500.0 * ch), baseRate / 2, static_cast<int>(y.size()) - (baseRate / 5));
		printf("stereo %d Hz to DSD%d channel %d: signal %.1f dB, residual %.1f dB, worst window %.1f dB\n", frequency, dsdTimes, ch,
			sineTestDB(result.signalRMS), sineTestDB(result.residualRMS), sineTestDB(result.wins[0].rms));
		EXPECT_GT(sineTestDB(result.signalRMS), -20.0);
		EXPECT_LT(sineTestDB(result.wins[0].rms), -75.0);
	}
}

TEST(PCMToDSDTrellis, stereo_CPU)
{
	testTrellisStereo(engine::PCMToDSD::e_computeMethodCPU, 44100, 64);
	testTrellisStereo(engine::PCMToDSD::e_computeMethodCPU, 192000, 64);
	testTrellisStereo(engine::PCMToDSD::e_computeMethodCPU, 44100, 512);
	testTrellisStereo(engine::PCMToDSD::e_computeMethodCPU, 192000, 512);
}

//-------------------------------------------------------------------------------------------
// A stage that fails in the second of four passes, or in all of them. m_isRunning and the stages
// belong to the thread of the trellis, noPasses is read after it has ended its work.
//-------------------------------------------------------------------------------------------

class PCMToDSDTrellisFailing : public engine::PCMToDSDTrellis
{
	public:
		enum Failure { e_none, e_filterBank, e_trellisOnce, e_trellis, e_splices, e_packing, e_everyPass, e_setUp };

		PCMToDSDTrellisFailing(ComputeMethod method, Failure failure) : engine::PCMToDSDTrellis(method), m_failure(failure), m_pass(0), m_noTries(0) {}
		virtual ~PCMToDSDTrellisFailing()
		{
			// Before the functions below are gone, which the thread calls.
			done();
		}

		int inputBlocksPerPass() const { return (numberOfBlocks() + blocksPerInput() - 1) / blocksPerInput(); }
		int noPasses() const { return m_pass; }

	protected:
		Failure m_failure;
		int m_pass;
		int m_noTries;

		// The first stage of every pass.
		bool isFilterBankFailure()
		{
			m_pass++;
			m_noTries = 0;
			return (m_failure == e_filterBank && m_pass == 2) || m_failure == e_everyPass;
		}
		bool isTrellisFailure()
		{
			m_noTries++;
			return m_pass == 2 && (m_failure == e_trellis || (m_failure == e_trellisOnce && m_noTries == 1));
		}
		// What a failed filter carries to the next block can be anything.
		static std::vector<double *> garbage(const std::vector<double *>& inputs, int noSamples)
		{
			for(double *in : inputs)
			{
				std::fill(in, in + noSamples, 1.0e6);
			}
			return inputs;
		}

		virtual bool upscaleCPU(const std::vector<double *>& inputs)
		{
			if(isFilterBankFailure())
			{
				engine::PCMToDSDTrellis::upscaleCPU(garbage(inputs, noInputSamples()));
				return false;
			}
			return engine::PCMToDSDTrellis::upscaleCPU(inputs);
		}
		virtual bool runTrellisCPU(int noSamples)
		{
			// The run changes the state of the trellis even so.
			const bool res = engine::PCMToDSDTrellis::runTrellisCPU(noSamples);
			return res && !isTrellisFailure();
		}
#if defined(OMEGA_CUDA)
		virtual bool upscaleCUDA(const std::vector<double *>& inputs)
		{
			if(isFilterBankFailure())
			{
				engine::PCMToDSDTrellis::upscaleCUDA(garbage(inputs, noInputSamples()));
				return false;
			}
			return engine::PCMToDSDTrellis::upscaleCUDA(inputs);
		}
		virtual bool runTrellisCUDA(int noBlocks)
		{
			return !isTrellisFailure() && engine::PCMToDSDTrellis::runTrellisCUDA(noBlocks);
		}
		virtual bool findSplicesCUDA(int noBlocks)
		{
			return !(m_failure == e_splices && m_pass == 2) && engine::PCMToDSDTrellis::findSplicesCUDA(noBlocks);
		}
		virtual bool packCUDA(int noBytes, std::vector<uint8_t *>& outputs)
		{
			const bool res = engine::PCMToDSDTrellis::packCUDA(noBytes, outputs);
			return res && !(m_failure == e_packing && m_pass == 2);
		}
#endif
#if defined(OMEGA_MACOSX)
		virtual bool initSDMMetal()
		{
			return m_failure != e_setUp && engine::PCMToDSDTrellis::initSDMMetal();
		}
		virtual bool upscaleMetal(const std::vector<double *>& inputs)
		{
			if(isFilterBankFailure())
			{
				engine::PCMToDSDTrellis::upscaleMetal(garbage(inputs, noInputSamples()));
				return false;
			}
			return engine::PCMToDSDTrellis::upscaleMetal(inputs);
		}
		virtual bool runTrellisMetal(int noBlocks)
		{
			return !isTrellisFailure() && engine::PCMToDSDTrellis::runTrellisMetal(noBlocks);
		}
		virtual bool findSplicesMetal(int noBlocks)
		{
			return !(m_failure == e_splices && m_pass == 2) && engine::PCMToDSDTrellis::findSplicesMetal(noBlocks);
		}
		virtual bool packMetal(int noBytes, const std::vector<uint8_t *>& outputs)
		{
			const bool res = engine::PCMToDSDTrellis::packMetal(noBytes, outputs);
			return res && !(m_failure == e_packing && m_pass == 2);
		}
#endif
#if defined(OMEGA_VULKAN)
		virtual bool initSDMVulkan()
		{
			return m_failure != e_setUp && engine::PCMToDSDTrellis::initSDMVulkan();
		}
		virtual bool upscaleVulkan(const std::vector<double *>& inputs)
		{
			if(isFilterBankFailure())
			{
				engine::PCMToDSDTrellis::upscaleVulkan(garbage(inputs, noInputSamples()));
				return false;
			}
			return engine::PCMToDSDTrellis::upscaleVulkan(inputs);
		}
		virtual bool runTrellisVulkan(int noBlocks)
		{
			return !isTrellisFailure() && engine::PCMToDSDTrellis::runTrellisVulkan(noBlocks);
		}
		virtual bool findSplicesVulkan(int noBlocks)
		{
			return !(m_failure == e_splices && m_pass == 2) && engine::PCMToDSDTrellis::findSplicesVulkan(noBlocks);
		}
		virtual bool packVulkan(int noBytes, const std::vector<uint8_t *>& outputs)
		{
			const bool res = engine::PCMToDSDTrellis::packVulkan(noBytes, outputs);
			return res && !(m_failure == e_packing && m_pass == 2);
		}
#endif
};

static void trellisTestFailure(engine::PCMToDSD::ComputeMethod method, int dsdTimes, PCMToDSDTrellisFailing::Failure failure,
	std::vector<uint8_t>& stream, size_t& passBytes, engine::PCMToDSD::ComputeMethod *pUsed = nullptr)
{
	const int c_frequency = 44100, c_noPasses = 4;
	std::vector<QSharedPointer<engine::PCMToDSDTrellis> > convs;
	QSharedPointer<PCMToDSDTrellisFailing> conv(new PCMToDSDTrellisFailing(method, failure));
	ASSERT_TRUE(conv->initInterleaved(c_frequency, dsdTimes, engine::e_SampleDSD8LSB, 0, 1));
	convs.push_back(conv);
	if(pUsed != nullptr)
	{
		*pUsed = conv->computeMethod();
	}
	const int noSamples = c_noPasses * conv->inputBlocksPerPass() * conv->noInputSamples();
	passBytes = static_cast<size_t>(noSamples / c_noPasses) * dsdTimes / 8;
	std::vector<sample_t> x = trellisTestTones(c_frequency, noSamples, 1);
	conv->push(x.data(), noSamples);
	conv->finalise();
	std::vector<std::vector<uint8_t> > streams(1);
	// The input is pushed at once, so this waits for all four passes. It hung before.
	trellisTestPull(convs, streams);
	EXPECT_EQ(conv->available(), 0);
	EXPECT_EQ(conv->noPasses(), c_noPasses);
	stream.swap(streams[0]);
	ASSERT_EQ(stream.size(), c_noPasses * passBytes);
}

static bool trellisTestIsSilent(const std::vector<uint8_t>& stream, size_t from, size_t to)
{
	return std::all_of(stream.begin() + from, stream.begin() + to, [](uint8_t b) { return b == 0x69; });
}

static void testTrellisFailures(engine::PCMToDSD::ComputeMethod method, int dsdTimes, const std::vector<PCMToDSDTrellisFailing::Failure>& failures)
{
	size_t passBytes = 0;
	std::vector<uint8_t> good;
	trellisTestFailure(method, dsdTimes, PCMToDSDTrellisFailing::e_none, good, passBytes);
	ASSERT_FALSE(::testing::Test::HasFatalFailure());
	for(PCMToDSDTrellisFailing::Failure failure : failures)
	{
		SCOPED_TRACE(::testing::Message() << "failure " << static_cast<int>(failure) << " at DSD" << dsdTimes);
		std::vector<uint8_t> stream;
		trellisTestFailure(method, dsdTimes, failure, stream, passBytes);
		ASSERT_FALSE(::testing::Test::HasFatalFailure());
		if(failure == PCMToDSDTrellisFailing::e_trellisOnce)
		{
			EXPECT_TRUE(stream == good);
			continue;
		}
		if(failure == PCMToDSDTrellisFailing::e_everyPass)
		{
			EXPECT_TRUE(trellisTestIsSilent(stream, 0, stream.size()));
			continue;
		}
		EXPECT_TRUE(std::equal(stream.begin(), stream.begin() + passBytes, good.begin()));
		EXPECT_TRUE(trellisTestIsSilent(stream, passBytes, 2 * passBytes));
		// From one input block into the third pass on. The tone is fitted from there, so what is
		// left of it anywhere is in the residual.
		const int c_baseRate = 44100, c_inputBlock = 2048;
		const int passSamples = static_cast<int>(passBytes * 8 / dsdTimes);
		const std::vector<double> y = sineTestDemodulate(stream, dsdTimes, c_baseRate * dsdTimes);
		const SineTestResult result = sineTestAnalyse(y, c_baseRate, 1000.0, (2 * passSamples) + c_inputBlock, 4 * passSamples);
		printf("DSD%d, failure %d: afterwards signal %.1f dB, worst window %.1f dB\n", dsdTimes, static_cast<int>(failure),
			sineTestDB(result.signalRMS), sineTestDB(result.wins[0].rms));
		EXPECT_GT(sineTestDB(result.signalRMS), -20.0);
		// -74.0 dB: the user decided 2026-12-31 that -74 against -75 is float rounding.
		EXPECT_LT(sineTestDB(result.wins[0].rms), -74.0);
	}
}

TEST(PCMToDSDTrellis, failure_CPU)
{
	const std::vector<PCMToDSDTrellisFailing::Failure> c_failures = { PCMToDSDTrellisFailing::e_filterBank, PCMToDSDTrellisFailing::e_trellis,
		PCMToDSDTrellisFailing::e_everyPass };
	testTrellisFailures(engine::PCMToDSD::e_computeMethodCPU, 64, c_failures);
	testTrellisFailures(engine::PCMToDSD::e_computeMethodCPU, 512, c_failures);
}

#if defined(OMEGA_CUDA)
//-------------------------------------------------------------------------------------------

TEST(PCMToDSDTrellis, failure_CUDA)
{
	if(!engine::PCMToDSDTrellis::isComputeMethodAvailable(engine::PCMToDSD::e_computeMethodCUDA))
	{
		GTEST_SKIP() << "No GPU for CUDA";
	}
	const std::vector<PCMToDSDTrellisFailing::Failure> c_failures = { PCMToDSDTrellisFailing::e_filterBank, PCMToDSDTrellisFailing::e_trellisOnce,
		PCMToDSDTrellisFailing::e_trellis, PCMToDSDTrellisFailing::e_splices, PCMToDSDTrellisFailing::e_packing, PCMToDSDTrellisFailing::e_everyPass };
	testTrellisFailures(engine::PCMToDSD::e_computeMethodCUDA, 64, c_failures);
	testTrellisFailures(engine::PCMToDSD::e_computeMethodCUDA, 512, c_failures);
}

#endif
#if defined(OMEGA_CUDA) || defined(OMEGA_MACOSX) || defined(OMEGA_VULKAN)
//-------------------------------------------------------------------------------------------
// The tests of the GPU methods other than CUDA, which came first and has its own above.
//-------------------------------------------------------------------------------------------

#define SKIP_WITHOUT(method) \
	if(!engine::PCMToDSDTrellis::isComputeMethodAvailable(method)) \
	{ \
		GTEST_SKIP() << "No GPU for it"; \
	}

// The memory of the program in megabytes, without that of a GPU of its own.
static double trellisTestMemoryMB()
{
#if defined(OMEGA_MACOSX)
	task_vm_info_data_t info;
	mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
	if(task_info(mach_task_self(), TASK_VM_INFO, reinterpret_cast<task_info_t>(&info), &count) == KERN_SUCCESS)
	{
		return static_cast<double>(info.phys_footprint) / 1048576.0;
	}
#elif defined(OMEGA_LINUX)
	std::ifstream file("/proc/self/status");
	for(std::string line; std::getline(file, line); )
	{
		if(!line.compare(0, 6, "VmRSS:"))
		{
			return atof(line.c_str() + 6) / 1024.0;
		}
	}
#endif
	return 0.0;
}

// The memory of the GPU that the program has, where the test can ask for it.
static double trellisTestGPUMemoryMB(engine::PCMToDSD::ComputeMethod method)
{
#if defined(OMEGA_VULKAN)
	if(method == engine::PCMToDSD::e_computeMethodVulkan)
	{
		return static_cast<double>(engine::omegaVulkanMemoryUsed()) / 1048576.0;
	}
#endif
	(void)method;
	return 0.0;
}

//-------------------------------------------------------------------------------------------
// The whole chain for two channels, with the input kept two passes ahead. noBlocks, samples (per block)
// and noPaths take the place of what the class chooses if they are not 0.
//-------------------------------------------------------------------------------------------

class PCMToDSDTrellisShaped : public engine::PCMToDSDTrellis
{
	public:
		PCMToDSDTrellisShaped(ComputeMethod method, int noBlocks, int samples, int noPaths) : engine::PCMToDSDTrellis(method),
			m_shapeBlocks(noBlocks), m_shapeSamples(samples), m_shapePaths(noPaths) {}
		virtual ~PCMToDSDTrellisShaped() { done(); }
		int noPaths() const { return m_is32Lane ? 16 : 32; }

	protected:
		int m_shapeBlocks, m_shapeSamples, m_shapePaths;

		virtual void setDefaultForTrellis(int noChannels)
		{
			engine::PCMToDSDTrellis::setDefaultForTrellis(noChannels);
			m_noBlocks = (m_shapeBlocks) ? m_shapeBlocks : m_noBlocks;
			m_outSamplesPerBlock = (m_shapeSamples) ? m_shapeSamples : m_outSamplesPerBlock;
			m_is32Lane = (m_shapePaths) ? (m_shapePaths == 16) : m_is32Lane;
		}
};

static void testTrellisSpeed(engine::PCMToDSD::ComputeMethod method, int dsdTimes, int noBlocks = 0, int samples = 0, int noPaths = 0)
{
	const int c_frequency = 44100, c_noPasses = 5;
		const double memoryBefore = trellisTestMemoryMB(), gpuBefore = trellisTestGPUMemoryMB(method);
		QElapsedTimer timer;
		timer.start();
		QSharedPointer<PCMToDSDTrellisShaped> convs[2];
		for(int ch = 0; ch < 2; ch++)
		{
			convs[ch].reset(new PCMToDSDTrellisShaped(method, noBlocks, samples, noPaths));
			ASSERT_TRUE(convs[ch]->initInterleaved(c_frequency, dsdTimes, engine::e_SampleDSD8LSB, ch, 2));
		}
		const double setUp = timer.nsecsElapsed() * 1.0e-9;
		const int passSamples = convs[0]->numberOfBlocks() / convs[0]->blocksPerInput() * convs[0]->noInputSamples();
		const std::vector<sample_t> x = trellisTestTones(c_frequency, passSamples, 2);
		// 64 bits per frame.
		const int passFrames = passSamples * (dsdTimes / 64);
		std::vector<sample_t> out(static_cast<size_t>(passFrames) * 2);
		timer.restart();
		double first = 0.0, last = 0.0, memory = 0.0, gpu = 0.0;
		int pushed = 0;
		for(int pass = 0; pass < c_noPasses; pass++)
		{
			while(pushed < c_noPasses + 2 && pushed < pass + 3)
			{
				for(auto& conv : convs)
				{
					conv->push(x.data(), passSamples);
				}
				pushed++;
			}
			for(auto& conv : convs)
			{
				ASSERT_EQ(conv->pullInterleaved(out.data(), passFrames), passFrames);
			}
			last = timer.nsecsElapsed() * 1.0e-9;
			if(!pass)
			{
				first = last;
			}
			memory = (std::max)(memory, trellisTestMemoryMB());
		gpu = (std::max)(gpu, trellisTestGPUMemoryMB(method));
		}
		const double seconds = static_cast<double>(passSamples) * (c_noPasses - 1) / c_frequency;
	printf("BENCH chain rate=%d blocks=%d samples=%d paths=%d realtime_stereo=%.2f load=%.1f%% first_pass_s=%.2f set_up_s=%.2f pass_audio_s=%.2f memory_mb=%.0f gpu_mb=%.0f\n",
		dsdTimes, convs[0]->numberOfBlocks(), convs[0]->outputSamplersPerBlock(), convs[0]->noPaths(), seconds / (last - first),
		100.0 * (last - first) / seconds, first, setUp, static_cast<double>(passSamples) / c_frequency, memory - memoryBefore, gpu - gpuBefore);
}

static void testTrellisSpeeds(engine::PCMToDSD::ComputeMethod method)
{
	SKIP_WITHOUT(method);
	for(int dsdTimes : { 64, 128, 256, 512, 1024 })
	{
		testTrellisSpeed(method, dsdTimes);
	}
}

#if defined(OMEGA_CUDA)
TEST(PCMToDSDTrellis, speed_Chain_CUDA)
{
	testTrellisSpeeds(engine::PCMToDSD::e_computeMethodCUDA);
}
#endif

#endif
#if defined(OMEGA_MACOSX) || defined(OMEGA_VULKAN)
//-------------------------------------------------------------------------------------------

// What the program has from malloc.
static double trellisTestHeapMB()
{
#if defined(OMEGA_MACOSX)
	malloc_statistics_t info;
	malloc_zone_statistics(nullptr, &info);
	return static_cast<double>(info.size_in_use) / 1048576.0;
#elif defined(OMEGA_LINUX) && defined(__GLIBC__) && (__GLIBC__ > 2 || __GLIBC_MINOR__ >= 33)
	const struct mallinfo2 info = mallinfo2();
	return static_cast<double>(info.uordblks + info.hblkhd) / 1048576.0;
#else
	return trellisTestMemoryMB();
#endif
}

//-------------------------------------------------------------------------------------------
// The filter bank against that of the CPU, in calls of different numbers of blocks.

template <class Access> static void testFilterBank(int inputFrequency, int dsdTimes)
{
	Access gpu;
	// init makes the filters only.
	ASSERT_TRUE(gpu.init(inputFrequency, dsdTimes, true));
	engine::PCMUpscale upscale(engine::PCMToDSD::e_computeMethodCPU);
	ASSERT_TRUE(upscale.init(inputFrequency, dsdTimes));
	const int noIn = gpu.noInputSamples(), noOut = gpu.noOutputSamples();
	ASSERT_EQ(upscale.noInputSamples(), noIn);
	ASSERT_EQ(upscale.noOutputSamples(), noOut);
	const int batch = gpu.filterBatch();
	// Every filter delays the signal by half a block, so the first 5 at DSD1024 are silent.
	const int noBlocks = (std::max)((batch * 2) + 1, 12);

	std::vector<double> in(static_cast<size_t>(noIn) * noBlocks);
	uint32_t random = 1;
	for(size_t i = 0; i < in.size(); i++)
	{
		random ^= random << 13;
		random ^= random >> 17;
		random ^= random << 5;
		in[i] = 0.4 * sin(2.0 * c_sinePi * 1000.0 * static_cast<double>(i) / inputFrequency) + 0.1 * static_cast<double>(static_cast<int32_t>(random)) / 2147483648.0;
	}
	int noOutput = 0;
	QSharedPointer<double> expected = upscale.upscale(in.data(), static_cast<int>(in.size()), noOutput);
	ASSERT_FALSE(expected.isNull());

	double sumError = 0.0, sumSignal = 0.0;
	int done = 0;
	for(int call = 0; done < noBlocks; call++)
	{
		const int noCall = (call == 1) ? 1 : (std::min)(batch, noBlocks - done);
		const std::vector<float> part(in.begin() + static_cast<size_t>(noIn) * done, in.begin() + static_cast<size_t>(noIn) * (done + noCall));
		std::vector<float> out;
		ASSERT_TRUE(gpu.filterBank(part, noCall, out));
		const double *want = expected.get() + (static_cast<size_t>(noOut) * done);
		for(size_t i = 0; i < out.size(); i++)
		{
			const double d = static_cast<double>(out[i]) - want[i];
			sumError += d * d;
			sumSignal += want[i] * want[i];
		}
		done += noCall;
	}
	// The tone and the noise did come through.
	ASSERT_GT(sumSignal / static_cast<double>(static_cast<size_t>(noOut) * noBlocks), 0.01);
	const double db = 10.0 * log10(sumError / sumSignal);
	printf("filter bank %d Hz to DSD%d, batch %d: %.1f dB from the CPU's\n", inputFrequency, dsdTimes, batch, db);
	EXPECT_LT(db, -110.0);
}

template <class Access> static void testFilterBanks()
{
	SKIP_WITHOUT(Access::c_method);
	for(int frequency : { 44100, 48000, 88200, 96000, 176400, 192000 })
	{
		testFilterBank<Access>(frequency, 64);
	}
	testFilterBank<Access>(44100, 256);
	testFilterBank<Access>(44100, 1024);
	testFilterBank<Access>(192000, 1024);
}

//-------------------------------------------------------------------------------------------
// The filters must not keep anything of a run once they have started the next one. Every handle
// that stayed kept a command buffer, some kilobytes, for as long as the filter was there.

template <class Access> static void testFilterBankMemory()
{
	SKIP_WITHOUT(Access::c_method);
	Access gpu;
	ASSERT_TRUE(gpu.init(44100, 64, true));
	const std::vector<float> in(gpu.noInputSamples(), 0.1f);
	std::vector<float> out;
	double before = 0.0, gpuBefore = 0.0;
	const int c_warmUp = 300, c_noRuns = 3000;
	for(int i = 0; i < c_warmUp + c_noRuns; i++)
	{
		if(i == c_warmUp)
		{
			before = trellisTestHeapMB();
			gpuBefore = trellisTestGPUMemoryMB(Access::c_method);
		}
		ASSERT_TRUE(gpu.filterBank(in, 1, out));
	}
	const double growth = trellisTestHeapMB() - before;
	printf("%d runs of the filter bank: %.1f MB more\n", c_noRuns, growth);
	EXPECT_LT(growth, 5.0);
	EXPECT_LT(trellisTestGPUMemoryMB(Access::c_method) - gpuBefore, 5.0);
}

//-------------------------------------------------------------------------------------------
// The same limit for the joins as the CPU has, and an overall residual at most 3 dB above the one
// measured with the CPU, which is in the table.

static void testSineResiduals(engine::PCMToDSD::ComputeMethod method, int dsdTimes)
{
	const struct { int dsdTimes, frequency; double residualCPU; } c_cases[] = {
		{ 64, 44100, -99.2 },
		{ 64, 48000, -100.9 },
		{ 64, 192000, -100.7 },
		{ 64, 96000, -100.9 },
		{ 128, 44100, -100.3 },
		{ 128, 48000, -101.4 },
		{ 128, 192000, -101.4 },
		{ 128, 96000, -101.4 },
		{ 256, 44100, -100.4 },
		{ 256, 48000, -101.5 },
		{ 256, 192000, -101.5 },
		{ 256, 96000, -101.5 },
		{ 512, 44100, -100.4 },
		{ 512, 48000, -101.5 },
		{ 512, 192000, -101.5 },
		{ 512, 96000, -101.5 },
		{ 1024, 44100, -101.4 },
		{ 1024, 48000, -102.4 },
		{ 1024, 192000, -102.4 },
		{ 1024, 96000, -102.4 } };
	SKIP_WITHOUT(method);
	for(const auto& c : c_cases)
	{
		if(c.dsdTimes == dsdTimes)
		{
			testPCMToDSDTrellisSineResidual(c.frequency, dsdTimes, 0.5, 4.0, -75.0, method, c.residualCPU + 3.0);
		}
	}
}

//-------------------------------------------------------------------------------------------

static void testStereo(engine::PCMToDSD::ComputeMethod method)
{
	SKIP_WITHOUT(method);
	testTrellisStereo(method, 44100, 64);
	testTrellisStereo(method, 192000, 64);
	testTrellisStereo(method, 44100, 512);
	testTrellisStereo(method, 192000, 512);
}

//-------------------------------------------------------------------------------------------
// All formats hold the same bits: bytes with the first bit at the bottom or at the top, and DSD
// over PCM with two bytes below a marker that alternates.

static uint8_t trellisTestReverse(uint8_t b)
{
	uint8_t r = 0;
	for(int i = 0; i < 8; i++)
	{
		r |= static_cast<uint8_t>(((b >> i) & 1) << (7 - i));
	}
	return r;
}

static void testOutputFormats(engine::PCMToDSD::ComputeMethod method)
{
	SKIP_WITHOUT(method);
	const std::vector<sample_t> x = trellisTestTones(44100, 2 * 44100, 2);
	const engine::CodecDataType c_types[4] = { engine::e_SampleDSD8LSB, engine::e_SampleDSD8MSB, engine::e_SampleInt24, engine::e_SampleInt32 };
	std::vector<std::vector<uint8_t> > streams[4];
	for(int i = 0; i < 4; i++)
	{
		trellisTestConvert(method, x, 44100, 64, c_types[i], 2, streams[i]);
		ASSERT_FALSE(::testing::Test::HasFatalFailure());
	}
	for(int ch = 0; ch < 2; ch++)
	{
		const std::vector<uint8_t>& lsb = streams[0][ch];
		ASSERT_GT(lsb.size(), static_cast<size_t>(2 * 44100 * 8));
		ASSERT_EQ(streams[1][ch].size(), lsb.size());
		size_t noWrong = 0;
		for(size_t i = 0; i < lsb.size(); i++)
		{
			noWrong += (streams[1][ch][i] == trellisTestReverse(lsb[i])) ? 0 : 1;
		}
		EXPECT_EQ(noWrong, 0u);
		for(int type = 2; type < 4; type++)
		{
			ASSERT_EQ(streams[type][ch].size(), 2 * lsb.size());
			const uint32_t *words = reinterpret_cast<const uint32_t *>(streams[type][ch].data());
			noWrong = 0;
			for(size_t i = 0; i < (lsb.size() / 2); i++)
			{
				uint32_t want = (static_cast<uint32_t>(streams[1][ch][2 * i]) << 8) | streams[1][ch][(2 * i) + 1];
				want |= (i & 1) ? 0xfffa0000 : 0x00050000;
				noWrong += (words[i] == ((type == 3) ? (want << 8) : want)) ? 0 : 1;
			}
			EXPECT_EQ(noWrong, 0u);
		}
	}
}

//-------------------------------------------------------------------------------------------
// Destroyed at different times in the first pass and just after it: the player would hang for as
// long as that takes.

static void testStopWhileRunning(engine::PCMToDSD::ComputeMethod method)
{
	SKIP_WITHOUT(method);
	const struct { int dsdTimes, delay; } c_cases[] = { { 64, 0 }, { 64, 20 }, { 64, 60 }, { 64, 120 }, { 1024, 0 }, { 1024, 50 },
		{ 1024, 200 }, { 1024, 500 }, { 1024, 1000 }, { 1024, 2000 }, { 1024, 3000 } };
	for(const auto& c : c_cases)
	{
		QSharedPointer<engine::PCMToDSDTrellis> convs[2];
		for(int ch = 0; ch < 2; ch++)
		{
			convs[ch].reset(new engine::PCMToDSDTrellis(method));
			ASSERT_TRUE(convs[ch]->initInterleaved(44100, c.dsdTimes, engine::e_SampleDSD8LSB, ch, 2));
		}
		const std::vector<sample_t> x = trellisTestTones(44100, convs[0]->inputRequired() * 2, 2);
		for(auto& conv : convs)
		{
			conv->push(x.data(), static_cast<int>(x.size()) / 2);
		}
		QThread::msleep(c.delay);
		QElapsedTimer timer;
		timer.start();
		for(auto& conv : convs)
		{
			conv.reset();
		}
		const double seconds = static_cast<double>(timer.nsecsElapsed()) * 1.0e-9;
		printf("DSD%d destroyed %d ms after the input: took %.3f s\n", c.dsdTimes, c.delay, seconds);
		EXPECT_LT(seconds, 0.5);
	}
}

//-------------------------------------------------------------------------------------------

static void testFailures(engine::PCMToDSD::ComputeMethod method)
{
	SKIP_WITHOUT(method);
	const std::vector<PCMToDSDTrellisFailing::Failure> c_failures = { PCMToDSDTrellisFailing::e_filterBank, PCMToDSDTrellisFailing::e_trellisOnce,
		PCMToDSDTrellisFailing::e_trellis, PCMToDSDTrellisFailing::e_splices, PCMToDSDTrellisFailing::e_packing, PCMToDSDTrellisFailing::e_everyPass };
	testTrellisFailures(method, 64, c_failures);
	testTrellisFailures(method, 512, c_failures);
}

//-------------------------------------------------------------------------------------------
// Without memory for the trellis on the GPU, say, the CPU takes over.

static void testFailureSetUp(engine::PCMToDSD::ComputeMethod method)
{
	SKIP_WITHOUT(method);
	size_t passBytes = 0;
	std::vector<uint8_t> cpu, stream;
	engine::PCMToDSD::ComputeMethod used = method;
	trellisTestFailure(engine::PCMToDSD::e_computeMethodCPU, 64, PCMToDSDTrellisFailing::e_none, cpu, passBytes);
	trellisTestFailure(method, 64, PCMToDSDTrellisFailing::e_setUp, stream, passBytes, &used);
	EXPECT_EQ(used, engine::PCMToDSD::e_computeMethodCPU);
	EXPECT_TRUE(stream == cpu);
}

//-------------------------------------------------------------------------------------------
// As many bytes come out as with the CPU, whatever the length of the input.

static void testShortInputs(engine::PCMToDSD::ComputeMethod method)
{
	SKIP_WITHOUT(method);
	for(int dsdTimes : { 64, 512 })
	{
		engine::PCMToDSDTrellis probe(method);
		ASSERT_TRUE(probe.initInterleaved(44100, dsdTimes, engine::e_SampleDSD8LSB, 0, 1));
		const int noIn = probe.noInputSamples(), noPass = probe.inputRequired();
		for(int noSamples : { 1, noIn - 1, noIn, noIn + 1, (3 * noIn) + 5, noPass, noPass + 1, noPass + (2 * noIn) + 7 })
		{
			SCOPED_TRACE(::testing::Message() << "DSD" << dsdTimes << ", " << noSamples << " samples");
			const std::vector<sample_t> x = trellisTestTones(44100, noSamples, 1);
			std::vector<std::vector<uint8_t> > gpu;
			trellisTestConvert(method, x, 44100, dsdTimes, engine::e_SampleDSD8LSB, 1, gpu);
			ASSERT_FALSE(::testing::Test::HasFatalFailure());
			// Whole input blocks, the last one filled up with zeros. The CPU does the same.
			const size_t noBlocks = (noSamples + noIn - 1) / noIn;
			EXPECT_EQ(gpu[0].size(), noBlocks * noIn * dsdTimes / 8);
			if(noSamples <= ((3 * noIn) + 5))
			{
				std::vector<std::vector<uint8_t> > cpu;
				trellisTestConvert(engine::PCMToDSD::e_computeMethodCPU, x, 44100, dsdTimes, engine::e_SampleDSD8LSB, 1, cpu);
				EXPECT_EQ(cpu[0].size(), gpu[0].size());
			}
		}
	}
}

//-------------------------------------------------------------------------------------------
// PCMUpscale and the plain PCMToDSD cannot do it, and must not say so.

static void testOnlyTheTrellisHas(engine::PCMToDSD::ComputeMethod method)
{
	EXPECT_FALSE(engine::PCMToDSD::isComputeMethodAvailable(method));
	EXPECT_FALSE(engine::PCMUpscale::isComputeMethodAvailable(method));
	engine::PCMUpscale upscale(method);
	EXPECT_EQ(upscale.computeMethod(), engine::PCMToDSD::e_computeMethodCPU);
	engine::PCMToDSDTrellis trellis(method);
	const bool isThere = engine::PCMToDSDTrellis::isComputeMethodAvailable(method);
	EXPECT_EQ(trellis.computeMethod(), isThere ? method : engine::PCMToDSD::e_computeMethodCPU);
}

#endif
#if defined(OMEGA_MACOSX)
//-------------------------------------------------------------------------------------------
// Metal
//-------------------------------------------------------------------------------------------

class PCMToDSDTrellisMetalAccess : public engine::PCMToDSDTrellis
{
	public:
		static const engine::PCMToDSD::ComputeMethod c_method = engine::PCMToDSD::e_computeMethodMetal;

		PCMToDSDTrellisMetalAccess() : engine::PCMToDSDTrellis(engine::PCMToDSD::e_computeMethodMetal) {}

		static void defaults(int dsdTimes, int noChannels, int noCores, double gigabytes, int& noBlocks, int& samples, bool& isLow)
		{
			// 24 blocks per core: see sdmTrellisMetalQueryBlockDimensions.
			defaultsForMetal(dsdTimes, noChannels, (24 * noCores) / noChannels, static_cast<size_t>(gigabytes * 1073741824.0),
				noBlocks, samples, isLow);
		}

		int filterBatch() const { return m_filterBatchMetal; }

		bool filterBank(const std::vector<float>& in, int noBlocks, std::vector<float>& out)
		{
			const FIRConvMetalBuffer *X = processFilterBankBatchMetal(in.data(), noBlocks);
			out.resize(static_cast<size_t>(noOutputSamples()) * noBlocks);
			return X != nullptr && FIRConvAddOverlapMetal_CopyToHost(X, out.data(), out.size());
		}
};

//-------------------------------------------------------------------------------------------

TEST(PCMToDSDTrellis, choosesPathsAndBlocks_Metal)
{
	const int c_rates[5] = { 64, 128, 256, 512, 1024 };
	const int c_samples[5] = { 131072, 131072, 262144, 262144, 524288 };
	// For each rate: the number of blocks, and whether there are 16 paths instead of 32.
	const struct { int noChannels, noCores; double gigabytes; int noBlocks[5]; bool isLow[5]; } c_cases[] = {
		// The M1 Pro of the measurements, whose Metal recommends about 12 of its 16 GB.
		{ 2, 16, 11.8, { 32, 64, 128, 256, 512 }, { false, false, false, false, true } },
		{ 1, 16, 11.8, { 32, 64, 128, 256, 512 }, { false, false, false, false, true } },
		{ 6, 16, 11.8, { 32, 64, 128, 256, 128 }, { false, false, true, true, true } },
		{ 2, 8, 5.3, { 32, 64, 128, 256, 256 }, { false, false, false, true, true } },
		{ 1, 8, 5.3, { 32, 64, 128, 256, 512 }, { false, false, false, false, true } },
		{ 2, 10, 11.8, { 32, 64, 128, 256, 512 }, { false, false, false, true, true } },
		{ 2, 32, 48.0, { 32, 64, 128, 256, 512 }, { false, false, false, false, true } },
		{ 6, 32, 48.0, { 32, 64, 128, 256, 512 }, { false, false, false, true, true } },
		{ 6, 8, 5.3, { 32, 64, 128, 128, 64 }, { true, true, true, true, true } } };
	for(const auto& c : c_cases)
	{
		for(int i = 0; i < 5; i++)
		{
			SCOPED_TRACE(::testing::Message() << c.noChannels << " channels, " << c.noCores << " cores, DSD" << c_rates[i]);
			int noBlocks = 0, samples = 0;
			bool isLow = false;
			PCMToDSDTrellisMetalAccess::defaults(c_rates[i], c.noChannels, c.noCores, c.gigabytes, noBlocks, samples, isLow);
			EXPECT_EQ(noBlocks, c.noBlocks[i]);
			EXPECT_EQ(samples, c_samples[i]);
			EXPECT_EQ(isLow, c.isLow[i]);
		}
	}
}

//-------------------------------------------------------------------------------------------

TEST(PCMToDSDTrellis, onlyTheTrellisHasMetal)
{
	testOnlyTheTrellisHas(engine::PCMToDSD::e_computeMethodMetal);
}

// Without being asked for.

TEST(PCMToDSDTrellis, metalIsTheDefault)
{
	SKIP_WITHOUT(engine::PCMToDSD::e_computeMethodMetal);
	engine::PCMToDSDTrellis trellis;
	EXPECT_EQ(trellis.computeMethod(), engine::PCMToDSD::isComputeMethodAvailable(engine::PCMToDSD::e_computeMethodCUDA) ?
		engine::PCMToDSD::e_computeMethodCUDA : engine::PCMToDSD::e_computeMethodMetal);
}

TEST(PCMToDSDTrellis, filterBank_Metal)
{
	testFilterBanks<PCMToDSDTrellisMetalAccess>();
}

TEST(PCMToDSDTrellis, filterBankMemory_Metal)
{
	testFilterBankMemory<PCMToDSDTrellisMetalAccess>();
}

TEST(PCMToDSDTrellis, sineResidual_DSD64_Metal)
{
	testSineResiduals(engine::PCMToDSD::e_computeMethodMetal, 64);
}

TEST(PCMToDSDTrellis, sineResidual_DSD128_Metal)
{
	testSineResiduals(engine::PCMToDSD::e_computeMethodMetal, 128);
}

TEST(PCMToDSDTrellis, sineResidual_DSD256_Metal)
{
	testSineResiduals(engine::PCMToDSD::e_computeMethodMetal, 256);
}

TEST(PCMToDSDTrellis, sineResidual_DSD512_Metal)
{
	testSineResiduals(engine::PCMToDSD::e_computeMethodMetal, 512);
}

TEST(PCMToDSDTrellis, sineResidual_DSD1024_Metal)
{
	testSineResiduals(engine::PCMToDSD::e_computeMethodMetal, 1024);
}

TEST(PCMToDSDTrellis, stereo_Metal)
{
	testStereo(engine::PCMToDSD::e_computeMethodMetal);
}

TEST(PCMToDSDTrellis, outputFormats_Metal)
{
	testOutputFormats(engine::PCMToDSD::e_computeMethodMetal);
}

TEST(PCMToDSDTrellis, stopWhileRunning_Metal)
{
	testStopWhileRunning(engine::PCMToDSD::e_computeMethodMetal);
}

TEST(PCMToDSDTrellis, failure_Metal)
{
	testFailures(engine::PCMToDSD::e_computeMethodMetal);
}

TEST(PCMToDSDTrellis, failure_SetUpMetal)
{
	testFailureSetUp(engine::PCMToDSD::e_computeMethodMetal);
}

TEST(PCMToDSDTrellis, shortInputs_Metal)
{
	testShortInputs(engine::PCMToDSD::e_computeMethodMetal);
}

TEST(PCMToDSDTrellis, speed_Chain_Metal)
{
	testTrellisSpeeds(engine::PCMToDSD::e_computeMethodMetal);
}

#endif
#if defined(OMEGA_VULKAN)
//-------------------------------------------------------------------------------------------
// Vulkan
//-------------------------------------------------------------------------------------------

class PCMToDSDTrellisVulkanAccess : public engine::PCMToDSDTrellis
{
	public:
		static const engine::PCMToDSD::ComputeMethod c_method = engine::PCMToDSD::e_computeMethodVulkan;

		PCMToDSDTrellisVulkanAccess() : engine::PCMToDSDTrellis(engine::PCMToDSD::e_computeMethodVulkan) {}

		static void defaults(int dsdTimes, int noChannels, int noSubgroups, double gigabytes, int& noBlocks, int& samples, bool& isLow)
		{
			// A block per subgroup: see sdmTrellisVulkanQueryBlockDimensions.
			defaultsForVulkan(dsdTimes, noChannels, noSubgroups / noChannels, static_cast<size_t>(gigabytes * 1073741824.0),
				noBlocks, samples, isLow);
		}

		int filterBatch() const { return m_filterBatchVulkan; }

		bool filterBank(const std::vector<float>& in, int noBlocks, std::vector<float>& out)
		{
			const FIRConvVulkanBuffer *X = processFilterBankBatchVulkan(in.data(), noBlocks);
			out.resize(static_cast<size_t>(noOutputSamples()) * noBlocks);
			return X != nullptr && FIRConvAddOverlapVulkan_CopyToHost(X, out.data(), out.size());
		}
};

//-------------------------------------------------------------------------------------------

TEST(PCMToDSDTrellis, choosesPathsAndBlocks_Vulkan)
{
	const int c_rates[5] = { 64, 128, 256, 512, 1024 };
	const int c_samples[5] = { 65536, 65536, 131072, 262144, 524288 };
	// For each rate: the number of blocks, and whether there are 16 paths instead of 32. The
	// blocks of 256 at DSD1024 where the upscaled input of all channels would take more than
	// half of the memory: the guard in defaultsForVulkan halves 512 until it fits.
	const struct { int noChannels, noSubgroups; double gigabytes; int noBlocks[5]; bool isLow[5]; } c_cases[] = {
		// The RTX 2080 Super.
		{ 2, 1536, 7.4, { 64, 128, 256, 512, 512 }, { false, false, false, false, false } },
		{ 1, 1536, 7.4, { 64, 128, 256, 512, 512 }, { false, false, false, false, false } },
		{ 6, 1536, 7.4, { 64, 128, 256, 512, 256 }, { false, false, false, false, true } },
		{ 2, 1536, 3.4, { 64, 128, 256, 512, 256 }, { false, false, false, false, false } },
		{ 2, 256, 3.4, { 64, 128, 256, 512, 256 }, { false, false, true, true, true } } };
	for(const auto& c : c_cases)
	{
		for(int i = 0; i < 5; i++)
		{
			SCOPED_TRACE(::testing::Message() << c.noChannels << " channels, " << c.noSubgroups << " subgroups, DSD" << c_rates[i]);
			int noBlocks = 0, samples = 0;
			bool isLow = false;
			PCMToDSDTrellisVulkanAccess::defaults(c_rates[i], c.noChannels, c.noSubgroups, c.gigabytes, noBlocks, samples, isLow);
			EXPECT_EQ(noBlocks, c.noBlocks[i]);
			EXPECT_EQ(samples, c_samples[i]);
			EXPECT_EQ(isLow, c.isLow[i]);
		}
	}
}

//-------------------------------------------------------------------------------------------

TEST(PCMToDSDTrellis, onlyTheTrellisHasVulkan)
{
	testOnlyTheTrellisHas(engine::PCMToDSD::e_computeMethodVulkan);
}

// Without being asked for, but only if there is nothing better.

TEST(PCMToDSDTrellis, vulkanIsTheLastGPU)
{
	SKIP_WITHOUT(engine::PCMToDSD::e_computeMethodVulkan);
	engine::PCMToDSD::ComputeMethod best = engine::PCMToDSD::e_computeMethodVulkan;
	for(engine::PCMToDSD::ComputeMethod method : { engine::PCMToDSD::e_computeMethodMetal, engine::PCMToDSD::e_computeMethodCUDA })
	{
		best = (engine::PCMToDSDTrellis::isComputeMethodAvailable(method)) ? method : best;
	}
	engine::PCMToDSDTrellis trellis;
	EXPECT_EQ(trellis.computeMethod(), best);
}

TEST(PCMToDSDTrellis, filterBank_Vulkan)
{
	testFilterBanks<PCMToDSDTrellisVulkanAccess>();
}

TEST(PCMToDSDTrellis, filterBankMemory_Vulkan)
{
	testFilterBankMemory<PCMToDSDTrellisVulkanAccess>();
}

TEST(PCMToDSDTrellis, sineResidual_DSD64_Vulkan)
{
	testSineResiduals(engine::PCMToDSD::e_computeMethodVulkan, 64);
}

TEST(PCMToDSDTrellis, sineResidual_DSD128_Vulkan)
{
	testSineResiduals(engine::PCMToDSD::e_computeMethodVulkan, 128);
}

TEST(PCMToDSDTrellis, sineResidual_DSD256_Vulkan)
{
	testSineResiduals(engine::PCMToDSD::e_computeMethodVulkan, 256);
}

TEST(PCMToDSDTrellis, sineResidual_DSD512_Vulkan)
{
	testSineResiduals(engine::PCMToDSD::e_computeMethodVulkan, 512);
}

TEST(PCMToDSDTrellis, sineResidual_DSD1024_Vulkan)
{
	testSineResiduals(engine::PCMToDSD::e_computeMethodVulkan, 1024);
}

TEST(PCMToDSDTrellis, stereo_Vulkan)
{
	testStereo(engine::PCMToDSD::e_computeMethodVulkan);
}

TEST(PCMToDSDTrellis, outputFormats_Vulkan)
{
	testOutputFormats(engine::PCMToDSD::e_computeMethodVulkan);
}

TEST(PCMToDSDTrellis, stopWhileRunning_Vulkan)
{
	testStopWhileRunning(engine::PCMToDSD::e_computeMethodVulkan);
}

TEST(PCMToDSDTrellis, failure_Vulkan)
{
	testFailures(engine::PCMToDSD::e_computeMethodVulkan);
}

TEST(PCMToDSDTrellis, failure_SetUpVulkan)
{
	testFailureSetUp(engine::PCMToDSD::e_computeMethodVulkan);
}

TEST(PCMToDSDTrellis, shortInputs_Vulkan)
{
	testShortInputs(engine::PCMToDSD::e_computeMethodVulkan);
}

TEST(PCMToDSDTrellis, speed_Chain_Vulkan)
{
	testTrellisSpeeds(engine::PCMToDSD::e_computeMethodVulkan);
}

//-------------------------------------------------------------------------------------------
// After the start-up function no track waits for a shader: there is nothing left to compile for a
// whole pass, whatever the rate.

TEST(PCMToDSDTrellis, preparedShaders_Vulkan)
{
	SKIP_WITHOUT(engine::PCMToDSD::e_computeMethodVulkan);
	const int noMade = engine::testOmegaVulkanPrepareAll();
	for(int frequency : { 44100, 192000 })
	{
		for(int dsdTimes : { 64, 128, 256, 512, 1024 })
		{
			engine::PCMToDSDTrellis conv(engine::PCMToDSD::e_computeMethodVulkan);
			ASSERT_TRUE(conv.initInterleaved(frequency, dsdTimes, engine::e_SampleDSD8LSB, 0, 1));
			const int noSamples = conv.inputRequired();
			const std::vector<sample_t> x = trellisTestTones(frequency, noSamples, 1);
			conv.push(x.data(), noSamples);
			conv.finalise();
			const int avail = conv.availablePCMSamples();
			std::vector<sample_t> out(avail);
			ASSERT_GT(avail, 0);
			ASSERT_EQ(conv.pullInterleaved(out.data(), avail), avail);
			EXPECT_EQ(engine::testOmegaVulkanShadersMade(), noMade) << frequency << " Hz to DSD" << dsdTimes;
		}
	}
}

// Must be the first Vulkan test of the program. See OmegaVulkanShaders.speed_start for the files.

TEST(PCMToDSDTrellis, speed_Prepare_Vulkan)
{
	QElapsedTimer timer;
	timer.start();
	const int noMade = engine::testOmegaVulkanPrepareAll();
	const double prepare = timer.nsecsElapsed() * 1.0e-6;
	SKIP_WITHOUT(engine::PCMToDSD::e_computeMethodVulkan);
	for(int dsdTimes : { 64, 1024 })
	{
		timer.restart();
		engine::PCMToDSDTrellis conv(engine::PCMToDSD::e_computeMethodVulkan);
		ASSERT_TRUE(conv.initInterleaved(44100, dsdTimes, engine::e_SampleDSD8LSB, 0, 1));
		printf("BENCH start prepare_ms=%.0f shaders_made=%d rate=%d set_up_ms=%.0f\n", prepare, noMade, dsdTimes, timer.nsecsElapsed() * 1.0e-6);
	}
}

//-------------------------------------------------------------------------------------------
// Other numbers and sizes of blocks than the class chooses, with both numbers of paths.

TEST(PCMToDSDTrellis, speed_Shapes_Vulkan)
{
	SKIP_WITHOUT(engine::PCMToDSD::e_computeMethodVulkan);
	const struct { int dsdTimes, noBlocks, samples; } c_shapes[] = { { 64, 32, 131072 }, { 64, 64, 65536 }, { 128, 64, 131072 },
		{ 128, 128, 65536 }, { 256, 128, 262144 }, { 256, 256, 131072 }, { 512, 256, 262144 }, { 512, 512, 131072 },
		{ 512, 512, 262144 }, { 1024, 512, 524288 }, { 1024, 1024, 262144 }, { 1024, 1024, 524288 } };
	for(const auto& c : c_shapes)
	{
		for(int noPaths : { 16, 32 })
		{
			testTrellisSpeed(engine::PCMToDSD::e_computeMethodVulkan, c.dsdTimes, c.noBlocks, c.samples, noPaths);
			ASSERT_FALSE(::testing::Test::HasFatalFailure());
		}
	}
}

// Five minutes of stereo at the two highest rates, and many set-ups: the memory must not grow.

TEST(PCMToDSDTrellis, speed_LongRun_Vulkan)
{
	const engine::PCMToDSD::ComputeMethod c_method = engine::PCMToDSD::e_computeMethodVulkan;
	SKIP_WITHOUT(c_method);
	const int c_frequency = 44100;
	for(int dsdTimes : { 512, 1024 })
	{
		QSharedPointer<engine::PCMToDSDTrellis> convs[2];
		for(int ch = 0; ch < 2; ch++)
		{
			convs[ch].reset(new engine::PCMToDSDTrellis(c_method));
			ASSERT_TRUE(convs[ch]->initInterleaved(c_frequency, dsdTimes, engine::e_SampleDSD8LSB, ch, 2));
		}
		const int passSamples = convs[0]->numberOfBlocks() / convs[0]->blocksPerInput() * convs[0]->noInputSamples();
		const int passFrames = passSamples * (dsdTimes / 64);
		const int noPasses = (5 * 60 * c_frequency) / passSamples;
		const std::vector<sample_t> x = trellisTestTones(c_frequency, passSamples, 2);
		std::vector<sample_t> out(static_cast<size_t>(passFrames) * 2);
		double memory = 0.0, gpu = 0.0;
		size_t noSilent = 0;
		for(int pass = 0; pass < noPasses + 2; pass++)
		{
			for(auto& conv : convs)
			{
				conv->push(x.data(), passSamples);
			}
			if(pass < 2)
			{
				continue;
			}
			for(auto& conv : convs)
			{
				ASSERT_EQ(conv->pullInterleaved(out.data(), passFrames), passFrames);
			}
			// 16 bytes in a row of what a failed pass gives.
			const uint8_t *bytes = reinterpret_cast<const uint8_t *>(&out[passFrames]);
			noSilent += std::all_of(bytes, bytes + 16, [](uint8_t b) { return b == 0x69; }) ? 1 : 0;
			if(pass == 11)
			{
				memory = trellisTestMemoryMB();
				gpu = trellisTestGPUMemoryMB(c_method);
			}
		}
		const double growth = trellisTestMemoryMB() - memory, growthGPU = trellisTestGPUMemoryMB(c_method) - gpu;
		printf("BENCH long rate=%d passes=%d silent=%d growth_mb=%.0f growth_gpu_mb=%.0f\n", dsdTimes, noPasses, static_cast<int>(noSilent), growth, growthGPU);
		EXPECT_EQ(noSilent, 0u);
		EXPECT_LT(growth, 100.0);
		EXPECT_LT(growthGPU, 20.0);
	}
	double memory = 0.0, gpu = 0.0;
	for(int i = 0; i < 50; i++)
	{
		engine::PCMToDSDTrellis conv(c_method);
		ASSERT_TRUE(conv.initInterleaved(c_frequency, (i & 1) ? 1024 : 64, engine::e_SampleDSD8LSB, 0, 2));
		if(i == 9)
		{
			memory = trellisTestMemoryMB();
			gpu = trellisTestGPUMemoryMB(c_method);
		}
		if(i == 49)
		{
			printf("BENCH set-ups growth_mb=%.0f growth_gpu_mb=%.0f\n", trellisTestMemoryMB() - memory, trellisTestGPUMemoryMB(c_method) - gpu);
			EXPECT_LT(trellisTestMemoryMB() - memory, 100.0);
			EXPECT_LT(trellisTestGPUMemoryMB(c_method) - gpu, 20.0);
		}
	}
}

//-------------------------------------------------------------------------------------------
#endif
//-------------------------------------------------------------------------------------------
