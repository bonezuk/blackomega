#include "gtest/gtest.h"

#include "engine/inc/FIRFilterDB.h"
#include "engine/inc/FIRConvolutionAddOverlapFFTW.h"
#include "engine/inc/FIRConvolutionAddOverlapSIMD.h"

#include <cstdint>
#include <iomanip>
#include <iostream>
#include <random>
#include <vector>

using namespace omega;

//------------------------------------------------------------------------------
// The four double FFTW / SIMD classes must keep their exact output through the
// template conversion of steps 2 to 4. This test hashes the output of each of
// them for three filter / block pairs. It expects nothing about the hash value
// (FFTW plans and compilers differ); it only pins that init succeeds and the
// pipeline runs. The hashes are recorded in FIRFloatConv_LOG.md and every
// later step must print exactly these.

namespace
{

//------------------------------------------------------------------------------
// FNV-1a, 64 bit, over the raw bytes of data.
uint64_t fnv1a64(uint64_t hash, const void *data, size_t noBytes)
{
	const unsigned char *bytes = (const unsigned char *)data;
	for(size_t i = 0; i < noBytes; i++)
	{
		hash ^= bytes[i];
		hash *= 0x00000100000001B3ULL;
	}
	return hash;
}

//------------------------------------------------------------------------------
// One class on one filter / block pair: init with maxBlocks = 1, then 8 blocks
// of the same random input through process(), and a 64 bit FNV-1a hash over
// all the output bytes.
template<typename T>
void hashOneClass(const char *name, const tfloat64 *taps, int filterLen, int L,
				  const std::vector<tfloat64> &input, int noBlocks)
{
	T conv;
	if(!conv.init(taps, filterLen, L, 1))
	{
		ADD_FAILURE() << name << ": init failed";
		return;
	}

	const int inPerBlock = conv.inputBlockSize();
	uint64_t hash = 0xcbf29ce484222325ULL; // FNV-1a 64 bit offset basis
	std::vector<tfloat64> out(L);
	for(int b = 0; b < noBlocks; b++)
	{
		conv.process(&input[b * inPerBlock], &out[0]);
		hash = fnv1a64(hash, &out[0], (size_t)L * sizeof(tfloat64));
	}

	std::cout << "HASH " << name << " L=" << L << " "
			  << std::hex << std::setw(16) << std::setfill('0') << hash << std::dec
			  << std::endl;
}

} // namespace

//------------------------------------------------------------------------------

TEST(FIRConvolutionAddOverlapDoubleMode, outputHash)
{
	const int c_noBlocks = 8;
	const int c_seed = 4242;

	struct FilterBlockPair
	{
		engine::FIRFilterType type;
		int L;
	};
	const FilterBlockPair c_pairs[] = {
		{ engine::e_lpHalf_DSD1, 2048 },
		{ engine::e_lpQuarter_DSD4, 8192 },
		{ engine::e_lpQuarter_DSD32, 65536 },
	};

	for(int p = 0; p < 3; p++)
	{
		int filterLen = 0;
		tfloat64 *taps = engine::getFIRFilterFromDB(c_pairs[p].type, filterLen);
		ASSERT_TRUE(taps != NULL);
		ASSERT_TRUE(filterLen > 0);

		const int L = c_pairs[p].L;

		// The same input for every class: 8 blocks of c_seed random values in
		// [-1, 1]. Each class reads its own inputBlockSize() samples per block
		// (L for the plain classes, L / 2 for the octave upscale ones).
		std::mt19937 gen(c_seed);
		std::uniform_real_distribution<tfloat64> dist(-1.0, 1.0);
		std::vector<tfloat64> input((size_t)c_noBlocks * L);
		for(size_t i = 0; i < input.size(); i++)
		{
			input[i] = dist(gen);
		}

		hashOneClass<engine::FIRConvolutionAddOverlapFFTW>("FIRConvolutionAddOverlapFFTW", taps, filterLen, L, input, c_noBlocks);
		hashOneClass<engine::FIRConvolutionAddOverlapFFTWOctaveUpscale>("FIRConvolutionAddOverlapFFTWOctaveUpscale", taps, filterLen, L, input, c_noBlocks);
		hashOneClass<engine::FIRConvolutionAddOverlapSIMD>("FIRConvolutionAddOverlapSIMD", taps, filterLen, L, input, c_noBlocks);
		hashOneClass<engine::FIRConvolutionAddOverlapSIMDOctaveUpscale>("FIRConvolutionAddOverlapSIMDOctaveUpscale", taps, filterLen, L, input, c_noBlocks);

		delete [] taps;
	}
}

