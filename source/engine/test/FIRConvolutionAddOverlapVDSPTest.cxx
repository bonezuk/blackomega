//-------------------------------------------------------------------------------------------
// FIRConvolutionAddOverlapVDSPTest.cxx
//
// Tests of the Apple vDSP library path inside the FIR overlap-add classes. macOS only:
// the whole file is inside OMEGA_MACOSX, and on the other platforms it is empty.
//
// Every test sets the library per object with setFFTLibrary before init, and checks
// fftLibrary() after init that the object really uses it, so the tests pass both with
// the vDSP default and with --fft=fftw. The helpers are templates on the class, so
// each comparison exists once.
//
// Limits, as everywhere against another library or against double: double
// |a - b| <= 1e-12 * max(1, P), float |a - b| <= 2e-6 * max(1, P), P the largest
// |expected| (pre-measured with vDSP: about 1.2e-15 double, about 6e-7 float). The
// tests that must be bit identical use EXPECT_EQ.
//-------------------------------------------------------------------------------------------

#if defined(OMEGA_MACOSX)

#include "gtest/gtest.h"

#include "engine/inc/FIRFilterDB.h"
#include "engine/inc/FIRConvolutionAddOverlapFFTW.h"
#include "engine/inc/FIRConvolutionAddOverlapSIMD.h"

#include <QtConcurrent/QtConcurrentMap>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

using namespace omega;

