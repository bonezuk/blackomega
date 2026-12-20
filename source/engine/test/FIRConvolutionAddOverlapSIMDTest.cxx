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
#include "engine/inc/FIRConvolutionAddOverlapFFTW.h"
#include "engine/inc/FIRConvolutionAddOverlapSIMD.h"
#include "track/model/test/TrackDBTestEnviroment.h"

#include <QtConcurrent/QtConcurrentMap>
#include <QThreadPool>

#include <chrono>
#include <cstring>
#include <functional>
#include <random>
#include <vector>

using namespace omega;

//-------------------------------------------------------------------------------------------
// The first four tests mirror FIRConvolutionAddOverlapTest.cxx (radix-2) with the same
// names, data, sizes and c_TOLERANCE, using the Highway SIMD classes. matchesRadix2 /
// matchesRadix2OctaveUpscale compare the SIMD classes with the radix-2 classes;
// matchesFFTW / matchesFFTWOctaveUpscale compare them with the FFTW classes; perTarget
// reruns the comparison on every Highway target this CPU can run; fallbackMatchesFFTW
// checks the setSIMDEnabled(false) path is bit identical to the FFTW classes.

TEST(FIRConvolutionAddOverlapSIMD, halfLowPassFFTSameFrequency)
{
	const tfloat64 c_TOLERANCE = 0.00000001;

	track::model::TrackDBTestEnviroment *testEnv = track::model::TrackDBTestEnviroment::instance();
	QString sourceFileName = common::DiskOps::mergeName(testEnv->getDBDirectory(), "kiss2sec_org.wav");
	QString expectFileName = common::DiskOps::mergeName(testEnv->getDBDirectory(), "kiss2sec_lp12500Hz.wav");

	ASSERT_TRUE(common::DiskOps::exist(sourceFileName));

	engine::Codec *codec = engine::Codec::get(sourceFileName);
	ASSERT_TRUE(codec != NULL);
	ASSERT_TRUE(codec->init());

	engine::Codec *expectCodec = engine::Codec::get(expectFileName);
	ASSERT_TRUE(expectCodec != NULL);
	ASSERT_TRUE(expectCodec->init());

	const int c_blockSize = 4096;
	int noChannels = codec->noChannels();

	int lpCoeffSize;
	tfloat64 *lpCoeff = engine::getFIRFilterFromDB(engine::e_lowPassHalf_4097, lpCoeffSize);
	ASSERT_TRUE(lpCoeff != NULL);
	ASSERT_EQ(lpCoeffSize, 4097);

	engine::FIRConvolutionAddOverlapSIMD *filter[2];
	for(int fIdx = 0; fIdx < noChannels; fIdx++)
	{
		filter[fIdx] = new engine::FIRConvolutionAddOverlapSIMD();
		ASSERT_TRUE(filter[fIdx]->init(lpCoeff, c_blockSize + 1, c_blockSize));
	}

	tfloat64 *inL = new tfloat64 [c_blockSize];
	tfloat64 *inR = new tfloat64 [c_blockSize];
	tfloat64 *outL = new tfloat64 [c_blockSize];
	tfloat64 *outR = new tfloat64 [c_blockSize];

	engine::RData data(c_blockSize, codec->noChannels(), codec->noChannels());
	engine::RData expectData(c_blockSize, codec->noChannels(), codec->noChannels());

	bool loop = true;
	do
	{
		loop = codec->next(data);
		if(data.noParts() > 0)
		{
			ASSERT_EQ(expectCodec->next(expectData), loop);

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

			filter[0]->process(inL, outL);
			filter[1]->process(inR, outR);

			if(loop)
			{
				const tfloat64 *expect = expectData.partData(0);
				for(int i = 0; i < c_blockSize; i++)
				{
					EXPECT_NEAR(expect[(i << 1) + 0], outL[i], c_TOLERANCE);
					EXPECT_NEAR(expect[(i << 1) + 1], outR[i], c_TOLERANCE);
				}
			}

		}
		data.reset();
		expectData.reset();
	} while(loop);

	for(int i = 0; i < noChannels; i++)
	{
		delete filter[i];
	}
	delete [] outL;
	delete [] outR;
	delete [] inL;
	delete [] inR;

	codec->close();
	delete codec;
	expectCodec->close();
	delete expectCodec;
}

//-------------------------------------------------------------------------------------------

TEST(FIRConvolutionAddOverlapSIMD, halfLowPassFFTDoubleFrequency)
{
	const tfloat64 c_TOLERANCE = 0.00000001;

	track::model::TrackDBTestEnviroment *testEnv = track::model::TrackDBTestEnviroment::instance();
	QString sourceFileName = common::DiskOps::mergeName(testEnv->getDBDirectory(), "kiss2sec_org.wav");
	QString expectFileName = common::DiskOps::mergeName(testEnv->getDBDirectory(), "kiss2sec_upx2.wav");

	ASSERT_TRUE(common::DiskOps::exist(sourceFileName));

	engine::Codec *codec = engine::Codec::get(sourceFileName);
	ASSERT_TRUE(codec != NULL);
	ASSERT_TRUE(codec->init());

	engine::Codec *expectCodec = engine::Codec::get(expectFileName);
	ASSERT_TRUE(expectCodec != NULL);
	ASSERT_TRUE(expectCodec->init());

	const int c_blockSize = 4096;
	int noChannels = codec->noChannels();

	int lpCoeffSize;
	tfloat64 *lpCoeff = engine::getFIRFilterFromDB(engine::e_lowPassHalf_4097, lpCoeffSize);
	ASSERT_TRUE(lpCoeff != NULL);
	ASSERT_EQ(lpCoeffSize, 4097);

	engine::FIRConvolutionAddOverlapSIMD *filter[2];
	for(int fIdx = 0; fIdx < noChannels; fIdx++)
	{
		filter[fIdx] = new engine::FIRConvolutionAddOverlapSIMD();
		ASSERT_TRUE(filter[fIdx]->init(lpCoeff, c_blockSize + 1, c_blockSize));
	}

	tfloat64 *inL = new tfloat64 [c_blockSize];
	tfloat64 *inR = new tfloat64 [c_blockSize];
	tfloat64 *outL = new tfloat64 [c_blockSize];
	tfloat64 *outR = new tfloat64 [c_blockSize];

	engine::RData data(c_blockSize / 2, codec->noChannels(), codec->noChannels());
	engine::RData expectData(c_blockSize, codec->noChannels(), codec->noChannels());

	bool loop = true;
	do
	{
		loop = codec->next(data);
		if(data.noParts() > 0)
		{
			ASSERT_EQ(expectCodec->next(expectData), loop);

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

			filter[0]->process(inL, outL);
			filter[1]->process(inR, outR);

			if(loop)
			{
				const tfloat64 *expect = expectData.partData(0);
				for(int i = 0; i < c_blockSize; i++)
				{
					// apply *2 gain
					outL[i] *= 2.0;
					outR[i] *= 2.0;
					EXPECT_NEAR(expect[(i << 1) + 0], outL[i], c_TOLERANCE);
					EXPECT_NEAR(expect[(i << 1) + 1], outR[i], c_TOLERANCE);
				}
			}
		}
		data.reset();
		expectData.reset();
	} while(loop);

	for(int i = 0; i < noChannels; i++)
	{
		delete filter[i];
	}
	delete [] outL;
	delete [] outR;
	delete [] inL;
	delete [] inR;

	codec->close();
	delete codec;
	expectCodec->close();
	delete expectCodec;
}

//-------------------------------------------------------------------------------------------

