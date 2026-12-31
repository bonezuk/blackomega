 //-------------------------------------------------------------------------------------------
 // FIRConvolutionAddOverlapVulkanTest.cxx: the tests of the Vulkan FIR overlap-add. The CPU
 // classes in double give the expected values, so they need no other GPU code. The limit is
 // |a - b| <= 4e-6 * max(1, P), P = the largest |expected|. The largest error is found first
 // and checked once.
 //-------------------------------------------------------------------------------------------

#if defined(OMEGA_VULKAN)

#include "gtest/gtest.h"

#include "common/inc/DiskOps.h"
#include "engine/inc/Codec.h"
#include "engine/inc/FIRFilterDB.h"
#include "engine/inc/FIRConvolutionAddOverlap.h"
#include "engine/inc/FIRConvolutionAddOverlapFFTW.h"
#include "engine/inc/FIRConvolutionAddOverlapVulkan.h"
#include "engine/inc/FIRConvolutionAddOverlapSIMD.h"
#include "engine/inc/OmegaVulkanShaders.h"
#include "track/model/test/TrackDBTestEnviroment.h"

#include <QVector>
#include <QtConcurrent/QtConcurrentMap>
#include <QThreadPool>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <random>
#include <thread>
#include <vector>

using namespace omega;

 //-------------------------------------------------------------------------------------------
 // THE LIMIT, wherever a Vulkan result is compared with the CPU or with another batch
 // size: |a - b| <= 4e-6 * max(1, P), with P = the largest |expected| in that test.
 //-------------------------------------------------------------------------------------------

static const tfloat64 c_VulkanTolerance = 4e-6;

 //-------------------------------------------------------------------------------------------
 // The fixture: skip every test when there is no GPU that can run the shaders.
 //-------------------------------------------------------------------------------------------

class FIRConvolutionAddOverlapVulkan : public ::testing::Test
{
protected:
	static void SetUpTestSuite()
	{
		available_ = FIRConvAddOverlapVulkan_IsAvailable();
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

bool FIRConvolutionAddOverlapVulkan::available_ = false;

 //-------------------------------------------------------------------------------------------
 // The comparison THE LIMIT asks for: the largest error and the largest |expected| are
 // found first, then the largest error is checked once, against the limit
 // 4e-6 * max(1, P). The error is printed as a ratio of the limit: below 1, it passes.
 //-------------------------------------------------------------------------------------------

struct VulkanError
{
	tfloat64 P;	// the largest |expected| so far
	tfloat64 maxErr;	// the largest |got - expected| so far

	VulkanError() : P(0.0), maxErr(0.0) {}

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
		const tfloat64 limit = c_VulkanTolerance * (P > 1.0 ? P : 1.0);
		const tfloat64 ratio = (limit > 0.0) ? (maxErr / limit) : 0.0;
		fprintf(stdout, "TARGET vulkan test=%s ratio=%.3f\n", name, ratio);
		EXPECT_LE(maxErr, limit) << name;
	}
};

// Random values in [-1, 1], a seeded generator per test so a failure repeats.
static void vulkanFillRandom(std::vector<tfloat64> &v, unsigned seed)
{
	std::mt19937 rng(seed);
	std::uniform_real_distribution<tfloat64> dist(-1.0, 1.0);
	for(size_t i = 0; i < v.size(); i++)
	{
		v[i] = dist(rng);
	}
}

 //-------------------------------------------------------------------------------------------
 // The plain filter at the same frequency: one block in, one block out, against the CPU
 // class in double.
 //-------------------------------------------------------------------------------------------

TEST_F(FIRConvolutionAddOverlapVulkan, halfLowPassFFTSameFrequency)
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
	FIRConvAddOverlapVulkan_Data *filterGPU[2];

	for(int fIdx = 0; fIdx < noChannels; fIdx++)
	{
		filterCPU[fIdx] = new engine::FIRConvolutionAddOverlap();
		ASSERT_TRUE(filterCPU[fIdx]->init(lpCoeff, c_blockSize + 1, c_blockSize));
		filterGPU[fIdx] = FIRConvAddOverlapVulkan_Init(lpCoeff, c_blockSize + 1, c_blockSize);
		ASSERT_TRUE(filterGPU[fIdx] != NULL);
	}

	tfloat64 *inL = new tfloat64[c_blockSize];
	tfloat64 *inR = new tfloat64[c_blockSize];
	tfloat64 *expectL = new tfloat64[c_blockSize];
	tfloat64 *expectR = new tfloat64[c_blockSize];
	float *vulkanL = new float[c_blockSize];
	float *vulkanR = new float[c_blockSize];
	float *outL = new float[c_blockSize];
	float *outR = new float[c_blockSize];

	engine::RData data(c_blockSize, codec->noChannels(), codec->noChannels());
	bool loop = true;
	VulkanError error;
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
				vulkanL[i] = static_cast<float>(inL[i]);
				vulkanR[i] = static_cast<float>(inR[i]);
			}

			ASSERT_TRUE(FIRConvAddOverlapVulkan_Process(vulkanL, outL, filterGPU[0]));
			ASSERT_TRUE(FIRConvAddOverlapVulkan_Process(vulkanR, outR, filterGPU[1]));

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
		FIRConvAddOverlapVulkan_Free(filterGPU[i]);
	}
	delete [] expectL;
	delete [] expectR;
	delete [] vulkanL;
	delete [] vulkanR;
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

TEST_F(FIRConvolutionAddOverlapVulkan, halfLowPassFFTDoubleFrequency)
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
	FIRConvAddOverlapVulkan_Data *filterGPU[2];
	for(int fIdx = 0; fIdx < noChannels; fIdx++)
	{
		filterCPU[fIdx] = new engine::FIRConvolutionAddOverlap();
		ASSERT_TRUE(filterCPU[fIdx]->init(lpCoeff, c_blockSize + 1, c_blockSize));
		filterGPU[fIdx] = FIRConvAddOverlapVulkan_Init(lpCoeff, c_blockSize + 1, c_blockSize);
		ASSERT_TRUE(filterGPU[fIdx] != NULL);
	}

	tfloat64 *inL = new tfloat64[c_blockSize];
	tfloat64 *inR = new tfloat64[c_blockSize];
	tfloat64 *expectL = new tfloat64[c_blockSize];
	tfloat64 *expectR = new tfloat64[c_blockSize];
	float *vulkanL = new float[c_blockSize];
	float *vulkanR = new float[c_blockSize];
	float *outL = new float[c_blockSize];
	float *outR = new float[c_blockSize];

	engine::RData data(c_blockSize / 2, codec->noChannels(), codec->noChannels());
	bool loop = true;
	VulkanError error;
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
				vulkanL[i] = static_cast<float>(inL[i]);
				vulkanR[i] = static_cast<float>(inR[i]);
			}

			ASSERT_TRUE(FIRConvAddOverlapVulkan_Process(vulkanL, outL, filterGPU[0]));
			ASSERT_TRUE(FIRConvAddOverlapVulkan_Process(vulkanR, outR, filterGPU[1]));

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
		FIRConvAddOverlapVulkan_Free(filterGPU[i]);
	}
	delete [] expectL;
	delete [] expectR;
	delete [] vulkanL;
	delete [] vulkanR;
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