namespace
{

//-------------------------------------------------------------------------------------------
// The limits against the FFTW reference, per precision.
//-------------------------------------------------------------------------------------------

const tfloat64 c_TOLERANCE_DOUBLE = 1e-12;
const tfloat64 c_TOLERANCE_FLOAT = 2e-6;

//-------------------------------------------------------------------------------------------
// A deterministic filter of the given size, for the sizes the filter database has no
// entry for (513 and 1001 taps): the same values every run. The comparison tests only
// need the same filter in both objects; any filter works.
//-------------------------------------------------------------------------------------------

tfloat64 *makeTestFilter(int size, unsigned int seed)
{
	std::mt19937 rng(seed);
	std::uniform_real_distribution<tfloat64> dist(-0.5, 0.5);
	tfloat64 *coeff = new tfloat64[size];
	for(int i = 0; i < size; i++)
	{
		coeff[i] = dist(rng);
	}
	return coeff;
}

//-------------------------------------------------------------------------------------------
// The same-class comparison: a vDSP object against an FFTW object of the SAME class,
// same filter, the same random blocks through process(). The outputs must match within
// tolerance * max(1, P), P the largest |expected|.
//-------------------------------------------------------------------------------------------

template<typename ConvType, typename T>
void compareVdspAgainstFFTW(const char *label, const tfloat64 *firFilter, int M, int L,
	int noBlocks, unsigned int seed, tfloat64 tolerance)
{
	ConvType vdsp;
	ConvType fftw;
	EXPECT_TRUE(vdsp.setFFTLibrary(engine::e_fftLibraryVDSP)) << label;
	EXPECT_TRUE(fftw.setFFTLibrary(engine::e_fftLibraryFFTW)) << label;
	ASSERT_TRUE(vdsp.init(firFilter, M, L)) << label;
	ASSERT_TRUE(fftw.init(firFilter, M, L)) << label;
	// The objects really use the library they chose (both lengths supported here).
	EXPECT_EQ(vdsp.fftLibrary(), engine::e_fftLibraryVDSP) << label;
	EXPECT_EQ(fftw.fftLibrary(), engine::e_fftLibraryFFTW) << label;

	const int inBlock = vdsp.inputBlockSize();
	std::vector<tfloat64> in(noBlocks * inBlock);
	std::mt19937 rng(seed);
	std::uniform_real_distribution<tfloat64> dist(-1.0, 1.0);
	for(size_t i = 0; i < in.size(); i++)
	{
		in[i] = dist(rng);
	}

	std::vector<T> outVdsp(noBlocks * L);
	std::vector<T> outFFTW(noBlocks * L);
	for(int b = 0; b < noBlocks; b++)
	{
		vdsp.process(&in[b * inBlock], &outVdsp[b * L]);
		fftw.process(&in[b * inBlock], &outFFTW[b * L]);
	}

	tfloat64 P = 0.0;
	tfloat64 maxErr = 0.0;
	for(int i = 0; i < noBlocks * L; i++)
	{
		const tfloat64 ref = outFFTW[i];
		P = std::max(P, std::fabs((tfloat64)ref));
		maxErr = std::max(maxErr, std::fabs((tfloat64)outVdsp[i] - ref));
	}
	const tfloat64 limit = tolerance * (P > 1.0 ? P : 1.0);
	fprintf(stdout, "TARGET compare %s M=%d L=%d maxErr=%.3e limit=%.3e\n",
		label, M, L, maxErr, limit);
	EXPECT_LE(maxErr, limit);
}

//-------------------------------------------------------------------------------------------
// The float comparison: a vDSP object of the FLOAT class against an FFTW object of the
// DOUBLE class (the same kernels and transforms in double), same filter, same random
// blocks. The float output is cast up to double for the comparison; the float limit.
//-------------------------------------------------------------------------------------------

template<typename VType, typename DType>
void compareVdspFloatAgainstFFTWDouble(const char *label, const tfloat64 *firFilter,
	int M, int L, int noBlocks, unsigned int seed)
{
	VType vdsp;
	DType fftw;
	EXPECT_TRUE(vdsp.setFFTLibrary(engine::e_fftLibraryVDSP)) << label;
	EXPECT_TRUE(fftw.setFFTLibrary(engine::e_fftLibraryFFTW)) << label;
	ASSERT_TRUE(vdsp.init(firFilter, M, L)) << label;
	ASSERT_TRUE(fftw.init(firFilter, M, L)) << label;
	EXPECT_EQ(vdsp.fftLibrary(), engine::e_fftLibraryVDSP) << label;
	EXPECT_EQ(fftw.fftLibrary(), engine::e_fftLibraryFFTW) << label;

	const int inBlock = vdsp.inputBlockSize();
	std::vector<tfloat64> in(noBlocks * inBlock);
	std::mt19937 rng(seed);
	std::uniform_real_distribution<tfloat64> dist(-1.0, 1.0);
	for(size_t i = 0; i < in.size(); i++)
	{
		in[i] = dist(rng);
	}

	std::vector<tfloat32> outVdsp(noBlocks * L);
	std::vector<tfloat64> outFFTW(noBlocks * L);
	for(int b = 0; b < noBlocks; b++)
	{
		vdsp.process(&in[b * inBlock], &outVdsp[b * L]);
		fftw.process(&in[b * inBlock], &outFFTW[b * L]);
	}

	tfloat64 P = 0.0;
	tfloat64 maxErr = 0.0;
	for(int i = 0; i < noBlocks * L; i++)
	{
		const tfloat64 ref = outFFTW[i];
		P = std::max(P, std::fabs(ref));
		maxErr = std::max(maxErr, std::fabs((tfloat64)outVdsp[i] - ref));
	}
	const tfloat64 limit = c_TOLERANCE_FLOAT * (P > 1.0 ? P : 1.0);
	fprintf(stdout, "TARGET compare %s M=%d L=%d maxErr=%.3e limit=%.3e\n",
		label, M, L, maxErr, limit);
	EXPECT_LE(maxErr, limit);
}

//-------------------------------------------------------------------------------------------
// One default-library check: a new object of ConvType takes the program's default,
// before and after init. (4097, 4096) gives N = 8192, supported by both libraries.
//-------------------------------------------------------------------------------------------

template<typename ConvType>
void defaultLibraryOne(const char *label, const tfloat64 *firFilter)
{
	ConvType conv;
	EXPECT_EQ(conv.fftLibrary(), engine::defaultFFTLibrary()) << label;
	ASSERT_TRUE(conv.init(firFilter, 4097, 4096)) << label;
	EXPECT_EQ(conv.fftLibrary(), engine::defaultFFTLibrary()) << label;
}

//-------------------------------------------------------------------------------------------
// One batch-vs-sequential check of a vDSP object: processBatch over calls of 8 blocks
// against a maxBlocks = 1 object with process() block by block. The same kernels and
// the same transforms per block, so the results must be bit identical.
//-------------------------------------------------------------------------------------------

template<typename ConvType, typename T>
void batchMatchesSequentialOne(const char *label, const tfloat64 *firFilter, int M, int L)
{
	const int c_noCalls = 3;
	const int c_blocksPerCall = 8;
	const int c_totalBlocks = c_noCalls * c_blocksPerCall;

	ConvType sequential;
	EXPECT_TRUE(sequential.setFFTLibrary(engine::e_fftLibraryVDSP)) << label;
	ASSERT_TRUE(sequential.init(firFilter, M, L)) << label;
	EXPECT_EQ(sequential.fftLibrary(), engine::e_fftLibraryVDSP) << label;
	ASSERT_EQ(sequential.maxBlocks(), 1) << label;

	ConvType batch;
	EXPECT_TRUE(batch.setFFTLibrary(engine::e_fftLibraryVDSP)) << label;
	ASSERT_TRUE(batch.init(firFilter, M, L, c_blocksPerCall)) << label;
	EXPECT_EQ(batch.fftLibrary(), engine::e_fftLibraryVDSP) << label;
	ASSERT_EQ(batch.maxBlocks(), c_blocksPerCall) << label;

	const int inBlock = sequential.inputBlockSize();
	std::vector<tfloat64> in(c_totalBlocks * inBlock);
	std::mt19937 rng(54321);
	std::uniform_real_distribution<tfloat64> dist(-1.0, 1.0);
	for(size_t i = 0; i < in.size(); i++)
	{
		in[i] = dist(rng);
	}

	std::vector<T> outSequential(c_totalBlocks * L);
	for(int b = 0; b < c_totalBlocks; b++)
	{
		sequential.process(&in[b * inBlock], &outSequential[b * L]);
	}

	std::vector<T> outBatch(c_totalBlocks * L);
	for(int k = 0; k < c_noCalls; k++)
	{
		batch.processBatch(&in[k * c_blocksPerCall * inBlock],
			&outBatch[k * c_blocksPerCall * L], c_blocksPerCall);
	}

	for(int i = 0; i < c_totalBlocks * L; i++)
	{
		EXPECT_EQ(outBatch[i], outSequential[i]) << label << " index " << i;
	}
}

//-------------------------------------------------------------------------------------------
// One threaded-vs-sequential check of a vDSP object: transformBlock for the block
// indices 0..7 in parallel, then overlapAdd in the calling thread, against a
// maxBlocks = 1 object with process() block by block. Bit identical.
//-------------------------------------------------------------------------------------------

template<typename ConvType, typename T>
void threadedMatchesSequentialOne(const char *label, const tfloat64 *firFilter, int M, int L)
{
	const int c_blocks = 8;

	ConvType sequential;
	EXPECT_TRUE(sequential.setFFTLibrary(engine::e_fftLibraryVDSP)) << label;
	ASSERT_TRUE(sequential.init(firFilter, M, L)) << label;
	EXPECT_EQ(sequential.fftLibrary(), engine::e_fftLibraryVDSP) << label;

	const int inBlock = sequential.inputBlockSize();
	std::vector<tfloat64> in(c_blocks * inBlock);
	std::mt19937 rng(98765);
	std::uniform_real_distribution<tfloat64> dist(-1.0, 1.0);
	for(size_t i = 0; i < in.size(); i++)
	{
		in[i] = dist(rng);
	}

	std::vector<T> outSequential(c_blocks * L);
	for(int b = 0; b < c_blocks; b++)
	{
		sequential.process(&in[b * inBlock], &outSequential[b * L]);
	}

	ConvType *threaded = new ConvType();
	EXPECT_TRUE(threaded->setFFTLibrary(engine::e_fftLibraryVDSP)) << label;
	ASSERT_TRUE(threaded->init(firFilter, M, L, c_blocks)) << label;
	EXPECT_EQ(threaded->fftLibrary(), engine::e_fftLibraryVDSP) << label;

	std::vector<int> indices(c_blocks);
	for(int b = 0; b < c_blocks; b++)
	{
		indices[b] = b;
	}
	QtConcurrent::blockingMap(indices, [threaded, &in, inBlock](int &b) {
		threaded->transformBlock(b, &in[b * inBlock]);
	});

	std::vector<T> outThreaded(c_blocks * L);
	threaded->overlapAdd(&outThreaded[0], c_blocks);

	for(int i = 0; i < c_blocks * L; i++)
	{
		EXPECT_EQ(outThreaded[i], outSequential[i]) << label << " index " << i;
	}

	delete threaded;
}

//-------------------------------------------------------------------------------------------
// One input-types check: the same float-representable values given through the double
// and the float process() overload of the same class, two objects so the tail state
// starts equal. The float values widen to double exactly, so both objects see
// identical input and must give identical output, bit for bit.
//-------------------------------------------------------------------------------------------

template<typename ConvType, typename T>
void inputTypesMatchOne(const char *label, const tfloat64 *firFilter, int M, int L, int noBlocks)
{
	ConvType convDouble;
	EXPECT_TRUE(convDouble.setFFTLibrary(engine::e_fftLibraryVDSP)) << label;
	ASSERT_TRUE(convDouble.init(firFilter, M, L)) << label;
	EXPECT_EQ(convDouble.fftLibrary(), engine::e_fftLibraryVDSP) << label;

	ConvType convFloat;
	EXPECT_TRUE(convFloat.setFFTLibrary(engine::e_fftLibraryVDSP)) << label;
	ASSERT_TRUE(convFloat.init(firFilter, M, L)) << label;
	EXPECT_EQ(convFloat.fftLibrary(), engine::e_fftLibraryVDSP) << label;

	const int inBlock = convDouble.inputBlockSize();
	std::vector<tfloat32> inF(noBlocks * inBlock);
	std::vector<tfloat64> inD(noBlocks * inBlock);
	std::mt19937 rng(123456);
	std::uniform_real_distribution<float> distF(-1.0f, 1.0f);
	for(size_t i = 0; i < inF.size(); i++)
	{
		inF[i] = distF(rng);
		inD[i] = (tfloat64)inF[i];
	}

	std::vector<T> outFromDouble(noBlocks * L);
	std::vector<T> outFromFloat(noBlocks * L);
	for(int b = 0; b < noBlocks; b++)
	{
		convDouble.process(&inD[b * inBlock], &outFromDouble[b * L]);
		convFloat.process(&inF[b * inBlock], &outFromFloat[b * L]);
	}
	for(int i = 0; i < noBlocks * L; i++)
	{
		EXPECT_EQ(outFromDouble[i], outFromFloat[i]) << label << " index " << i;
	}
}

//-------------------------------------------------------------------------------------------
// done() is protected: the fallback test calls it to re-init with a supported size, so
// a small derived class exposes it.
//-------------------------------------------------------------------------------------------

class FallbackConv : public engine::FIRConvolutionAddOverlapFFTW
{
	public:
		using engine::FIRConvolutionAddOverlapFFTW::done;
};

} // namespace

