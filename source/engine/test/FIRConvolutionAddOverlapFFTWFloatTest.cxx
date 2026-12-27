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
#include "track/model/test/TrackDBTestEnviroment.h"

#include <QtConcurrent/QtConcurrentMap>

#include <cstring>
#include <random>
#include <vector>

using namespace omega;

//-------------------------------------------------------------------------------------------
// The float FFTW classes: the eleven tests of FIRConvolutionAddOverlapFFTWTest.cxx
// again, with FIRConvolutionAddOverlapFFTWFloat and
// FIRConvolutionAddOverlapFFTWOctaveUpscaleFloat, plus inputTypesMatch.
//
// The codec driven tests keep their tfloat64 signal buffers (filled from the
// codec) and go in through the double input overload; the synthetic signal tests
// use tfloat32 buffers through the float input overload. Wherever a float result
// is compared with a double one the float limit applies:
// |float - expected| <= 2e-6 * max(1, P), P the largest |expected| of the test.
// The pre-measured worst errors are 7e-7 after one stage and 1.1e-6 after two
// stages, far below the limit; anything far above it is a bug. Float against
// float (batch, threaded, filter bank, inputTypesMatch) stays bit exact.

TEST(FIRConvolutionAddOverlapFFTWFloat, halfLowPassFFTSameFrequency)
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

	engine::FIRConvolutionAddOverlapFFTWFloat *filter[2];
	for(int fIdx = 0; fIdx < noChannels; fIdx++)
	{
		filter[fIdx] = new engine::FIRConvolutionAddOverlapFFTWFloat();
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

TEST(FIRConvolutionAddOverlapFFTWFloat, halfLowPassFFTDoubleFrequency)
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

	engine::FIRConvolutionAddOverlapFFTWFloat *filter[2];
	for(int fIdx = 0; fIdx < noChannels; fIdx++)
	{
		filter[fIdx] = new engine::FIRConvolutionAddOverlapFFTWFloat();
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

TEST(FIRConvolutionAddOverlapFFTWFloat, halfLowPassFFTQuadripleFrequency)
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

	engine::FIRConvolutionAddOverlapFFTWFloat *filterA[2], *filterB[2];
	for(int fIdx = 0; fIdx < noChannels; fIdx++)
	{
		filterA[fIdx] = new engine::FIRConvolutionAddOverlapFFTWFloat();
		ASSERT_TRUE(filterA[fIdx]->init(lpCoeffA, c_blockSize + 1, c_blockSize));
		filterB[fIdx] = new engine::FIRConvolutionAddOverlapFFTWFloat();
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

TEST(FIRConvolutionAddOverlapFFTWFloat, halfLowPassFFTDoubleFrequencyOctaveUpscale)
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

	engine::FIRConvolutionAddOverlapFFTWOctaveUpscaleFloat *filter[2];
	for(int fIdx = 0; fIdx < noChannels; fIdx++)
	{
		filter[fIdx] = new engine::FIRConvolutionAddOverlapFFTWOctaveUpscaleFloat();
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

TEST(FIRConvolutionAddOverlapFFTWFloat, matchesRadix2)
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
	engine::FIRConvolutionAddOverlapFFTWFloat fftw;
	ASSERT_TRUE(fftw.init(lpCoeff, c_M, c_L));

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
		fftw.process(&inF[b * c_L], &outF[b * c_L]);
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

TEST(FIRConvolutionAddOverlapFFTWFloat, matchesRadix2OctaveUpscale)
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
	engine::FIRConvolutionAddOverlapFFTWOctaveUpscaleFloat fftw;
	ASSERT_TRUE(fftw.init(lpCoeff, c_M, c_L));
	ASSERT_EQ(fftw.inputBlockSize(), c_L / 2);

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
		fftw.process(&inF[b * (c_L / 2)], &outF[b * c_L]);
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

TEST(FIRConvolutionAddOverlapFFTWFloat, batchMatchesSequential)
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

		engine::FIRConvolutionAddOverlapFFTWFloat sequential;
		ASSERT_TRUE(sequential.init(lpCoeff, c_M, c_L));
		ASSERT_EQ(sequential.maxBlocks(), 1);
		ASSERT_EQ(sequential.inputBlockSize(), c_L);

		std::vector<tfloat32> outSequential(c_totalBlocks * c_L);
		for(int b = 0; b < c_totalBlocks; b++)
		{
			sequential.process(&in[b * c_L], &outSequential[b * c_L]);
		}

		engine::FIRConvolutionAddOverlapFFTWFloat batch;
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

		engine::FIRConvolutionAddOverlapFFTWOctaveUpscaleFloat sequential;
		ASSERT_TRUE(sequential.init(lpCoeff, c_M, c_L));
		ASSERT_EQ(sequential.inputBlockSize(), c_L / 2);

		std::vector<tfloat32> outSequential(c_totalBlocks * c_L);
		for(int b = 0; b < c_totalBlocks; b++)
		{
			sequential.process(&in[b * (c_L / 2)], &outSequential[b * c_L]);
		}

		engine::FIRConvolutionAddOverlapFFTWOctaveUpscaleFloat batch;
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

TEST(FIRConvolutionAddOverlapFFTWFloat, threadedMatchesSequential)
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

		engine::FIRConvolutionAddOverlapFFTWFloat sequential;
		ASSERT_TRUE(sequential.init(lpCoeff, c_M, c_L));

		std::vector<tfloat32> outSequential(c_blocks * c_L);
		for(int b = 0; b < c_blocks; b++)
		{
			sequential.process(&in[b * c_L], &outSequential[b * c_L]);
		}

		engine::FIRConvolutionAddOverlapFFTWFloat *threaded = new engine::FIRConvolutionAddOverlapFFTWFloat();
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

		engine::FIRConvolutionAddOverlapFFTWOctaveUpscaleFloat sequential;
		ASSERT_TRUE(sequential.init(lpCoeff, c_M, c_L));

		std::vector<tfloat32> outSequential(c_blocks * c_L);
		for(int b = 0; b < c_blocks; b++)
		{
			sequential.process(&in[b * (c_L / 2)], &outSequential[b * c_L]);
		}

		engine::FIRConvolutionAddOverlapFFTWOctaveUpscaleFloat *threaded = new engine::FIRConvolutionAddOverlapFFTWOctaveUpscaleFloat();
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

TEST(FIRConvolutionAddOverlapFFTWFloat, concurrentInit)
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

	engine::FIRConvolutionAddOverlapFFTWFloat **instances = new engine::FIRConvolutionAddOverlapFFTWFloat *[c_instances];
	for(int i = 0; i < c_instances; i++)
	{
		instances[i] = new engine::FIRConvolutionAddOverlapFFTWFloat();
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

TEST(FIRConvolutionAddOverlapFFTWFloat, filterBankQtConcurrent)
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
	engine::FIRConvolutionAddOverlapFFTWOctaveUpscaleFloat *stages[c_noStages];
	for(int s = 0; s < c_noStages; s++)
	{
		lpCoeff[s] = engine::getFIRFilterFromDB(c_filterType[s], lpCoeffSize);
		ASSERT_TRUE(lpCoeff[s] != NULL);
		ASSERT_EQ(lpCoeffSize, c_firSize[s]);

		stages[s] = new engine::FIRConvolutionAddOverlapFFTWOctaveUpscaleFloat();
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
	engine::FIRConvolutionAddOverlapFFTWOctaveUpscaleFloat *reference[c_noStages];
	for(int s = 0; s < c_noStages; s++)
	{
		reference[s] = new engine::FIRConvolutionAddOverlapFFTWOctaveUpscaleFloat();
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

TEST(FIRConvolutionAddOverlapFFTWFloat, nonPowerOfTwo)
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

	engine::FIRConvolutionAddOverlapFFTWFloat conv;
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

TEST(FIRConvolutionAddOverlapFFTWFloat, inputTypesMatch)
{
	// The same float-representable input fed through the double input overload and
	// through the float input overload must give bit identical output: the double
	// overload's only extra step is the exact T(in[i]) conversion at the copy.
	const int c_M = 4097;
	const int c_L = 4096;
	const int c_blocks = 16;

	int lpCoeffSize;
	tfloat64 *lpCoeff = engine::getFIRFilterFromDB(engine::e_lowPassHalf_4097, lpCoeffSize);
	ASSERT_TRUE(lpCoeff != NULL);
	ASSERT_EQ(lpCoeffSize, c_M);

	std::mt19937 rng(13579);
	std::uniform_real_distribution<tfloat64> dist(-1.0, 1.0);

	// Plain class.
	{
		std::vector<tfloat32> inF(c_blocks * c_L);
		std::vector<tfloat64> inD(c_blocks * c_L);
		for(size_t i = 0; i < inF.size(); i++)
		{
			inF[i] = (tfloat32)dist(rng);
			inD[i] = inF[i];
		}

		engine::FIRConvolutionAddOverlapFFTWFloat convD;
		ASSERT_TRUE(convD.init(lpCoeff, c_M, c_L));
		engine::FIRConvolutionAddOverlapFFTWFloat convF;
		ASSERT_TRUE(convF.init(lpCoeff, c_M, c_L));

		std::vector<tfloat32> outD(c_blocks * c_L);
		std::vector<tfloat32> outF(c_blocks * c_L);
		for(int b = 0; b < c_blocks; b++)
		{
			convD.process(&inD[b * c_L], &outD[b * c_L]);
			convF.process(&inF[b * c_L], &outF[b * c_L]);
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
		std::vector<tfloat32> inF(c_blocks * (c_L / 2));
		std::vector<tfloat64> inD(c_blocks * (c_L / 2));
		for(size_t i = 0; i < inF.size(); i++)
		{
			inF[i] = (tfloat32)dist(rng);
			inD[i] = inF[i];
		}

		engine::FIRConvolutionAddOverlapFFTWOctaveUpscaleFloat convD;
		ASSERT_TRUE(convD.init(lpCoeff, c_M, c_L));
		engine::FIRConvolutionAddOverlapFFTWOctaveUpscaleFloat convF;
		ASSERT_TRUE(convF.init(lpCoeff, c_M, c_L));

		std::vector<tfloat32> outD(c_blocks * c_L);
		std::vector<tfloat32> outF(c_blocks * c_L);
		for(int b = 0; b < c_blocks; b++)
		{
			convD.process(&inD[b * (c_L / 2)], &outD[b * c_L]);
			convF.process(&inF[b * (c_L / 2)], &outF[b * c_L]);
		}

		for(int b = 0; b < c_blocks; b++)
		{
			for(int i = 0; i < c_L; i++)
			{
				EXPECT_EQ(outD[b * c_L + i], outF[b * c_L + i]) << "block " << b << " sample " << i;
			}
		}
	}

	delete [] lpCoeff;
}

//-------------------------------------------------------------------------------------------