TEST(FIRConvolutionAddOverlapSIMD, halfLowPassFFTQuadripleFrequency)
{
	const tfloat64 c_TOLERANCE = 0.00000001;

	track::model::TrackDBTestEnviroment *testEnv = track::model::TrackDBTestEnviroment::instance();
	QString sourceFileName = common::DiskOps::mergeName(testEnv->getDBDirectory(), "kiss2sec_org.wav");
	QString expectFileName = common::DiskOps::mergeName(testEnv->getDBDirectory(), "kiss2sec_upx4.wav");

	ASSERT_TRUE(common::DiskOps::exist(sourceFileName));

	engine::Codec *codec = engine::Codec::get(sourceFileName);
	ASSERT_TRUE(codec != NULL);
	ASSERT_TRUE(codec->init());

	engine::Codec *expectCodec = engine::Codec::get(expectFileName);
	ASSERT_TRUE(expectCodec != NULL);
	ASSERT_TRUE(expectCodec->init());

	const int c_blockSize = 4096;
	int noChannels = codec->noChannels();

	int lpCoeffSizeA;
	tfloat64 *lpCoeffA = engine::getFIRFilterFromDB(engine::e_lowPassHalf_4097, lpCoeffSizeA);
	ASSERT_TRUE(lpCoeffA != NULL);
	ASSERT_EQ(lpCoeffSizeA, 4097);
	int lpCoeffSizeB;
	tfloat64 *lpCoeffB = engine::getFIRFilterFromDB(engine::e_lowPassQuarter_8193, lpCoeffSizeB);
	ASSERT_TRUE(lpCoeffB != NULL);
	ASSERT_EQ(lpCoeffSizeB, 8193);

	engine::FIRConvolutionAddOverlapSIMD *filterA[2], *filterB[2];
	for(int fIdx = 0; fIdx < noChannels; fIdx++)
	{
		filterA[fIdx] = new engine::FIRConvolutionAddOverlapSIMD();
		ASSERT_TRUE(filterA[fIdx]->init(lpCoeffA, c_blockSize + 1, c_blockSize));
		filterB[fIdx] = new engine::FIRConvolutionAddOverlapSIMD();
		ASSERT_TRUE(filterB[fIdx]->init(lpCoeffB, (c_blockSize * 2) + 1, (c_blockSize * 2)));
	}

	tfloat64 *inL = new tfloat64 [c_blockSize];
	tfloat64 *inR = new tfloat64 [c_blockSize];

	tfloat64 *sA_L = new tfloat64 [c_blockSize];
	tfloat64 *sA_R = new tfloat64 [c_blockSize];

	tfloat64 *inB_L = new tfloat64 [c_blockSize * 2];
	tfloat64 *inB_R = new tfloat64 [c_blockSize * 2];

	tfloat64 *outL = new tfloat64 [c_blockSize * 2];
	tfloat64 *outR = new tfloat64 [c_blockSize * 2];

	int totalDataSize = 0;
	engine::RData data(c_blockSize / 2, codec->noChannels(), codec->noChannels());
	engine::RData expectData(c_blockSize * 2, codec->noChannels(), codec->noChannels());

	bool loop = true;
	do
	{
		loop = codec->next(data);
		if(data.noParts() > 0)
		{
			ASSERT_EQ(expectCodec->next(expectData), loop);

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

			filterA[0]->process(inL, sA_L);
			filterA[1]->process(inR, sA_R);
			for(idx = 0; idx < c_blockSize; idx++)
			{
				inB_L[(idx << 1) + 0] = sA_L[idx] * 2.0;
				inB_L[(idx << 1) + 1] = 0.0;
				inB_R[(idx << 1) + 0] = sA_R[idx] * 2.0;
				inB_R[(idx << 1) + 1] = 0.0;
			}
			filterB[0]->process(inB_L, outL);
			filterB[1]->process(inB_R, outR);

			if(loop)
			{
				const tfloat64 *expect = expectData.partData(0);
				for(idx = 0; idx < c_blockSize * 2; idx++)
				{
					// apply *2 gain
					outL[idx] *= 2.0;
					outR[idx] *= 2.0;
					EXPECT_NEAR(expect[(idx << 1) + 0], outL[idx], c_TOLERANCE);
					EXPECT_NEAR(expect[(idx << 1) + 1], outR[idx], c_TOLERANCE);
				}
			}
		}
		data.reset();
		expectData.reset();
	} while(loop);

	for(int i = 0; i < noChannels; i++)
	{
		delete filterA[i];
		delete filterB[i];
	}
	delete [] lpCoeffA;
	delete [] lpCoeffB;
	delete [] outL;
	delete [] outR;
	delete [] inB_L;
	delete [] inB_R;
	delete [] sA_L;
	delete [] sA_R;
	delete [] inL;
	delete [] inR;

	codec->close();
	delete codec;
	expectCodec->close();
	delete expectCodec;
}

//-------------------------------------------------------------------------------------------

TEST(FIRConvolutionAddOverlapSIMD, halfLowPassFFTDoubleFrequencyOctaveUpscale)
{
	const tfloat64 c_TOLERANCE = 0.00000001;

	track::model::TrackDBTestEnviroment *testEnv = track::model::TrackDBTestEnviroment::instance();
	QString sourceFileName = common::DiskOps::mergeName(testEnv->getDBDirectory(), "kiss2sec_org.wav");
	QString expectFileName = common::DiskOps::mergeName(testEnv->getDBDirectory(), "kiss2sec_upx2.wav");

	ASSERT_TRUE(common::DiskOps::exist(sourceFileName));

	engine::Codec *codec = engine::Codec::get(sourceFileName);
	ASSERT_TRUE(codec != NULL);
	ASSERT_TRUE(codec->init());

	engine::Codec *expectCodec = engine::Codec::get(expectFileName);
	ASSERT_TRUE(expectCodec != NULL);
	ASSERT_TRUE(expectCodec->init());

	const int c_blockSize = 4096;
	int noChannels = codec->noChannels();

	int lpCoeffSize;
	tfloat64 *lpCoeff = engine::getFIRFilterFromDB(engine::e_lowPassHalf_4097, lpCoeffSize);
	ASSERT_TRUE(lpCoeff != NULL);
	ASSERT_EQ(lpCoeffSize, 4097);

	engine::FIRConvolutionAddOverlapSIMDOctaveUpscale *filter[2];
	for(int fIdx = 0; fIdx < noChannels; fIdx++)
	{
		filter[fIdx] = new engine::FIRConvolutionAddOverlapSIMDOctaveUpscale();
		ASSERT_TRUE(filter[fIdx]->init(lpCoeff, c_blockSize + 1, c_blockSize));
	}

	tfloat64 *inL = new tfloat64 [c_blockSize / 2];
	tfloat64 *inR = new tfloat64 [c_blockSize / 2];
	tfloat64 *outL = new tfloat64 [c_blockSize];
	tfloat64 *outR = new tfloat64 [c_blockSize];

	engine::RData data(c_blockSize / 2, codec->noChannels(), codec->noChannels());
	engine::RData expectData(c_blockSize, codec->noChannels(), codec->noChannels());

	bool loop = true;
	do
	{
		loop = codec->next(data);
		if(data.noParts() > 0)
		{
			ASSERT_EQ(expectCodec->next(expectData), loop);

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

			filter[0]->process(inL, outL);
			filter[1]->process(inR, outR);

			if(loop)
			{
				const tfloat64 *expect = expectData.partData(0);
				for(int i = 0; i < c_blockSize; i++)
				{
					EXPECT_NEAR(expect[(i << 1) + 0], outL[i], c_TOLERANCE);
					EXPECT_NEAR(expect[(i << 1) + 1], outR[i], c_TOLERANCE);
				}
			}
		}
		data.reset();
		expectData.reset();
	} while(loop);

	for(int i = 0; i < noChannels; i++)
	{
		delete filter[i];
	}
	delete [] outL;
	delete [] outR;
	delete [] inL;
	delete [] inR;

	codec->close();
	delete codec;
	expectCodec->close();
	delete expectCodec;
}

//-------------------------------------------------------------------------------------------