//-------------------------------------------------------------------------------------------

TEST(FIRConvolutionAddOverlapVDSP, defaultIsVDSP)
{
	// A new object of each of the eight classes takes the program's default library:
	// vDSP as the program started (the macOS default), FFTW when started with
	// --fft=fftw. Compared with defaultFFTLibrary(), so both starts are tested.
	int lpCoeffSize;
	tfloat64 *lpCoeff = engine::getFIRFilterFromDB(engine::e_lowPassHalf_4097, lpCoeffSize);
	ASSERT_TRUE(lpCoeff != NULL);
	ASSERT_EQ(lpCoeffSize, 4097);

	defaultLibraryOne<engine::FIRConvolutionAddOverlapFFTW>("FFTW", lpCoeff);
	defaultLibraryOne<engine::FIRConvolutionAddOverlapFFTWFloat>("FFTWFloat", lpCoeff);
	defaultLibraryOne<engine::FIRConvolutionAddOverlapFFTWOctaveUpscale>("FFTWOctaveUpscale", lpCoeff);
	defaultLibraryOne<engine::FIRConvolutionAddOverlapFFTWOctaveUpscaleFloat>("FFTWOctaveUpscaleFloat", lpCoeff);
	defaultLibraryOne<engine::FIRConvolutionAddOverlapSIMD>("SIMD", lpCoeff);
	defaultLibraryOne<engine::FIRConvolutionAddOverlapSIMDFloat>("SIMDFloat", lpCoeff);
	defaultLibraryOne<engine::FIRConvolutionAddOverlapSIMDOctaveUpscale>("SIMDOctaveUpscale", lpCoeff);
	defaultLibraryOne<engine::FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat>("SIMDOctaveUpscaleFloat", lpCoeff);

	delete [] lpCoeff;
}

