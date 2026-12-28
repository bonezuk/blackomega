 //-------------------------------------------------------------------------------------------
 // FIRConvolutionAddOverlapMetalTest.cxx: the tests of the Metal FIR overlap-add, like
 // FIRConvolutionAddOverlapCUDATest.cxx: the same audio file, filter, sizes and run
 // lengths, the CPU classes in double for the expected values. Changes: float buffers for
 // Metal, THE LIMIT (|a - b| <= 4e-6 * max(1, P), P = the largest |expected|) in place of
 // 1e-8, the largest error found first and checked once, and the filter coefficients
 // freed at the end.
 //-------------------------------------------------------------------------------------------

#if defined(OMEGA_MACOSX)

#include "gtest/gtest.h"

#include "common/inc/DiskOps.h"
#include "engine/inc/Codec.h"
#include "engine/inc/FIRFilterDB.h"
#include "engine/inc/FIRConvolutionAddOverlap.h"
#include "engine/inc/FIRConvolutionAddOverlapMetal.h"
#include "track/model/test/TrackDBTestEnviroment.h"

#include <QVector>

#include <algorithm>
#include <cmath>
#include <cstdio>

using namespace omega;

 //-------------------------------------------------------------------------------------------
 // THE LIMIT, wherever a Metal result is compared with the CPU or with another batch
 // size: |a - b| <= 4e-6 * max(1, P), with P = the largest |expected| in that test.
 //-------------------------------------------------------------------------------------------

static const tfloat64 c_MetalTolerance = 4e-6;

 //-------------------------------------------------------------------------------------------
 // The fixture: skip every test when there is no Apple GPU that can run the kernels.
 //-------------------------------------------------------------------------------------------

class FIRConvolutionAddOverlapMetal : public ::testing::Test
{
protected:
	static void SetUpTestSuite()
	{
		available_ = FIRConvAddOverlapMetal_IsAvailable();
	}

	void SetUp() override
	{
		if(!available_)
		{
			GTEST_SKIP();
		}
	}

	static void TearDownTestSuite() {}

private:
	static bool available_;
};

bool FIRConvolutionAddOverlapMetal::available_ = false;

 //-------------------------------------------------------------------------------------------
 // The comparison THE LIMIT asks for: the largest error and the largest |expected| are
 // found first, then the largest error is checked once, against the limit
 // 4e-6 * max(1, P). The error is printed as a ratio of the limit: below 1, it passes.
 //-------------------------------------------------------------------------------------------

struct MetalError
{
	tfloat64 P;	// the largest |expected| so far
	tfloat64 maxErr;	// the largest |got - expected| so far

	MetalError() : P(0.0), maxErr(0.0) {}

	void add(const tfloat64 *expect, const float *got, int noSamples)
	{
		for(int i = 0; i < noSamples; i++)
		{
			P = std::max(P, std::fabs(expect[i]));
			maxErr = std::max(maxErr, std::fabs(static_cast<tfloat64>(got[i]) - expect[i]));
		}
	}

	void check(const char *name) const
	{
		const tfloat64 limit = c_MetalTolerance * (P > 1.0 ? P : 1.0);
		const tfloat64 ratio = (limit > 0.0) ? (maxErr / limit) : 0.0;
		fprintf(stdout, "TARGET metal test=%s ratio=%.3f\n", name, ratio);
		EXPECT_LE(maxErr, limit) << name;
	}
};

 //-------------------------------------------------------------------------------------------
 // The plain filter at the same frequency: one block in, one block out, against the CPU
 // class in double.
 //-------------------------------------------------------------------------------------------