TEST(FIRConvolutionAddOverlapSIMD, matchesRadix2)
{
	const int c_M = 4097;
	const int c_L = 4096;
	const int c_blocks = 64;
	const tfloat64 c_TOLERANCE = 0.000000001;

	int lpCoeffSize;
	tfloat64 *lpCoeff = engine::getFIRFilterFromDB(engine::e_lowPassHalf_4097, lpCoeffSize);
	ASSERT_TRUE(lpCoeff != NULL);
	ASSERT_EQ(lpCoeffSize, c_M);

	engine::FIRConvolutionAddOverlap radix2;
	ASSERT_TRUE(radix2.init(lpCoeff, c_M, c_L));
	engine::FIRConvolutionAddOverlapSIMD simd;
	ASSERT_TRUE(simd.init(lpCoeff, c_M, c_L));

	std::mt19937 rng(12345);
	std::uniform_real_distribution<tfloat64> dist(-1.0, 1.0);

	std::vector<tfloat64> in(c_blocks * c_L);
	for(size_t i = 0; i < in.size(); i++)
	{
		in[i] = dist(rng);
	}

	std::vector<tfloat64> outR(c_L), outF(c_L);
	for(int b = 0; b < c_blocks; b++)
	{
		radix2.process(&in[b * c_L], &outR[0]);
		simd.process(&in[b * c_L], &outF[0]);
		for(int i = 0; i < c_L; i++)
		{
			EXPECT_NEAR(outF[i], outR[i], c_TOLERANCE) << "block " << b << " sample " << i;
		}
	}

	delete [] lpCoeff;
}

//-------------------------------------------------------------------------------------------

TEST(FIRConvolutionAddOverlapSIMD, matchesRadix2OctaveUpscale)
{
	const int c_M = 4097;
	const int c_L = 4096;
	const int c_blocks = 64;
	const tfloat64 c_TOLERANCE = 0.000000001;

	int lpCoeffSize;
	tfloat64 *lpCoeff = engine::getFIRFilterFromDB(engine::e_lowPassHalf_4097, lpCoeffSize);
	ASSERT_TRUE(lpCoeff != NULL);
	ASSERT_EQ(lpCoeffSize, c_M);

	engine::FIRConvolutionAddOverlapOctaveUpscale radix2;
	ASSERT_TRUE(radix2.init(lpCoeff, c_M, c_L));
	engine::FIRConvolutionAddOverlapSIMDOctaveUpscale simd;
	ASSERT_TRUE(simd.init(lpCoeff, c_M, c_L));
	ASSERT_EQ(simd.inputBlockSize(), c_L / 2);

	std::mt19937 rng(12345);
	std::uniform_real_distribution<tfloat64> dist(-1.0, 1.0);

	std::vector<tfloat64> in(c_blocks * (c_L / 2));
	for(size_t i = 0; i < in.size(); i++)
	{
		in[i] = dist(rng);
	}

	std::vector<tfloat64> outR(c_L), outF(c_L);
	for(int b = 0; b < c_blocks; b++)
	{
		radix2.process(&in[b * (c_L / 2)], &outR[0]);
		simd.process(&in[b * (c_L / 2)], &outF[0]);
		for(int i = 0; i < c_L; i++)
		{
			EXPECT_NEAR(outF[i], outR[i], c_TOLERANCE) << "block " << b << " sample " << i;
		}
	}

	delete [] lpCoeff;
}

namespace
{

//-------------------------------------------------------------------------------------------
// The comparison body of matchesFFTW and of every perTarget pass: 64 random blocks
// through the SIMD and the FFTW class, EXPECT_NEAR within the tolerance.
void checkSIMDvsFFTW(const tfloat64 *lpCoeff, int c_M, int c_L, int c_blocks, tfloat64 c_TOLERANCE)
{
	engine::FIRConvolutionAddOverlapFFTW fftw;
	EXPECT_TRUE(fftw.init(lpCoeff, c_M, c_L));
	engine::FIRConvolutionAddOverlapSIMD simd;
	EXPECT_TRUE(simd.init(lpCoeff, c_M, c_L));

	std::mt19937 rng(12345);
	std::uniform_real_distribution<tfloat64> dist(-1.0, 1.0);

	std::vector<tfloat64> in(c_blocks * c_L);
	for(size_t i = 0; i < in.size(); i++)
	{
		in[i] = dist(rng);
	}

	std::vector<tfloat64> outF(c_L), outS(c_L);
	for(int b = 0; b < c_blocks; b++)
	{
		fftw.process(&in[b * c_L], &outF[0]);
		simd.process(&in[b * c_L], &outS[0]);
		for(int i = 0; i < c_L; i++)
		{
			EXPECT_NEAR(outS[i], outF[i], c_TOLERANCE) << "block " << b << " sample " << i;
		}
	}
}

} // namespace

//-------------------------------------------------------------------------------------------

TEST(FIRConvolutionAddOverlapSIMD, matchesFFTW)
{
	const int c_M = 4097;
	const int c_L = 4096;
	const tfloat64 c_TOLERANCE = 0.000000000001;

	int lpCoeffSize;
	tfloat64 *lpCoeff = engine::getFIRFilterFromDB(engine::e_lowPassHalf_4097, lpCoeffSize);
	ASSERT_TRUE(lpCoeff != NULL);
	ASSERT_EQ(lpCoeffSize, c_M);

	fprintf(stdout, "TARGET %s lanes=%d\n", engine::FIRConvolutionAddOverlapSIMD::simdTargetName(),
		engine::FIRConvolutionAddOverlapSIMD::simdLanes());

	checkSIMDvsFFTW(lpCoeff, c_M, c_L, 64, c_TOLERANCE);

	delete [] lpCoeff;
}

//-------------------------------------------------------------------------------------------

TEST(FIRConvolutionAddOverlapSIMD, matchesFFTWOctaveUpscale)
{
	const int c_M = 4097;
	const int c_L = 4096;
	const int c_blocks = 64;
	const tfloat64 c_TOLERANCE = 0.000000000001;

	int lpCoeffSize;
	tfloat64 *lpCoeff = engine::getFIRFilterFromDB(engine::e_lowPassHalf_4097, lpCoeffSize);
	ASSERT_TRUE(lpCoeff != NULL);
	ASSERT_EQ(lpCoeffSize, c_M);

	engine::FIRConvolutionAddOverlapFFTWOctaveUpscale fftw;
	ASSERT_TRUE(fftw.init(lpCoeff, c_M, c_L));
	engine::FIRConvolutionAddOverlapSIMDOctaveUpscale simd;
	ASSERT_TRUE(simd.init(lpCoeff, c_M, c_L));
	ASSERT_EQ(simd.inputBlockSize(), c_L / 2);

	fprintf(stdout, "TARGET %s lanes=%d\n", engine::FIRConvolutionAddOverlapSIMDOctaveUpscale::simdTargetName(),
		engine::FIRConvolutionAddOverlapSIMDOctaveUpscale::simdLanes());

	std::mt19937 rng(12345);
	std::uniform_real_distribution<tfloat64> dist(-1.0, 1.0);

	std::vector<tfloat64> in(c_blocks * (c_L / 2));
	for(size_t i = 0; i < in.size(); i++)
	{
		in[i] = dist(rng);
	}

	std::vector<tfloat64> outF(c_L), outS(c_L);
	for(int b = 0; b < c_blocks; b++)
	{
		fftw.process(&in[b * (c_L / 2)], &outF[0]);
		simd.process(&in[b * (c_L / 2)], &outS[0]);
		for(int i = 0; i < c_L; i++)
		{
			EXPECT_NEAR(outS[i], outF[i], c_TOLERANCE) << "block " << b << " sample " << i;
		}
	}

	delete [] lpCoeff;
}