//-------------------------------------------------------------------------------------------

TEST(FIRConvolutionAddOverlapVDSP, selection)
{
	int lpCoeffSize;
	tfloat64 *lpCoeff = engine::getFIRFilterFromDB(engine::e_lowPassHalf_4097, lpCoeffSize);
	ASSERT_TRUE(lpCoeff != NULL);

	const engine::FFTLibrary original = engine::defaultFFTLibrary();

	// setFFTLibrary works before init, and returns false once the object is
	// initialised. An unknown library never changes the choice.
	{
		engine::FIRConvolutionAddOverlapFFTW conv;
		EXPECT_TRUE(conv.setFFTLibrary(engine::e_fftLibraryVDSP));
		EXPECT_FALSE(conv.setFFTLibrary((engine::FFTLibrary)99));
		EXPECT_EQ(conv.fftLibrary(), engine::e_fftLibraryVDSP);
		ASSERT_TRUE(conv.init(lpCoeff, 4097, 4096));
		EXPECT_EQ(conv.fftLibrary(), engine::e_fftLibraryVDSP);
		EXPECT_FALSE(conv.setFFTLibrary(engine::e_fftLibraryFFTW));
	}

	// setDefaultFFTLibrary affects new objects only. From here on EXPECT only, so the
	// restore below runs on every path.
	engine::FIRConvolutionAddOverlapFFTW before;
	EXPECT_EQ(before.fftLibrary(), original);
	EXPECT_TRUE(engine::setDefaultFFTLibrary(engine::e_fftLibraryVDSP));
	engine::FIRConvolutionAddOverlapFFTW after;
	EXPECT_EQ(after.fftLibrary(), engine::e_fftLibraryVDSP);
	EXPECT_TRUE(engine::setDefaultFFTLibrary(original));
	EXPECT_EQ(engine::defaultFFTLibrary(), original);

	// An unavailable library changes nothing.
	EXPECT_FALSE(engine::setDefaultFFTLibrary((engine::FFTLibrary)99));
	EXPECT_EQ(engine::defaultFFTLibrary(), original);

	delete [] lpCoeff;
}

//-------------------------------------------------------------------------------------------

TEST(FIRConvolutionAddOverlapVDSP, matchesFFTWDouble)
{
	// vDSP against FFTW, the same double class, 64 random blocks, both sizes.
	int lpCoeffSize;
	tfloat64 *lp4097 = engine::getFIRFilterFromDB(engine::e_lowPassHalf_4097, lpCoeffSize);
	ASSERT_TRUE(lp4097 != NULL);
	ASSERT_EQ(lpCoeffSize, 4097);
	tfloat64 *lp65537 = engine::getFIRFilterFromDB(engine::e_lpQuarter_DSD32, lpCoeffSize);
	ASSERT_TRUE(lp65537 != NULL);
	ASSERT_EQ(lpCoeffSize, 65537);

	compareVdspAgainstFFTW<engine::FIRConvolutionAddOverlapFFTW, tfloat64>(
		"matchesFFTWDouble FFTW", lp4097, 4097, 4096, 64, 1111, c_TOLERANCE_DOUBLE);
	compareVdspAgainstFFTW<engine::FIRConvolutionAddOverlapFFTW, tfloat64>(
		"matchesFFTWDouble FFTW", lp65537, 65537, 65536, 64, 2222, c_TOLERANCE_DOUBLE);
	compareVdspAgainstFFTW<engine::FIRConvolutionAddOverlapSIMD, tfloat64>(
		"matchesFFTWDouble SIMD", lp4097, 4097, 4096, 64, 3333, c_TOLERANCE_DOUBLE);
	compareVdspAgainstFFTW<engine::FIRConvolutionAddOverlapSIMD, tfloat64>(
		"matchesFFTWDouble SIMD", lp65537, 65537, 65536, 64, 4444, c_TOLERANCE_DOUBLE);

	delete [] lp4097;
	delete [] lp65537;
}

//-------------------------------------------------------------------------------------------