TEST_F(FIRConvolutionAddOverlapVulkan, halfLowPassFFTDoubleFrequencyOctaveUpscale)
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
	FIRConvAddOverlapVulkan_Data *filterGPU[2];
	for(int fIdx = 0; fIdx < noChannels; fIdx++)
	{
		filterCPU[fIdx] = new engine::FIRConvolutionAddOverlapOctaveUpscale();
		ASSERT_TRUE(filterCPU[fIdx]->init(lpCoeff, c_blockSize + 1, c_blockSize));
		filterGPU[fIdx] = FIRConvAddOverlapVulkan_Init(lpCoeff, c_blockSize + 1, c_blockSize);
		ASSERT_TRUE(filterGPU[fIdx] != NULL);
	}

	tfloat64 *inL = new tfloat64[c_blockSize / 2];
	tfloat64 *inR = new tfloat64[c_blockSize / 2];
	tfloat64 *expectL = new tfloat64[c_blockSize];
	tfloat64 *expectR = new tfloat64[c_blockSize];
	float *vulkanL = new float[c_blockSize / 2];
	float *vulkanR = new float[c_blockSize / 2];
	float *outL = new float[c_blockSize];
	float *outR = new float[c_blockSize];

	engine::RData data(c_blockSize / 2, codec->noChannels(), codec->noChannels());
	bool loop = true;
	VulkanError error;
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
				vulkanL[i] = static_cast<float>(inL[i]);
				vulkanR[i] = static_cast<float>(inR[i]);
			}

			ASSERT_TRUE(FIRConvAddOverlapVulkan_OctaveUpscale_Process(vulkanL, outL, filterGPU[0]));
			ASSERT_TRUE(FIRConvAddOverlapVulkan_OctaveUpscale_Process(vulkanR, outR, filterGPU[1]));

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
		FIRConvAddOverlapVulkan_Free(filterGPU[i]);
	}
	delete [] expectL;
	delete [] expectR;
	delete [] vulkanL;
	delete [] vulkanR;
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

TEST_F(FIRConvolutionAddOverlapVulkan, halfLowPassFFTDoubleFrequencyOctaveUpscaleBatch)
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

	VulkanError error;
	for(int ch = 0; ch < noChannels; ch++)
	{
		engine::FIRConvolutionAddOverlapOctaveUpscale filterCPU;
		ASSERT_TRUE(filterCPU.init(lpCoeff, c_blockSize + 1, c_blockSize));
		FIRConvAddOverlapVulkan_Data *filterGPU = FIRConvAddOverlapVulkan_InitBatch(lpCoeff, c_blockSize + 1, c_blockSize, c_maxBatch);
		ASSERT_TRUE(filterGPU != NULL);
		ASSERT_EQ(FIRConvAddOverlapVulkan_MaxBatch(filterGPU), c_maxBatch);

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
			ASSERT_TRUE(FIRConvAddOverlapVulkan_OctaveUpscale_ProcessBatch(&inF[b * c_inBlock], &out[b * c_blockSize], count, filterGPU));
			b += count;
		}

		error.add(expect.constData(), out.constData(), noBlocks * c_blockSize);
		FIRConvAddOverlapVulkan_Free(filterGPU);
	}

	error.check("halfLowPassFFTDoubleFrequencyOctaveUpscaleBatch");
	delete [] lpCoeff;
}

 //-------------------------------------------------------------------------------------------
 // Filters made and freed over and over: the GPU memory of the program must not grow.
 //-------------------------------------------------------------------------------------------

TEST_F(FIRConvolutionAddOverlapVulkan, freesItsMemory)
{
	const int c_M = 65537;
	const int c_L = 65536;
	const int c_maxBatch = 4;
	std::vector<tfloat64> fir(c_M);
	vulkanFillRandom(fir, 900);
	std::vector<float> in(c_maxBatch * (c_L / 2), 0.5f);
	std::vector<float> out(c_maxBatch * c_L);

	size_t early = 0;
	size_t during = 0;
	for(int i = 0; i < 40; i++)
	{
		FIRConvAddOverlapVulkan_Data *filter = FIRConvAddOverlapVulkan_InitBatch(&fir[0], c_M, c_L, c_maxBatch);
		ASSERT_TRUE(filter != NULL);
		ASSERT_TRUE(FIRConvAddOverlapVulkan_OctaveUpscale_ProcessBatch(in.data(), out.data(), c_maxBatch, filter));
		during = engine::omegaVulkanMemoryUsed();
		FIRConvAddOverlapVulkan_Free(filter);
		if(i == 4)
		{
			early = engine::omegaVulkanMemoryUsed();
		}
	}
	const size_t late = engine::omegaVulkanMemoryUsed();
	if(!during)
	{
		GTEST_SKIP() << "the driver does not tell how much memory is used";
	}
	fprintf(stdout, "TARGET vulkan memory early=%.2f MB with a filter=%.2f MB late=%.2f MB\n",
		early / 1048576.0, during / 1048576.0, late / 1048576.0);
	EXPECT_LT(late, early + (static_cast<size_t>(2) << 20));
}

 //-------------------------------------------------------------------------------------------
 // Step 3: sizes, chains, threads and errors. The expected values come from the double
 // FFTW classes with their default library; random input in [-1, 1] unless stated.
 //-------------------------------------------------------------------------------------------