//-------------------------------------------------------------------------------------------
// perTarget: rerun the matchesFFTW comparison on every Highway target this CPU can
// run (and on the automatic selection first), forcing each in turn. The mock is set
// through the engine's static helpers, not hwy:: directly: Highway is linked
// statically, so hwy::SetSupportedTargetsForTest called from the test binary would
// mock a copy of the per-DSO state the engine never reads (same pattern as
// sdmTrellisSetTarget). Targets the CPU lacks are not listed, so print which ran.
// The mock is restored to 0 (automatic) at the end.

TEST(FIRConvolutionAddOverlapSIMD, perTarget)
{
	const int c_M = 4097;
	const int c_L = 4096;
	const tfloat64 c_TOLERANCE = 0.000000000001;

	int lpCoeffSize;
	tfloat64 *lpCoeff = engine::getFIRFilterFromDB(engine::e_lowPassHalf_4097, lpCoeffSize);
	ASSERT_TRUE(lpCoeff != NULL);
	ASSERT_EQ(lpCoeffSize, c_M);

	std::vector<int64_t> targets = engine::FIRConvolutionAddOverlapSIMD::simdSupportedTargets();
	targets.insert(targets.begin(), 0);	// the automatic selection first

	for(int64_t target : targets)
	{
		engine::FIRConvolutionAddOverlapSIMD::simdSetTarget(target);
		checkSIMDvsFFTW(lpCoeff, c_M, c_L, 64, c_TOLERANCE);
		fprintf(stdout, "TARGET %s lanes=%d ok\n", engine::FIRConvolutionAddOverlapSIMD::simdTargetName(),
			engine::FIRConvolutionAddOverlapSIMD::simdLanes());
	}

	engine::FIRConvolutionAddOverlapSIMD::simdSetTarget(0);

	delete [] lpCoeff;
}

//-------------------------------------------------------------------------------------------
// fallbackMatchesFFTW: setSIMDEnabled(false) makes the kernels call the FFTW base
// class kernels - the whole pipeline becomes the FFTW class's, bit for bit. Both the
// plain and the octave upscale class.

TEST(FIRConvolutionAddOverlapSIMD, fallbackMatchesFFTW)
{
	const int c_M = 4097;
	const int c_L = 4096;
	const int c_blocks = 8;

	int lpCoeffSize;
	tfloat64 *lpCoeff = engine::getFIRFilterFromDB(engine::e_lowPassHalf_4097, lpCoeffSize);
	ASSERT_TRUE(lpCoeff != NULL);
	ASSERT_EQ(lpCoeffSize, c_M);

	std::mt19937 rng(54321);
	std::uniform_real_distribution<tfloat64> dist(-1.0, 1.0);

	std::vector<tfloat64> in(c_blocks * c_L);
	for(size_t i = 0; i < in.size(); i++)
	{
		in[i] = dist(rng);
	}

	// Plain class.
	{
		engine::FIRConvolutionAddOverlapFFTW fftw;
		ASSERT_TRUE(fftw.init(lpCoeff, c_M, c_L));
		engine::FIRConvolutionAddOverlapSIMD simd;
		simd.setSIMDEnabled(false);
		ASSERT_FALSE(simd.isSIMDEnabled());
		ASSERT_TRUE(simd.init(lpCoeff, c_M, c_L));

		std::vector<tfloat64> outF(c_L), outS(c_L);
		for(int b = 0; b < c_blocks; b++)
		{
			fftw.process(&in[b * c_L], &outF[0]);
			simd.process(&in[b * c_L], &outS[0]);
			for(int i = 0; i < c_L; i++)
			{
				EXPECT_EQ(outS[i], outF[i]) << "block " << b << " sample " << i;
			}
		}
	}

	// Octave upscale class: the fallback runs the FFTW class's expansion and multiply.
	{
		engine::FIRConvolutionAddOverlapFFTWOctaveUpscale fftw;
		ASSERT_TRUE(fftw.init(lpCoeff, c_M, c_L));
		engine::FIRConvolutionAddOverlapSIMDOctaveUpscale simd;
		simd.setSIMDEnabled(false);
		ASSERT_FALSE(simd.isSIMDEnabled());
		ASSERT_TRUE(simd.init(lpCoeff, c_M, c_L));

		std::vector<tfloat64> outF(c_L), outS(c_L);
		for(int b = 0; b < c_blocks; b++)
		{
			fftw.process(&in[b * (c_L / 2)], &outF[0]);
			simd.process(&in[b * (c_L / 2)], &outS[0]);
			for(int i = 0; i < c_L; i++)
			{
				EXPECT_EQ(outS[i], outF[i]) << "block " << b << " sample " << i;
			}
		}
	}

	delete [] lpCoeff;
}

//-------------------------------------------------------------------------------------------

TEST(FIRConvolutionAddOverlapSIMD, batchMatchesSequential)
{
	const int c_M = 4097;
	const int c_L = 4096;
	const int c_noCalls = 3;
	const int c_blocksPerCall = 8;
	const int c_totalBlocks = c_noCalls * c_blocksPerCall;

	int lpCoeffSize;
	tfloat64 *lpCoeff = engine::getFIRFilterFromDB(engine::e_lowPassHalf_4097, lpCoeffSize);
	ASSERT_TRUE(lpCoeff != NULL);
	ASSERT_EQ(lpCoeffSize, c_M);

	std::mt19937 rng(54321);
	std::uniform_real_distribution<tfloat64> dist(-1.0, 1.0);

	// Plain class: processBatch with maxBlocks = 8 over several calls, vs a maxBlocks = 1
	// instance called with process() block by block. The same kernels and the same plans
	// (FFTW shares its measured wisdom within the process), so the results must be
	// bit identical.
	{
		std::vector<tfloat64> in(c_totalBlocks * c_L);
		for(size_t i = 0; i < in.size(); i++)
		{
			in[i] = dist(rng);
		}

		engine::FIRConvolutionAddOverlapSIMD sequential;
		ASSERT_TRUE(sequential.init(lpCoeff, c_M, c_L));
		ASSERT_EQ(sequential.maxBlocks(), 1);
		ASSERT_EQ(sequential.inputBlockSize(), c_L);

		std::vector<tfloat64> outSequential(c_totalBlocks * c_L);
		for(int b = 0; b < c_totalBlocks; b++)
		{
			sequential.process(&in[b * c_L], &outSequential[b * c_L]);
		}

		engine::FIRConvolutionAddOverlapSIMD batch;
		ASSERT_TRUE(batch.init(lpCoeff, c_M, c_L, c_blocksPerCall));
		ASSERT_EQ(batch.maxBlocks(), c_blocksPerCall);

		std::vector<tfloat64> outBatch(c_totalBlocks * c_L);
		for(int k = 0; k < c_noCalls; k++)
		{
			batch.processBatch(&in[k * c_blocksPerCall * c_L], &outBatch[k * c_blocksPerCall * c_L], c_blocksPerCall);
		}

		for(int i = 0; i < c_totalBlocks * c_L; i++)
		{
			EXPECT_EQ(outBatch[i], outSequential[i]) << "index " << i;
		}
	}

	// Octave upscale class: the same, with an input block of L / 2 samples.
	{
		std::vector<tfloat64> in(c_totalBlocks * (c_L / 2));
		for(size_t i = 0; i < in.size(); i++)
		{
			in[i] = dist(rng);
		}

		engine::FIRConvolutionAddOverlapSIMDOctaveUpscale sequential;
		ASSERT_TRUE(sequential.init(lpCoeff, c_M, c_L));
		ASSERT_EQ(sequential.inputBlockSize(), c_L / 2);

		std::vector<tfloat64> outSequential(c_totalBlocks * c_L);
		for(int b = 0; b < c_totalBlocks; b++)
		{
			sequential.process(&in[b * (c_L / 2)], &outSequential[b * c_L]);
		}

		engine::FIRConvolutionAddOverlapSIMDOctaveUpscale batch;
		ASSERT_TRUE(batch.init(lpCoeff, c_M, c_L, c_blocksPerCall));

		std::vector<tfloat64> outBatch(c_totalBlocks * c_L);
		for(int k = 0; k < c_noCalls; k++)
		{
			batch.processBatch(&in[k * c_blocksPerCall * (c_L / 2)], &outBatch[k * c_blocksPerCall * c_L], c_blocksPerCall);
		}

		for(int i = 0; i < c_totalBlocks * c_L; i++)
		{
			EXPECT_EQ(outBatch[i], outSequential[i]) << "index " << i;
		}
	}

	delete [] lpCoeff;
}

