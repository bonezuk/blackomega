#include "gtest/gtest.h"

#include "common/inc/DiskOps.h"
#include "common/inc/BIOBufferedStream.h"
#include "engine/inc/Codec.h"
#include "engine/blueomega/inc/WaveEngine.h"
#include "engine/inc/FormatTypeFromFloat.h"
#include "engine/inc/FIRFilter.h"
#include "engine/inc/FFTRadix2_R2C.h"
#include "engine/inc/FFTRadix2_C2R.h"
#include "engine/inc/FIRFilterDB.h"
#include "engine/inc/FIRConvolutionAddOverlap.h"
#include "engine/inc/FIRConvolutionAddOverlapCUDA.h"
#include "track/model/test/TrackDBTestEnviroment.h"

using namespace omega;

//-------------------------------------------------------------------------------------------

class FIRConvolutionAddOverlapCUDA : public ::testing::Test 
{
protected:
    static void SetUpTestSuite() {
        cuda_init_result_ = initCUDAOmega();
    }

    void SetUp() override {
        if (cuda_init_result_ < 0) {
            GTEST_SKIP();
        }
    }

    static void TearDownTestSuite() {}

private:
    static int cuda_init_result_;
};

int FIRConvolutionAddOverlapCUDA::cuda_init_result_ = -1;

//-------------------------------------------------------------------------------------------

TEST_F(FIRConvolutionAddOverlapCUDA, halfLowPassFFTSameFrequency)
{
    const tfloat64 c_TOLERANCE = 0.00000001;

	track::model::TrackDBTestEnviroment *testEnv = track::model::TrackDBTestEnviroment::instance();
	QString sourceFileName = common::DiskOps::mergeName(testEnv->getDBDirectory(), "kiss2sec_org.wav");

	ASSERT_TRUE(common::DiskOps::exist(sourceFileName));
	
	engine::Codec *codec = engine::Codec::get(sourceFileName);
    ASSERT_TRUE(codec != NULL);
	ASSERT_TRUE(codec->init());
			
	const int c_blockSize = 4096;
	int noChannels = codec->noChannels();
	
	int lpCoeffSize;
	tfloat64 *lpCoeff = engine::getFIRFilterFromDB(engine::e_lowPassHalf_4097, lpCoeffSize);
	ASSERT_TRUE(lpCoeff != NULL);
	ASSERT_EQ(lpCoeffSize, 4097);

	engine::FIRConvolutionAddOverlap *filterCPU[2];
    FIRConvAddOverlapCuda_Data *filterGPU[2];

	for(int fIdx = 0; fIdx < noChannels; fIdx++)
	{
		filterCPU[fIdx] = new engine::FIRConvolutionAddOverlap();
		ASSERT_TRUE(filterCPU[fIdx]->init(lpCoeff, c_blockSize + 1, c_blockSize));
        filterGPU[fIdx] = FIRConvAddOverlapCUDA_Init(lpCoeff, c_blockSize + 1, c_blockSize);
        ASSERT_TRUE(filterGPU[fIdx] != NULL);
	}

	tfloat64 *inL = new tfloat64 [c_blockSize];
	tfloat64 *inR = new tfloat64 [c_blockSize];
	tfloat64 *outL = new tfloat64 [c_blockSize];
	tfloat64 *outR = new tfloat64 [c_blockSize];
    tfloat64 *expectL = new tfloat64 [c_blockSize];
	tfloat64 *expectR = new tfloat64 [c_blockSize];

	engine::RData data(c_blockSize, codec->noChannels(), codec->noChannels());
	bool loop = true;
	do
	{
		loop = codec->next(data);
		if(data.noParts() > 0)
		{
			EXPECT_EQ(data.noParts(), 1);
			sample_t *x = data.partData(0);
			int idx;
			for(idx = 0; idx < data.part(0).length(); idx++)
			{
				inL[idx] = x[(idx * noChannels) + 0];
				inR[idx] = x[(idx * noChannels) + 1];
			}
			while(idx < c_blockSize)
			{
				inL[idx] = 0.0;
				inR[idx] = 0.0;
				idx++;
			}

			filterCPU[0]->process(inL, expectL);
			filterCPU[1]->process(inR, expectR);

            ASSERT_TRUE(FIRConvAddOverlapCUDA_Process(inL, outL, filterGPU[0]));
            ASSERT_TRUE(FIRConvAddOverlapCUDA_Process(inR, outR, filterGPU[1]));

            if(loop)
            {
                for(int i = 0; i < c_blockSize; i++)
                {
                    EXPECT_NEAR(expectL[i], outL[i], c_TOLERANCE);
                    EXPECT_NEAR(expectR[i], outR[i], c_TOLERANCE);
                }
            }
		}
		data.reset();
	} while(loop);
	
	for(int i = 0; i < noChannels; i++)
	{
		delete filterCPU[i];
        FIRConvAddOverlapCUDA_Free(filterGPU[i]);
	}
    delete [] expectL;
    delete [] expectR;
	delete [] outL;
	delete [] outR;
	delete [] inL;
	delete [] inR;

    codec->close();
    delete codec;
}