TEST_F(FIRConvolutionAddOverlapVulkan, plainSizes)
{
	const int c_M[3] = {513, 4097, 65537};
	const int c_L[3] = {1024, 4096, 65536};
	const int c_noBlocks = 6;

	VulkanError error;
	for(int s = 0; s < 3; s++)
	{
		std::vector<tfloat64> fir(c_M[s]);
		vulkanFillRandom(fir, 100 + s);
		std::vector<tfloat64> in(c_noBlocks * c_L[s]);
		vulkanFillRandom(in, 200 + s);

		engine::FIRConvolutionAddOverlapFFTW cpu;
		ASSERT_TRUE(cpu.init(&fir[0], c_M[s], c_L[s]));
		FIRConvAddOverlapVulkan_Data *gpu = FIRConvAddOverlapVulkan_Init(&fir[0], c_M[s], c_L[s]);
		ASSERT_TRUE(gpu != NULL);

		std::vector<float> inF(in.size());
		for(size_t i = 0; i < in.size(); i++)
		{
			inF[i] = static_cast<float>(in[i]);
		}
		std::vector<float> out(c_noBlocks * c_L[s]);

		for(int b = 0; b < c_noBlocks; b++)
		{
			std::vector<tfloat64> expect(c_L[s]);
			cpu.process(&in[b * c_L[s]], &expect[0]);
			ASSERT_TRUE(FIRConvAddOverlapVulkan_Process(&inF[b * c_L[s]], &out[b * c_L[s]], gpu));
			error.add(&expect[0], &out[b * c_L[s]], c_L[s]);
		}
		FIRConvAddOverlapVulkan_Free(gpu);
	}
	error.check("plainSizes");
}

TEST_F(FIRConvolutionAddOverlapVulkan, octaveSizes)
{
	const int c_M[3] = {513, 4097, 65537};
	const int c_L[3] = {1024, 4096, 65536};
	const int c_maxBatch = 3;
	const int c_noBlocks = 7;
	// 7 blocks as runs of 3, 1 and 3.
	const int c_runs[3] = {3, 1, 3};

	VulkanError error;
	for(int s = 0; s < 3; s++)
	{
		std::vector<tfloat64> fir(c_M[s]);
		vulkanFillRandom(fir, 300 + s);
		const int inBlock = c_L[s] / 2;
		std::vector<tfloat64> in(c_noBlocks * inBlock);
		vulkanFillRandom(in, 400 + s);

		engine::FIRConvolutionAddOverlapFFTWOctaveUpscale cpu;
		ASSERT_TRUE(cpu.init(&fir[0], c_M[s], c_L[s]));
		FIRConvAddOverlapVulkan_Data *gpu = FIRConvAddOverlapVulkan_InitBatch(&fir[0], c_M[s], c_L[s], c_maxBatch);
		ASSERT_TRUE(gpu != NULL);
		ASSERT_EQ(FIRConvAddOverlapVulkan_MaxBatch(gpu), c_maxBatch);

		std::vector<float> inF(in.size());
		for(size_t i = 0; i < in.size(); i++)
		{
			inF[i] = static_cast<float>(in[i]);
		}
		std::vector<float> out(c_noBlocks * c_L[s]);

		int b = 0;
		for(int r = 0; r < 3; r++)
		{
			const int count = c_runs[r];
			ASSERT_TRUE(FIRConvAddOverlapVulkan_OctaveUpscale_ProcessBatch(&inF[b * inBlock], &out[b * c_L[s]], count, gpu));
			for(int k = 0; k < count; k++)
			{
				std::vector<tfloat64> expect(c_L[s]);
				cpu.process(&in[(b + k) * inBlock], &expect[0]);
				error.add(&expect[0], &out[(b + k) * c_L[s]], c_L[s]);
			}
			b += count;
		}
		ASSERT_EQ(b, c_noBlocks);
		FIRConvAddOverlapVulkan_Free(gpu);
	}
	error.check("octaveSizes");
}

TEST_F(FIRConvolutionAddOverlapVulkan, largeSizes)
{
	const engine::FIRFilterType c_type[2] = {engine::e_lpQuarter_DSD256, engine::e_lpQuarter_DSD1024};
	const int c_L[2] = {524288, 2097152};
	const int c_noBlocks = 3;

	VulkanError error;
	for(int s = 0; s < 2; s++)
	{
		int firSize = 0;
		tfloat64 *fir = engine::getFIRFilterFromDB(c_type[s], firSize);
		ASSERT_TRUE(fir != NULL);

		const int inBlock = c_L[s] / 2;
		std::vector<tfloat64> in(c_noBlocks * inBlock);
		vulkanFillRandom(in, 500 + s);

		engine::FIRConvolutionAddOverlapFFTWOctaveUpscale cpu;
		ASSERT_TRUE(cpu.init(fir, firSize, c_L[s]));
		FIRConvAddOverlapVulkan_Data *gpu = FIRConvAddOverlapVulkan_InitBatch(fir, firSize, c_L[s], 1);
		ASSERT_TRUE(gpu != NULL);

		std::vector<float> inF(in.size());
		for(size_t i = 0; i < in.size(); i++)
		{
			inF[i] = static_cast<float>(in[i]);
		}
		std::vector<float> out(c_noBlocks * c_L[s]);

		for(int b = 0; b < c_noBlocks; b++)
		{
			std::vector<tfloat64> expect(c_L[s]);
			cpu.process(&in[b * inBlock], &expect[0]);
			ASSERT_TRUE(FIRConvAddOverlapVulkan_OctaveUpscale_ProcessBatch(&inF[b * inBlock], &out[b * c_L[s]], 1, gpu));
			error.add(&expect[0], &out[b * c_L[s]], c_L[s]);
		}
		FIRConvAddOverlapVulkan_Free(gpu);
		delete [] fir;
	}
	error.check("largeSizes");
}