TEST(FIRConvolutionAddOverlapVDSP, matchesFFTWDoubleOctaveUpscale)
{
	// The same for the double octave classes.
	int lpCoeffSize;
	tfloat64 *lp4097 = engine::getFIRFilterFromDB(engine::e_lowPassHalf_4097, lpCoeffSize);
	ASSERT_TRUE(lp4097 != NULL);
	ASSERT_EQ(lpCoeffSize, 4097);
	tfloat64 *lp65537 = engine::getFIRFilterFromDB(engine::e_lpQuarter_DSD32, lpCoeffSize);
	ASSERT_TRUE(lp65537 != NULL);
	ASSERT_EQ(lpCoeffSize, 65537);

	compareVdspAgainstFFTW<engine::FIRConvolutionAddOverlapFFTWOctaveUpscale, tfloat64>(
		"matchesFFTWDoubleOctaveUpscale FFTW", lp4097, 4097, 4096, 64, 5555, c_TOLERANCE_DOUBLE);
	compareVdspAgainstFFTW<engine::FIRConvolutionAddOverlapFFTWOctaveUpscale, tfloat64>(
		"matchesFFTWDoubleOctaveUpscale FFTW", lp65537, 65537, 65536, 64, 6666, c_TOLERANCE_DOUBLE);
	compareVdspAgainstFFTW<engine::FIRConvolutionAddOverlapSIMDOctaveUpscale, tfloat64>(
		"matchesFFTWDoubleOctaveUpscale SIMD", lp4097, 4097, 4096, 64, 7777, c_TOLERANCE_DOUBLE);
	compareVdspAgainstFFTW<engine::FIRConvolutionAddOverlapSIMDOctaveUpscale, tfloat64>(
		"matchesFFTWDoubleOctaveUpscale SIMD", lp65537, 65537, 65536, 64, 8888, c_TOLERANCE_DOUBLE);

	delete [] lp4097;
	delete [] lp65537;
}

//-------------------------------------------------------------------------------------------

TEST(FIRConvolutionAddOverlapVDSP, matchesFFTWFloat)
{
	// The float classes with vDSP against the double classes with FFTW, float limit,
	// 64 random blocks, both sizes.
	int lpCoeffSize;
	tfloat64 *lp4097 = engine::getFIRFilterFromDB(engine::e_lowPassHalf_4097, lpCoeffSize);
	ASSERT_TRUE(lp4097 != NULL);
	ASSERT_EQ(lpCoeffSize, 4097);
	tfloat64 *lp65537 = engine::getFIRFilterFromDB(engine::e_lpQuarter_DSD32, lpCoeffSize);
	ASSERT_TRUE(lp65537 != NULL);
	ASSERT_EQ(lpCoeffSize, 65537);

	compareVdspFloatAgainstFFTWDouble<engine::FIRConvolutionAddOverlapFFTWFloat,
		engine::FIRConvolutionAddOverlapFFTW>(
		"matchesFFTWFloat FFTW", lp4097, 4097, 4096, 64, 1212);
	compareVdspFloatAgainstFFTWDouble<engine::FIRConvolutionAddOverlapFFTWFloat,
		engine::FIRConvolutionAddOverlapFFTW>(
		"matchesFFTWFloat FFTW", lp65537, 65537, 65536, 64, 2323);
	compareVdspFloatAgainstFFTWDouble<engine::FIRConvolutionAddOverlapSIMDFloat,
		engine::FIRConvolutionAddOverlapSIMD>(
		"matchesFFTWFloat SIMD", lp4097, 4097, 4096, 64, 3434);
	compareVdspFloatAgainstFFTWDouble<engine::FIRConvolutionAddOverlapSIMDFloat,
		engine::FIRConvolutionAddOverlapSIMD>(
		"matchesFFTWFloat SIMD", lp65537, 65537, 65536, 64, 4545);

	delete [] lp4097;
	delete [] lp65537;
}

//-------------------------------------------------------------------------------------------

TEST(FIRConvolutionAddOverlapVDSP, matchesFFTWFloatOctaveUpscale)
{
	// The same for the float octave classes, against the double octave classes.
	int lpCoeffSize;
	tfloat64 *lp4097 = engine::getFIRFilterFromDB(engine::e_lowPassHalf_4097, lpCoeffSize);
	ASSERT_TRUE(lp4097 != NULL);
	ASSERT_EQ(lpCoeffSize, 4097);
	tfloat64 *lp65537 = engine::getFIRFilterFromDB(engine::e_lpQuarter_DSD32, lpCoeffSize);
	ASSERT_TRUE(lp65537 != NULL);
	ASSERT_EQ(lpCoeffSize, 65537);

	compareVdspFloatAgainstFFTWDouble<engine::FIRConvolutionAddOverlapFFTWOctaveUpscaleFloat,
		engine::FIRConvolutionAddOverlapFFTWOctaveUpscale>(
		"matchesFFTWFloatOctaveUpscale FFTW", lp4097, 4097, 4096, 64, 5656);
	compareVdspFloatAgainstFFTWDouble<engine::FIRConvolutionAddOverlapFFTWOctaveUpscaleFloat,
		engine::FIRConvolutionAddOverlapFFTWOctaveUpscale>(
		"matchesFFTWFloatOctaveUpscale FFTW", lp65537, 65537, 65536, 64, 6767);
	compareVdspFloatAgainstFFTWDouble<engine::FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat,
		engine::FIRConvolutionAddOverlapSIMDOctaveUpscale>(
		"matchesFFTWFloatOctaveUpscale SIMD", lp4097, 4097, 4096, 64, 7878);
	compareVdspFloatAgainstFFTWDouble<engine::FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat,
		engine::FIRConvolutionAddOverlapSIMDOctaveUpscale>(
		"matchesFFTWFloatOctaveUpscale SIMD", lp65537, 65537, 65536, 64, 8989);

	delete [] lp4097;
	delete [] lp65537;
}

