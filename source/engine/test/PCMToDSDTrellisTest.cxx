#include "gtest/gtest.h"

#include "engine/inc/Codec.h"
#include "engine/inc/RData.h"
#include "engine/inc/PCMToDSDTrellis.h"
#include "engine/inc/PCMUpscale.h"
#include "engine/test/SDMTestUtils.h"
#include "track/model/test/TrackDBTestEnviroment.h"

using namespace omega;

//-------------------------------------------------------------------------------------------

void testPCMToDSDTrellisCodecRun(const int dsdTimes, engine::PCMToDSD::ComputeMethod computeMethod)
{
	const int c_trellisOrder = engine::PCMToDSDTrellis::c_defaultTrellisOrder;
    const int c_prefBlockSamples = engine::PCMToDSDTrellis::c_defaultOutSamplesPerBlock;

    if(initCUDAOmega() < 0)
        GTEST_SKIP() << "No CUDA device available";

    //track::model::TrackDBTestEnviroment *testEnv = track::model::TrackDBTestEnviroment::instance();
    //QString sourceFileName = common::DiskOps::mergeName(testEnv->getDBDirectory(), "kiss2sec_org.wav");
	QString sourceFileName = "D:\\Development\\Temp\\dsd\\chopin1.wav";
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

    const size_t totalNoInputSamples = static_cast<size_t>(static_cast<double>(codec->frequency()) * static_cast<double>(codec->length()));
    const size_t totalNoOutputSamples = totalNoInputSamples * dsdTimes;
    size_t totalNoOutputBlockSamples = totalNoOutputSamples / upscaleL.noOutputSamples();
    if(totalNoOutputSamples % upscaleL.noOutputSamples())
        totalNoOutputBlockSamples++;
    totalNoOutputBlockSamples *= upscaleL.noOutputSamples();
    size_t totalNoOutputBlockDSDBytes = totalNoOutputBlockSamples / 8;

    uint8_t *out = new uint8_t [(2 * trellisCPU_L.prefBlockSamples * c_noBlocks) / 8];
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

TEST(PCMToDSDTrellis, runCodecOnTrellis_DSD1024_CUDA)
{
    testPCMToDSDTrellisCodecRun(1024, engine::PCMToDSD::ComputeMethod::e_computeMethodCUDA);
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

//-------------------------------------------------------------------------------------------