TEST_F(FIRConvolutionAddOverlapVulkan, mixedModes)
{
	// One filter, blocks alternating between Process and OctaveUpscale_Process. Expected:
	// one plain CPU chain, given for the octave blocks 2 * the input, zero stuffed: the
	// octave output is 2 * (h * x zero stuffed), which is the plain filter of 2 * x zero
	// stuffed, so the carry has the right gain in both directions.
	const int c_M = 4097;
	const int c_L = 4096;
	const int c_noBlocks = 8;

	std::vector<tfloat64> fir(c_M);
	vulkanFillRandom(fir, 600);
	std::vector<tfloat64> rand(c_noBlocks * c_L);
	vulkanFillRandom(rand, 601);

	engine::FIRConvolutionAddOverlapFFTW cpu;
	ASSERT_TRUE(cpu.init(&fir[0], c_M, c_L));
	FIRConvAddOverlapVulkan_Data *gpu = FIRConvAddOverlapVulkan_InitBatch(&fir[0], c_M, c_L, 1);
	ASSERT_TRUE(gpu != NULL);

	VulkanError error;
	std::vector<tfloat64> cpuIn(c_L);
	std::vector<float> vulkanIn(c_L);
	std::vector<float> out(c_L);
	for(int b = 0; b < c_noBlocks; b++)
	{
		std::fill(cpuIn.begin(), cpuIn.end(), 0.0);
		if(b & 1)
		{
			for(int i = 0; i < c_L / 2; i++)
			{
				const tfloat64 v = rand[b * c_L + i];
				cpuIn[2 * i] = 2.0 * v;
				cpuIn[2 * i + 1] = 0.0;
				vulkanIn[i] = static_cast<float>(v);
			}
			ASSERT_TRUE(FIRConvAddOverlapVulkan_OctaveUpscale_Process(vulkanIn.data(), out.data(), gpu));
		}
		else
		{
			for(int i = 0; i < c_L; i++)
			{
				cpuIn[i] = rand[b * c_L + i];
				vulkanIn[i] = static_cast<float>(cpuIn[i]);
			}
			ASSERT_TRUE(FIRConvAddOverlapVulkan_Process(vulkanIn.data(), out.data(), gpu));
		}

		std::vector<tfloat64> expect(c_L);
		cpu.process(cpuIn.data(), expect.data());
		error.add(expect.data(), out.data(), c_L);
	}
	error.check("mixedModes");

	FIRConvAddOverlapVulkan_Free(gpu);
}

TEST_F(FIRConvolutionAddOverlapVulkan, repeatable)
{
	// The same input through two new filters, batch 4: identical, bit for bit.
	const int c_M = 4097;
	const int c_L = 4096;
	const int c_maxBatch = 4;
	const int c_noBlocks = 4;

	std::vector<tfloat64> fir(c_M);
	vulkanFillRandom(fir, 700);
	std::vector<tfloat64> in(c_noBlocks * (c_L / 2));
	vulkanFillRandom(in, 701);

	std::vector<float> inF(in.size());
	for(size_t i = 0; i < in.size(); i++)
	{
		inF[i] = static_cast<float>(in[i]);
	}

	FIRConvAddOverlapVulkan_Data *f1 = FIRConvAddOverlapVulkan_InitBatch(&fir[0], c_M, c_L, c_maxBatch);
	FIRConvAddOverlapVulkan_Data *f2 = FIRConvAddOverlapVulkan_InitBatch(&fir[0], c_M, c_L, c_maxBatch);
	ASSERT_TRUE(f1 != NULL);
	ASSERT_TRUE(f2 != NULL);

	std::vector<float> out1(c_noBlocks * c_L);
	std::vector<float> out2(c_noBlocks * c_L);
	ASSERT_TRUE(FIRConvAddOverlapVulkan_OctaveUpscale_ProcessBatch(inF.data(), out1.data(), c_noBlocks, f1));
	ASSERT_TRUE(FIRConvAddOverlapVulkan_OctaveUpscale_ProcessBatch(inF.data(), out2.data(), c_noBlocks, f2));

	for(size_t i = 0; i < out1.size(); i++)
	{
		EXPECT_EQ(out1[i], out2[i]) << "index " << i;
	}

	FIRConvAddOverlapVulkan_Free(f1);
	FIRConvAddOverlapVulkan_Free(f2);
}

TEST_F(FIRConvolutionAddOverlapVulkan, chainOnDevice)
{
	// The three filter chain of FIRConvolutionAddOverlapSIMD.filterBankQtConcurrent, batch
	// 4, 6 runs: once with handles from filter to filter, once host to host at every
	// stage. Two chains of new filters, the same input: identical, bit for bit.
	const int c_noStages = 3;
	const engine::FIRFilterType c_type[3] = {engine::e_lpHalf_DSD1, engine::e_lpQuarter_DSD2, engine::e_lpQuarter_DSD4};
	const int c_M[3] = {2049, 4097, 8193};
	const int c_L[3] = {2048, 4096, 8192};
	const int c_maxBatch = 4;
	const int c_noRuns = 6;

	tfloat64 *fir[3];
	FIRConvAddOverlapVulkan_Data *dev[3];
	FIRConvAddOverlapVulkan_Data *host[3];
	for(int s = 0; s < c_noStages; s++)
	{
		int firSize = 0;
		fir[s] = engine::getFIRFilterFromDB(c_type[s], firSize);
		ASSERT_TRUE(fir[s] != NULL);
		ASSERT_EQ(firSize, c_M[s]);
		dev[s] = FIRConvAddOverlapVulkan_InitBatch(fir[s], c_M[s], c_L[s], c_maxBatch);
		host[s] = FIRConvAddOverlapVulkan_InitBatch(fir[s], c_M[s], c_L[s], c_maxBatch);
		ASSERT_TRUE(dev[s] != NULL);
		ASSERT_TRUE(host[s] != NULL);
	}

	const int inBlock = c_L[0] / 2;	// stage 0 is an octave upscale: 1024
	std::vector<tfloat64> in(c_noRuns * c_maxBatch * inBlock);
	vulkanFillRandom(in, 800);
	std::vector<float> inF(in.size());
	for(size_t i = 0; i < in.size(); i++)
	{
		inF[i] = static_cast<float>(in[i]);
	}

	std::vector<float> outDev(c_noRuns * c_maxBatch * c_L[2]);
	std::vector<float> outHost(outDev.size());
	std::vector<float> stage0(c_maxBatch * c_L[0]);
	std::vector<float> stage1(c_maxBatch * c_L[1]);

	for(int k = 0; k < c_noRuns; k++)
	{
		const float *inK = &inF[k * c_maxBatch * inBlock];

		// Handles from filter to filter, CopyToHost once at the end of the chain.
		const FIRConvVulkanBuffer *buf = FIRConvAddOverlapVulkan_OctaveUpscale_ProcessBatch_HostToDevice(inK, c_maxBatch, dev[0]);
		ASSERT_TRUE(buf != NULL);
		buf = FIRConvAddOverlapVulkan_OctaveUpscale_ProcessBatch_Device(buf, c_maxBatch, dev[1]);
		ASSERT_TRUE(buf != NULL);
		buf = FIRConvAddOverlapVulkan_OctaveUpscale_ProcessBatch_Device(buf, c_maxBatch, dev[2]);
		ASSERT_TRUE(buf != NULL);
		ASSERT_TRUE(FIRConvAddOverlapVulkan_CopyToHost(buf, &outDev[k * c_maxBatch * c_L[2]], static_cast<size_t>(c_maxBatch) * c_L[2]));

		// Host to host at every stage.
		ASSERT_TRUE(FIRConvAddOverlapVulkan_OctaveUpscale_ProcessBatch(inK, stage0.data(), c_maxBatch, host[0]));
		ASSERT_TRUE(FIRConvAddOverlapVulkan_OctaveUpscale_ProcessBatch(stage0.data(), stage1.data(), c_maxBatch, host[1]));
		ASSERT_TRUE(FIRConvAddOverlapVulkan_OctaveUpscale_ProcessBatch(stage1.data(), &outHost[k * c_maxBatch * c_L[2]], c_maxBatch, host[2]));
	}

	for(size_t i = 0; i < outDev.size(); i++)
	{
		EXPECT_EQ(outDev[i], outHost[i]) << "index " << i;
	}

	for(int s = 0; s < c_noStages; s++)
	{
		FIRConvAddOverlapVulkan_Free(dev[s]);
		FIRConvAddOverlapVulkan_Free(host[s]);
		delete [] fir[s];
	}
}