//-------------------------------------------------------------------------------------------

TEST(FIRConvolutionAddOverlapVDSP, inputTypesMatch)
{
	// Both modes with vDSP: the same float-representable values given as float and as
	// double give identical output, bit for bit.
	int lpCoeffSize;
	tfloat64 *lpCoeff = engine::getFIRFilterFromDB(engine::e_lowPassHalf_4097, lpCoeffSize);
	ASSERT_TRUE(lpCoeff != NULL);

	inputTypesMatchOne<engine::FIRConvolutionAddOverlapFFTW, tfloat64>(
		"inputTypesMatch FFTW", lpCoeff, 4097, 4096, 4);
	inputTypesMatchOne<engine::FIRConvolutionAddOverlapFFTWFloat, tfloat32>(
		"inputTypesMatch FFTWFloat", lpCoeff, 4097, 4096, 4);
	inputTypesMatchOne<engine::FIRConvolutionAddOverlapFFTWOctaveUpscale, tfloat64>(
		"inputTypesMatch FFTWOctaveUpscale", lpCoeff, 4097, 4096, 4);
	inputTypesMatchOne<engine::FIRConvolutionAddOverlapFFTWOctaveUpscaleFloat, tfloat32>(
		"inputTypesMatch FFTWOctaveUpscaleFloat", lpCoeff, 4097, 4096, 4);

	delete [] lpCoeff;
}

//-------------------------------------------------------------------------------------------

TEST(FIRConvolutionAddOverlapVDSP, batchMatchesSequential)
{
	// vDSP octave classes, both modes: processBatch over calls of 8 blocks against a
	// maxBlocks = 1 object with process() block by block. Bit identical, like the
	// test of that name in FIRConvolutionAddOverlapFFTWTest.cxx.
	int lpCoeffSize;
	tfloat64 *lpCoeff = engine::getFIRFilterFromDB(engine::e_lowPassHalf_4097, lpCoeffSize);
	ASSERT_TRUE(lpCoeff != NULL);

	batchMatchesSequentialOne<engine::FIRConvolutionAddOverlapFFTWOctaveUpscale, tfloat64>(
		"batchMatchesSequential FFTWOctaveUpscale", lpCoeff, 4097, 4096);
	batchMatchesSequentialOne<engine::FIRConvolutionAddOverlapFFTWOctaveUpscaleFloat, tfloat32>(
		"batchMatchesSequential FFTWOctaveUpscaleFloat", lpCoeff, 4097, 4096);
	batchMatchesSequentialOne<engine::FIRConvolutionAddOverlapSIMDOctaveUpscale, tfloat64>(
		"batchMatchesSequential SIMDOctaveUpscale", lpCoeff, 4097, 4096);
	batchMatchesSequentialOne<engine::FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat, tfloat32>(
		"batchMatchesSequential SIMDOctaveUpscaleFloat", lpCoeff, 4097, 4096);

	delete [] lpCoeff;
}

//-------------------------------------------------------------------------------------------

TEST(FIRConvolutionAddOverlapVDSP, threadedMatchesSequential)
{
	// vDSP octave classes, both modes: transformBlock for the blocks in parallel plus
	// overlapAdd, against a maxBlocks = 1 object with process() block by block. Bit
	// identical, like the test of that name in FIRConvolutionAddOverlapFFTWTest.cxx.
	int lpCoeffSize;
	tfloat64 *lpCoeff = engine::getFIRFilterFromDB(engine::e_lowPassHalf_4097, lpCoeffSize);
	ASSERT_TRUE(lpCoeff != NULL);

	threadedMatchesSequentialOne<engine::FIRConvolutionAddOverlapFFTWOctaveUpscale, tfloat64>(
		"threadedMatchesSequential FFTWOctaveUpscale", lpCoeff, 4097, 4096);
	threadedMatchesSequentialOne<engine::FIRConvolutionAddOverlapFFTWOctaveUpscaleFloat, tfloat32>(
		"threadedMatchesSequential FFTWOctaveUpscaleFloat", lpCoeff, 4097, 4096);
	threadedMatchesSequentialOne<engine::FIRConvolutionAddOverlapSIMDOctaveUpscale, tfloat64>(
		"threadedMatchesSequential SIMDOctaveUpscale", lpCoeff, 4097, 4096);
	threadedMatchesSequentialOne<engine::FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat, tfloat32>(
		"threadedMatchesSequential SIMDOctaveUpscaleFloat", lpCoeff, 4097, 4096);

	delete [] lpCoeff;
}

//-------------------------------------------------------------------------------------------