//-------------------------------------------------------------------------------------------

TEST(FIRConvolutionAddOverlapSIMD, threadedMatchesSequential)
{
	const int c_M = 4097;
	const int c_L = 4096;
	const int c_blocks = 8;

	int lpCoeffSize;
	tfloat64 *lpCoeff = engine::getFIRFilterFromDB(engine::e_lowPassHalf_4097, lpCoeffSize);
	ASSERT_TRUE(lpCoeff != NULL);
	ASSERT_EQ(lpCoeffSize, c_M);

	std::mt19937 rng(98765);
	std::uniform_real_distribution<tfloat64> dist(-1.0, 1.0);

	// Plain class: transformBlock for the block indices 0..7 in parallel, then overlapAdd
	// in the calling thread, vs a maxBlocks = 1 instance called with process() block by
	// block. Bit identical.
	{
		std::vector<tfloat64> in(c_blocks * c_L);
		for(size_t i = 0; i < in.size(); i++)
		{
			in[i] = dist(rng);
		}

		engine::FIRConvolutionAddOverlapSIMD sequential;
		ASSERT_TRUE(sequential.init(lpCoeff, c_M, c_L));

		std::vector<tfloat64> outSequential(c_blocks * c_L);
		for(int b = 0; b < c_blocks; b++)
		{
			sequential.process(&in[b * c_L], &outSequential[b * c_L]);
		}

		engine::FIRConvolutionAddOverlapSIMD *threaded = new engine::FIRConvolutionAddOverlapSIMD();
		ASSERT_TRUE(threaded->init(lpCoeff, c_M, c_L, c_blocks));

		std::vector<int> indices(c_blocks);
		for(int b = 0; b < c_blocks; b++)
		{
			indices[b] = b;
		}
		QtConcurrent::blockingMap(indices, [threaded, &in](int &b) {
			threaded->transformBlock(b, &in[b * c_L]);
		});

		std::vector<tfloat64> outThreaded(c_blocks * c_L);
		threaded->overlapAdd(&outThreaded[0], c_blocks);

		for(int i = 0; i < c_blocks * c_L; i++)
		{
			EXPECT_EQ(outThreaded[i], outSequential[i]) << "index " << i;
		}

		delete threaded;
	}

	// Octave upscale class: the same, with an input block of L / 2 samples.
	{
		std::vector<tfloat64> in(c_blocks * (c_L / 2));
		for(size_t i = 0; i < in.size(); i++)
		{
			in[i] = dist(rng);
		}

		engine::FIRConvolutionAddOverlapSIMDOctaveUpscale sequential;
		ASSERT_TRUE(sequential.init(lpCoeff, c_M, c_L));

		std::vector<tfloat64> outSequential(c_blocks * c_L);
		for(int b = 0; b < c_blocks; b++)
		{
			sequential.process(&in[b * (c_L / 2)], &outSequential[b * c_L]);
		}

		engine::FIRConvolutionAddOverlapSIMDOctaveUpscale *threaded = new engine::FIRConvolutionAddOverlapSIMDOctaveUpscale();
		ASSERT_TRUE(threaded->init(lpCoeff, c_M, c_L, c_blocks));

		std::vector<int> indices(c_blocks);
		for(int b = 0; b < c_blocks; b++)
		{
			indices[b] = b;
		}
		QtConcurrent::blockingMap(indices, [threaded, &in](int &b) {
			threaded->transformBlock(b, &in[b * (c_L / 2)]);
		});

		std::vector<tfloat64> outThreaded(c_blocks * c_L);
		threaded->overlapAdd(&outThreaded[0], c_blocks);

		for(int i = 0; i < c_blocks * c_L; i++)
		{
			EXPECT_EQ(outThreaded[i], outSequential[i]) << "index " << i;
		}

		delete threaded;
	}

	delete [] lpCoeff;
}

//-------------------------------------------------------------------------------------------

TEST(FIRConvolutionAddOverlapSIMD, concurrentInit)
{
	// Eight instances are created from several threads at once: every fftw_plan_* and
	// fftw_destroy_plan call goes through the planner mutex in the .cxx. Each task inits
	// its own instance, checks it, then destroys it in its own task.
	const int c_M = 4097;
	const int c_L = 4096;
	const int c_instances = 8;

	int lpCoeffSize;
	tfloat64 *lpCoeff = engine::getFIRFilterFromDB(engine::e_lowPassHalf_4097, lpCoeffSize);
	ASSERT_TRUE(lpCoeff != NULL);
	ASSERT_EQ(lpCoeffSize, c_M);

	engine::FIRConvolutionAddOverlapSIMD **instances = new engine::FIRConvolutionAddOverlapSIMD *[c_instances];
	for(int i = 0; i < c_instances; i++)
	{
		instances[i] = new engine::FIRConvolutionAddOverlapSIMD();
	}

	std::vector<int> indices(c_instances);
	for(int i = 0; i < c_instances; i++)
	{
		indices[i] = i;
	}
	std::vector<int> results(c_instances, 0);

	QtConcurrent::blockingMap(indices, [instances, lpCoeff, c_M, c_L, &results](int &i) {
		bool ok = instances[i]->init(lpCoeff, c_M, c_L, 4);
		results[i] = ok ? 1 : 0;
		delete instances[i];
		instances[i] = NULL;
	});

	for(int i = 0; i < c_instances; i++)
	{
		EXPECT_EQ(results[i], 1) << "instance " << i;
	}

	delete [] instances;
	delete [] lpCoeff;
}

//-------------------------------------------------------------------------------------------
// filterBankQtConcurrent: the WORKED EXAMPLE of the block API, for Stuart to copy into
// PCMToDSDTrellis::processSDMTrellisCPU later. The three rules:
//
// 1. TRANSFORMS IN PARALLEL: QtConcurrent::blockingMap over the block indices
//    0..noBlocks-1; each task calls transformBlock(b, stageIn + b * inputBlockSize()).
//    transformBlock writes only block b's own buffers, so distinct blocks are thread safe.
// 2. OVERLAP ADD IS SERIAL, AFTER ALL TRANSFORMS: overlapAdd(stageOut, noBlocks) runs in
//    the calling thread once blockingMap has returned: block b needs block b-1's tail, so
//    this pass cannot be parallelised (it is cheap). The tail of the last block is kept by
//    the instance for the next call, so the calls must go through the same instance, in
//    order.
// 3. STAGES ARE SEQUENTIAL: stage s+1's input is stage s's output, so a stage can only
//    start when the previous stage's overlapAdd has finished.

