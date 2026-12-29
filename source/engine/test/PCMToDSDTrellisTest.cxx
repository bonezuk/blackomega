#include "gtest/gtest.h"

#include <algorithm>
#include <cmath>
#include <vector>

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

    engine::SDMTrellisBlockDataCUDA trellisCPU_L;
    memset(&trellisCPU_L, 0, sizeof(engine::SDMTrellisBlockDataCUDA));
    ASSERT_TRUE(engine::initSDMTrellisBlockCUDA(dsdTimes, c_trellisOrder, false, &trellisCPU_L, BaseSamplingRate));
    engine::SDMTrellisBlockDataCUDA *pTrellisGPU_L = engine::allocateSDMTrellisCUDABlockData();
    trellisCPU_L.prefBlockSamples = trellisL.outputSamplersPerBlock();
    engine::sdmTrellisCUDACalcBlockSize(&trellisCPU_L, trellisCPU_L.prefBlockSamples * c_noBlocks);
    engine::SDMTrellisBlockOutputCUDA *pOutVGPU_L = allocateSDMTrellisCUDABlockOuput(&trellisCPU_L, true);
    engine::copySDMTrellisCUDABlockData(&trellisCPU_L, pTrellisGPU_L);

    engine::SDMTrellisBlockDataCUDA trellisCPU_R;
    memset(&trellisCPU_R, 0, sizeof(engine::SDMTrellisBlockDataCUDA));
    ASSERT_TRUE(engine::initSDMTrellisBlockCUDA(dsdTimes, c_trellisOrder, false, &trellisCPU_R, BaseSamplingRate));
    engine::SDMTrellisBlockDataCUDA *pTrellisGPU_R = engine::allocateSDMTrellisCUDABlockData();
    trellisCPU_R.prefBlockSamples = trellisR.outputSamplersPerBlock();
    engine::sdmTrellisCUDACalcBlockSize(&trellisCPU_R, trellisCPU_R.prefBlockSamples * c_noBlocks);
    engine::SDMTrellisBlockOutputCUDA *pOutVGPU_R = allocateSDMTrellisCUDABlockOuput(&trellisCPU_R, true);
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
    uint8_t *out = nullptr;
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
    uint8_t *outL = new uint8_t [totalNoOutputBlockDSDBytes];
    uint8_t *outR = new uint8_t [totalNoOutputBlockDSDBytes];
    uint8_t *expectL = new uint8_t [totalNoOutputBlockDSDBytes];
    uint8_t *expectR = new uint8_t [totalNoOutputBlockDSDBytes];
    engine::RData data(inputBlockSize, codec->noChannels(), codec->noChannels());

    const int numberOfUpscalePerOp = (trellisCPU_L.prefBlockSamples * c_noBlocks) / upscaleL.noOutputSamples();
    tfloat64 *inL = new tfloat64 [inputBlockSize];
    tfloat64 *inR = new tfloat64 [inputBlockSize];
    tfloat32 *upLBlock = reinterpret_cast<tfloat32 *>(allocateCUDAMemory(numberOfUpscalePerOp * upscaleL.noOutputSamples() * sizeof(tfloat32)));
    ASSERT_TRUE(upLBlock != NULL);
    tfloat32 *upRBlock = reinterpret_cast<tfloat32 *>(allocateCUDAMemory(numberOfUpscalePerOp * upscaleR.noOutputSamples() * sizeof(tfloat32)));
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

    freeCUDAMemory(upLBlock);
    freeCUDAMemory(upRBlock);
    delete [] inL;
    delete [] inR;
    delete [] out;
    delete [] outL;
    delete [] outR;
    delete [] expectL;
    delete [] expectR;
    freeSDMTrellisCUDABlockData(pTrellisGPU_L);
    freeSDMTrellisCUDABlockData(pTrellisGPU_R);
    freeSDMTrellisCUDABlockOutput(pOutVGPU_L);
    freeSDMTrellisCUDABlockOutput(pOutVGPU_R);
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

}

void testPCMToDSDTrellisSineResidual(int inputFrequency, int dsdTimes, double amplitude, double seconds, double worstLimitDB,
    engine::PCMToDSD::ComputeMethod computeMethod = engine::PCMToDSD::ComputeMethod::e_computeMethodCUDA)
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
    ASSERT_GT(static_cast<int>(y.size()), 2 * baseRate);

    // Fit the tone over the steady part, past the filter and trellis warm up.
    const int fitStart = baseRate;
    const int fitEnd = static_cast<int>(y.size()) - baseRate / 10;
    double I = 0.0, Q = 0.0;
    for(int n = fitStart; n < fitEnd; n++)
    {
        double t = static_cast<double>(n) / static_cast<double>(baseRate);
        I += y[n] * cos(2.0 * c_sinePi * c_tone * t);
        Q += y[n] * sin(2.0 * c_sinePi * c_tone * t);
    }
    const double N = static_cast<double>(fitEnd - fitStart);
    const double a = 2.0 * I / N, b = 2.0 * Q / N;
    const double signalRMS = sqrt((a * a + b * b) / 2.0);

    // Residual, overall and in 1ms windows.
    const int window = baseRate / 1000;
    struct Win { double rms; int start; };
    std::vector<Win> wins;
    double sumAll = 0.0, sumWin = 0.0;
    int noWin = 0, winStart = fitStart;
    for(int n = fitStart; n < fitEnd; n++)
    {
        double t = static_cast<double>(n) / static_cast<double>(baseRate);
        double r = y[n] - (a * cos(2.0 * c_sinePi * c_tone * t) + b * sin(2.0 * c_sinePi * c_tone * t));
        sumAll += r * r;
        sumWin += r * r;
        noWin++;
        if(noWin == window)
        {
            Win w;
            w.rms = sqrt(sumWin / static_cast<double>(window));
            w.start = winStart;
            wins.push_back(w);
            sumWin = 0.0;
            noWin = 0;
            winStart = n + 1;
        }
    }
    const double residualRMS = sqrt(sumAll / N);
    std::sort(wins.begin(), wins.end(), [](const Win& p, const Win& q) { return p.rms > q.rms; });

    // Median window level, as the floor the worst windows are measured against.
    const double medianRMS = wins[wins.size() / 2].rms;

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