TEST_F(FIRConvolutionAddOverlapMetal, halfLowPassFFTSameFrequency)
{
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
	FIRConvAddOverlapMetal_Data *filterGPU[2];

	for(int fIdx = 0; fIdx < noChannels; fIdx++)
	{
		filterCPU[fIdx] = new engine::FIRConvolutionAddOverlap();
		ASSERT_TRUE(filterCPU[fIdx]->init(lpCoeff, c_blockSize + 1, c_blockSize));
		filterGPU[fIdx] = FIRConvAddOverlapMetal_Init(lpCoeff, c_blockSize + 1, c_blockSize);
		ASSERT_TRUE(filterGPU[fIdx] != NULL);
	}

	tfloat64 *inL = new tfloat64[c_blockSize];
	tfloat64 *inR = new tfloat64[c_blockSize];
	tfloat64 *expectL = new tfloat64[c_blockSize];
	tfloat64 *expectR = new tfloat64[c_blockSize];
	float *metalL = new float[c_blockSize];
	float *metalR = new float[c_blockSize];
	float *outL = new float[c_blockSize];
	float *outR = new float[c_blockSize];

	engine::RData data(c_blockSize, codec->noChannels(), codec->noChannels());
	bool loop = true;
	MetalError error;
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

			for(int i = 0; i < c_blockSize; i++)
			{
				metalL[i] = static_cast<float>(inL[i]);
				metalR[i] = static_cast<float>(inR[i]);
			}

			ASSERT_TRUE(FIRConvAddOverlapMetal_Process(metalL, outL, filterGPU[0]));
			ASSERT_TRUE(FIRConvAddOverlapMetal_Process(metalR, outR, filterGPU[1]));

			if(loop)
			{
				error.add(expectL, outL, c_blockSize);
				error.add(expectR, outR, c_blockSize);
			}
		}
		data.reset();
	} while(loop);

	error.check("halfLowPassFFTSameFrequency");

	for(int i = 0; i < noChannels; i++)
	{
		delete filterCPU[i];
		FIRConvAddOverlapMetal_Free(filterGPU[i]);
	}
	delete [] expectL;
	delete [] expectR;
	delete [] metalL;
	delete [] metalR;
	delete [] outL;
	delete [] outR;
	delete [] inL;
	delete [] inR;
	delete [] lpCoeff;

	codec->close();
	delete codec;
}

 //-------------------------------------------------------------------------------------------
 // The same filter at double frequency: the input zero stuffed, one block in, one block
 // out, against the CPU class in double.
 //-------------------------------------------------------------------------------------------

TEST_F(FIRConvolutionAddOverlapMetal, halfLowPassFFTDoubleFrequency)
{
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
	FIRConvAddOverlapMetal_Data *filterGPU[2];
	for(int fIdx = 0; fIdx < noChannels; fIdx++)
	{
		filterCPU[fIdx] = new engine::FIRConvolutionAddOverlap();
		ASSERT_TRUE(filterCPU[fIdx]->init(lpCoeff, c_blockSize + 1, c_blockSize));
		filterGPU[fIdx] = FIRConvAddOverlapMetal_Init(lpCoeff, c_blockSize + 1, c_blockSize);
		ASSERT_TRUE(filterGPU[fIdx] != NULL);
	}

	tfloat64 *inL = new tfloat64[c_blockSize];
	tfloat64 *inR = new tfloat64[c_blockSize];
	tfloat64 *expectL = new tfloat64[c_blockSize];
	tfloat64 *expectR = new tfloat64[c_blockSize];
	float *metalL = new float[c_blockSize];
	float *metalR = new float[c_blockSize];
	float *outL = new float[c_blockSize];
	float *outR = new float[c_blockSize];

	engine::RData data(c_blockSize / 2, codec->noChannels(), codec->noChannels());
	bool loop = true;
	MetalError error;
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

			for(int i = 0; i < c_blockSize; i++)
			{
				metalL[i] = static_cast<float>(inL[i]);
				metalR[i] = static_cast<float>(inR[i]);
			}

			ASSERT_TRUE(FIRConvAddOverlapMetal_Process(metalL, outL, filterGPU[0]));
			ASSERT_TRUE(FIRConvAddOverlapMetal_Process(metalR, outR, filterGPU[1]));

			if(loop)
			{
				error.add(expectL, outL, c_blockSize);
				error.add(expectR, outR, c_blockSize);
			}
		}
		data.reset();
	} while(loop);

	error.check("halfLowPassFFTDoubleFrequency");

	for(int i = 0; i < noChannels; i++)
	{
		delete filterCPU[i];
		FIRConvAddOverlapMetal_Free(filterGPU[i]);
	}
	delete [] expectL;
	delete [] expectR;
	delete [] metalL;
	delete [] metalR;
	delete [] outL;
	delete [] outR;
	delete [] inL;
	delete [] inR;
	delete [] lpCoeff;

	codec->close();
	delete codec;
}

 //-------------------------------------------------------------------------------------------
 // The octave upscale: half a block in, a block out, against the CPU octave class in
 // double.
 //-------------------------------------------------------------------------------------------