//------------------------------------------------------------------------------

TEST(FIRConvolutionAddOverlapDoubleMode, floatInputFFTW)
{
	// The double FFTW classes accept a float input through their float overload:
	// the same float-representable values fed as float and widened to double must
	// give bit identical output, because the float overload's only extra step is
	// the exact T(in[i]) conversion at the copy.
	const int c_M = 4097;
	const int c_L = 4096;
	const int c_blocks = 16;

	int lpCoeffSize;
	tfloat64 *lpCoeff = engine::getFIRFilterFromDB(engine::e_lowPassHalf_4097, lpCoeffSize);
	ASSERT_TRUE(lpCoeff != NULL);
	ASSERT_EQ(lpCoeffSize, c_M);

	std::mt19937 rng(24680);
	std::uniform_real_distribution<tfloat64> dist(-1.0, 1.0);

	// Plain class: an input block of L samples.
	{
		std::vector<tfloat32> inF((size_t)c_blocks * c_L);
		std::vector<tfloat64> inD((size_t)c_blocks * c_L);
		for(size_t i = 0; i < inF.size(); i++)
		{
			inF[i] = (tfloat32)dist(rng);
			inD[i] = inF[i];
		}

		engine::FIRConvolutionAddOverlapFFTW convD;
		ASSERT_TRUE(convD.init(lpCoeff, c_M, c_L));
		engine::FIRConvolutionAddOverlapFFTW convF;
		ASSERT_TRUE(convF.init(lpCoeff, c_M, c_L));

		std::vector<tfloat64> outD((size_t)c_blocks * c_L);
		std::vector<tfloat64> outF((size_t)c_blocks * c_L);
		for(int b = 0; b < c_blocks; b++)
		{
			convD.process(&inD[b * c_L], &outD[b * c_L]);
			convF.process(&inF[b * c_L], &outF[b * c_L]);
		}

		for(size_t i = 0; i < outD.size(); i++)
		{
			EXPECT_EQ(outD[i], outF[i]) << "sample " << i;
		}
	}

	// Octave upscale class: an input block of L / 2 samples, an output block of L.
	{
		std::vector<tfloat32> inF((size_t)c_blocks * (c_L / 2));
		std::vector<tfloat64> inD((size_t)c_blocks * (c_L / 2));
		for(size_t i = 0; i < inF.size(); i++)
		{
			inF[i] = (tfloat32)dist(rng);
			inD[i] = inF[i];
		}

		engine::FIRConvolutionAddOverlapFFTWOctaveUpscale convD;
		ASSERT_TRUE(convD.init(lpCoeff, c_M, c_L));
		engine::FIRConvolutionAddOverlapFFTWOctaveUpscale convF;
		ASSERT_TRUE(convF.init(lpCoeff, c_M, c_L));

		std::vector<tfloat64> outD((size_t)c_blocks * c_L);
		std::vector<tfloat64> outF((size_t)c_blocks * c_L);
		for(int b = 0; b < c_blocks; b++)
		{
			convD.process(&inD[b * (c_L / 2)], &outD[b * c_L]);
			convF.process(&inF[b * (c_L / 2)], &outF[b * c_L]);
		}

		for(size_t i = 0; i < outD.size(); i++)
		{
			EXPECT_EQ(outD[i], outF[i]) << "sample " << i;
		}
	}

	delete [] lpCoeff;
}

//------------------------------------------------------------------------------