TEST_F(FIRConvolutionAddOverlapVulkan, chainAccuracy)
{
	// The 6 stage chain and input of FIRConvolutionAddOverlapSIMDFloat.chainAccuracy (the
	// DSD64 from 44.1 kHz chain), on Vulkan, against the double chain: below -110 dB. About
	// -117 was measured beforehand.
	const int c_noStages = 6;
	const engine::FIRFilterType c_type[6] = {
		engine::e_lpHalf_DSD2, engine::e_lpQuarter_DSD4, engine::e_lpQuarter_DSD8,
		engine::e_lpQuarter_DSD16, engine::e_lpQuarter_DSD32, engine::e_lpQuarter_DSD64 };
	const int c_M[6] = {4097, 8193, 16385, 32769, 65537, 131073};
	const int c_L[6] = {4096, 8192, 16384, 32768, 65536, 131072};	// L

	const int c_inputBlockSize = 2048;	// stage 0 input block, 8 blocks of it
	const int c_noBlocks = 8;
	const int c_skipBlocks = 3;			// the filter transient of the first blocks

	// 2 * pi * 1000 / 44100, written out so the file needs no M_PI.
	const tfloat64 c_W = 6.2831853071795864769 * 1000.0 / 44100.0;

	tfloat64 *fir[6];
	FIRConvAddOverlapVulkan_Data *gpu[6];
	engine::FIRConvolutionAddOverlapFFTWOctaveUpscale cpu[6];
	for(int s = 0; s < c_noStages; s++)
	{
		int firSize = 0;
		fir[s] = engine::getFIRFilterFromDB(c_type[s], firSize);
		ASSERT_TRUE(fir[s] != NULL);
		ASSERT_EQ(firSize, c_M[s]);
		gpu[s] = FIRConvAddOverlapVulkan_InitBatch(fir[s], c_M[s], c_L[s], 1);
		ASSERT_TRUE(gpu[s] != NULL);
		ASSERT_TRUE(cpu[s].init(fir[s], c_M[s], c_L[s]));
	}

	// The sine: block b holds samples b * 2048 .. b * 2048 + 2047.
	std::vector<tfloat64> in(c_noBlocks * c_inputBlockSize);
	for(int n = 0; n < c_noBlocks * c_inputBlockSize; n++)
	{
		in[n] = 0.5 * sin(c_W * (double)n);
	}

	std::vector<tfloat64> outD[6];
	std::vector<float> outM[6];
	for(int s = 0; s < c_noStages; s++)
	{
		outD[s].resize(c_L[s]);
		outM[s].resize(c_L[s]);
	}

	tfloat64 sumErr = 0.0, sumRef = 0.0;
	for(int b = 0; b < c_noBlocks; b++)
	{
		const tfloat64 *curD = &in[b * c_inputBlockSize];
		std::vector<float> curM(c_inputBlockSize);
		for(int i = 0; i < c_inputBlockSize; i++)
		{
			curM[i] = static_cast<float>(curD[i]);
		}

		for(int s = 0; s < c_noStages; s++)
		{
			cpu[s].process(curD, &outD[s][0]);
			ASSERT_TRUE(FIRConvAddOverlapVulkan_OctaveUpscale_Process(curM.data(), &outM[s][0], gpu[s]));
			curD = &outD[s][0];
			curM = outM[s];
		}

		if(b < c_skipBlocks)
		{
			continue;	// the filter transient
		}

		for(int i = 0; i < c_L[c_noStages - 1]; i++)
		{
			const tfloat64 ref = outD[c_noStages - 1][i];
			const tfloat64 diff = static_cast<tfloat64>(outM[c_noStages - 1][i]) - ref;
			sumErr += diff * diff;
			sumRef += ref * ref;
		}
	}

	const tfloat64 error_dB = 10.0 * log10(sumErr / sumRef);
	fprintf(stdout, "TARGET chain=6 vulkan error_dB=%.2f\n", error_dB);
	EXPECT_LT(error_dB, -110.0);

	for(int s = 0; s < c_noStages; s++)
	{
		FIRConvAddOverlapVulkan_Free(gpu[s]);
		delete [] fir[s];
	}
}