//-------------------------------------------------------------------------------------------

TEST_F(FIRConvolutionAddOverlapCUDA, halfLowPassFFTDoubleFrequency)
{
    const tfloat64 c_TOLERANCE = 0.00000001;

	track::model::TrackDBTestEnviroment *testEnv = track::model::TrackDBTestEnviroment::instance();
	QString sourceFileName = common::DiskOps::mergeName(testEnv->getDBDirectory(), "kiss2sec_org.wav");

	ASSERT_TRUE(common::DiskOps::exist(sourceFileName));
	
	engine::Codec *codec = engine::Codec::get(sourceFileName);
    ASSERT_TRUE(codec != NULL);
	ASSERT_TRUE(codec->init());
	
	const int c_blockSize = 4096;
	int noChannels = codec->noChannels();
	
	int lpCoeffSize;
	tfloat64 *lpCoeff = engine::getFIRFilterFromDB(engine::e_lowPassHalf_4097, lpCoeffSize);
	ASSERT_TRUE(lpCoeff != NULL);
	ASSERT_EQ(lpCoeffSize, 4097);

	engine::FIRConvolutionAddOverlap *filterCPU[2];
	FIRConvAddOverlapCuda_Data *filterGPU[2];
	for(int fIdx = 0; fIdx < noChannels; fIdx++)
	{
		filterCPU[fIdx] = new engine::FIRConvolutionAddOverlap();
		ASSERT_TRUE(filterCPU[fIdx]->init(lpCoeff, c_blockSize + 1, c_blockSize));
		filterGPU[fIdx] = FIRConvAddOverlapCUDA_Init(lpCoeff, c_blockSize + 1, c_blockSize);
		ASSERT_TRUE(filterGPU[fIdx] != NULL);
	}

	tfloat64 *inL = new tfloat64 [c_blockSize];
	tfloat64 *inR = new tfloat64 [c_blockSize];
	tfloat64 *outL = new tfloat64 [c_blockSize];
	tfloat64 *outR = new tfloat64 [c_blockSize];
    tfloat64 *expectL = new tfloat64 [c_blockSize];
	tfloat64 *expectR = new tfloat64 [c_blockSize];

	engine::RData data(c_blockSize / 2, codec->noChannels(), codec->noChannels());
	bool loop = true;
	do
	{
		loop = codec->next(data);
		if(data.noParts() > 0)
		{
			EXPECT_EQ(data.noParts(), 1);
			sample_t *x = data.partData(0);
			int idx;
			for(idx = 0; idx < data.part(0).length(); idx++)
			{
				inL[(idx << 1) + 0] = x[(idx * noChannels) + 0];
				inL[(idx << 1) + 1] = 0.0;
				inR[(idx << 1) + 0] = x[(idx * noChannels) + 1];
				inR[(idx << 1) + 1] = 0.0;
			}
			idx <<= 1;
			while(idx < c_blockSize)
			{
				inL[idx] = 0.0;
				inR[idx] = 0.0;
				idx++;
			}

			filterCPU[0]->process(inL, expectL);
			filterCPU[1]->process(inR, expectR);

            ASSERT_TRUE(FIRConvAddOverlapCUDA_Process(inL, outL, filterGPU[0]));
            ASSERT_TRUE(FIRConvAddOverlapCUDA_Process(inR, outR, filterGPU[1]));

            if(loop)
            {
                for(int i = 0; i < c_blockSize; i++)
                {
                    EXPECT_NEAR(expectL[i], outL[i], c_TOLERANCE);
                    EXPECT_NEAR(expectR[i], outR[i], c_TOLERANCE);
                }
            }
		}
		data.reset();
	} while(loop);
	
	for(int i = 0; i < noChannels; i++)
	{
		delete filterCPU[i];
		FIRConvAddOverlapCUDA_Free(filterGPU[i]);
	}
	delete [] expectL;
	delete [] expectR;
	delete [] outL;
	delete [] outR;
	delete [] inL;
	delete [] inR;

    codec->close();
    delete codec;
}