TEST(FIRConvolutionAddOverlapSIMD, filterBankQtConcurrent)
{
	// The first three stages of the PCMToDSD filter bank (8x upscale), as in
	// PCMToDSD.cxx's c_filterDescriptions. Stage s+1's input block size is stage s's
	// output block size L.
	const int c_noStages = 3;
	const engine::FIRFilterType c_filterType[c_noStages] = {engine::e_lpHalf_DSD1, engine::e_lpQuarter_DSD2, engine::e_lpQuarter_DSD4};
	const int c_firSize[c_noStages] = {2049, 4097, 8193};
	const int c_blockSize[c_noStages] = {2048, 4096, 8192};	// L of each stage

	const int c_blocksPerCall = 16;	// maxBlocks of every stage
	const int c_noCalls = 4;
	const int c_totalBlocks = c_blocksPerCall * c_noCalls;

	const int c_inputBlockSize = c_blockSize[0] / 2;	// stage 0 is an octave upscale: 1024

	int lpCoeffSize;
	tfloat64 *lpCoeff[c_noStages];
	engine::FIRConvolutionAddOverlapSIMDOctaveUpscale *stages[c_noStages];
	for(int s = 0; s < c_noStages; s++)
	{
		lpCoeff[s] = engine::getFIRFilterFromDB(c_filterType[s], lpCoeffSize);
		ASSERT_TRUE(lpCoeff[s] != NULL);
		ASSERT_EQ(lpCoeffSize, c_firSize[s]);

		stages[s] = new engine::FIRConvolutionAddOverlapSIMDOctaveUpscale();
		ASSERT_TRUE(stages[s]->init(lpCoeff[s], c_firSize[s], c_blockSize[s], c_blocksPerCall));
		ASSERT_EQ(stages[s]->maxBlocks(), c_blocksPerCall);
		ASSERT_EQ(stages[s]->inputBlockSize(), c_blockSize[s] / 2);
	}

	std::mt19937 rng(13579);
	std::uniform_real_distribution<tfloat64> dist(-1.0, 1.0);

	std::vector<tfloat64> input(c_totalBlocks * c_inputBlockSize);
	for(size_t i = 0; i < input.size(); i++)
	{
		input[i] = dist(rng);
	}

	// Per stage buffers. stageOut[s] has c_blocksPerCall * L[s] samples, which is
	// exactly stage s+1's stageIn: the buffers are aliased, no copy needed.
	std::vector<tfloat64> stageOut[c_noStages];
	stageOut[0].resize(c_blocksPerCall * c_blockSize[0]);
	stageOut[1].resize(c_blocksPerCall * c_blockSize[1]);
	stageOut[2].resize(c_blocksPerCall * c_blockSize[2]);

	std::vector<tfloat64> finalOut(c_totalBlocks * c_blockSize[2]);

	for(int k = 0; k < c_noCalls; k++)
	{
		// Rule 3 makes the stages sequential; within a stage, rules 1 and 2.
		for(int s = 0; s < c_noStages; s++)
		{
			tfloat64 *in = (s == 0) ? &input[k * c_blocksPerCall * c_inputBlockSize] : &stageOut[s - 1][0];

			// Rule 1: the transforms of the 16 blocks run in parallel.
			std::vector<int> indices(c_blocksPerCall);
			for(int b = 0; b < c_blocksPerCall; b++)
			{
				indices[b] = b;
			}
			QtConcurrent::blockingMap(indices, [stages, s, in](int &b) {
				stages[s]->transformBlock(b, in + b * stages[s]->inputBlockSize());
			});

			// Rule 2: the overlap stage is serial, after blockingMap has returned.
			stages[s]->overlapAdd(&stageOut[s][0], c_blocksPerCall);
		}

		// The last stage's output of this call feeds the comparison buffer.
		memcpy(&finalOut[k * c_blocksPerCall * c_blockSize[2]], &stageOut[2][0], sizeof(tfloat64) * c_blocksPerCall * c_blockSize[2]);
	}

	// The reference: the same three-stage chain, run with process() block by block in one
	// thread. Same filters, same instances' state machine (the tail carries across the
	// calls), so the results must be bit identical.
	engine::FIRConvolutionAddOverlapSIMDOctaveUpscale *reference[c_noStages];
	for(int s = 0; s < c_noStages; s++)
	{
		reference[s] = new engine::FIRConvolutionAddOverlapSIMDOctaveUpscale();
		ASSERT_TRUE(reference[s]->init(lpCoeff[s], c_firSize[s], c_blockSize[s]));
	}

	std::vector<tfloat64> ref0(c_blockSize[0]), ref1(c_blockSize[1]), ref2(c_blockSize[2]);
	std::vector<tfloat64> refOut(c_totalBlocks * c_blockSize[2]);
	for(int b = 0; b < c_totalBlocks; b++)
	{
		reference[0]->process(&input[b * c_inputBlockSize], &ref0[0]);
		reference[1]->process(&ref0[0], &ref1[0]);
		reference[2]->process(&ref1[0], &ref2[0]);
		memcpy(&refOut[b * c_blockSize[2]], &ref2[0], sizeof(tfloat64) * c_blockSize[2]);
	}

	for(int i = 0; i < c_totalBlocks * c_blockSize[2]; i++)
	{
		EXPECT_EQ(finalOut[i], refOut[i]) << "index " << i;
	}

	for(int s = 0; s < c_noStages; s++)
	{
		delete stages[s];
		delete reference[s];
		delete [] lpCoeff[s];
	}
}

//-------------------------------------------------------------------------------------------

TEST(FIRConvolutionAddOverlapSIMD, nonPowerOfTwo)
{
	// N = L + M - 1 = 1024 + 513 - 1 = 1536 = 3 * 512: not a power of 2. FFTW accepts
	// it; the radix-2 classes would not.
	const int c_M = 513;
	const int c_L = 1024;
	const tfloat64 c_TOLERANCE = 0.000000001;

	std::mt19937 rng(24680);
	std::uniform_real_distribution<tfloat64> dist(-1.0, 1.0);

	std::vector<tfloat64> fir(c_M);
	for(size_t i = 0; i < fir.size(); i++)
	{
		fir[i] = dist(rng);
	}
	std::vector<tfloat64> in(c_L);
	for(size_t i = 0; i < in.size(); i++)
	{
		in[i] = dist(rng);
	}

	engine::FIRConvolutionAddOverlapSIMD conv;
	ASSERT_TRUE(conv.init(&fir[0], c_M, c_L));
	ASSERT_EQ(conv.inputBlockSize(), c_L);

	std::vector<tfloat64> out(c_L);
	conv.process(&in[0], &out[0]);

	// Direct time domain convolution. First block, so the overlap tail is zero:
	// out[i] = sum over j of fir[j] * in[i - j], in zero outside [0, L).
	for(int i = 0; i < c_L; i++)
	{
		tfloat64 expect = 0.0;
		for(int j = 0; j < c_M; j++)
		{
			int k = i - j;
			if(k >= 0)
			{
				expect += fir[j] * in[k];
			}
		}
		EXPECT_NEAR(out[i], expect, c_TOLERANCE) << "sample " << i;
	}
}

//-------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------
// Step 5 - the benchmarks. Octave upscale classes only (that is what the PCMToDSD filter
// bank uses): FIRConvolutionAddOverlapOctaveUpscale (radix-2), ...FFTWOctaveUpscale and
// ...SIMDOctaveUpscale. Timing: std::chrono::steady_clock, one warm-up batch, two timed
// runs, the better figure kept; the suite is run twice and the better figure of each line
// is used (see the campaign log).

namespace
{

// The global QThreadPool, used unchanged, as the codec does (PCMToDSDTrellis reads
// maxThreadCount() the same way; Qt defaults the global pool to idealThreadCount()).
int speedPoolThreads()
{
	int noThreads = QThreadPool::globalInstance()->maxThreadCount();
	if(noThreads < 1)
	{
		noThreads = 1;
	}
	return noThreads;
}

// Warm-up, then two timed runs of run(); the better blocks_per_sec of the two is kept.
double speedBlocksPerSec(const std::function<void()> &run, int noBlocks)
{
	run();	// warm up: pool threads up, caches and FFTW plans hot

	double best = 0.0;
	for(int k = 0; k < 2; k++)
	{
		std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
		run();
		std::chrono::steady_clock::time_point t1 = std::chrono::steady_clock::now();
		double seconds = std::chrono::duration<double>(t1 - t0).count();
		double blocksPerSec = noBlocks / seconds;
		if(blocksPerSec > best)
		{
			best = blocksPerSec;
		}
	}
	return best;
}

// One two phase batch of the filterBankQtConcurrent pattern: transformBlock for the
// batch's block indices in parallel on the global QThreadPool, overlapAdd in the calling
// thread. in holds noBlocks * inputBlockSize() samples at inBase; out gets noBlocks * m_L.
void speedRunBatch(engine::FIRConvolutionAddOverlapFFTW *filter, const tfloat64 *inBase,
	tfloat64 *outBase, std::vector<int> &indices)
{
	const int inBlock = filter->inputBlockSize();
	QtConcurrent::blockingMap(indices, [filter, inBase, inBlock](int &b) {
		filter->transformBlock(b, inBase + b * inBlock);
	});
	filter->overlapAdd(outBase, static_cast<int>(indices.size()));
}

} // namespace