TEST_F(FIRConvolutionAddOverlapVulkan, twoThreads)
{
	// Two filters, each driven by its own std::thread for 100 blocks, L = 8192: identical
	// to the same work done alone.
	const int c_M = 8193;
	const int c_L = 8192;
	const int c_noBlocks = 100;

	std::vector<tfloat64> fir(c_M);
	vulkanFillRandom(fir, 900);
	std::vector<tfloat64> in(c_noBlocks * c_L);
	vulkanFillRandom(in, 901);
	std::vector<float> inF(in.size());
	for(size_t i = 0; i < in.size(); i++)
	{
		inF[i] = static_cast<float>(in[i]);
	}

	FIRConvAddOverlapVulkan_Data *f1 = FIRConvAddOverlapVulkan_Init(&fir[0], c_M, c_L);
	FIRConvAddOverlapVulkan_Data *f2 = FIRConvAddOverlapVulkan_Init(&fir[0], c_M, c_L);
	FIRConvAddOverlapVulkan_Data *f3 = FIRConvAddOverlapVulkan_Init(&fir[0], c_M, c_L);
	ASSERT_TRUE(f1 != NULL);
	ASSERT_TRUE(f2 != NULL);
	ASSERT_TRUE(f3 != NULL);

	std::vector<float> out1(c_noBlocks * c_L);
	std::vector<float> out2(c_noBlocks * c_L);
	std::vector<float> out3(c_noBlocks * c_L);

	std::thread t1([&]() {
		for(int b = 0; b < c_noBlocks; b++)
		{
			EXPECT_TRUE(FIRConvAddOverlapVulkan_Process(&inF[b * c_L], &out1[b * c_L], f1));
		}
	});
	std::thread t2([&]() {
		for(int b = 0; b < c_noBlocks; b++)
		{
			EXPECT_TRUE(FIRConvAddOverlapVulkan_Process(&inF[b * c_L], &out2[b * c_L], f2));
		}
	});
	for(int b = 0; b < c_noBlocks; b++)
	{
		EXPECT_TRUE(FIRConvAddOverlapVulkan_Process(&inF[b * c_L], &out3[b * c_L], f3));
	}
	t1.join();
	t2.join();

	for(size_t i = 0; i < out1.size(); i++)
	{
		EXPECT_EQ(out1[i], out3[i]) << "index " << i;
		EXPECT_EQ(out2[i], out3[i]) << "index " << i;
	}

	FIRConvAddOverlapVulkan_Free(f1);
	FIRConvAddOverlapVulkan_Free(f2);
	FIRConvAddOverlapVulkan_Free(f3);
}

TEST_F(FIRConvolutionAddOverlapVulkan, invalidArguments)
{
	// InitBatch returns NULL for every refusal it lists, among them the three sizes the
	// spec names. Free(NULL) is safe.
	std::vector<tfloat64> fir(4097);
	vulkanFillRandom(fir, 1000);
	std::vector<tfloat64> fir3(3, 0.25);

	EXPECT_TRUE(FIRConvAddOverlapVulkan_InitBatch(NULL, 4097, 4096, 1) == NULL);
	EXPECT_TRUE(FIRConvAddOverlapVulkan_InitBatch(&fir[0], 1, 4096, 1) == NULL);
	EXPECT_TRUE(FIRConvAddOverlapVulkan_InitBatch(&fir[0], 4097, 1, 1) == NULL);
	EXPECT_TRUE(FIRConvAddOverlapVulkan_InitBatch(&fir[0], 513, 1023, 1) == NULL);
	EXPECT_TRUE(FIRConvAddOverlapVulkan_InitBatch(&fir[0], 4097, 4096, 0) == NULL);
	EXPECT_TRUE(FIRConvAddOverlapVulkan_InitBatch(&fir[0], 4097, 2048, 1) == NULL);
	EXPECT_TRUE(FIRConvAddOverlapVulkan_InitBatch(&fir[0], 4096, 4096, 1) == NULL);
	EXPECT_TRUE(FIRConvAddOverlapVulkan_InitBatch(&fir3[0], 3, 2, 1) == NULL);	// N = 4 < 8
	EXPECT_TRUE(FIRConvAddOverlapVulkan_InitBatch(&fir[0], 1001, 2000, 1) == NULL);	// not f * 2^n
	EXPECT_TRUE(FIRConvAddOverlapVulkan_Init(NULL, 4097, 2048) == NULL);
	FIRConvAddOverlapVulkan_Free(NULL);

	// The run functions refuse NULL, noBlocks 0 and noBlocks > maxBatch, a handle with too
	// few samples, and the filter's own handle. After each refusal the filter still gives
	// the right output.
	const int c_M = 4097;
	const int c_L = 4096;
	const int c_maxBatch = 4;

	FIRConvAddOverlapVulkan_Data *gpu = FIRConvAddOverlapVulkan_InitBatch(&fir[0], c_M, c_L, c_maxBatch);
	ASSERT_TRUE(gpu != NULL);

	engine::FIRConvolutionAddOverlapFFTWOctaveUpscale cpu;
	ASSERT_TRUE(cpu.init(&fir[0], c_M, c_L));

	std::vector<tfloat64> in(c_L / 2);
	vulkanFillRandom(in, 1001);
	std::vector<float> inF(c_L / 2);
	for(size_t i = 0; i < in.size(); i++)
	{
		inF[i] = static_cast<float>(in[i]);
	}

	// One valid run, to have a handle and a CPU state to compare against.
	std::vector<tfloat64> expect(c_L);
	cpu.process(in.data(), expect.data());
	const FIRConvVulkanBuffer *buf = FIRConvAddOverlapVulkan_OctaveUpscale_Process_HostToDevice(inF.data(), gpu);
	ASSERT_TRUE(buf != NULL);
	std::vector<float> got(c_L);
	ASSERT_TRUE(FIRConvAddOverlapVulkan_CopyToHost(buf, got.data(), static_cast<size_t>(c_L)));
	VulkanError error;
	error.add(expect.data(), got.data(), c_L);

	// NULL in, NULL filter, for every run function.
	EXPECT_FALSE(FIRConvAddOverlapVulkan_Process(NULL, got.data(), gpu));
	EXPECT_FALSE(FIRConvAddOverlapVulkan_Process(inF.data(), got.data(), NULL));
	EXPECT_FALSE(FIRConvAddOverlapVulkan_OctaveUpscale_Process(NULL, got.data(), gpu));
	EXPECT_FALSE(FIRConvAddOverlapVulkan_OctaveUpscale_ProcessBatch(NULL, got.data(), 1, gpu));
	EXPECT_FALSE(FIRConvAddOverlapVulkan_OctaveUpscale_ProcessBatch(inF.data(), got.data(), 1, NULL));
	EXPECT_TRUE(FIRConvAddOverlapVulkan_OctaveUpscale_Process_HostToDevice(NULL, gpu) == NULL);
	EXPECT_TRUE(FIRConvAddOverlapVulkan_OctaveUpscale_ProcessBatch_HostToDevice(NULL, 1, gpu) == NULL);
	EXPECT_TRUE(FIRConvAddOverlapVulkan_OctaveUpscale_Process_Device(NULL, gpu) == NULL);
	EXPECT_TRUE(FIRConvAddOverlapVulkan_OctaveUpscale_ProcessBatch_Device(NULL, 1, gpu) == NULL);

	// noBlocks 0 and noBlocks > maxBatch.
	EXPECT_FALSE(FIRConvAddOverlapVulkan_OctaveUpscale_ProcessBatch(inF.data(), got.data(), 0, gpu));
	EXPECT_FALSE(FIRConvAddOverlapVulkan_OctaveUpscale_ProcessBatch(inF.data(), got.data(), c_maxBatch + 1, gpu));
	EXPECT_TRUE(FIRConvAddOverlapVulkan_OctaveUpscale_ProcessBatch_HostToDevice(inF.data(), c_maxBatch + 1, gpu) == NULL);
	EXPECT_TRUE(FIRConvAddOverlapVulkan_OctaveUpscale_ProcessBatch_Device(buf, c_maxBatch + 1, gpu) == NULL);

	// A handle with too few samples: the handle holds one block, three blocks are asked.
	EXPECT_TRUE(FIRConvAddOverlapVulkan_OctaveUpscale_ProcessBatch_Device(buf, 3, gpu) == NULL);

	// The filter's own output as its input.
	EXPECT_TRUE(FIRConvAddOverlapVulkan_OctaveUpscale_Process_Device(buf, gpu) == NULL);
	EXPECT_TRUE(FIRConvAddOverlapVulkan_OctaveUpscale_ProcessBatch_Device(buf, 2, gpu) == NULL);

	// CopyToHost refuses NULL and more samples than there are.
	EXPECT_FALSE(FIRConvAddOverlapVulkan_CopyToHost(NULL, got.data(), 1));
	EXPECT_FALSE(FIRConvAddOverlapVulkan_CopyToHost(buf, NULL, 1));
	EXPECT_FALSE(FIRConvAddOverlapVulkan_CopyToHost(buf, got.data(), static_cast<size_t>(c_L) + 1));

	// The filter still gives the right output after all those refusals.
	std::vector<float> out(c_L);
	ASSERT_TRUE(FIRConvAddOverlapVulkan_OctaveUpscale_Process(inF.data(), out.data(), gpu));
	cpu.process(in.data(), expect.data());
	error.add(expect.data(), out.data(), c_L);
	error.check("invalidArguments");

	FIRConvAddOverlapVulkan_Free(gpu);
}