TEST_F(FIRConvolutionAddOverlapMetal, halfLowPassFFTDoubleFrequencyOctaveUpscale)
{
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
	FIRConvAddOverlapMetal_Data *filterGPU[2];
	for(int fIdx = 0; fIdx < noChannels; fIdx++)
	{
		filterCPU[fIdx] = new engine::FIRConvolutionAddOverlapOctaveUpscale();
		ASSERT_TRUE(filterCPU[fIdx]->init(lpCoeff, c_blockSize + 1, c_blockSize));
		filterGPU[fIdx] = FIRConvAddOverlapMetal_Init(lpCoeff, c_blockSize + 1, c_blockSize);
		ASSERT_TRUE(filterGPU[fIdx] != NULL);
	}

	tfloat64 *inL = new tfloat64[c_blockSize / 2];
	tfloat64 *inR = new tfloat64[c_blockSize / 2];
	tfloat64 *expectL = new tfloat64[c_blockSize];
	tfloat64 *expectR = new tfloat64[c_blockSize];
	float *metalL = new float[c_blockSize / 2];
	float *metalR = new float[c_blockSize / 2];
	float *outL = new float[c_blockSize];
	float *outR = new float[c_blockSize];

	engine::RData data(c_blockSize / 2, codec->noChannels(), codec->noChannels());
	bool loop = true;
	MetalError error;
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

			for(int i = 0; i < c_blockSize / 2; i++)
			{
				metalL[i] = static_cast<float>(inL[i]);
				metalR[i] = static_cast<float>(inR[i]);
			}

			ASSERT_TRUE(FIRConvAddOverlapMetal_OctaveUpscale_Process(metalL, outL, filterGPU[0]));
			ASSERT_TRUE(FIRConvAddOverlapMetal_OctaveUpscale_Process(metalR, outR, filterGPU[1]));

			if(loop)
			{
				error.add(expectL, outL, c_blockSize);
				error.add(expectR, outR, c_blockSize);
			}
		}
		data.reset();
	} while(loop);

	error.check("halfLowPassFFTDoubleFrequencyOctaveUpscale");

	for(int i = 0; i < noChannels; i++)
	{
		delete filterCPU[i];
		FIRConvAddOverlapMetal_Free(filterGPU[i]);
	}
	delete [] expectL;
	delete [] expectR;
	delete [] metalL;
	delete [] metalR;
	delete [] outL;
	delete [] outR;
	delete [] inL;
	delete [] inR;
	delete [] lpCoeff;

	codec->close();
	delete codec;
}

 //-------------------------------------------------------------------------------------------
 // The batched octave upscale: a run of consecutive blocks through the filter in one call
 // must give what the CPU filter gives block by block, whatever the run lengths, since the
 // overlap of one block feeds the next inside a batch as well as between batches.
 //-------------------------------------------------------------------------------------------

TEST_F(FIRConvolutionAddOverlapMetal, halfLowPassFFTDoubleFrequencyOctaveUpscaleBatch)
{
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

	MetalError error;
	for(int ch = 0; ch < noChannels; ch++)
	{
		engine::FIRConvolutionAddOverlapOctaveUpscale filterCPU;
		ASSERT_TRUE(filterCPU.init(lpCoeff, c_blockSize + 1, c_blockSize));
		FIRConvAddOverlapMetal_Data *filterGPU = FIRConvAddOverlapMetal_InitBatch(lpCoeff, c_blockSize + 1, c_blockSize, c_maxBatch);
		ASSERT_TRUE(filterGPU != NULL);
		ASSERT_EQ(FIRConvAddOverlapMetal_MaxBatch(filterGPU), c_maxBatch);

		QVector<tfloat64> expect(noBlocks * c_blockSize);
		QVector<float> inF(noBlocks * c_inBlock);
		QVector<float> out(noBlocks * c_blockSize);
		const tfloat64 *in = input[ch].constData();

		for(int i = 0; i < noBlocks * c_inBlock; i++)
		{
			inF[i] = static_cast<float>(in[i]);
		}

		for(int b = 0; b < noBlocks; b++)
		{
			filterCPU.process(&in[b * c_inBlock], &expect[b * c_blockSize]);
		}

		int run = 0;
		for(int b = 0; b < noBlocks; run++)
		{
			const int count = qMin(c_runLengths[run % c_noRunLengths], noBlocks - b);
			ASSERT_TRUE(FIRConvAddOverlapMetal_OctaveUpscale_ProcessBatch(&inF[b * c_inBlock], &out[b * c_blockSize], count, filterGPU));
			b += count;
		}

		error.add(expect.constData(), out.constData(), noBlocks * c_blockSize);
		FIRConvAddOverlapMetal_Free(filterGPU);
	}

	error.check("halfLowPassFFTDoubleFrequencyOctaveUpscaleBatch");
	delete [] lpCoeff;
}

 //-------------------------------------------------------------------------------------------

#endif
 //-------------------------------------------------------------------------------------------