TEST(FIRConvolutionAddOverlapVDSP, nonPowerOfTwo)
{
	// M = 513, L = 1024: N = 1536 = 3 * 2^9, a vDSP size (f * 2^n, f = 3, n >= 4).
	// The filter database has no 513-tap filter: a deterministic generated one, the
	// same in both objects. The helper checks that the objects really use vDSP.
	const int c_M = 513;
	const int c_L = 1024;
	tfloat64 *coeff = makeTestFilter(c_M, 424242);

	compareVdspAgainstFFTW<engine::FIRConvolutionAddOverlapFFTW, tfloat64>(
		"nonPowerOfTwo FFTW", coeff, c_M, c_L, 8, 777, c_TOLERANCE_DOUBLE);
	compareVdspAgainstFFTW<engine::FIRConvolutionAddOverlapFFTWOctaveUpscale, tfloat64>(
		"nonPowerOfTwo FFTWOctaveUpscale", coeff, c_M, c_L, 8, 888, c_TOLERANCE_DOUBLE);

	delete [] coeff;
}

//-------------------------------------------------------------------------------------------

TEST(FIRConvolutionAddOverlapVDSP, fallbackToFFTW)
{
	// M = 1001, L = 2000: N = 3000 = 2^3 * 375, not a vDSP size. vDSP chosen: init
	// succeeds, fftLibrary() says FFTW, and the output is identical to an object with
	// FFTW chosen. Then done() and init again with (4097, 4096): it uses vDSP.
	const int c_M = 1001;
	const int c_L = 2000;
	tfloat64 *coeff = makeTestFilter(c_M, 99991);

	FallbackConv conv;
	EXPECT_TRUE(conv.setFFTLibrary(engine::e_fftLibraryVDSP));
	ASSERT_TRUE(conv.init(coeff, c_M, c_L));
	EXPECT_EQ(conv.fftLibrary(), engine::e_fftLibraryFFTW);

	FallbackConv ref;
	EXPECT_TRUE(ref.setFFTLibrary(engine::e_fftLibraryFFTW));
	ASSERT_TRUE(ref.init(coeff, c_M, c_L));
	EXPECT_EQ(ref.fftLibrary(), engine::e_fftLibraryFFTW);

	const int c_blocks = 8;
	std::vector<tfloat64> in(c_blocks * c_L);
	std::mt19937 rng(31337);
	std::uniform_real_distribution<tfloat64> dist(-1.0, 1.0);
	for(size_t i = 0; i < in.size(); i++)
	{
		in[i] = dist(rng);
	}

	std::vector<tfloat64> outConv(c_blocks * c_L);
	std::vector<tfloat64> outRef(c_blocks * c_L);
	for(int b = 0; b < c_blocks; b++)
	{
		conv.process(&in[b * c_L], &outConv[b * c_L]);
		ref.process(&in[b * c_L], &outRef[b * c_L]);
	}
	for(int i = 0; i < c_blocks * c_L; i++)
	{
		EXPECT_EQ(outConv[i], outRef[i]) << "index " << i;
	}

	// done() and init again with a vDSP size: the original choice is retried.
	conv.done();
	int lpCoeffSize;
	tfloat64 *lpCoeff = engine::getFIRFilterFromDB(engine::e_lowPassHalf_4097, lpCoeffSize);
	ASSERT_TRUE(lpCoeff != NULL);
	ASSERT_TRUE(conv.init(lpCoeff, lpCoeffSize, 4096));
	EXPECT_EQ(conv.fftLibrary(), engine::e_fftLibraryVDSP);

	delete [] coeff;
	delete [] lpCoeff;
}

//-------------------------------------------------------------------------------------------