TEST_F(FIRConvolutionAddOverlapVulkan, budget)
{
	// BatchForBudget as documented: 32 wanted with room for 31 gives 16; room for all
	// gives 32; no room gives 1.
	const int M = 4097;
	const int L = 4096;
	const size_t B = FIRConvAddOverlapVulkan_BytesPerBlock(M, L);
	ASSERT_GT(B, static_cast<size_t>(0));

	EXPECT_EQ(FIRConvAddOverlapVulkan_BatchForBudget(&M, &L, 1, 32, 31 * B), 16);
	EXPECT_EQ(FIRConvAddOverlapVulkan_BatchForBudget(&M, &L, 1, 32, 32 * B), 32);
	EXPECT_EQ(FIRConvAddOverlapVulkan_BatchForBudget(&M, &L, 1, 32, B - 1), 1);
}

 //-------------------------------------------------------------------------------------------
 // The benchmark. The octave upscale chain from L = 4096, doubling: 6 stages to L = 131072 (the
 // DSD64 from 44.1 kHz chain) and 10 to L = 2097152. Vulkan hands the samples on with handles
 // and copies once at the end; the CPU runs the same chain with
 // FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat, threads=1 with process() and, for the larger
 // batch, also threads=T with the two phase API. Warm up first, then the best of 10 timed runs,
 // ms per chain block: one pass of the 2048 samples of stage 0 through all the stages. Run it
 // twice as separate program runs, with nothing else running and without the validation layer.
 //-------------------------------------------------------------------------------------------

namespace
{

// The global QThreadPool, used unchanged, as the codec does.
int speedPoolThreads()
{
	int noThreads = QThreadPool::globalInstance()->maxThreadCount();
	if(noThreads < 1)
	{
		noThreads = 1;
	}
	return noThreads;
}

// One warm-up run, then 10 timed runs of run(); the best ms per block of the 10 is kept.
double speedMsPerBlock(const std::function<void()> &run, int noBlocks)
{
	run();	// warm up: plans compiled, pool threads up, caches and the GPU hot

	double best = 0.0;
	for(int k = 0; k < 10; k++)
	{
		std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
		run();
		std::chrono::steady_clock::time_point t1 = std::chrono::steady_clock::now();
		const double ms = std::chrono::duration<double, std::milli>(t1 - t0).count() / noBlocks;
		if(best == 0.0 || ms < best)
		{
			best = ms;
		}
	}
	return best;
}

// One two phase batch, the pattern of the speed_* tests: transformBlock for the batch's
// block indices in parallel on the global QThreadPool, then overlapAdd in this thread.
// in holds noBlocks * inputBlockSize() samples at inBase; out gets noBlocks * m_L.
void speedRunBatch(engine::FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat *filter,
	const float *inBase, float *outBase, std::vector<int> &indices)
{
	const int inBlock = filter->inputBlockSize();
	QtConcurrent::blockingMap(indices, [filter, inBase, inBlock](int &b) {
		filter->transformBlock(b, inBase + b * inBlock);
	});
	filter->overlapAdd(outBase, static_cast<int>(indices.size()));
}

} // namespace