TEST(FIRConvolutionAddOverlapDoubleMode, floatInputSIMD)
{
	// The double SIMD classes accept a float input through their float overload:
	// the same float-representable values fed as float and widened to double must
	// give bit identical output, because the float overload's only extra step is
	// the exact T(in[i]) conversion at the copy - the dispatched conversion kernel
	// gives exactly the C++ cast on every target. Run on every supported target;
	// the mock is restored to 0 (automatic) at the end.
	const int c_M = 4097;
	const int c_L = 4096;
	const int c_blocks = 16;

	int lpCoeffSize;
	tfloat64 *lpCoeff = engine::getFIRFilterFromDB(engine::e_lowPassHalf_4097, lpCoeffSize);
	ASSERT_TRUE(lpCoeff != NULL);
	ASSERT_EQ(lpCoeffSize, c_M);

	std::mt19937 rng(24680);
	std::uniform_real_distribution<tfloat64> dist(-1.0, 1.0);

	// The same values for every target, generated once.
	std::vector<tfloat32> inFPlain((size_t)c_blocks * c_L);
	std::vector<tfloat64> inDPlain((size_t)c_blocks * c_L);
	for(size_t i = 0; i < inFPlain.size(); i++)
	{
		inFPlain[i] = (tfloat32)dist(rng);
		inDPlain[i] = inFPlain[i];
	}

	std::vector<tfloat32> inFOct((size_t)c_blocks * (c_L / 2));
	std::vector<tfloat64> inDOct((size_t)c_blocks * (c_L / 2));
	for(size_t i = 0; i < inFOct.size(); i++)
	{
		inFOct[i] = (tfloat32)dist(rng);
		inDOct[i] = inFOct[i];
	}

	std::vector<int64_t> targets = engine::FIRConvolutionAddOverlapSIMD::simdSupportedTargets();
	for(int64_t target : targets)
	{
		engine::FIRConvolutionAddOverlapSIMD::simdSetTarget(target);

		// Plain class: an input block of L samples.
		{
			engine::FIRConvolutionAddOverlapSIMD convD;
			ASSERT_TRUE(convD.init(lpCoeff, c_M, c_L));
			engine::FIRConvolutionAddOverlapSIMD convF;
			ASSERT_TRUE(convF.init(lpCoeff, c_M, c_L));

			std::vector<tfloat64> outD((size_t)c_blocks * c_L);
			std::vector<tfloat64> outF((size_t)c_blocks * c_L);
			for(int b = 0; b < c_blocks; b++)
			{
				convD.process(&inDPlain[b * c_L], &outD[b * c_L]);
				convF.process(&inFPlain[b * c_L], &outF[b * c_L]);
			}

			for(size_t i = 0; i < outD.size(); i++)
			{
				EXPECT_EQ(outD[i], outF[i]) << "sample " << i;
			}
		}

		// Octave upscale class: an input block of L / 2 samples, an output block of L.
		{
			engine::FIRConvolutionAddOverlapSIMDOctaveUpscale convD;
			ASSERT_TRUE(convD.init(lpCoeff, c_M, c_L));
			engine::FIRConvolutionAddOverlapSIMDOctaveUpscale convF;
			ASSERT_TRUE(convF.init(lpCoeff, c_M, c_L));

			std::vector<tfloat64> outD((size_t)c_blocks * c_L);
			std::vector<tfloat64> outF((size_t)c_blocks * c_L);
			for(int b = 0; b < c_blocks; b++)
			{
				convD.process(&inDOct[b * (c_L / 2)], &outD[b * c_L]);
				convF.process(&inFOct[b * (c_L / 2)], &outF[b * c_L]);
			}

			for(size_t i = 0; i < outD.size(); i++)
			{
				EXPECT_EQ(outD[i], outF[i]) << "sample " << i;
			}
		}
	}

	engine::FIRConvolutionAddOverlapSIMD::simdSetTarget(0);

	delete [] lpCoeff;
}

//------------------------------------------------------------------------------