//-------------------------------------------------------------------------------------------

TEST_F(FIRConvolutionAddOverlapCUDA, halfLowPassFFTDoubleFrequencyOctaveUpscale)
{
    const tfloat64 c_TOLERANCE = 0.00000001;

	track::model::TrackDBTestEnviroment *testEnv = track::model::TrackDBTestEnviroment::instance();
	QString sourceFileName = common::DiskOps::mergeName(testEnv->getDBDirectory(), "kiss2sec_org.wav");

	ASSERT_TRUE(common::DiskOps::exist(sourceFileName));
	
	engine::Codec *codec = engine::Codec::get(sourceFileName);
    ASSERT_TRUE(codec != NULL);
	ASSERT_TRUE(codec->init());
	
	const int c_blockSize = 4096;
	int noChannels = codec->noChannels();
	
	int lpCoeffSize;
	tfloat64 *lpCoeff = engine::getFIRFilterFromDB(engine::e_lowPassHalf_4097, lpCoeffSize);
	ASSERT_TRUE(lpCoeff != NULL);
	ASSERT_EQ(lpCoeffSize, 4097);

	engine::FIRConvolutionAddOverlapOctaveUpscale *filterCPU[2];
	FIRConvAddOverlapCuda_Data *filterGPU[2];
	for(int fIdx = 0; fIdx < noChannels; fIdx++)
	{
		filterCPU[fIdx] = new engine::FIRConvolutionAddOverlapOctaveUpscale();
		ASSERT_TRUE(filterCPU[fIdx]->init(lpCoeff, c_blockSize + 1, c_blockSize));
		filterGPU[fIdx] = FIRConvAddOverlapCUDA_Init(lpCoeff, c_blockSize + 1, c_blockSize);
		ASSERT_TRUE(filterGPU[fIdx] != NULL);
	}

	tfloat64 *inL = new tfloat64 [c_blockSize / 2];
	tfloat64 *inR = new tfloat64 [c_blockSize / 2];
	tfloat64 *outL = new tfloat64 [c_blockSize];
	tfloat64 *outR = new tfloat64 [c_blockSize];
    tfloat64 *expectL = new tfloat64 [c_blockSize];
	tfloat64 *expectR = new tfloat64 [c_blockSize];

	engine::RData data(c_blockSize / 2, codec->noChannels(), codec->noChannels());
	bool loop = true;
	do
	{
		loop = codec->next(data);
		if(data.noParts() > 0)
		{
			EXPECT_EQ(data.noParts(), 1);
			sample_t *x = data.partData(0);
			int idx;
			for(idx = 0; idx < data.part(0).length(); idx++)
			{
				inL[idx] = x[(idx * noChannels) + 0];
				inR[idx] = x[(idx * noChannels) + 1];
			}
			while(idx < c_blockSize / 2)
			{
				inL[idx] = 0.0;
				inR[idx] = 0.0;
				idx++;
			}

			filterCPU[0]->process(inL, expectL);
			filterCPU[1]->process(inR, expectR);

            ASSERT_TRUE(FIRConvAddOverlapCUDA_OctaveUpscale_Process(inL, outL, filterGPU[0]));
            ASSERT_TRUE(FIRConvAddOverlapCUDA_OctaveUpscale_Process(inR, outR, filterGPU[1]));

            if(loop)
            {
                for(int i = 0; i < c_blockSize; i++)
                {
                    EXPECT_NEAR(expectL[i], outL[i], c_TOLERANCE);
                    EXPECT_NEAR(expectR[i], outR[i], c_TOLERANCE);
                }
            }
		}
		data.reset();
	} while(loop);
	
	for(int i = 0; i < noChannels; i++)
	{
		delete filterCPU[i];
		FIRConvAddOverlapCUDA_Free(filterGPU[i]);
	}
	delete [] expectL;
	delete [] expectR;
	delete [] outL;
	delete [] outR;
	delete [] inL;
	delete [] inR;

    codec->close();
    delete codec;
}