TEST_F(FIRConvolutionAddOverlapVulkan, speed_filterBankChain)
{
	const int c_noStagesMax = 10;
	const engine::FIRFilterType c_filterType[c_noStagesMax] = {
		engine::e_lpHalf_DSD2, engine::e_lpQuarter_DSD4, engine::e_lpQuarter_DSD8,
		engine::e_lpQuarter_DSD16, engine::e_lpQuarter_DSD32, engine::e_lpQuarter_DSD64,
		engine::e_lpQuarter_DSD128, engine::e_lpQuarter_DSD256, engine::e_lpQuarter_DSD512,
		engine::e_lpQuarter_DSD1024 };
	const int c_firSize[c_noStagesMax] = {4097, 8193, 16385, 32769, 65537, 131073,
		262145, 524289, 1048577, 2097153};
	const int c_blockSize[c_noStagesMax] = {4096, 8192, 16384, 32768, 65536, 131072,
		262144, 524288, 1048576, 2097152};	// L of each stage

	const int c_inputBlockSize = c_blockSize[0] / 2;	// stage 0 is an octave upscale: 2048

	const int noThreads = speedPoolThreads();
	fprintf(stdout, "TARGET speed_filterBankChain QThreadPool=%d\n", noThreads);

	tfloat64 *fir[c_noStagesMax];
	for(int s = 0; s < c_noStagesMax; s++)
	{
		int firSize = 0;
		fir[s] = engine::getFIRFilterFromDB(c_filterType[s], firSize);
		ASSERT_TRUE(fir[s] != NULL);
		ASSERT_EQ(firSize, c_firSize[s]);
	}

	// The input: the same random values in both types, so only each side's own work is
	// timed. The largest configuration below is 6 stages batch 8; every configuration
	// reads the same start, the runs differ only in the filters' carry state.
	const int c_maxBatch = 8;
	const int c_noRuns = 11;	// the warm-up run and the 10 timed ones
	std::vector<tfloat64> inD(c_noRuns * c_maxBatch * c_inputBlockSize);
	std::vector<float> inF(inD.size());
	std::mt19937 rng(13579);
	std::uniform_real_distribution<tfloat64> dist(-1.0, 1.0);
	for(size_t i = 0; i < inD.size(); i++)
	{
		inD[i] = dist(rng);
		inF[i] = static_cast<float>(inD[i]);
	}
	const float *const inCfg = &inF[0];

	// The four configurations: 6 stages with batch 1 and 8, 10 stages with batch 1 and 2.
	const int c_noStages[4] = {6, 6, 10, 10};
	const int c_batch[4] = {1, 8, 1, 2};

	for(int cfg = 0; cfg < 4; cfg++)
	{
		const int noStages = c_noStages[cfg];
		const int batch = c_batch[cfg];
		const int lastL = c_blockSize[noStages - 1];

		// Vulkan: handles from stage to stage, CopyToHost once at the end. threads=1: one
		// host thread launches the work, the GPU does it; nothing waits between the stages.
		{
			FIRConvAddOverlapVulkan_Data *dev[c_noStagesMax];
			for(int s = 0; s < noStages; s++)
			{
				dev[s] = FIRConvAddOverlapVulkan_InitBatch(fir[s], c_firSize[s], c_blockSize[s], batch);
				ASSERT_TRUE(dev[s] != NULL);
			}
			std::vector<float> out(batch * lastL);
			bool failed = false;
			const std::function<void()> runChain = [&]() {
				const FIRConvVulkanBuffer *buf =
					FIRConvAddOverlapVulkan_OctaveUpscale_ProcessBatch_HostToDevice(inCfg, batch, dev[0]);
				if(buf == NULL)
				{
					failed = true;
					return;
				}
				for(int s = 1; s < noStages; s++)
				{
					buf = FIRConvAddOverlapVulkan_OctaveUpscale_ProcessBatch_Device(buf, batch, dev[s]);
					if(buf == NULL)
					{
						failed = true;
						return;
					}
				}
				failed = !FIRConvAddOverlapVulkan_CopyToHost(buf, &out[0], static_cast<size_t>(batch) * lastL);
			};
			const double ms = speedMsPerBlock(runChain, batch);
			EXPECT_FALSE(failed);
			fprintf(stdout, "BENCH device=vulkan stages=%d batch=%d threads=1 ms_per_block=%.3f\n",
				noStages, batch, ms);
			for(int s = 0; s < noStages; s++)
			{
				FIRConvAddOverlapVulkan_Free(dev[s]);
			}
		}

		// The CPU: FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat, the same batch.
		// threads=1: process() block by block through the chain.
		{
			engine::FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat *cpu[c_noStagesMax];
			for(int s = 0; s < noStages; s++)
			{
				cpu[s] = new engine::FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat();
				ASSERT_TRUE(cpu[s]->init(fir[s], c_firSize[s], c_blockSize[s]));
			}
			std::vector<float> stage[c_noStagesMax - 1];
			for(int s = 0; s < noStages - 1; s++)
			{
				stage[s].resize(c_blockSize[s]);
			}
			std::vector<float> out(batch * lastL);
			const std::function<void()> runChain = [&]() {
				for(int b = 0; b < batch; b++)
				{
					cpu[0]->process(inCfg + b * c_inputBlockSize, &stage[0][0]);
					for(int s = 1; s < noStages - 1; s++)
					{
						cpu[s]->process(&stage[s - 1][0], &stage[s][0]);
					}
					cpu[noStages - 1]->process(&stage[noStages - 2][0], &out[b * lastL]);
				}
			};
			const double ms = speedMsPerBlock(runChain, batch);
			fprintf(stdout, "BENCH device=cpu stages=%d batch=%d threads=1 ms_per_block=%.3f\n",
				noStages, batch, ms);
			for(int s = 0; s < noStages; s++)
			{
				delete cpu[s];
			}
		}

		// For the larger batch also threads=T: the two phase API on the global
		// QThreadPool, the stages still sequential.
		if(batch > 1)
		{
			engine::FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat *cpu[c_noStagesMax];
			for(int s = 0; s < noStages; s++)
			{
				cpu[s] = new engine::FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat();
				ASSERT_TRUE(cpu[s]->init(fir[s], c_firSize[s], c_blockSize[s], batch));
			}
			std::vector<float> stageOut[c_noStagesMax];
			for(int s = 0; s < noStages; s++)
			{
				stageOut[s].resize(batch * c_blockSize[s]);
			}
			std::vector<int> indices(batch);
			for(int b = 0; b < batch; b++)
			{
				indices[b] = b;
			}
			const std::function<void()> runChain = [&]() {
				speedRunBatch(cpu[0], inCfg, &stageOut[0][0], indices);
				for(int s = 1; s < noStages; s++)
				{
					speedRunBatch(cpu[s], &stageOut[s - 1][0], &stageOut[s][0], indices);
				}
			};
			const double ms = speedMsPerBlock(runChain, batch);
			fprintf(stdout, "BENCH device=cpu stages=%d batch=%d threads=%d ms_per_block=%.3f\n",
				noStages, batch, noThreads, ms);
			for(int s = 0; s < noStages; s++)
			{
				delete cpu[s];
			}
		}
	}

	for(int s = 0; s < c_noStagesMax; s++)
	{
		delete [] fir[s];
	}
}

 //-------------------------------------------------------------------------------------------

#endif
 //-------------------------------------------------------------------------------------------