//-------------------------------------------------------------------------------------------
// speed_filterBankStages: the (firSize, outputSize) pairs of the DSD64 from 44.1 kHz
// chain - PCMToDSD.cxx's c_filterDescriptions stages 2..7, the chain filterForFrequency(
// 44100) = e_lpHalf_DSD2 builds for dsdTimes = 64. Stage s sees 44100 * 2^s input samples
// per second and an L / 2 = 2048 * 2^s sample input block, so every stage processes
// 44100 / 2048 = 21.5 blocks per second: one batch of maxBlocks = 64 is ~3 s of audio,
// more than the 2 s asked for. The one thread figures use process(); the threaded figures
// the two phase API in batches of maxBlocks = 64 (4 batches, 256 blocks, for a stable
// window).

TEST(FIRConvolutionAddOverlapSIMD, speed_filterBankStages)
{
	const int c_noStages = 6;
	const engine::FIRFilterType c_filterType[c_noStages] = {
		engine::e_lpHalf_DSD2, engine::e_lpQuarter_DSD4, engine::e_lpQuarter_DSD8,
		engine::e_lpQuarter_DSD16, engine::e_lpQuarter_DSD32, engine::e_lpQuarter_DSD64 };
	const int c_firSize[c_noStages] = {4097, 8193, 16385, 32769, 65537, 131073};
	const int c_blockSize[c_noStages] = {4096, 8192, 16384, 32768, 65536, 131072};	// L

	const int c_noBlocks = 64;			// one batch of maxBlocks = 64
	const int c_threadedBlocks = 256;	// 4 batches, for the threaded figures

	const int noThreads = speedPoolThreads();
	fprintf(stdout, "TARGET %s lanes=%d QThreadPool=%d\n",
		engine::FIRConvolutionAddOverlapSIMDOctaveUpscale::simdTargetName(),
		engine::FIRConvolutionAddOverlapSIMDOctaveUpscale::simdLanes(), noThreads);

	std::mt19937 rng(24680);
	std::uniform_real_distribution<tfloat64> dist(-1.0, 1.0);

	for(int s = 0; s < c_noStages; s++)
	{
		const int c_M = c_firSize[s];
		const int c_L = c_blockSize[s];
		const int c_inBlock = c_L / 2;	// the octave input block

		int lpCoeffSize;
		tfloat64 *lpCoeff = engine::getFIRFilterFromDB(c_filterType[s], lpCoeffSize);
		ASSERT_TRUE(lpCoeff != NULL);
		ASSERT_EQ(lpCoeffSize, c_M);

		std::vector<tfloat64> in(c_threadedBlocks * c_inBlock);
		for(size_t i = 0; i < in.size(); i++)
		{
			in[i] = dist(rng);
		}
		std::vector<tfloat64> out(c_threadedBlocks * c_L);

		// radix-2, one thread: process() block by block.
		{
			engine::FIRConvolutionAddOverlapOctaveUpscale radix2;
			ASSERT_TRUE(radix2.init(lpCoeff, c_M, c_L));
			double bps = speedBlocksPerSec([&]() {
				for(int b = 0; b < c_noBlocks; b++)
				{
					radix2.process(&in[b * c_inBlock], &out[b * c_L]);
				}
			}, c_noBlocks);
			fprintf(stdout, "BENCH class=radix2 M=%d L=%d threads=1 blocks_per_sec=%.0f\n", c_M, c_L, bps);
		}

		// FFTW, one thread: process().
		{
			engine::FIRConvolutionAddOverlapFFTWOctaveUpscale fftw;
			ASSERT_TRUE(fftw.init(lpCoeff, c_M, c_L));
			double bps = speedBlocksPerSec([&]() {
				for(int b = 0; b < c_noBlocks; b++)
				{
					fftw.process(&in[b * c_inBlock], &out[b * c_L]);
				}
			}, c_noBlocks);
			fprintf(stdout, "BENCH class=fftw M=%d L=%d threads=1 blocks_per_sec=%.0f\n", c_M, c_L, bps);
		}

		// SIMD, one thread: process().
		{
			engine::FIRConvolutionAddOverlapSIMDOctaveUpscale simd;
			ASSERT_TRUE(simd.init(lpCoeff, c_M, c_L));
			double bps = speedBlocksPerSec([&]() {
				for(int b = 0; b < c_noBlocks; b++)
				{
					simd.process(&in[b * c_inBlock], &out[b * c_L]);
				}
			}, c_noBlocks);
			fprintf(stdout, "BENCH class=simd M=%d L=%d threads=1 blocks_per_sec=%.0f\n", c_M, c_L, bps);
		}

		// FFTW and SIMD, two phase API on the global QThreadPool.
		std::vector<int> batch(c_noBlocks);
		for(int b = 0; b < c_noBlocks; b++)
		{
			batch[b] = b;
		}

		{
			engine::FIRConvolutionAddOverlapFFTWOctaveUpscale *fftw =
				new engine::FIRConvolutionAddOverlapFFTWOctaveUpscale();
			ASSERT_TRUE(fftw->init(lpCoeff, c_M, c_L, c_noBlocks));
			double bps = speedBlocksPerSec([&]() {
				for(int k = 0; k < c_threadedBlocks / c_noBlocks; k++)
				{
					speedRunBatch(fftw, &in[k * c_noBlocks * c_inBlock],
						&out[k * c_noBlocks * c_L], batch);
				}
			}, c_threadedBlocks);
			fprintf(stdout, "BENCH class=fftw M=%d L=%d threads=%d blocks_per_sec=%.0f\n",
				c_M, c_L, noThreads, bps);
			delete fftw;
		}

		{
			engine::FIRConvolutionAddOverlapSIMDOctaveUpscale *simd =
				new engine::FIRConvolutionAddOverlapSIMDOctaveUpscale();
			ASSERT_TRUE(simd->init(lpCoeff, c_M, c_L, c_noBlocks));
			double bps = speedBlocksPerSec([&]() {
				for(int k = 0; k < c_threadedBlocks / c_noBlocks; k++)
				{
					speedRunBatch(simd, &in[k * c_noBlocks * c_inBlock],
						&out[k * c_noBlocks * c_L], batch);
				}
			}, c_threadedBlocks);
			fprintf(stdout, "BENCH class=simd M=%d L=%d threads=%d blocks_per_sec=%.0f\n",
				c_M, c_L, noThreads, bps);
			delete simd;
		}

		delete [] lpCoeff;
	}
}

//-------------------------------------------------------------------------------------------
// speed_filterBankQtConcurrent: the three stage chain of the filterBankQtConcurrent test
// - (2049, 2048), (4097, 4096), (8193, 8192) - timed the same way. One chain block is one
// pass through the three stages, consuming the 1024 sample stage 0 input block. The
// radix-2 chain runs with process() (the radix-2 classes have no batch API, so threads=1
// is the only figure); the FFTW and SIMD chains also run with the two phase API on the
// global QThreadPool.