//-------------------------------------------------------------------------------------------
// The batched octave upscale: a run of consecutive blocks through the filter in one call
// must give what the CPU filter gives block by block, whatever the run lengths, since the
// overlap of one block feeds the next inside a batch as well as between batches.
//-------------------------------------------------------------------------------------------

TEST_F(FIRConvolutionAddOverlapCUDA, halfLowPassFFTDoubleFrequencyOctaveUpscaleBatch)
{
    const tfloat64 c_TOLERANCE = 0.00000001;
    const int c_blockSize = 4096;
    const int c_inBlock = c_blockSize / 2;
    const int c_maxBatch = 8;
    // Run lengths cycled through to cover a single block, part batches and full batches.
    const int c_runLengths[] = { 1, 3, 8, 2, 5, 8, 1, 7 };
    const int c_noRunLengths = sizeof(c_runLengths) / sizeof(int);

    track::model::TrackDBTestEnviroment *testEnv = track::model::TrackDBTestEnviroment::instance();
    QString sourceFileName = common::DiskOps::mergeName(testEnv->getDBDirectory(), "kiss2sec_org.wav");
    ASSERT_TRUE(common::DiskOps::exist(sourceFileName));

    engine::Codec *codec = engine::Codec::get(sourceFileName);
    ASSERT_TRUE(codec != NULL);
    ASSERT_TRUE(codec->init());
    const int noChannels = codec->noChannels();
    ASSERT_EQ(noChannels, 2);

    int lpCoeffSize;
    tfloat64 *lpCoeff = engine::getFIRFilterFromDB(engine::e_lowPassHalf_4097, lpCoeffSize);
    ASSERT_TRUE(lpCoeff != NULL);
    ASSERT_EQ(lpCoeffSize, c_blockSize + 1);

    // The whole file per channel, in complete input blocks.
    QVector<tfloat64> input[2];
    engine::RData data(c_inBlock, noChannels, noChannels);
    bool loop = true;
    do
    {
        loop = codec->next(data);
        for(int part = 0; part < data.noParts(); part++)
        {
            const sample_t *x = data.partData(part);
            for(int idx = 0; idx < data.part(part).length(); idx++)
            {
                input[0].append(x[(idx * noChannels) + 0]);
                input[1].append(x[(idx * noChannels) + 1]);
            }
        }
        data.reset();
    } while(loop);
    codec->close();
    delete codec;

    const int noBlocks = input[0].size() / c_inBlock;
    ASSERT_GT(noBlocks, 2 * c_maxBatch);

    for(int ch = 0; ch < noChannels; ch++)
    {
        engine::FIRConvolutionAddOverlapOctaveUpscale filterCPU;
        ASSERT_TRUE(filterCPU.init(lpCoeff, c_blockSize + 1, c_blockSize));
        FIRConvAddOverlapCuda_Data *filterGPU = FIRConvAddOverlapCUDA_InitBatch(lpCoeff, c_blockSize + 1, c_blockSize, c_maxBatch);
        ASSERT_TRUE(filterGPU != NULL);
        ASSERT_EQ(FIRConvAddOverlapCUDA_MaxBatch(filterGPU), c_maxBatch);

        QVector<tfloat64> expect(noBlocks * c_blockSize);
        QVector<tfloat64> out(noBlocks * c_blockSize);
        const tfloat64 *in = input[ch].constData();

        for(int b = 0; b < noBlocks; b++)
        {
            filterCPU.process(&in[b * c_inBlock], &expect[b * c_blockSize]);
        }

        int run = 0;
        for(int b = 0; b < noBlocks; run++)
        {
            const int count = qMin(c_runLengths[run % c_noRunLengths], noBlocks - b);
            ASSERT_TRUE(FIRConvAddOverlapCUDA_OctaveUpscale_ProcessBatch(&in[b * c_inBlock], &out[b * c_blockSize], count, filterGPU));
            b += count;
        }

        int noErrors = 0;
        for(int i = 0; i < noBlocks * c_blockSize && noErrors < 20; i++)
        {
            if(::fabs(expect[i] - out[i]) > c_TOLERANCE)
            {
                EXPECT_NEAR(expect[i], out[i], c_TOLERANCE) << "channel " << ch << " block " << (i / c_blockSize) << " sample " << (i % c_blockSize);
                noErrors++;
            }
        }
        FIRConvAddOverlapCUDA_Free(filterGPU);
    }
    delete [] lpCoeff;
}

//-------------------------------------------------------------------------------------------
