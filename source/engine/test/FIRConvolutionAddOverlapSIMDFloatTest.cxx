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
#include <cmath>
#include <cstring>
#include <functional>
#include <random>
#include <vector>

using namespace omega;

//-------------------------------------------------------------------------------------------
// The float SIMD classes: the fifteen tests of FIRConvolutionAddOverlapSIMDTest.cxx
// that are not speed_* again, with FIRConvolutionAddOverlapSIMDFloat and
// FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat, plus inputTypesMatch and
// chainAccuracy.
//
// The codec driven tests keep their tfloat64 signal buffers (filled from the
// codec) and go in through the double input overload; the synthetic signal tests
// use tfloat32 buffers through the float input overload. Wherever a float result
// is compared with a double one, or with the other implementation's float output,
// the float limit applies:
// |float - expected| <= 2e-6 * max(1, P), P the largest |expected| of the test.
// The pre-measured worst errors are 7e-7 after one stage and 1.1e-6 after two
// stages, far below the limit; anything far above it is a bug. Float against
// float of the same class (batch, threaded, filter bank, inputTypesMatch) stays
// bit exact, and so does the SIMD disabled fallback against the FFTW float class.

TEST(FIRConvolutionAddOverlapSIMDFloat, halfLowPassFFTSameFrequency)
{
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

	engine::FIRConvolutionAddOverlapSIMDFloat *filter[2];
	for(int fIdx = 0; fIdx < noChannels; fIdx++)
	{
		filter[fIdx] = new engine::FIRConvolutionAddOverlapSIMDFloat();
		ASSERT_TRUE(filter[fIdx]->init(lpCoeff, c_blockSize + 1, c_blockSize));
	}

	tfloat64 *inL = new tfloat64 [c_blockSize];
	tfloat64 *inR = new tfloat64 [c_blockSize];
	tfloat32 *outL = new tfloat32 [c_blockSize];
	tfloat32 *outR = new tfloat32 [c_blockSize];

	engine::RData data(c_blockSize, codec->noChannels(), codec->noChannels());
	engine::RData expectData(c_blockSize, codec->noChannels(), codec->noChannels());

	// P, the largest |expected| of this test: a first pass over the expected file
	// with its own codec instance (Codec::get creates an unmanaged one). The float
	// limit is 2e-6 * max(1, P); the pre-measured worst error after one stage is
	// 7e-7, far below it.
	tfloat64 P = 0.0;
	{
		engine::Codec *scanCodec = engine::Codec::get(expectFileName);
		ASSERT_TRUE(scanCodec != NULL);
		ASSERT_TRUE(scanCodec->init());

		engine::RData scanData(c_blockSize, scanCodec->noChannels(), scanCodec->noChannels());
		bool scanLoop = true;
		do
		{
			scanLoop = scanCodec->next(scanData);
			if(scanData.noParts() > 0)
			{
				const tfloat64 *expect = scanData.partData(0);
				for(int i = 0; i < c_blockSize; i++)
				{
					tfloat64 v0 = expect[(i << 1) + 0];
					tfloat64 v1 = expect[(i << 1) + 1];
					if(v0 < 0.0)
					{
						v0 = -v0;
					}
					if(v1 < 0.0)
					{
						v1 = -v1;
					}
					if(v0 > P)
					{
						P = v0;
					}
					if(v1 > P)
					{
						P = v1;
					}
				}
			}
			scanData.reset();
		} while(scanLoop);

		scanCodec->close();
		delete scanCodec;
	}
	const tfloat64 c_LIMIT = 2e-6 * (P > 1.0 ? P : 1.0);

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
					EXPECT_NEAR(expect[(i << 1) + 0], outL[i], c_LIMIT);
					EXPECT_NEAR(expect[(i << 1) + 1], outR[i], c_LIMIT);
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

TEST(FIRConvolutionAddOverlapSIMDFloat, halfLowPassFFTDoubleFrequency)
{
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

	engine::FIRConvolutionAddOverlapSIMDFloat *filter[2];
	for(int fIdx = 0; fIdx < noChannels; fIdx++)
	{
		filter[fIdx] = new engine::FIRConvolutionAddOverlapSIMDFloat();
		ASSERT_TRUE(filter[fIdx]->init(lpCoeff, c_blockSize + 1, c_blockSize));
	}

	tfloat64 *inL = new tfloat64 [c_blockSize];
	tfloat64 *inR = new tfloat64 [c_blockSize];
	tfloat32 *outL = new tfloat32 [c_blockSize];
	tfloat32 *outR = new tfloat32 [c_blockSize];

	engine::RData data(c_blockSize / 2, codec->noChannels(), codec->noChannels());
	engine::RData expectData(c_blockSize, codec->noChannels(), codec->noChannels());

	// P, the largest |expected| of this test: a first pass over the expected file
	// with its own codec instance (Codec::get creates an unmanaged one). The float
	// limit is 2e-6 * max(1, P); the pre-measured worst error after one stage is
	// 7e-7, far below it.
	tfloat64 P = 0.0;
	{
		engine::Codec *scanCodec = engine::Codec::get(expectFileName);
		ASSERT_TRUE(scanCodec != NULL);
		ASSERT_TRUE(scanCodec->init());

		engine::RData scanData(c_blockSize, scanCodec->noChannels(), scanCodec->noChannels());
		bool scanLoop = true;
		do
		{
			scanLoop = scanCodec->next(scanData);
			if(scanData.noParts() > 0)
			{
				const tfloat64 *expect = scanData.partData(0);
				for(int i = 0; i < c_blockSize; i++)
				{
					tfloat64 v0 = expect[(i << 1) + 0];
					tfloat64 v1 = expect[(i << 1) + 1];
					if(v0 < 0.0)
					{
						v0 = -v0;
					}
					if(v1 < 0.0)
					{
						v1 = -v1;
					}
					if(v0 > P)
					{
						P = v0;
					}
					if(v1 > P)
					{
						P = v1;
					}
				}
			}
			scanData.reset();
		} while(scanLoop);

		scanCodec->close();
		delete scanCodec;
	}
	const tfloat64 c_LIMIT = 2e-6 * (P > 1.0 ? P : 1.0);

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
					EXPECT_NEAR(expect[(i << 1) + 0], outL[i], c_LIMIT);
					EXPECT_NEAR(expect[(i << 1) + 1], outR[i], c_LIMIT);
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

TEST(FIRConvolutionAddOverlapSIMDFloat, halfLowPassFFTQuadripleFrequency)
{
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

	engine::FIRConvolutionAddOverlapSIMDFloat *filterA[2], *filterB[2];
	for(int fIdx = 0; fIdx < noChannels; fIdx++)
	{
		filterA[fIdx] = new engine::FIRConvolutionAddOverlapSIMDFloat();
		ASSERT_TRUE(filterA[fIdx]->init(lpCoeffA, c_blockSize + 1, c_blockSize));
		filterB[fIdx] = new engine::FIRConvolutionAddOverlapSIMDFloat();
		ASSERT_TRUE(filterB[fIdx]->init(lpCoeffB, (c_blockSize * 2) + 1, (c_blockSize * 2)));
	}

	tfloat64 *inL = new tfloat64 [c_blockSize];
	tfloat64 *inR = new tfloat64 [c_blockSize];

	tfloat32 *sA_L = new tfloat32 [c_blockSize];
	tfloat32 *sA_R = new tfloat32 [c_blockSize];

	tfloat64 *inB_L = new tfloat64 [c_blockSize * 2];
	tfloat64 *inB_R = new tfloat64 [c_blockSize * 2];

	tfloat32 *outL = new tfloat32 [c_blockSize * 2];
	tfloat32 *outR = new tfloat32 [c_blockSize * 2];

	int totalDataSize = 0;
	engine::RData data(c_blockSize / 2, codec->noChannels(), codec->noChannels());
	engine::RData expectData(c_blockSize * 2, codec->noChannels(), codec->noChannels());

	// P, the largest |expected| of this test: a first pass over the expected file
	// with its own codec instance (Codec::get creates an unmanaged one). The float
	// limit is 2e-6 * max(1, P); the pre-measured worst error after two stages is
	// 1.1e-6, far below it.
	tfloat64 P = 0.0;
	{
		engine::Codec *scanCodec = engine::Codec::get(expectFileName);
		ASSERT_TRUE(scanCodec != NULL);
		ASSERT_TRUE(scanCodec->init());

		engine::RData scanData(c_blockSize * 2, scanCodec->noChannels(), scanCodec->noChannels());
		bool scanLoop = true;
		do
		{
			scanLoop = scanCodec->next(scanData);
			if(scanData.noParts() > 0)
			{
				const tfloat64 *expect = scanData.partData(0);
				for(int i = 0; i < c_blockSize * 2; i++)
				{
					tfloat64 v0 = expect[(i << 1) + 0];
					tfloat64 v1 = expect[(i << 1) + 1];
					if(v0 < 0.0)
					{
						v0 = -v0;
					}
					if(v1 < 0.0)
					{
						v1 = -v1;
					}
					if(v0 > P)
					{
						P = v0;
					}
					if(v1 > P)
					{
						P = v1;
					}
				}
			}
			scanData.reset();
		} while(scanLoop);

		scanCodec->close();
		delete scanCodec;
	}
	const tfloat64 c_LIMIT = 2e-6 * (P > 1.0 ? P : 1.0);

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
					EXPECT_NEAR(expect[(idx << 1) + 0], outL[idx], c_LIMIT);
					EXPECT_NEAR(expect[(idx << 1) + 1], outR[idx], c_LIMIT);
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

TEST(FIRConvolutionAddOverlapSIMDFloat, halfLowPassFFTDoubleFrequencyOctaveUpscale)
{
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

	engine::FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat *filter[2];
	for(int fIdx = 0; fIdx < noChannels; fIdx++)
	{
		filter[fIdx] = new engine::FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat();
		ASSERT_TRUE(filter[fIdx]->init(lpCoeff, c_blockSize + 1, c_blockSize));
	}

	tfloat64 *inL = new tfloat64 [c_blockSize / 2];
	tfloat64 *inR = new tfloat64 [c_blockSize / 2];
	tfloat32 *outL = new tfloat32 [c_blockSize];
	tfloat32 *outR = new tfloat32 [c_blockSize];

	engine::RData data(c_blockSize / 2, codec->noChannels(), codec->noChannels());
	engine::RData expectData(c_blockSize, codec->noChannels(), codec->noChannels());

	// P, the largest |expected| of this test: a first pass over the expected file
	// with its own codec instance (Codec::get creates an unmanaged one). The float
	// limit is 2e-6 * max(1, P); the pre-measured worst error after one stage is
	// 7e-7, far below it.
	tfloat64 P = 0.0;
	{
		engine::Codec *scanCodec = engine::Codec::get(expectFileName);
		ASSERT_TRUE(scanCodec != NULL);
		ASSERT_TRUE(scanCodec->init());

		engine::RData scanData(c_blockSize, scanCodec->noChannels(), scanCodec->noChannels());
		bool scanLoop = true;
		do
		{
			scanLoop = scanCodec->next(scanData);
			if(scanData.noParts() > 0)
			{
				const tfloat64 *expect = scanData.partData(0);
				for(int i = 0; i < c_blockSize; i++)
				{
					tfloat64 v0 = expect[(i << 1) + 0];
					tfloat64 v1 = expect[(i << 1) + 1];
					if(v0 < 0.0)
					{
						v0 = -v0;
					}
					if(v1 < 0.0)
					{
						v1 = -v1;
					}
					if(v0 > P)
					{
						P = v0;
					}
					if(v1 > P)
					{
						P = v1;
					}
				}
			}
			scanData.reset();
		} while(scanLoop);

		scanCodec->close();
		delete scanCodec;
	}
	const tfloat64 c_LIMIT = 2e-6 * (P > 1.0 ? P : 1.0);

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
					EXPECT_NEAR(expect[(i << 1) + 0], outL[i], c_LIMIT);
					EXPECT_NEAR(expect[(i << 1) + 1], outR[i], c_LIMIT);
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

TEST(FIRConvolutionAddOverlapSIMDFloat, matchesRadix2)
{
	const int c_M = 4097;
	const int c_L = 4096;
	const int c_blocks = 64;

	int lpCoeffSize;
	tfloat64 *lpCoeff = engine::getFIRFilterFromDB(engine::e_lowPassHalf_4097, lpCoeffSize);
	ASSERT_TRUE(lpCoeff != NULL);
	ASSERT_EQ(lpCoeffSize, c_M);

	engine::FIRConvolutionAddOverlap radix2;
	ASSERT_TRUE(radix2.init(lpCoeff, c_M, c_L));
	engine::FIRConvolutionAddOverlapSIMDFloat simd;
	ASSERT_TRUE(simd.init(lpCoeff, c_M, c_L));

	std::mt19937 rng(12345);
	std::uniform_real_distribution<tfloat64> dist(-1.0, 1.0);

	// The same double values go to the radix-2 class; the float class gets the
	// float copies of them, through the float input overload.
	std::vector<tfloat64> in(c_blocks * c_L);
	for(size_t i = 0; i < in.size(); i++)
	{
		in[i] = dist(rng);
	}
	std::vector<tfloat32> inF(in.size());
	for(size_t i = 0; i < in.size(); i++)
	{
		inF[i] = (tfloat32)in[i];
	}

	std::vector<tfloat64> outR(c_blocks * c_L);
	std::vector<tfloat32> outF(c_blocks * c_L);
	for(int b = 0; b < c_blocks; b++)
	{
		radix2.process(&in[b * c_L], &outR[b * c_L]);
		simd.process(&inF[b * c_L], &outF[b * c_L]);
	}

	// P, the largest |expected| of this test: the radix-2 double output. The
	// float limit is 2e-6 * max(1, P); the pre-measured worst error after one
	// stage is 7e-7, far below it.
	tfloat64 P = 0.0;
	for(size_t i = 0; i < outR.size(); i++)
	{
		tfloat64 v = outR[i] < 0.0 ? -outR[i] : outR[i];
		if(v > P)
		{
			P = v;
		}
	}
	const tfloat64 c_LIMIT = 2e-6 * (P > 1.0 ? P : 1.0);

	for(int b = 0; b < c_blocks; b++)
	{
		for(int i = 0; i < c_L; i++)
		{
			EXPECT_NEAR(outF[b * c_L + i], outR[b * c_L + i], c_LIMIT) << "block " << b << " sample " << i;
		}
	}

	delete [] lpCoeff;
}

//-------------------------------------------------------------------------------------------

TEST(FIRConvolutionAddOverlapSIMDFloat, matchesRadix2OctaveUpscale)
{
	const int c_M = 4097;
	const int c_L = 4096;
	const int c_blocks = 64;

	int lpCoeffSize;
	tfloat64 *lpCoeff = engine::getFIRFilterFromDB(engine::e_lowPassHalf_4097, lpCoeffSize);
	ASSERT_TRUE(lpCoeff != NULL);
	ASSERT_EQ(lpCoeffSize, c_M);

	engine::FIRConvolutionAddOverlapOctaveUpscale radix2;
	ASSERT_TRUE(radix2.init(lpCoeff, c_M, c_L));
	engine::FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat simd;
	ASSERT_TRUE(simd.init(lpCoeff, c_M, c_L));
	ASSERT_EQ(simd.inputBlockSize(), c_L / 2);

	std::mt19937 rng(12345);
	std::uniform_real_distribution<tfloat64> dist(-1.0, 1.0);

	// The same double values go to the radix-2 class; the float class gets the
	// float copies of them, through the float input overload.
	std::vector<tfloat64> in(c_blocks * (c_L / 2));
	for(size_t i = 0; i < in.size(); i++)
	{
		in[i] = dist(rng);
	}
	std::vector<tfloat32> inF(in.size());
	for(size_t i = 0; i < in.size(); i++)
	{
		inF[i] = (tfloat32)in[i];
	}

	std::vector<tfloat64> outR(c_blocks * c_L);
	std::vector<tfloat32> outF(c_blocks * c_L);
	for(int b = 0; b < c_blocks; b++)
	{
		radix2.process(&in[b * (c_L / 2)], &outR[b * c_L]);
		simd.process(&inF[b * (c_L / 2)], &outF[b * c_L]);
	}

	// P, the largest |expected| of this test: the radix-2 double output. The
	// float limit is 2e-6 * max(1, P); the pre-measured worst error after one
	// stage is 7e-7, far below it.
	tfloat64 P = 0.0;
	for(size_t i = 0; i < outR.size(); i++)
	{
		tfloat64 v = outR[i] < 0.0 ? -outR[i] : outR[i];
		if(v > P)
		{
			P = v;
		}
	}
	const tfloat64 c_LIMIT = 2e-6 * (P > 1.0 ? P : 1.0);

	for(int b = 0; b < c_blocks; b++)
	{
		for(int i = 0; i < c_L; i++)
		{
			EXPECT_NEAR(outF[b * c_L + i], outR[b * c_L + i], c_LIMIT) << "block " << b << " sample " << i;
		}
	}

	delete [] lpCoeff;
}

//-------------------------------------------------------------------------------------------

TEST(FIRConvolutionAddOverlapSIMDFloat, batchMatchesSequential)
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
	// bit identical. Float in, float out, through the float input overload.
	{
		std::vector<tfloat32> in(c_totalBlocks * c_L);
		for(size_t i = 0; i < in.size(); i++)
		{
			in[i] = (tfloat32)dist(rng);
		}

		engine::FIRConvolutionAddOverlapSIMDFloat sequential;
		ASSERT_TRUE(sequential.init(lpCoeff, c_M, c_L));
		ASSERT_EQ(sequential.maxBlocks(), 1);
		ASSERT_EQ(sequential.inputBlockSize(), c_L);

		std::vector<tfloat32> outSequential(c_totalBlocks * c_L);
		for(int b = 0; b < c_totalBlocks; b++)
		{
			sequential.process(&in[b * c_L], &outSequential[b * c_L]);
		}

		engine::FIRConvolutionAddOverlapSIMDFloat batch;
		ASSERT_TRUE(batch.init(lpCoeff, c_M, c_L, c_blocksPerCall));
		ASSERT_EQ(batch.maxBlocks(), c_blocksPerCall);

		std::vector<tfloat32> outBatch(c_totalBlocks * c_L);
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
		std::vector<tfloat32> in(c_totalBlocks * (c_L / 2));
		for(size_t i = 0; i < in.size(); i++)
		{
			in[i] = (tfloat32)dist(rng);
		}

		engine::FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat sequential;
		ASSERT_TRUE(sequential.init(lpCoeff, c_M, c_L));
		ASSERT_EQ(sequential.inputBlockSize(), c_L / 2);

		std::vector<tfloat32> outSequential(c_totalBlocks * c_L);
		for(int b = 0; b < c_totalBlocks; b++)
		{
			sequential.process(&in[b * (c_L / 2)], &outSequential[b * c_L]);
		}

		engine::FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat batch;
		ASSERT_TRUE(batch.init(lpCoeff, c_M, c_L, c_blocksPerCall));

		std::vector<tfloat32> outBatch(c_totalBlocks * c_L);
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

TEST(FIRConvolutionAddOverlapSIMDFloat, threadedMatchesSequential)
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
	// block. Bit identical. Float in, float out, through the float input overload.
	{
		std::vector<tfloat32> in(c_blocks * c_L);
		for(size_t i = 0; i < in.size(); i++)
		{
			in[i] = (tfloat32)dist(rng);
		}

		engine::FIRConvolutionAddOverlapSIMDFloat sequential;
		ASSERT_TRUE(sequential.init(lpCoeff, c_M, c_L));

		std::vector<tfloat32> outSequential(c_blocks * c_L);
		for(int b = 0; b < c_blocks; b++)
		{
			sequential.process(&in[b * c_L], &outSequential[b * c_L]);
		}

		engine::FIRConvolutionAddOverlapSIMDFloat *threaded = new engine::FIRConvolutionAddOverlapSIMDFloat();
		ASSERT_TRUE(threaded->init(lpCoeff, c_M, c_L, c_blocks));

		std::vector<int> indices(c_blocks);
		for(int b = 0; b < c_blocks; b++)
		{
			indices[b] = b;
		}
		QtConcurrent::blockingMap(indices, [threaded, &in](int &b) {
			threaded->transformBlock(b, &in[b * c_L]);
		});

		std::vector<tfloat32> outThreaded(c_blocks * c_L);
		threaded->overlapAdd(&outThreaded[0], c_blocks);

		for(int i = 0; i < c_blocks * c_L; i++)
		{
			EXPECT_EQ(outThreaded[i], outSequential[i]) << "index " << i;
		}

		delete threaded;
	}

	// Octave upscale class: the same, with an input block of L / 2 samples.
	{
		std::vector<tfloat32> in(c_blocks * (c_L / 2));
		for(size_t i = 0; i < in.size(); i++)
		{
			in[i] = (tfloat32)dist(rng);
		}

		engine::FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat sequential;
		ASSERT_TRUE(sequential.init(lpCoeff, c_M, c_L));

		std::vector<tfloat32> outSequential(c_blocks * c_L);
		for(int b = 0; b < c_blocks; b++)
		{
			sequential.process(&in[b * (c_L / 2)], &outSequential[b * c_L]);
		}

		engine::FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat *threaded = new engine::FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat();
		ASSERT_TRUE(threaded->init(lpCoeff, c_M, c_L, c_blocks));

		std::vector<int> indices(c_blocks);
		for(int b = 0; b < c_blocks; b++)
		{
			indices[b] = b;
		}
		QtConcurrent::blockingMap(indices, [threaded, &in](int &b) {
			threaded->transformBlock(b, &in[b * (c_L / 2)]);
		});

		std::vector<tfloat32> outThreaded(c_blocks * c_L);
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

TEST(FIRConvolutionAddOverlapSIMDFloat, concurrentInit)
{
	// Eight instances are created from several threads at once: every fftwf_plan_* and
	// fftwf_destroy_plan call goes through the planner mutex in the .cxx. Each task inits
	// its own instance, checks it, then destroys it in its own task.
	const int c_M = 4097;
	const int c_L = 4096;
	const int c_instances = 8;

	int lpCoeffSize;
	tfloat64 *lpCoeff = engine::getFIRFilterFromDB(engine::e_lowPassHalf_4097, lpCoeffSize);
	ASSERT_TRUE(lpCoeff != NULL);
	ASSERT_EQ(lpCoeffSize, c_M);

	engine::FIRConvolutionAddOverlapSIMDFloat **instances = new engine::FIRConvolutionAddOverlapSIMDFloat *[c_instances];
	for(int i = 0; i < c_instances; i++)
	{
		instances[i] = new engine::FIRConvolutionAddOverlapSIMDFloat();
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

TEST(FIRConvolutionAddOverlapSIMDFloat, filterBankQtConcurrent)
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
	engine::FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat *stages[c_noStages];
	for(int s = 0; s < c_noStages; s++)
	{
		lpCoeff[s] = engine::getFIRFilterFromDB(c_filterType[s], lpCoeffSize);
		ASSERT_TRUE(lpCoeff[s] != NULL);
		ASSERT_EQ(lpCoeffSize, c_firSize[s]);

		stages[s] = new engine::FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat();
		ASSERT_TRUE(stages[s]->init(lpCoeff[s], c_firSize[s], c_blockSize[s], c_blocksPerCall));
		ASSERT_EQ(stages[s]->maxBlocks(), c_blocksPerCall);
		ASSERT_EQ(stages[s]->inputBlockSize(), c_blockSize[s] / 2);
	}

	std::mt19937 rng(13579);
	std::uniform_real_distribution<tfloat64> dist(-1.0, 1.0);

	// Float in, float out, through the float input overload: the whole chain is
	// float, so the comparison against the float reference below stays bit exact.
	std::vector<tfloat32> input(c_totalBlocks * c_inputBlockSize);
	for(size_t i = 0; i < input.size(); i++)
	{
		input[i] = (tfloat32)dist(rng);
	}

	// Per stage buffers. stageOut[s] has c_blocksPerCall * L[s] samples, which is
	// exactly stage s+1's stageIn: the buffers are aliased, no copy needed.
	std::vector<tfloat32> stageOut[c_noStages];
	stageOut[0].resize(c_blocksPerCall * c_blockSize[0]);
	stageOut[1].resize(c_blocksPerCall * c_blockSize[1]);
	stageOut[2].resize(c_blocksPerCall * c_blockSize[2]);

	std::vector<tfloat32> finalOut(c_totalBlocks * c_blockSize[2]);

	for(int k = 0; k < c_noCalls; k++)
	{
		// Rule 3 makes the stages sequential; within a stage, rules 1 and 2.
		for(int s = 0; s < c_noStages; s++)
		{
			tfloat32 *in = (s == 0) ? &input[k * c_blocksPerCall * c_inputBlockSize] : &stageOut[s - 1][0];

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
		memcpy(&finalOut[k * c_blocksPerCall * c_blockSize[2]], &stageOut[2][0], sizeof(tfloat32) * c_blocksPerCall * c_blockSize[2]);
	}

	// The reference: the same three-stage chain, run with process() block by block in one
	// thread. Same filters, same instances' state machine (the tail carries across the
	// calls), so the results must be bit identical.
	engine::FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat *reference[c_noStages];
	for(int s = 0; s < c_noStages; s++)
	{
		reference[s] = new engine::FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat();
		ASSERT_TRUE(reference[s]->init(lpCoeff[s], c_firSize[s], c_blockSize[s]));
	}

	std::vector<tfloat32> ref0(c_blockSize[0]), ref1(c_blockSize[1]), ref2(c_blockSize[2]);
	std::vector<tfloat32> refOut(c_totalBlocks * c_blockSize[2]);
	for(int b = 0; b < c_totalBlocks; b++)
	{
		reference[0]->process(&input[b * c_inputBlockSize], &ref0[0]);
		reference[1]->process(&ref0[0], &ref1[0]);
		reference[2]->process(&ref1[0], &ref2[0]);
		memcpy(&refOut[b * c_blockSize[2]], &ref2[0], sizeof(tfloat32) * c_blockSize[2]);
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

TEST(FIRConvolutionAddOverlapSIMDFloat, nonPowerOfTwo)
{
	// N = L + M - 1 = 1024 + 513 - 1 = 1536 = 3 * 512: not a power of 2. FFTW accepts
	// it; the radix-2 classes would not. The filter stays double (init takes double
	// taps); the input goes in as float, through the float input overload, and the
	// direct convolution below is computed in double over those same input values.
	const int c_M = 513;
	const int c_L = 1024;

	std::mt19937 rng(24680);
	std::uniform_real_distribution<tfloat64> dist(-1.0, 1.0);

	std::vector<tfloat64> fir(c_M);
	for(size_t i = 0; i < fir.size(); i++)
	{
		fir[i] = dist(rng);
	}
	std::vector<tfloat32> inF(c_L);
	for(size_t i = 0; i < inF.size(); i++)
	{
		inF[i] = (tfloat32)dist(rng);
	}

	engine::FIRConvolutionAddOverlapSIMDFloat conv;
	ASSERT_TRUE(conv.init(&fir[0], c_M, c_L));
	ASSERT_EQ(conv.inputBlockSize(), c_L);

	std::vector<tfloat32> out(c_L);
	conv.process(&inF[0], &out[0]);

	// Direct time domain convolution, in double. First block, so the overlap tail is
	// zero: out[i] = sum over j of fir[j] * in[i - j], in zero outside [0, L).
	std::vector<tfloat64> expect(c_L);
	tfloat64 P = 0.0;
	for(int i = 0; i < c_L; i++)
	{
		tfloat64 sum = 0.0;
		for(int j = 0; j < c_M; j++)
		{
			int k = i - j;
			if(k >= 0)
			{
				sum += fir[j] * inF[k];
			}
		}
		expect[i] = sum;
		tfloat64 v = sum < 0.0 ? -sum : sum;
		if(v > P)
		{
			P = v;
		}
	}

	// The float limit: 2e-6 * max(1, P), P the largest |expected| of this test.
	const tfloat64 c_LIMIT = 2e-6 * (P > 1.0 ? P : 1.0);
	for(int i = 0; i < c_L; i++)
	{
		EXPECT_NEAR(out[i], expect[i], c_LIMIT) << "sample " << i;
	}
}

//-------------------------------------------------------------------------------------------

TEST(FIRConvolutionAddOverlapSIMDFloat, inputTypesMatch)
{
	// The same float-representable input fed through the double input overload and
	// through the float input overload must give bit identical output: the double
	// overload's only extra step is the exact T(in[i]) conversion at the copy.
	// Run on every target of simdSupportedTargets(): the conversion kernels are
	// width agnostic - DemoteTo and PromoteTo give exactly the C++ casts - so the
	// outputs are the same on every target. The mock is restored to 0 at the end.
	const int c_M = 4097;
	const int c_L = 4096;
	const int c_blocks = 16;

	int lpCoeffSize;
	tfloat64 *lpCoeff = engine::getFIRFilterFromDB(engine::e_lowPassHalf_4097, lpCoeffSize);
	ASSERT_TRUE(lpCoeff != NULL);
	ASSERT_EQ(lpCoeffSize, c_M);

	std::mt19937 rng(13579);
	std::uniform_real_distribution<tfloat64> dist(-1.0, 1.0);

	// The same values for every target, generated once.
	std::vector<tfloat32> inFPlain(c_blocks * c_L);
	std::vector<tfloat64> inDPlain(c_blocks * c_L);
	for(size_t i = 0; i < inFPlain.size(); i++)
	{
		inFPlain[i] = (tfloat32)dist(rng);
		inDPlain[i] = inFPlain[i];
	}

	std::vector<tfloat32> inFOct(c_blocks * (c_L / 2));
	std::vector<tfloat64> inDOct(c_blocks * (c_L / 2));
	for(size_t i = 0; i < inFOct.size(); i++)
	{
		inFOct[i] = (tfloat32)dist(rng);
		inDOct[i] = inFOct[i];
	}

	std::vector<int64_t> targets = engine::FIRConvolutionAddOverlapSIMDFloat::simdSupportedTargets();
	for(int64_t target : targets)
	{
		engine::FIRConvolutionAddOverlapSIMDFloat::simdSetTarget(target);

		// Plain class.
		{
			engine::FIRConvolutionAddOverlapSIMDFloat convD;
			ASSERT_TRUE(convD.init(lpCoeff, c_M, c_L));
			engine::FIRConvolutionAddOverlapSIMDFloat convF;
			ASSERT_TRUE(convF.init(lpCoeff, c_M, c_L));

			std::vector<tfloat32> outD(c_blocks * c_L);
			std::vector<tfloat32> outF(c_blocks * c_L);
			for(int b = 0; b < c_blocks; b++)
			{
				convD.process(&inDPlain[b * c_L], &outD[b * c_L]);
				convF.process(&inFPlain[b * c_L], &outF[b * c_L]);
			}

			for(int b = 0; b < c_blocks; b++)
			{
				for(int i = 0; i < c_L; i++)
				{
					EXPECT_EQ(outD[b * c_L + i], outF[b * c_L + i]) << "block " << b << " sample " << i;
				}
			}
		}

		// Octave upscale class: an input block of L / 2 samples, an output block of L.
		{
			engine::FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat convD;
			ASSERT_TRUE(convD.init(lpCoeff, c_M, c_L));
			engine::FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat convF;
			ASSERT_TRUE(convF.init(lpCoeff, c_M, c_L));

			std::vector<tfloat32> outD(c_blocks * c_L);
			std::vector<tfloat32> outF(c_blocks * c_L);
			for(int b = 0; b < c_blocks; b++)
			{
				convD.process(&inDOct[b * (c_L / 2)], &outD[b * c_L]);
				convF.process(&inFOct[b * (c_L / 2)], &outF[b * c_L]);
			}

			for(int b = 0; b < c_blocks; b++)
			{
				for(int i = 0; i < c_L; i++)
				{
					EXPECT_EQ(outD[b * c_L + i], outF[b * c_L + i]) << "block " << b << " sample " << i;
				}
			}
		}
	}

	engine::FIRConvolutionAddOverlapSIMDFloat::simdSetTarget(0);

	delete [] lpCoeff;
}

//-------------------------------------------------------------------------------------------
// matchesFFTW and the perTarget passes: the SIMD float pipeline against the FFTW float
// pipeline. Both run the same fftwf plans; only the kernels between and around them
// differ, and the Highway multiply uses FMA, so the outputs differ by a few ulps: the
// comparison uses the float limit 2e-6 * max(1, P), P the largest |expected| (the FFTW
// float output) of the test. The same double values go to both classes, through the
// double input overload, as in the double tests of FIRConvolutionAddOverlapSIMDTest.cxx.

namespace
{

// The comparison body of matchesFFTW and of every perTarget pass: 64 random blocks
// through the SIMD float and the FFTW float class, EXPECT_NEAR within the float limit.
void checkSIMDvsFFTW(const tfloat64 *lpCoeff, int c_M, int c_L, int c_blocks)
{
	engine::FIRConvolutionAddOverlapFFTWFloat fftw;
	EXPECT_TRUE(fftw.init(lpCoeff, c_M, c_L));
	engine::FIRConvolutionAddOverlapSIMDFloat simd;
	EXPECT_TRUE(simd.init(lpCoeff, c_M, c_L));

	std::mt19937 rng(12345);
	std::uniform_real_distribution<tfloat64> dist(-1.0, 1.0);

	std::vector<tfloat64> in(c_blocks * c_L);
	for(size_t i = 0; i < in.size(); i++)
	{
		in[i] = dist(rng);
	}

	std::vector<tfloat32> outF(c_blocks * c_L), outS(c_blocks * c_L);
	for(int b = 0; b < c_blocks; b++)
	{
		fftw.process(&in[b * c_L], &outF[b * c_L]);
		simd.process(&in[b * c_L], &outS[b * c_L]);
	}

	// P, the largest |expected| of this test: the FFTW float output. The float
	// limit is 2e-6 * max(1, P).
	tfloat64 P = 0.0;
	for(size_t i = 0; i < outF.size(); i++)
	{
		tfloat64 v = outF[i] < 0.0 ? -outF[i] : outF[i];
		if(v > P)
		{
			P = v;
		}
	}
	const tfloat64 c_LIMIT = 2e-6 * (P > 1.0 ? P : 1.0);

	for(int b = 0; b < c_blocks; b++)
	{
		for(int i = 0; i < c_L; i++)
		{
			EXPECT_NEAR(outS[b * c_L + i], outF[b * c_L + i], c_LIMIT) << "block " << b << " sample " << i;
		}
	}
}

} // namespace

TEST(FIRConvolutionAddOverlapSIMDFloat, matchesFFTW)
{
	const int c_M = 4097;
	const int c_L = 4096;

	int lpCoeffSize;
	tfloat64 *lpCoeff = engine::getFIRFilterFromDB(engine::e_lowPassHalf_4097, lpCoeffSize);
	ASSERT_TRUE(lpCoeff != NULL);
	ASSERT_EQ(lpCoeffSize, c_M);

	fprintf(stdout, "TARGET %s lanes=%d\n", engine::FIRConvolutionAddOverlapSIMDFloat::simdTargetName(),
		engine::FIRConvolutionAddOverlapSIMDFloat::simdLanes());

	checkSIMDvsFFTW(lpCoeff, c_M, c_L, 64);

	delete [] lpCoeff;
}

//-------------------------------------------------------------------------------------------

TEST(FIRConvolutionAddOverlapSIMDFloat, matchesFFTWOctaveUpscale)
{
	const int c_M = 4097;
	const int c_L = 4096;
	const int c_blocks = 64;

	int lpCoeffSize;
	tfloat64 *lpCoeff = engine::getFIRFilterFromDB(engine::e_lowPassHalf_4097, lpCoeffSize);
	ASSERT_TRUE(lpCoeff != NULL);
	ASSERT_EQ(lpCoeffSize, c_M);

	engine::FIRConvolutionAddOverlapFFTWOctaveUpscaleFloat fftw;
	ASSERT_TRUE(fftw.init(lpCoeff, c_M, c_L));
	engine::FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat simd;
	ASSERT_TRUE(simd.init(lpCoeff, c_M, c_L));
	ASSERT_EQ(simd.inputBlockSize(), c_L / 2);

	fprintf(stdout, "TARGET %s lanes=%d\n", engine::FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat::simdTargetName(),
		engine::FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat::simdLanes());

	std::mt19937 rng(12345);
	std::uniform_real_distribution<tfloat64> dist(-1.0, 1.0);

	std::vector<tfloat64> in(c_blocks * (c_L / 2));
	for(size_t i = 0; i < in.size(); i++)
	{
		in[i] = dist(rng);
	}

	std::vector<tfloat32> outF(c_blocks * c_L), outS(c_blocks * c_L);
	for(int b = 0; b < c_blocks; b++)
	{
		fftw.process(&in[b * (c_L / 2)], &outF[b * c_L]);
		simd.process(&in[b * (c_L / 2)], &outS[b * c_L]);
	}

	// P, the largest |expected| of this test: the FFTW float output. The float
	// limit is 2e-6 * max(1, P).
	tfloat64 P = 0.0;
	for(size_t i = 0; i < outF.size(); i++)
	{
		tfloat64 v = outF[i] < 0.0 ? -outF[i] : outF[i];
		if(v > P)
		{
			P = v;
		}
	}
	const tfloat64 c_LIMIT = 2e-6 * (P > 1.0 ? P : 1.0);

	for(int b = 0; b < c_blocks; b++)
	{
		for(int i = 0; i < c_L; i++)
		{
			EXPECT_NEAR(outS[b * c_L + i], outF[b * c_L + i], c_LIMIT) << "block " << b << " sample " << i;
		}
	}

	delete [] lpCoeff;
}

//-------------------------------------------------------------------------------------------
// perTarget: rerun the matchesFFTW comparison on every Highway target this CPU can
// run (and on the automatic selection first), forcing each in turn, through the
// engine's static helpers. The mock is restored to 0 (automatic) at the end.

TEST(FIRConvolutionAddOverlapSIMDFloat, perTarget)
{
	const int c_M = 4097;
	const int c_L = 4096;

	int lpCoeffSize;
	tfloat64 *lpCoeff = engine::getFIRFilterFromDB(engine::e_lowPassHalf_4097, lpCoeffSize);
	ASSERT_TRUE(lpCoeff != NULL);
	ASSERT_EQ(lpCoeffSize, c_M);

	std::vector<int64_t> targets = engine::FIRConvolutionAddOverlapSIMDFloat::simdSupportedTargets();
	targets.insert(targets.begin(), 0);	// the automatic selection first

	for(int64_t target : targets)
	{
		engine::FIRConvolutionAddOverlapSIMDFloat::simdSetTarget(target);
		checkSIMDvsFFTW(lpCoeff, c_M, c_L, 64);
		fprintf(stdout, "TARGET %s lanes=%d ok\n", engine::FIRConvolutionAddOverlapSIMDFloat::simdTargetName(),
			engine::FIRConvolutionAddOverlapSIMDFloat::simdLanes());
	}

	engine::FIRConvolutionAddOverlapSIMDFloat::simdSetTarget(0);

	delete [] lpCoeff;
}

//-------------------------------------------------------------------------------------------
// fallbackMatchesFFTW: setSIMDEnabled(false) makes the kernels call the FFTW float base
// class kernels - the whole pipeline becomes the FFTW float class's, bit for bit. Both
// the plain and the octave upscale class.

TEST(FIRConvolutionAddOverlapSIMDFloat, fallbackMatchesFFTW)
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
		engine::FIRConvolutionAddOverlapFFTWFloat fftw;
		ASSERT_TRUE(fftw.init(lpCoeff, c_M, c_L));
		engine::FIRConvolutionAddOverlapSIMDFloat simd;
		simd.setSIMDEnabled(false);
		ASSERT_FALSE(simd.isSIMDEnabled());
		ASSERT_TRUE(simd.init(lpCoeff, c_M, c_L));

		std::vector<tfloat32> outF(c_L), outS(c_L);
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

	// Octave upscale class: the fallback runs the FFTW float class's expansion and multiply.
	{
		engine::FIRConvolutionAddOverlapFFTWOctaveUpscaleFloat fftw;
		ASSERT_TRUE(fftw.init(lpCoeff, c_M, c_L));
		engine::FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat simd;
		simd.setSIMDEnabled(false);
		ASSERT_FALSE(simd.isSIMDEnabled());
		ASSERT_TRUE(simd.init(lpCoeff, c_M, c_L));

		std::vector<tfloat32> outF(c_L), outS(c_L);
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
// chainAccuracy: the 6 stages of speed_filterBankStages in FIRConvolutionAddOverlapSIMDTest.cxx
// (the DSD64 from 44.1 kHz chain), a double chain and a float chain of the SIMD octave
// classes, fed with the same 1 kHz sine of amplitude 0.5 at 44.1 kHz, block by block:
// 8 blocks of 2048 input samples, the output of the first 3 blocks ignored (the filter
// transient). Prints the error of the float chain against the double chain in dB; about
// -122 was measured beforehand, the test expects below -115.

TEST(FIRConvolutionAddOverlapSIMDFloat, chainAccuracy)
{
	const int c_noStages = 6;
	const engine::FIRFilterType c_filterType[c_noStages] = {
		engine::e_lpHalf_DSD2, engine::e_lpQuarter_DSD4, engine::e_lpQuarter_DSD8,
		engine::e_lpQuarter_DSD16, engine::e_lpQuarter_DSD32, engine::e_lpQuarter_DSD64 };
	const int c_firSize[c_noStages] = {4097, 8193, 16385, 32769, 65537, 131073};
	const int c_blockSize[c_noStages] = {4096, 8192, 16384, 32768, 65536, 131072};	// L

	const int c_inputBlockSize = 2048;	// stage 0 input block, 8 blocks of it
	const int c_noBlocks = 8;
	const int c_skipBlocks = 3;			// the filter transient of the first blocks

	// 2 * pi * 1000 / 44100, written out so the file needs no M_PI.
	const tfloat64 c_W = 6.2831853071795864769 * 1000.0 / 44100.0;

	int lpCoeffSize;
	tfloat64 *lpCoeff[c_noStages];
	engine::FIRConvolutionAddOverlapSIMDOctaveUpscale *chainD[c_noStages];
	engine::FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat *chainF[c_noStages];
	for(int s = 0; s < c_noStages; s++)
	{
		lpCoeff[s] = engine::getFIRFilterFromDB(c_filterType[s], lpCoeffSize);
		ASSERT_TRUE(lpCoeff[s] != NULL);
		ASSERT_EQ(lpCoeffSize, c_firSize[s]);

		chainD[s] = new engine::FIRConvolutionAddOverlapSIMDOctaveUpscale();
		ASSERT_TRUE(chainD[s]->init(lpCoeff[s], c_firSize[s], c_blockSize[s]));
		chainF[s] = new engine::FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat();
		ASSERT_TRUE(chainF[s]->init(lpCoeff[s], c_firSize[s], c_blockSize[s]));
	}

	// The sine: block b holds samples b * 2048 .. b * 2048 + 2047. Both chains get
	// the same double values; the float class converts them at the copy.
	std::vector<tfloat64> in(c_noBlocks * c_inputBlockSize);
	for(int n = 0; n < c_noBlocks * c_inputBlockSize; n++)
	{
		in[n] = 0.5 * sin(c_W * (double)n);
	}

	// Per stage output buffers: stage s+1 consumes stage s's output block, so the
	// block sizes double along the chain.
	std::vector<tfloat64> outD[c_noStages];
	std::vector<tfloat32> outF[c_noStages];
	for(int s = 0; s < c_noStages; s++)
	{
		outD[s].resize(c_blockSize[s]);
		outF[s].resize(c_blockSize[s]);
	}

	tfloat64 sumErr = 0.0, sumRef = 0.0;
	for(int b = 0; b < c_noBlocks; b++)
	{
		tfloat64 *curD = &in[b * c_inputBlockSize];
		for(int s = 0; s < c_noStages; s++)
		{
			chainD[s]->process(curD, &outD[s][0]);
			chainF[s]->process(curD, &outF[s][0]);
			curD = &outD[s][0];
		}

		if(b < c_skipBlocks)
		{
			continue;	// the filter transient
		}

		for(int i = 0; i < c_blockSize[c_noStages - 1]; i++)
		{
			const tfloat64 ref = outD[c_noStages - 1][i];
			const tfloat64 diff = (tfloat64)outF[c_noStages - 1][i] - ref;
			sumErr += diff * diff;
			sumRef += ref * ref;
		}
	}

	const tfloat64 error_dB = 10.0 * log10(sumErr / sumRef);
	fprintf(stdout, "TARGET chain=6 error_dB=%.2f\n", error_dB);
	EXPECT_LT(error_dB, -115.0);

	for(int s = 0; s < c_noStages; s++)
	{
		delete chainD[s];
		delete chainF[s];
		delete [] lpCoeff[s];
	}
}

//-------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------
// Step 5 - the benchmarks. The pattern of the two speed_* tests of
// FIRConvolutionAddOverlapSIMDTest.cxx, the octave classes only (no radix-2): each
// class = fftw, simd and each mode = double, float, threads=1 with process() and
// threads=T with the two phase API (batches of maxBlocks = 64 through
// QtConcurrent::blockingMap, then overlapAdd). Each mode is fed input of its own
// type, the same random values, so only the class's own work is timed. Timing:
// std::chrono::steady_clock, one warm-up batch, two timed runs, the better figure
// kept; the suite is run twice as separate program runs and the better figure of
// each line is used (see the campaign log).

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

// One two phase batch of the filterBankQtConcurrent pattern, templated over the
// filter and its sample type: transformBlock for the batch's block indices in
// parallel on the global QThreadPool (the InT overload of the virtual), then
// overlapAdd in the calling thread. in holds noBlocks * inputBlockSize() samples
// at inBase; out gets noBlocks * m_L.
template<typename FilterT, typename InT, typename OutT>
void speedRunBatchT(FilterT *filter, const InT *inBase, OutT *outBase, std::vector<int> &indices)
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
// chain, as in speed_filterBankStages of FIRConvolutionAddOverlapSIMDTest.cxx. Every
// stage processes 44100 / 2048 = 21.5 blocks per second, so one batch of 64 blocks is
// ~3 s of audio. The one thread figures use process(); the threaded figures the two
// phase API in batches of 64 (4 batches, 256 blocks, for a stable window).

TEST(FIRConvolutionAddOverlapSIMDFloat, speed_filterBankStages)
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
		engine::FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat::simdTargetName(),
		engine::FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat::simdLanes(), noThreads);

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

		// The same random values in both types: the float classes get float copies,
		// so only their own work is timed.
		std::vector<tfloat64> in(c_threadedBlocks * c_inBlock);
		std::vector<tfloat32> inF(c_threadedBlocks * c_inBlock);
		for(size_t i = 0; i < in.size(); i++)
		{
			in[i] = dist(rng);
			inF[i] = (tfloat32)in[i];
		}
		std::vector<tfloat64> out(c_threadedBlocks * c_L);
		std::vector<tfloat32> outF(c_threadedBlocks * c_L);

		// threads=1: process(), each class with its own type's overload.
		{
			engine::FIRConvolutionAddOverlapFFTWOctaveUpscale fftw;
			ASSERT_TRUE(fftw.init(lpCoeff, c_M, c_L));
			double bps = speedBlocksPerSec([&]() {
				for(int b = 0; b < c_noBlocks; b++)
				{
					fftw.process(&in[b * c_inBlock], &out[b * c_L]);
				}
			}, c_noBlocks);
			fprintf(stdout, "BENCH class=fftw mode=double M=%d L=%d threads=1 blocks_per_sec=%.0f\n", c_M, c_L, bps);
		}

		{
			engine::FIRConvolutionAddOverlapSIMDOctaveUpscale simd;
			ASSERT_TRUE(simd.init(lpCoeff, c_M, c_L));
			double bps = speedBlocksPerSec([&]() {
				for(int b = 0; b < c_noBlocks; b++)
				{
					simd.process(&in[b * c_inBlock], &out[b * c_L]);
				}
			}, c_noBlocks);
			fprintf(stdout, "BENCH class=simd mode=double M=%d L=%d threads=1 blocks_per_sec=%.0f\n", c_M, c_L, bps);
		}

		{
			engine::FIRConvolutionAddOverlapFFTWOctaveUpscaleFloat fftw;
			ASSERT_TRUE(fftw.init(lpCoeff, c_M, c_L));
			double bps = speedBlocksPerSec([&]() {
				for(int b = 0; b < c_noBlocks; b++)
				{
					fftw.process(&inF[b * c_inBlock], &outF[b * c_L]);
				}
			}, c_noBlocks);
			fprintf(stdout, "BENCH class=fftw mode=float M=%d L=%d threads=1 blocks_per_sec=%.0f\n", c_M, c_L, bps);
		}

		{
			engine::FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat simd;
			ASSERT_TRUE(simd.init(lpCoeff, c_M, c_L));
			double bps = speedBlocksPerSec([&]() {
				for(int b = 0; b < c_noBlocks; b++)
				{
					simd.process(&inF[b * c_inBlock], &outF[b * c_L]);
				}
			}, c_noBlocks);
			fprintf(stdout, "BENCH class=simd mode=float M=%d L=%d threads=1 blocks_per_sec=%.0f\n", c_M, c_L, bps);
		}

		// threads=T: the two phase API on the global QThreadPool.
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
					speedRunBatchT(fftw, &in[k * c_noBlocks * c_inBlock],
						&out[k * c_noBlocks * c_L], batch);
				}
			}, c_threadedBlocks);
			fprintf(stdout, "BENCH class=fftw mode=double M=%d L=%d threads=%d blocks_per_sec=%.0f\n",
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
					speedRunBatchT(simd, &in[k * c_noBlocks * c_inBlock],
						&out[k * c_noBlocks * c_L], batch);
				}
			}, c_threadedBlocks);
			fprintf(stdout, "BENCH class=simd mode=double M=%d L=%d threads=%d blocks_per_sec=%.0f\n",
				c_M, c_L, noThreads, bps);
			delete simd;
		}

		{
			engine::FIRConvolutionAddOverlapFFTWOctaveUpscaleFloat *fftw =
				new engine::FIRConvolutionAddOverlapFFTWOctaveUpscaleFloat();
			ASSERT_TRUE(fftw->init(lpCoeff, c_M, c_L, c_noBlocks));
			double bps = speedBlocksPerSec([&]() {
				for(int k = 0; k < c_threadedBlocks / c_noBlocks; k++)
				{
					speedRunBatchT(fftw, &inF[k * c_noBlocks * c_inBlock],
						&outF[k * c_noBlocks * c_L], batch);
				}
			}, c_threadedBlocks);
			fprintf(stdout, "BENCH class=fftw mode=float M=%d L=%d threads=%d blocks_per_sec=%.0f\n",
				c_M, c_L, noThreads, bps);
			delete fftw;
		}

		{
			engine::FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat *simd =
				new engine::FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat();
			ASSERT_TRUE(simd->init(lpCoeff, c_M, c_L, c_noBlocks));
			double bps = speedBlocksPerSec([&]() {
				for(int k = 0; k < c_threadedBlocks / c_noBlocks; k++)
				{
					speedRunBatchT(simd, &inF[k * c_noBlocks * c_inBlock],
						&outF[k * c_noBlocks * c_L], batch);
				}
			}, c_threadedBlocks);
			fprintf(stdout, "BENCH class=simd mode=float M=%d L=%d threads=%d blocks_per_sec=%.0f\n",
				c_M, c_L, noThreads, bps);
			delete simd;
		}

		delete [] lpCoeff;
	}
}

//-------------------------------------------------------------------------------------------
// speed_filterBankChain: the three stage chain of speed_filterBankQtConcurrent -
// (2049, 2048), (4097, 4096), (8193, 8192) - timed the same way. One chain block is
// one pass through the three stages, consuming the 1024 sample stage 0 input block.

TEST(FIRConvolutionAddOverlapSIMDFloat, speed_filterBankChain)
{
	const int c_noStages = 3;
	const engine::FIRFilterType c_filterType[c_noStages] = {engine::e_lpHalf_DSD1, engine::e_lpQuarter_DSD2, engine::e_lpQuarter_DSD4};
	const int c_firSize[c_noStages] = {2049, 4097, 8193};
	const int c_blockSize[c_noStages] = {2048, 4096, 8192};	// L of each stage

	const int c_noBlocks = 64;			// one batch of maxBlocks = 64
	const int c_singleBlocks = 128;		// the one thread figures: ~3 s of audio
	const int c_threadedBlocks = 256;	// 4 batches, for the threaded figures

	const int c_inputBlockSize = c_blockSize[0] / 2;	// stage 0 is an octave upscale: 1024

	const int noThreads = speedPoolThreads();
	fprintf(stdout, "TARGET %s lanes=%d QThreadPool=%d\n",
		engine::FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat::simdTargetName(),
		engine::FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat::simdLanes(), noThreads);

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

	// The same random values in both types.
	std::vector<tfloat64> input(c_threadedBlocks * c_inputBlockSize);
	std::vector<tfloat32> inputF(c_threadedBlocks * c_inputBlockSize);
	for(size_t i = 0; i < input.size(); i++)
	{
		input[i] = dist(rng);
		inputF[i] = (tfloat32)input[i];
	}

	// The one thread figures: the three stages with process(), block by block.
	{
		std::vector<tfloat64> s0(c_blockSize[0]), s1(c_blockSize[1]), s2(c_blockSize[2]);
		std::vector<tfloat32> s0F(c_blockSize[0]), s1F(c_blockSize[1]), s2F(c_blockSize[2]);

		// FFTW double.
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
			fprintf(stdout, "BENCH class=fftw mode=double chain=3 threads=1 blocks_per_sec=%.0f\n", bps);
			for(int s = 0; s < c_noStages; s++)
			{
				delete fftw[s];
			}
		}

		// SIMD double.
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
			fprintf(stdout, "BENCH class=simd mode=double chain=3 threads=1 blocks_per_sec=%.0f\n", bps);
			for(int s = 0; s < c_noStages; s++)
			{
				delete simd[s];
			}
		}

		// FFTW float.
		{
			engine::FIRConvolutionAddOverlapFFTWOctaveUpscaleFloat *fftw[c_noStages];
			for(int s = 0; s < c_noStages; s++)
			{
				fftw[s] = new engine::FIRConvolutionAddOverlapFFTWOctaveUpscaleFloat();
				ASSERT_TRUE(fftw[s]->init(lpCoeff[s], c_firSize[s], c_blockSize[s]));
			}
			double bps = speedBlocksPerSec([&]() {
				for(int b = 0; b < c_singleBlocks; b++)
				{
					fftw[0]->process(&inputF[b * c_inputBlockSize], &s0F[0]);
					fftw[1]->process(&s0F[0], &s1F[0]);
					fftw[2]->process(&s1F[0], &s2F[0]);
				}
			}, c_singleBlocks);
			fprintf(stdout, "BENCH class=fftw mode=float chain=3 threads=1 blocks_per_sec=%.0f\n", bps);
			for(int s = 0; s < c_noStages; s++)
			{
				delete fftw[s];
			}
		}

		// SIMD float.
		{
			engine::FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat *simd[c_noStages];
			for(int s = 0; s < c_noStages; s++)
			{
				simd[s] = new engine::FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat();
				ASSERT_TRUE(simd[s]->init(lpCoeff[s], c_firSize[s], c_blockSize[s]));
			}
			double bps = speedBlocksPerSec([&]() {
				for(int b = 0; b < c_singleBlocks; b++)
				{
					simd[0]->process(&inputF[b * c_inputBlockSize], &s0F[0]);
					simd[1]->process(&s0F[0], &s1F[0]);
					simd[2]->process(&s1F[0], &s2F[0]);
				}
			}, c_singleBlocks);
			fprintf(stdout, "BENCH class=simd mode=float chain=3 threads=1 blocks_per_sec=%.0f\n", bps);
			for(int s = 0; s < c_noStages; s++)
			{
				delete simd[s];
			}
		}
	}

	// The threaded figures: the two phase API, batches of maxBlocks = 64. stageOut[s]
	// is stage s+1's input, aliased as in the filterBankQtConcurrent test; one set of
	// buffers per mode type.
	{
		std::vector<tfloat64> stageOutD[c_noStages];
		std::vector<tfloat32> stageOutF[c_noStages];
		for(int s = 0; s < c_noStages; s++)
		{
			stageOutD[s].resize(c_noBlocks * c_blockSize[s]);
			stageOutF[s].resize(c_noBlocks * c_blockSize[s]);
		}

		std::vector<int> batch(c_noBlocks);
		for(int b = 0; b < c_noBlocks; b++)
		{
			batch[b] = b;
		}

		engine::FIRConvolutionAddOverlapFFTWOctaveUpscale *fftwD[c_noStages];
		engine::FIRConvolutionAddOverlapSIMDOctaveUpscale *simdD[c_noStages];
		engine::FIRConvolutionAddOverlapFFTWOctaveUpscaleFloat *fftwF[c_noStages];
		engine::FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat *simdF[c_noStages];
		for(int s = 0; s < c_noStages; s++)
		{
			fftwD[s] = new engine::FIRConvolutionAddOverlapFFTWOctaveUpscale();
			ASSERT_TRUE(fftwD[s]->init(lpCoeff[s], c_firSize[s], c_blockSize[s], c_noBlocks));
			simdD[s] = new engine::FIRConvolutionAddOverlapSIMDOctaveUpscale();
			ASSERT_TRUE(simdD[s]->init(lpCoeff[s], c_firSize[s], c_blockSize[s], c_noBlocks));
			fftwF[s] = new engine::FIRConvolutionAddOverlapFFTWOctaveUpscaleFloat();
			ASSERT_TRUE(fftwF[s]->init(lpCoeff[s], c_firSize[s], c_blockSize[s], c_noBlocks));
			simdF[s] = new engine::FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat();
			ASSERT_TRUE(simdF[s]->init(lpCoeff[s], c_firSize[s], c_blockSize[s], c_noBlocks));
		}

		double bps = speedBlocksPerSec([&]() {
			for(int k = 0; k < c_threadedBlocks / c_noBlocks; k++)
			{
				for(int s = 0; s < c_noStages; s++)
				{
					const tfloat64 *in = (s == 0) ? &input[k * c_noBlocks * c_inputBlockSize] : &stageOutD[s - 1][0];
					speedRunBatchT(fftwD[s], in, &stageOutD[s][0], batch);
				}
			}
		}, c_threadedBlocks);
		fprintf(stdout, "BENCH class=fftw mode=double chain=3 threads=%d blocks_per_sec=%.0f\n", noThreads, bps);

		bps = speedBlocksPerSec([&]() {
			for(int k = 0; k < c_threadedBlocks / c_noBlocks; k++)
			{
				for(int s = 0; s < c_noStages; s++)
				{
					const tfloat64 *in = (s == 0) ? &input[k * c_noBlocks * c_inputBlockSize] : &stageOutD[s - 1][0];
					speedRunBatchT(simdD[s], in, &stageOutD[s][0], batch);
				}
			}
		}, c_threadedBlocks);
		fprintf(stdout, "BENCH class=simd mode=double chain=3 threads=%d blocks_per_sec=%.0f\n", noThreads, bps);

		bps = speedBlocksPerSec([&]() {
			for(int k = 0; k < c_threadedBlocks / c_noBlocks; k++)
			{
				for(int s = 0; s < c_noStages; s++)
				{
					const tfloat32 *in = (s == 0) ? &inputF[k * c_noBlocks * c_inputBlockSize] : &stageOutF[s - 1][0];
					speedRunBatchT(fftwF[s], in, &stageOutF[s][0], batch);
				}
			}
		}, c_threadedBlocks);
		fprintf(stdout, "BENCH class=fftw mode=float chain=3 threads=%d blocks_per_sec=%.0f\n", noThreads, bps);

		bps = speedBlocksPerSec([&]() {
			for(int k = 0; k < c_threadedBlocks / c_noBlocks; k++)
			{
				for(int s = 0; s < c_noStages; s++)
				{
					const tfloat32 *in = (s == 0) ? &inputF[k * c_noBlocks * c_inputBlockSize] : &stageOutF[s - 1][0];
					speedRunBatchT(simdF[s], in, &stageOutF[s][0], batch);
				}
			}
		}, c_threadedBlocks);
		fprintf(stdout, "BENCH class=simd mode=float chain=3 threads=%d blocks_per_sec=%.0f\n", noThreads, bps);

		for(int s = 0; s < c_noStages; s++)
		{
			delete fftwD[s];
			delete simdD[s];
			delete fftwF[s];
			delete simdF[s];
		}
	}

	for(int s = 0; s < c_noStages; s++)
	{
		delete [] lpCoeff[s];
	}
}

//-------------------------------------------------------------------------------------------