TEST(FIRConvolutionAddOverlapSIMD, speed_filterBankQtConcurrent)
{
	const int c_noStages = 3;
	const engine::FIRFilterType c_filterType[c_noStages] = {engine::e_lpHalf_DSD1, engine::e_lpQuarter_DSD2, engine::e_lpQuarter_DSD4};
	const int c_firSize[c_noStages] = {2049, 4097, 8193};
	const int c_blockSize[c_noStages] = {2048, 4096, 8192};	// L of each stage

	const int c_noBlocks = 64;			// one batch of maxBlocks = 64
	const int c_singleBlocks = 128;		// one thread figures: ~3 s of audio at 44.1 kHz
	const int c_threadedBlocks = 256;	// 4 batches, for the threaded figures

	const int c_inputBlockSize = c_blockSize[0] / 2;	// stage 0 is an octave upscale: 1024

	const int noThreads = speedPoolThreads();
	fprintf(stdout, "TARGET %s lanes=%d QThreadPool=%d\n",
		engine::FIRConvolutionAddOverlapSIMDOctaveUpscale::simdTargetName(),
		engine::FIRConvolutionAddOverlapSIMDOctaveUpscale::simdLanes(), noThreads);

	int lpCoeffSize;
	tfloat64 *lpCoeff[c_noStages];
	for(int s = 0; s < c_noStages; s++)
	{
		lpCoeff[s] = engine::getFIRFilterFromDB(c_filterType[s], lpCoeffSize);
		ASSERT_TRUE(lpCoeff[s] != NULL);
		ASSERT_EQ(lpCoeffSize, c_firSize[s]);
	}

	std::mt19937 rng(13579);
	std::uniform_real_distribution<tfloat64> dist(-1.0, 1.0);

	std::vector<tfloat64> input(c_threadedBlocks * c_inputBlockSize);
	for(size_t i = 0; i < input.size(); i++)
	{
		input[i] = dist(rng);
	}

	// The one thread figures: the three stages with process(), block by block.
	{
		std::vector<tfloat64> s0(c_blockSize[0]), s1(c_blockSize[1]), s2(c_blockSize[2]);

		// radix-2.
		{
			engine::FIRConvolutionAddOverlapOctaveUpscale *radix2[c_noStages];
			for(int s = 0; s < c_noStages; s++)
			{
				radix2[s] = new engine::FIRConvolutionAddOverlapOctaveUpscale();
				ASSERT_TRUE(radix2[s]->init(lpCoeff[s], c_firSize[s], c_blockSize[s]));
			}
			double bps = speedBlocksPerSec([&]() {
				for(int b = 0; b < c_singleBlocks; b++)
				{
					radix2[0]->process(&input[b * c_inputBlockSize], &s0[0]);
					radix2[1]->process(&s0[0], &s1[0]);
					radix2[2]->process(&s1[0], &s2[0]);
				}
			}, c_singleBlocks);
			fprintf(stdout, "BENCH class=radix2 chain=3 threads=1 blocks_per_sec=%.0f\n", bps);
			for(int s = 0; s < c_noStages; s++)
			{
				delete radix2[s];
			}
		}

		// FFTW.
		{
			engine::FIRConvolutionAddOverlapFFTWOctaveUpscale *fftw[c_noStages];
			for(int s = 0; s < c_noStages; s++)
			{
				fftw[s] = new engine::FIRConvolutionAddOverlapFFTWOctaveUpscale();
				ASSERT_TRUE(fftw[s]->init(lpCoeff[s], c_firSize[s], c_blockSize[s]));
			}
			double bps = speedBlocksPerSec([&]() {
				for(int b = 0; b < c_singleBlocks; b++)
				{
					fftw[0]->process(&input[b * c_inputBlockSize], &s0[0]);
					fftw[1]->process(&s0[0], &s1[0]);
					fftw[2]->process(&s1[0], &s2[0]);
				}
			}, c_singleBlocks);
			fprintf(stdout, "BENCH class=fftw chain=3 threads=1 blocks_per_sec=%.0f\n", bps);
			for(int s = 0; s < c_noStages; s++)
			{
				delete fftw[s];
			}
		}

		// SIMD.
		{
			engine::FIRConvolutionAddOverlapSIMDOctaveUpscale *simd[c_noStages];
			for(int s = 0; s < c_noStages; s++)
			{
				simd[s] = new engine::FIRConvolutionAddOverlapSIMDOctaveUpscale();
				ASSERT_TRUE(simd[s]->init(lpCoeff[s], c_firSize[s], c_blockSize[s]));
			}
			double bps = speedBlocksPerSec([&]() {
				for(int b = 0; b < c_singleBlocks; b++)
				{
					simd[0]->process(&input[b * c_inputBlockSize], &s0[0]);
					simd[1]->process(&s0[0], &s1[0]);
					simd[2]->process(&s1[0], &s2[0]);
				}
			}, c_singleBlocks);
			fprintf(stdout, "BENCH class=simd chain=3 threads=1 blocks_per_sec=%.0f\n", bps);
			for(int s = 0; s < c_noStages; s++)
			{
				delete simd[s];
			}
		}
	}

	// The threaded figures: the two phase API, batches of maxBlocks = 64. stageOut[s] is
	// stage s+1's input, aliased as in the filterBankQtConcurrent test.
	{
		std::vector<tfloat64> stageOut[c_noStages];
		for(int s = 0; s < c_noStages; s++)
		{
			stageOut[s].resize(c_noBlocks * c_blockSize[s]);
		}

		std::vector<int> batch(c_noBlocks);
		for(int b = 0; b < c_noBlocks; b++)
		{
			batch[b] = b;
		}

		engine::FIRConvolutionAddOverlapFFTWOctaveUpscale *fftw[c_noStages];
		engine::FIRConvolutionAddOverlapSIMDOctaveUpscale *simd[c_noStages];
		for(int s = 0; s < c_noStages; s++)
		{
			fftw[s] = new engine::FIRConvolutionAddOverlapFFTWOctaveUpscale();
			ASSERT_TRUE(fftw[s]->init(lpCoeff[s], c_firSize[s], c_blockSize[s], c_noBlocks));
			simd[s] = new engine::FIRConvolutionAddOverlapSIMDOctaveUpscale();
			ASSERT_TRUE(simd[s]->init(lpCoeff[s], c_firSize[s], c_blockSize[s], c_noBlocks));
		}

		double bpsF = speedBlocksPerSec([&]() {
			for(int k = 0; k < c_threadedBlocks / c_noBlocks; k++)
			{
				for(int s = 0; s < c_noStages; s++)
				{
					const tfloat64 *in = (s == 0) ? &input[k * c_noBlocks * c_inputBlockSize] : &stageOut[s - 1][0];
					speedRunBatch(fftw[s], in, &stageOut[s][0], batch);
				}
			}
		}, c_threadedBlocks);
		fprintf(stdout, "BENCH class=fftw chain=3 threads=%d blocks_per_sec=%.0f\n", noThreads, bpsF);

		double bpsS = speedBlocksPerSec([&]() {
			for(int k = 0; k < c_threadedBlocks / c_noBlocks; k++)
			{
				for(int s = 0; s < c_noStages; s++)
				{
					const tfloat64 *in = (s == 0) ? &input[k * c_noBlocks * c_inputBlockSize] : &stageOut[s - 1][0];
					speedRunBatch(simd[s], in, &stageOut[s][0], batch);
				}
			}
		}, c_threadedBlocks);
		fprintf(stdout, "BENCH class=simd chain=3 threads=%d blocks_per_sec=%.0f\n", noThreads, bpsS);

		for(int s = 0; s < c_noStages; s++)
		{
			delete fftw[s];
			delete simd[s];
		}
	}

	for(int s = 0; s < c_noStages; s++)
	{
		delete [] lpCoeff[s];
	}
}

//-------------------------------------------------------------------------------------------