TEST(FIRConvolutionAddOverlapVDSP, concurrentInit)
{
	// Eight instances are created from several threads at once, each with vDSP
	// chosen: every FFTvDSP create and destroy goes through the planner mutex in the
	// .cxx. Each task inits its own instance, checks it, then destroys it in its own
	// task. Like the test of that name in FIRConvolutionAddOverlapFFTWTest.cxx.
	const int c_M = 4097;
	const int c_L = 4096;
	const int c_instances = 8;

	int lpCoeffSize;
	tfloat64 *lpCoeff = engine::getFIRFilterFromDB(engine::e_lowPassHalf_4097, lpCoeffSize);
	ASSERT_TRUE(lpCoeff != NULL);
	ASSERT_EQ(lpCoeffSize, c_M);

	engine::FIRConvolutionAddOverlapFFTW **instances = new engine::FIRConvolutionAddOverlapFFTW *[c_instances];
	for(int i = 0; i < c_instances; i++)
	{
		instances[i] = new engine::FIRConvolutionAddOverlapFFTW();
	}

	std::vector<int> indices(c_instances);
	for(int i = 0; i < c_instances; i++)
	{
		indices[i] = i;
	}
	std::vector<int> results(c_instances, 0);

	QtConcurrent::blockingMap(indices, [instances, lpCoeff, c_M, c_L, &results](int &i) {
		bool ok = instances[i]->setFFTLibrary(engine::e_fftLibraryVDSP);
		ok = ok && instances[i]->init(lpCoeff, c_M, c_L, 4);
		ok = ok && instances[i]->fftLibrary() == engine::e_fftLibraryVDSP;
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
// chainAccuracy: the 6 stages of FIRConvolutionAddOverlapSIMDFloat.chainAccuracy (the
// DSD64 from 44.1 kHz chain), same input: a double chain with vDSP and a float chain
// with vDSP, each against the double chain with FFTW. Measured beforehand: about
// -296 dB double and -122 dB float; the test expects below -250 and -115.

TEST(FIRConvolutionAddOverlapVDSP, chainAccuracy)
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
	engine::FIRConvolutionAddOverlapSIMDOctaveUpscale *chainRef[c_noStages];
	engine::FIRConvolutionAddOverlapSIMDOctaveUpscale *chainVDSP[c_noStages];
	engine::FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat *chainFloat[c_noStages];
	for(int s = 0; s < c_noStages; s++)
	{
		lpCoeff[s] = engine::getFIRFilterFromDB(c_filterType[s], lpCoeffSize);
		ASSERT_TRUE(lpCoeff[s] != NULL);
		ASSERT_EQ(lpCoeffSize, c_firSize[s]);

		chainRef[s] = new engine::FIRConvolutionAddOverlapSIMDOctaveUpscale();
		ASSERT_TRUE(chainRef[s]->setFFTLibrary(engine::e_fftLibraryFFTW));
		ASSERT_TRUE(chainRef[s]->init(lpCoeff[s], c_firSize[s], c_blockSize[s]));

		chainVDSP[s] = new engine::FIRConvolutionAddOverlapSIMDOctaveUpscale();
		ASSERT_TRUE(chainVDSP[s]->setFFTLibrary(engine::e_fftLibraryVDSP));
		ASSERT_TRUE(chainVDSP[s]->init(lpCoeff[s], c_firSize[s], c_blockSize[s]));
		ASSERT_EQ(chainVDSP[s]->fftLibrary(), engine::e_fftLibraryVDSP);

		chainFloat[s] = new engine::FIRConvolutionAddOverlapSIMDOctaveUpscaleFloat();
		ASSERT_TRUE(chainFloat[s]->setFFTLibrary(engine::e_fftLibraryVDSP));
		ASSERT_TRUE(chainFloat[s]->init(lpCoeff[s], c_firSize[s], c_blockSize[s]));
		ASSERT_EQ(chainFloat[s]->fftLibrary(), engine::e_fftLibraryVDSP);
	}

	// The sine: block b holds samples b * 2048 .. b * 2048 + 2047. All three chains get
	// the same double values; the float class converts them at the copy.
	std::vector<tfloat64> in(c_noBlocks * c_inputBlockSize);
	for(int n = 0; n < c_noBlocks * c_inputBlockSize; n++)
	{
		in[n] = 0.5 * sin(c_W * (double)n);
	}

	// Per stage output buffers: stage s+1 consumes stage s's output block, so the
	// block sizes double along the chain.
	std::vector<tfloat64> outRef[c_noStages];
	std::vector<tfloat64> outVDSP[c_noStages];
	std::vector<tfloat32> outFloat[c_noStages];
	for(int s = 0; s < c_noStages; s++)
	{
		outRef[s].resize(c_blockSize[s]);
		outVDSP[s].resize(c_blockSize[s]);
		outFloat[s].resize(c_blockSize[s]);
	}

	tfloat64 sumErrDouble = 0.0, sumErrFloat = 0.0, sumRef = 0.0;
	for(int b = 0; b < c_noBlocks; b++)
	{
		tfloat64 *curRef = &in[b * c_inputBlockSize];
		tfloat64 *curVDSP = &in[b * c_inputBlockSize];
		for(int s = 0; s < c_noStages; s++)
		{
			// The float chain is fed with the reference chain's output, as in
			// FIRConvolutionAddOverlapSIMDFloat.chainAccuracy: all chains see the
			// same input values, the float class converts them at the copy.
			chainRef[s]->process(curRef, &outRef[s][0]);
			chainVDSP[s]->process(curVDSP, &outVDSP[s][0]);
			chainFloat[s]->process(curRef, &outFloat[s][0]);
			curRef = &outRef[s][0];
			curVDSP = &outVDSP[s][0];
		}

		if(b < c_skipBlocks)
		{
			continue;	// the filter transient
		}

		for(int i = 0; i < c_blockSize[c_noStages - 1]; i++)
		{
			const tfloat64 ref = outRef[c_noStages - 1][i];
			const tfloat64 diffDouble = (tfloat64)outVDSP[c_noStages - 1][i] - ref;
			const tfloat64 diffFloat = (tfloat64)outFloat[c_noStages - 1][i] - ref;
			sumErrDouble += diffDouble * diffDouble;
			sumErrFloat += diffFloat * diffFloat;
			sumRef += ref * ref;
		}
	}

	const tfloat64 errorDouble_dB = 10.0 * log10(sumErrDouble / sumRef);
	const tfloat64 errorFloat_dB = 10.0 * log10(sumErrFloat / sumRef);
	fprintf(stdout, "TARGET chain=6 mode=double fft=vdsp error_dB=%.2f\n", errorDouble_dB);
	EXPECT_LT(errorDouble_dB, -250.0);
	fprintf(stdout, "TARGET chain=6 mode=float fft=vdsp error_dB=%.2f\n", errorFloat_dB);
	EXPECT_LT(errorFloat_dB, -115.0);

	for(int s = 0; s < c_noStages; s++)
	{
		delete chainRef[s];
		delete chainVDSP[s];
		delete chainFloat[s];
		delete [] lpCoeff[s];
	}
}

#endif // OMEGA_MACOSX