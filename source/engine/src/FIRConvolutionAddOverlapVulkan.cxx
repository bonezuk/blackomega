//-------------------------------------------------------------------------------------------
// FIRConvolutionAddOverlapVulkan.cxx: FIR filtering by FFT overlap-add on the GPU, with VkFFT
// doing the transforms and our own shaders the rest, like FIRConvolutionAddOverlapCUDA.cu does
// with cuFFT.
//
// The calls return before the GPU has finished. A filter has c_noRuns command buffers, used in
// turn, each with the number of its last submit: see OmegaVulkanCommon.h. A filter reads the
// output of another in place. The barrier at the start of each command buffer makes it wait
// on the GPU for all that was submitted before.
//
// The filter spectrum H is computed on the CPU in double, times 1 / N, and cast to float. The
// gain (2 for the octave upscale, 1 for plain) is applied by firOverlapAdd.comp, so one filter
// does both modes.
//-------------------------------------------------------------------------------------------
#if defined(OMEGA_VULKAN)

#include "engine/inc/OmegaVulkanCommon.h"

// The only file that includes VkFFT. volk.h, included above, has to come first.
#define VKFFT_BACKEND 0
#include <vkFFT.h>

#include "engine/inc/FIRConvolutionAddOverlapFFTW.h"
#include "engine/inc/FIRConvolutionAddOverlapVulkan.h"

#include <cmath>
#include <complex>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <tuple>
#include <vector>

using namespace omega::engine;

//-------------------------------------------------------------------------------------------
// Must match Params in resource/vulkan/firCommon.glsl.
//-------------------------------------------------------------------------------------------

struct FIRVulkanParams
{
	int L;
	int M;
	int N;
	int noBlocks;
	int inLen;
	int padLen;
	float gain;
	int tailOffset;	// float base of the last block of the call before, in the y half it wrote
	float prevGain;	// the gain of the call that wrote that tail, which is raw
	int prevSplit;	// that call ran the split inverse, which writes the A and B halves
};

static_assert(sizeof(FIRVulkanParams) == 40, "FIRVulkanParams must match firCommon.glsl");

static const uint32_t c_firGroup = 256;	// local_size_x in firCommon.glsl
static const int c_noRuns = 3;
static const int c_noPlanSets = 8;
static const uint32_t c_noTimes = 6;	// the start of a run, and the end of each of its 5 parts
// The inverse of the complex octave path is run as one Q-point plan twice (the A and B halves of
// the product, see firOctaveMultiply.comp) from N = c_firSplitInverseN up, and as one N / 2 point
// in-place plan below it. The two appends of the split cost a dispatch more, which only the large
// transforms win back. The shader branches on the same number; keep the two in step.
static const int c_firSplitInverseN = 524288;

//-------------------------------------------------------------------------------------------
// The pipelines, made once and never released.
//-------------------------------------------------------------------------------------------

static OmegaVulkanPipeline g_firPack, g_firMultiply, g_firExpand, g_firOctave, g_firOverlap, g_firOverlapComplex;
static bool g_isFirVulkan = false;
static std::once_flag g_firVulkanOnce;

bool FIRConvAddOverlapVulkan_IsAvailable()
{
	std::call_once(g_firVulkanOnce, []()
	{
		const uint32_t size = sizeof(FIRVulkanParams);
		g_isFirVulkan = (omegaVulkan() != nullptr)
			&& omegaVulkanMakePipeline("firPackInput.comp", 2, size, 0, &g_firPack)
			&& omegaVulkanMakePipeline("firMultiply.comp", 2, size, 0, &g_firMultiply)
			&& omegaVulkanMakePipeline("firExpandAndMultiply.comp", 3, size, 0, &g_firExpand)
			&& omegaVulkanMakePipeline("firOctaveMultiply.comp", 3, size, 0, &g_firOctave)
			&& omegaVulkanMakePipeline("firOverlapAdd.comp", 3, size, 0, &g_firOverlap)
			&& omegaVulkanMakePipeline("firOverlapAddComplex.comp", 3, size, 0, &g_firOverlapComplex);
	});
	return g_isFirVulkan;
}

//-------------------------------------------------------------------------------------------
// One FFT. noIn = 0: real in "real", noBatch blocks of n floats; complex in "bins", noBatch blocks
// of n / 2 + 1. noIn > 0: complex, n points. Forward reads blocks of noIn values from "real" and
// takes the rest as zeros; inverse works in place in "bins". split: the inverse is one n-point
// plan run twice over each block's 2n-point region, the halves at offset 0 and n points into it.
// VkFFT keeps pointers into its configuration, so a plan must not move: always new.
// Without buffers only the shaders are made, to keep them.
//-------------------------------------------------------------------------------------------

struct FIRVulkanFFT
{
	VkFFTApplication app;
	uint64_t realSize, binsSize;
	VkBuffer real, bins;
	bool isInverse;
	bool isMade;
	int cacheN = 0;		// the key this plan is pooled under: n, noBatch, isInverse, noIn, split
	int cacheNoBatch = 0;
	int cacheNoIn = 0;
	bool cacheSplit = false;

	FIRVulkanFFT() : app(), isInverse(false), isMade(false) {}
	~FIRVulkanFFT()
	{
		if(isMade)
		{
			deleteVkFFT(&app);
		}
	}
};

static std::unique_ptr<FIRVulkanFFT> firVulkanMakeFFT(int n, int noBatch, bool isInverse, VkBuffer real, VkBuffer bins, int noIn = 0, bool isKept = true, bool split = false)
{
	OmegaVulkan *v = omegaVulkan();
	const QByteArray key = "fft " + QByteArray::number(n) + " " + QByteArray::number(noBatch) + ((isInverse) ? " inverse " : " forward ") + QByteArray::number(noIn) + ((split) ? QByteArray(" split") : QByteArray());
	QByteArray code = (isKept) ? omegaVulkanFindShader(key) : QByteArray();
	std::unique_ptr<FIRVulkanFFT> fft(new FIRVulkanFFT());
	const uint64_t noBins = (static_cast<uint64_t>(n) / 2) + 1;

	fft->real = real;
	fft->bins = bins;
	fft->realSize = static_cast<uint64_t>(n) * noBatch * sizeof(float);
	fft->binsSize = noBins * noBatch * 2 * sizeof(float);
	fft->isInverse = isInverse;
	fft->cacheN = n;
	fft->cacheNoBatch = noBatch;
	fft->cacheNoIn = noIn;
	fft->cacheSplit = split;

	VkFFTConfiguration c = {};
	c.FFTdim = 1;
	c.size[0] = static_cast<uint64_t>(n);
	c.numberBatches = static_cast<uint64_t>(noBatch);
	c.performR2C = 1;
	c.useLUT = 1;	// tables for sine and cosine: 7 dB better than the driver's functions
	c.makeForwardPlanOnly = (isInverse) ? 0 : 1;
	c.makeInversePlanOnly = (isInverse) ? 1 : 0;
	c.isInputFormatted = 1;
	c.inverseReturnToInputBuffer = 1;
	c.inputBufferNum = 1;
	c.inputBufferSize = &fft->realSize;
	c.inputBufferStride[0] = static_cast<uint64_t>(n);
	c.inputBufferStride[1] = static_cast<uint64_t>(n) * noBatch;
	c.bufferNum = 1;
	c.bufferSize = &fft->binsSize;
	c.bufferStride[0] = noBins;
	c.bufferStride[1] = noBins * noBatch;
	if(noIn)
	{
		// Complex: forward noIn values and zeros up to n, inverse in place.
		c.performR2C = 0;
		c.inverseReturnToInputBuffer = 0;
		c.isInputFormatted = (isInverse) ? 0 : 1;
		fft->realSize = static_cast<uint64_t>(noIn) * noBatch * 2 * sizeof(float);
		fft->binsSize = static_cast<uint64_t>(n) * noBatch * 2 * sizeof(float);
		c.inputBufferStride[0] = static_cast<uint64_t>(noIn);
		c.inputBufferStride[1] = static_cast<uint64_t>(noIn) * noBatch;
		c.bufferStride[0] = static_cast<uint64_t>(n);
		c.bufferStride[1] = static_cast<uint64_t>(n) * noBatch;
		if(!isInverse && noIn < n)
		{
			c.performZeropadding[0] = 1;
			c.fft_zeropad_left[0] = static_cast<uint64_t>(noIn);
			c.fft_zeropad_right[0] = static_cast<uint64_t>(n);
		}
	}
	if(split)
	{
		// Split inverse, run twice over each block's 2n complex points: firOctaveMultiply.comp
		// writes the A and B halves of the product there, and the two appends read them at the
		// offsets 0 and n complex points. VkFFT reads the offset from the launch parameters at
		// every append and pushes it into the kernels, so nothing is compiled per offset.
		fft->binsSize = 2 * static_cast<uint64_t>(n) * noBatch * 2 * sizeof(float);
		c.bufferStride[0] = 2 * static_cast<uint64_t>(n);
		c.bufferStride[1] = 2 * static_cast<uint64_t>(n) * noBatch;
		c.specifyOffsetsAtLaunch = 1;
	}
	if(real != VK_NULL_HANDLE)
	{
		c.inputBuffer = &fft->real;
		c.buffer = &fft->bins;
	}
	c.physicalDevice = &v->physicalDevice;
	c.device = &v->device;
	c.queue = &v->queue;
	c.commandPool = &v->fftPool;
	c.fence = &v->fftFence;
	c.pipelineCache = &v->pipelineCache;
	c.isCompilerInitialized = 1;
	if(code.isEmpty())
	{
		omegaVulkanInitGLSLang();
		c.saveApplicationToString = 1;
	}
	else
	{
		c.loadApplicationFromString = 1;
		c.loadApplicationString = code.data();
	}

	VkFFTResult res;
	{
		// VkFFT submits its tables to the queue and waits for them.
		std::lock_guard<std::mutex> lock(v->queueMutex);
		res = initializeVkFFT(&fft->app, c);
	}
	if(res != VKFFT_SUCCESS)
	{
		// VkFFT has already released what it had.
		if(!code.isEmpty())
		{
			return firVulkanMakeFFT(n, noBatch, isInverse, real, bins, noIn, false, split);	// compile it again
		}
		fprintf(stderr, "FIRConvAddOverlapVulkan: FFT N=%d batch=%d failed (%s)\n", n, noBatch, getVkFFTErrorString(res));
		return nullptr;
	}
	fft->isMade = true;
	if(code.isEmpty())
	{
		omegaVulkanKeepShader(key, QByteArray(static_cast<const char *>(fft->app.saveApplicationString),
			static_cast<qsizetype>(fft->app.applicationStringSize)));
	}
	return fft;
}

//-------------------------------------------------------------------------------------------
// A pool of finished plans, ready to be pointed at fresh buffers. Making a plan is expensive:
// VkFFT uploads its tables and compiles its pipelines, and it does that with submits of its own.
// A run of filters made and freed one after another would pay that again and again, and the
// driver keeps grow while it does. A plan kept here is instead rebound to buffers of the same
// size: VkFFT reads the input and output VkBuffer handles from the configuration again when it
// next appends, so pointing the plan at new buffers and asking it to refresh the descriptor
// sets is all that is needed. That is what keeps such a run from asking the driver for the same
// tables and pipelines over and over.
//-------------------------------------------------------------------------------------------

static std::mutex g_fftPoolMutex;
// Kept to the end on purpose, like the device and every other Vulkan resource: the pool would be
// destroyed after the Vulkan loader has been torn down, and letting a plan go then would call into
// it. What is left is few and the process is going away, so the system takes it back. Plans given
// up while running, when the pool is full, are destroyed as usual, while the device is alive.
using FIRVulkanFFTPool = std::map<std::tuple<int, int, bool, int, bool>, std::vector<std::unique_ptr<FIRVulkanFFT>>>;
static FIRVulkanFFTPool &g_fftPool = *new FIRVulkanFFTPool();
static const size_t c_fftPoolPerKey = 4;

// Point a pooled plan at new buffers and ask VkFFT to write them into the descriptor sets at the
// next append. The request is the same one VkFFT makes for itself when a plan is made or when the
// launch buffers change (vkFFT_InitializeApp.h): the flag lives in the plan and the append that
// follows clears it again. The plan only ever reads the handles through the configuration, which
// points at real and bins, so the old handles are never touched.
static void firVulkanRebindFFT(FIRVulkanFFT *fft, VkBuffer real, VkBuffer bins)
{
	fft->real = real;
	fft->bins = bins;
	VkFFTApplication &app = fft->app;
	// A run of the filter that held this plan last may have left the configuration's input
	// pointing at one of that filter's launch buffers, in its plan set, which is gone now:
	// VkFFTAppend re-points app.configuration.inputBuffer at launchParams->inputBuffer and
	// keeps it. Point it back at this plan's own handles, so the rebind above is the one the
	// next append reads through.
	app.configuration.inputBuffer = &fft->real;
	app.configuration.buffer = &fft->bins;
	if(!app.configuration.makeInversePlanOnly && app.localFFTPlan != nullptr)
	{
		for(pfUINT i = 0; i < app.configuration.FFTdim; i++)
		{
			for(pfUINT j = 0; j < app.localFFTPlan->numAxisUploads[i]; j++)
			{
				app.localFFTPlan->axes[i][j].specializationConstants.performBufferSetUpdate = 1;
			}
			if(app.useBluesteinFFT[i] && (app.localFFTPlan->numAxisUploads[i] > 1))
			{
				for(pfUINT j = 1; j < app.localFFTPlan->numAxisUploads[i]; j++)
				{
					app.localFFTPlan->inverseBluesteinAxes[i][j].specializationConstants.performBufferSetUpdate = 1;
				}
			}
		}
		if(app.localFFTPlan->bigSequenceEvenR2C)
		{
			app.localFFTPlan->R2Cdecomposition.specializationConstants.performBufferSetUpdate = 1;
		}
	}
	if(!app.configuration.makeForwardPlanOnly && app.localFFTPlan_inverse != nullptr)
	{
		for(pfUINT i = 0; i < app.configuration.FFTdim; i++)
		{
			for(pfUINT j = 0; j < app.localFFTPlan_inverse->numAxisUploads[i]; j++)
			{
				app.localFFTPlan_inverse->axes[i][j].specializationConstants.performBufferSetUpdate = 1;
			}
			if(app.useBluesteinFFT[i] && (app.localFFTPlan_inverse->numAxisUploads[i] > 1))
			{
				for(pfUINT j = 1; j < app.localFFTPlan_inverse->numAxisUploads[i]; j++)
				{
					app.localFFTPlan_inverse->inverseBluesteinAxes[i][j].specializationConstants.performBufferSetUpdate = 1;
				}
			}
		}
		if(app.localFFTPlan_inverse->bigSequenceEvenR2C)
		{
			app.localFFTPlan_inverse->R2Cdecomposition.specializationConstants.performBufferSetUpdate = 1;
		}
	}
}

static std::unique_ptr<FIRVulkanFFT> firVulkanTakeFFT(int n, int noBatch, bool isInverse, VkBuffer real, VkBuffer bins, int noIn = 0, bool split = false)
{
	{
		std::lock_guard<std::mutex> lock(g_fftPoolMutex);
		std::vector<std::unique_ptr<FIRVulkanFFT>> &pool = g_fftPool[std::make_tuple(n, noBatch, isInverse, noIn, split)];
		if(!pool.empty())
		{
			std::unique_ptr<FIRVulkanFFT> fft = std::move(pool.back());
			pool.pop_back();
			firVulkanRebindFFT(fft.get(), real, bins);
			return fft;
		}
	}
	return firVulkanMakeFFT(n, noBatch, isInverse, real, bins, noIn, true, split);
}

static void firVulkanGiveFFT(std::unique_ptr<FIRVulkanFFT> fft)
{
	if(fft == nullptr || !fft->isMade)
	{
		return;	// nothing to keep, the unique_ptr destroys it
	}
	std::lock_guard<std::mutex> lock(g_fftPoolMutex);
	std::vector<std::unique_ptr<FIRVulkanFFT>> &pool = g_fftPool[std::make_tuple(fft->cacheN, fft->cacheNoBatch, fft->isInverse, fft->cacheNoIn, fft->cacheSplit)];
	if(pool.size() < c_fftPoolPerKey)
	{
		pool.push_back(std::move(fft));
	}
}

//-------------------------------------------------------------------------------------------

bool omega::engine::omegaVulkanRemakeFFT(const QByteArray& key)
{
	const QList<QByteArray> part = key.split(' ');
	if((part.size() != 5 && part.size() != 6) || omegaVulkan() == nullptr)
	{
		return false;
	}
	const int n = part.at(1).toInt();
	const int noBatch = part.at(2).toInt();
	const bool split = (part.size() == 6) && (part.at(5) == "split");
	return n >= 4 && noBatch >= 1 && firVulkanMakeFFT(n, noBatch, part.at(3) == "inverse", VK_NULL_HANDLE, VK_NULL_HANDLE, part.at(4).toInt(), true, split) != nullptr;
}

//-------------------------------------------------------------------------------------------
// One filter
//-------------------------------------------------------------------------------------------

struct s_FIRConvVulkanBuffer
{
	VkBuffer output;
	size_t noOutSamples;
	uint64_t number;	// of the submit that makes the samples
	FIRConvAddOverlapVulkan_Data *owner;
};

struct FIRVulkanPlanSet
{
	int noBatch = 0;
	// One plan per half of the y pair: a plan keeps the VkBuffers it was made with for ever, so
	// the two halves of the pair each have their own, and no handle is ever changed at run time.
	std::unique_ptr<FIRVulkanFFT> r2c[2], r2cHalf[2], c2r[2];	// real
	std::unique_ptr<FIRVulkanFFT> forward;	// complex, reads the source, which does move
	std::unique_ptr<FIRVulkanFFT> inverse[2];	// complex, works in place in the y half
	bool inverseSplit = false;	// the complex inverse is the Q-point plan run twice, see c_firSplitInverseN
	VkBuffer source = VK_NULL_HANDLE;	// that forward reads
	VkBuffer sources[2] = {};
	int sourceIdx = 0;
};

struct FIRVulkanFilter
{
	OmegaVulkanBuffer H;	// N + 2 floats
	OmegaVulkanBuffer G;	// N + N / 4 + 2 floats, see firOctaveMultiply.comp
	OmegaVulkanBuffer in;	// maxBatch * L floats, upload: host input
	OmegaVulkanBuffer out;	// maxBatch * L floats
	OmegaVulkanBuffer copy;	// maxBatch * L floats, readback: made by the first CopyToHost
	OmegaVulkanBuffer packed[2];	// maxBatch * N floats each, the y pair: with real transforms, the
					// padded input, then the inverse transforms; with complex
					// transforms, the product, then its inverse in place. The two
					// are used in turn, so the inverse output of the call before is
					// still there for the overlap-add of this one to read its tail.
	OmegaVulkanBuffer Xh;	// maxBatch * (N / 2 + 2) floats: octave upscale, its spectrum
	OmegaVulkanBuffer X;	// maxBatch * (N + 2) floats: with real transforms, the spectrum;
				// made on the first use of the real path, the complex ones never need it
	int packedIdx = 0;	// the half of the y pair this call writes, flipped after each one
	int prevNoBlocks = 0;	// blocks of the call before, 0 before the first: its tail is at
				// (prevNoBlocks - 1) * N, or nowhere, the buffer then zeroed
	float prevGain = 1.0f;	// the gain of the call before, its tail being raw
	bool prevSplit = false;	// whether the call before ran the split inverse
	FIRVulkanPlanSet plans[c_noPlanSets];
	int noPlanSets = 0;
	VkCommandPool pool = VK_NULL_HANDLE;
	VkCommandBuffer commands[c_noRuns] = {};
	uint64_t numbers[c_noRuns] = {};
	int runIdx = 0;
	uint64_t lastNumber = 0;
	s_FIRConvVulkanBuffer handle = {};
	VkQueryPool times = VK_NULL_HANDLE;	// c_noTimes timestamps of the last run, only for measuring
};

//-------------------------------------------------------------------------------------------
// Can the octave upscale use the complex transforms of firOctaveMultiply.comp? Only if N is a power
// of 2, as in all chains of the player: for N = 3 * 2^n VkFFT gave wrong blocks now and then (MoltenVK).

static bool firVulkanIsComplex(const FIRConvAddOverlapVulkan_Data *data, bool isOctave)
{
	return isOctave && !(data->L & 3) && !(data->N & (data->N - 1));
}

//-------------------------------------------------------------------------------------------
// The next command buffer of the filter, begun, or NULL. Waits if the GPU is still at it.

static VkCommandBuffer firVulkanBegin(FIRVulkanFilter *filter)
{
	VkCommandBuffer commands = filter->commands[filter->runIdx];
	if(!omegaVulkanWait(filter->numbers[filter->runIdx]))
	{
		return VK_NULL_HANDLE;
	}
	VkCommandBufferBeginInfo bi{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
	bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
	if(vkBeginCommandBuffer(commands, &bi) != VK_SUCCESS)
	{
		return VK_NULL_HANDLE;
	}
	omegaVulkanBarrier(commands);
	return commands;
}

//-------------------------------------------------------------------------------------------

static uint64_t firVulkanSubmit(FIRVulkanFilter *filter, VkCommandBuffer commands)
{
	if(vkEndCommandBuffer(commands) != VK_SUCCESS)
	{
		return 0;
	}
	const uint64_t number = omegaVulkanSubmit(commands);
	if(number)
	{
		filter->numbers[filter->runIdx] = number;
		filter->runIdx = (filter->runIdx + 1) % c_noRuns;
		filter->lastNumber = number;
	}
	return number;
}

//-------------------------------------------------------------------------------------------
// The FFTs of one batch size, made on first use. Like the cuFFT plan sets: at most 8, and when
// full the newest is given up, after the GPU has finished with it.

// X, the spectrum of the real transforms, is made on the first use of the real path: the complex
// transforms, which is all the player runs, never touch it, and a filter of the player then does
// not carry it. BytesPerBlock does not count it.
static bool firVulkanEnsureX(FIRVulkanFilter *filter, FIRConvAddOverlapVulkan_Data *data)
{
	if(filter->X.buffer != VK_NULL_HANDLE)
	{
		return true;
	}
	return omegaVulkanAllocate(static_cast<size_t>(data->maxBatch) * (data->N + 2) * sizeof(float), e_vulkanDevice, &filter->X);
}

static FIRVulkanPlanSet *firVulkanPlanSet(FIRConvAddOverlapVulkan_Data *data, int noBatch, bool isOctave, VkBuffer source)
{
	FIRVulkanFilter *filter = static_cast<FIRVulkanFilter *>(data->impl);
	FIRVulkanPlanSet *set = nullptr;
	for(int i = 0; i < filter->noPlanSets; i++)
	{
		if(filter->plans[i].noBatch == noBatch)
		{
			set = &filter->plans[i];
		}
	}
	if(set == nullptr)
	{
		if(filter->noPlanSets == c_noPlanSets)
		{
			omegaVulkanWait(filter->lastNumber);
			filter->noPlanSets--;
		}
		set = &filter->plans[filter->noPlanSets];
		*set = FIRVulkanPlanSet();
		set->noBatch = noBatch;
		filter->noPlanSets++;
	}
	if(firVulkanIsComplex(data, isOctave))
	{
		if(!set->forward)
		{
			set->forward = firVulkanTakeFFT(data->N / 4, noBatch, false, source, filter->Xh.buffer, data->L / 4);
			set->source = source;
		}
		if(!set->inverse[0] || !set->inverse[1])
		{
			// One plan per half of the y pair, made once and never rebound: the inverse works in
			// place in the half of the pair this call writes.
			const bool split = (data->N >= c_firSplitInverseN);
			const int n = (split) ? (data->N / 4) : (data->N / 2);
			for(int h = 0; h < 2; h++)
			{
				if(!set->inverse[h])
				{
					// Split: one Q-point plan, run twice over each block's N / 2 points, the A and
					// B halves that firOctaveMultiply.comp writes, see its comment. Below the
					// threshold: one N / 2 point in-place plan over the product in the natural
					// order, run once.
					set->inverse[h] = firVulkanTakeFFT(n, noBatch, true, filter->packed[h].buffer, filter->packed[h].buffer, data->N / 2, split);
				}
			}
			set->inverseSplit = split;
		}
		return (set->forward && set->inverse[0] && set->inverse[1]) ? set : nullptr;
	}
	// The real path's plans bind X: make it here, on the first use of the real path.
	if(!firVulkanEnsureX(filter, data))
	{
		return nullptr;
	}
	for(int h = 0; h < 2; h++)
	{
		if(!set->c2r[h])
		{
			set->c2r[h] = firVulkanTakeFFT(data->N, noBatch, true, filter->packed[h].buffer, filter->X.buffer);
		}
		if(isOctave)
		{
			if(!set->r2cHalf[h])
			{
				set->r2cHalf[h] = firVulkanTakeFFT(data->N / 2, noBatch, false, filter->packed[h].buffer, filter->Xh.buffer);
			}
		}
		else if(!set->r2c[h])
		{
			set->r2c[h] = firVulkanTakeFFT(data->N, noBatch, false, filter->packed[h].buffer, filter->X.buffer);
		}
	}
	return (set->c2r[0] && set->c2r[1]
		&& ((isOctave) ? (set->r2cHalf[0] && set->r2cHalf[1]) : (set->r2c[0] && set->r2c[1]))) ? set : nullptr;
}

//-------------------------------------------------------------------------------------------

static void firVulkanKernel(VkCommandBuffer commands, const OmegaVulkanPipeline& pipeline, const std::vector<VkBuffer>& buffers,
	const FIRVulkanParams& p, int width, int height)
{
	omegaVulkanBind(commands, pipeline, buffers.data(), static_cast<int>(buffers.size()), &p, sizeof(p));
	vkCmdDispatch(commands, (static_cast<uint32_t>(width) + c_firGroup - 1) / c_firGroup, static_cast<uint32_t>(height), 1);
	omegaVulkanBarrier(commands);
}

//-------------------------------------------------------------------------------------------
// The time on the GPU, once all that was recorded before it is done.

static void firVulkanTime(FIRVulkanFilter *filter, VkCommandBuffer commands, uint32_t idx)
{
	if(filter->times != VK_NULL_HANDLE)
	{
		if(!idx)
		{
			vkCmdResetQueryPool(commands, filter->times, 0, c_noTimes);
		}
		vkCmdWriteTimestamp(commands, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, filter->times, idx);
	}
}

//-------------------------------------------------------------------------------------------
// The batch: pack, forward transform, multiply by the filter, inverse transform, overlap-add. The
// octave upscale with N = 2^n uses complex transforms of N / 4 points, forward once, and needs no
// packing: VkFFT reads the input and adds the zeros. Its inverse is one N / 2 point in-place plan
// below N = c_firSplitInverseN and one Q-point plan run twice over the split product above it, see
// firOctaveMultiply.comp. The inverse transforms write one half of the y pair, packed, and the
// overlap-add reads it together with the other half, which still holds the inverse output of the
// call before: its tail is that, no copy of it is made. Exactly one of hostIn and deviceIn is given.

static const FIRConvVulkanBuffer *firVulkanRun(const float *hostIn, const FIRConvVulkanBuffer *deviceIn,
	int noBlocks, bool isOctave, FIRConvAddOverlapVulkan_Data *data)
{
	if(data == NULL)
	{
		return NULL;
	}
	FIRVulkanFilter *filter = static_cast<FIRVulkanFilter *>(data->impl);
	if((hostIn == NULL) == (deviceIn == NULL))
	{
		fprintf(stderr, "FIRConvAddOverlapVulkan: input must be host or device, not both or neither\n");
		return NULL;
	}
	if(noBlocks < 1 || noBlocks > data->maxBatch)
	{
		fprintf(stderr, "FIRConvAddOverlapVulkan: noBlocks %d outside 1..%d\n", noBlocks, data->maxBatch);
		return NULL;
	}

	FIRVulkanParams p;
	p.L = data->L;
	p.M = data->M;
	p.N = data->N;
	p.noBlocks = noBlocks;
	p.inLen = (isOctave) ? (data->L >> 1) : data->L;
	p.padLen = (isOctave) ? (data->N >> 1) : data->N;
	p.gain = (isOctave) ? 2.0f : 1.0f;
	p.tailOffset = (filter->prevNoBlocks > 0) ? ((filter->prevNoBlocks - 1) * data->N) : 0;
	p.prevGain = filter->prevGain;
	p.prevSplit = (filter->prevSplit) ? 1 : 0;
	const size_t noInSamples = static_cast<size_t>(noBlocks) * p.inLen;

	if(deviceIn != NULL && (deviceIn->owner == data || deviceIn->noOutSamples < noInSamples))
	{
		fprintf(stderr, "FIRConvAddOverlapVulkan: the input is the filter's own output, or shorter than %d samples\n", static_cast<int>(noInSamples));
		return NULL;
	}
	FIRVulkanPlanSet *plans = firVulkanPlanSet(data, noBlocks, isOctave, (hostIn != NULL) ? filter->in.buffer : deviceIn->output);
	if(plans == nullptr)
	{
		return NULL;
	}
	if(hostIn != NULL)
	{
		// The GPU may still be reading the input of the run before.
		if(!omegaVulkanWait(filter->lastNumber))
		{
			return NULL;
		}
		memcpy(filter->in.host, hostIn, noInSamples * sizeof(float));
	}

	VkCommandBuffer commands = firVulkanBegin(filter);
	if(commands == VK_NULL_HANDLE)
	{
		return NULL;
	}
	VkFFTLaunchParams launch = {};
	launch.commandBuffer = &commands;

	const VkBuffer source = (hostIn != NULL) ? filter->in.buffer : deviceIn->output;
	const bool isComplex = firVulkanIsComplex(data, isOctave);
	const int h = filter->packedIdx;
	const VkBuffer y = filter->packed[h].buffer;
	const VkBuffer tailIn = filter->packed[h ^ 1].buffer;
	firVulkanTime(filter, commands, 0);
	if(!isComplex)
	{
		firVulkanKernel(commands, g_firPack, { source, filter->packed[h].buffer }, p, p.padLen, noBlocks);
	}
	else if(plans->source != source)
	{
		// VkFFT writes the new buffer in its descriptors, so the GPU must have finished with them.
		omegaVulkanWait(filter->lastNumber);
		plans->source = source;
		// It sees a change by the address of the handle, not by its value.
		plans->sourceIdx ^= 1;
		plans->sources[plans->sourceIdx] = source;
		launch.inputBuffer = &plans->sources[plans->sourceIdx];
	}
	firVulkanTime(filter, commands, 1);
	VkFFTResult res = VkFFTAppend((isComplex) ? &plans->forward->app
		: ((isOctave) ? &plans->r2cHalf[h]->app : &plans->r2c[h]->app), -1, &launch);
	launch.inputBuffer = nullptr;
	omegaVulkanBarrier(commands);
	firVulkanTime(filter, commands, 2);
	if(isComplex)
	{
		firVulkanKernel(commands, g_firOctave, { filter->Xh.buffer, filter->G.buffer, filter->packed[h].buffer }, p, (data->N / 8) + 1, noBlocks);
	}
	else if(isOctave)
	{
		firVulkanKernel(commands, g_firExpand, { filter->Xh.buffer, filter->H.buffer, filter->X.buffer }, p, data->Nout, noBlocks);
	}
	else
	{
		firVulkanKernel(commands, g_firMultiply, { filter->H.buffer, filter->X.buffer }, p, data->Nout, noBlocks);
	}
	firVulkanTime(filter, commands, 3);
	if(res == VKFFT_SUCCESS)
	{
		if(isComplex)
		{
			res = VkFFTAppend(&plans->inverse[h]->app, 1, &launch);
			if(res == VKFFT_SUCCESS && plans->inverseSplit)
			{
				// Split inverse: the same plan twice, the A halves at offset 0 and the B halves one
				// Q complex point into each block's region.
				launch.bufferOffset = static_cast<uint32_t>(data->N) * 2;
				res = VkFFTAppend(&plans->inverse[h]->app, 1, &launch);
				launch.bufferOffset = 0;
			}
		}
		else
		{
			res = VkFFTAppend(&plans->c2r[h]->app, 1, &launch);
		}
	}
	omegaVulkanBarrier(commands);
	firVulkanTime(filter, commands, 4);
	const OmegaVulkanPipeline& overlap = (isComplex && plans->inverseSplit) ? g_firOverlapComplex : g_firOverlap;
	firVulkanKernel(commands, overlap, { y, tailIn, filter->out.buffer }, p, data->L, noBlocks);
	firVulkanTime(filter, commands, 5);

	if(res != VKFFT_SUCCESS)
	{
		fprintf(stderr, "FIRConvAddOverlapVulkan: FFT N=%d batch=%d failed (%s)\n", data->N, noBlocks, getVkFFTErrorString(res));
		vkEndCommandBuffer(commands);
		return NULL;
	}
	const uint64_t number = firVulkanSubmit(filter, commands);
	if(!number)
	{
		return NULL;
	}
	// The y pair turns for the next call, which reads this one's inverse output as its tail.
	filter->packedIdx = h ^ 1;
	filter->prevNoBlocks = noBlocks;
	filter->prevGain = p.gain;
	filter->prevSplit = (isComplex && plans->inverseSplit);
	filter->handle.output = filter->out.buffer;
	filter->handle.noOutSamples = static_cast<size_t>(noBlocks) * data->L;
	filter->handle.number = number;
	filter->handle.owner = data;
	if(deviceIn != NULL)
	{
		// The filter that made the input must not be freed before this run has read it.
		static_cast<FIRVulkanFilter *>(deviceIn->owner->impl)->lastNumber = number;
	}
	return &filter->handle;
}

//-------------------------------------------------------------------------------------------

bool FIRConvAddOverlapVulkan_GPUTimes(FIRConvAddOverlapVulkan_Data *data, double *ms)
{
	OmegaVulkan *v = omegaVulkan();
	FIRVulkanFilter *filter = (data != NULL) ? static_cast<FIRVulkanFilter *>(data->impl) : NULL;
	if(filter == NULL)
	{
		return false;
	}
	if(filter->times == VK_NULL_HANDLE)
	{
		VkQueryPoolCreateInfo qi{ VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO };
		qi.queryType = VK_QUERY_TYPE_TIMESTAMP;
		qi.queryCount = c_noTimes;
		vkCreateQueryPool(v->device, &qi, nullptr, &filter->times);
		return false;
	}
	uint64_t t[c_noTimes] = {};
	if(!omegaVulkanWait(filter->lastNumber) || vkGetQueryPoolResults(v->device, filter->times, 0, c_noTimes, sizeof(t), t,
		sizeof(uint64_t), VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT) != VK_SUCCESS)
	{
		return false;
	}
	for(uint32_t i = 0; i + 1 < c_noTimes; i++)
	{
		ms[i] = static_cast<double>(t[i + 1] - t[i]) * v->properties.limits.timestampPeriod * 1.0e-6;
	}
	return true;
}

//-------------------------------------------------------------------------------------------

void FIRConvAddOverlapVulkan_Free(FIRConvAddOverlapVulkan_Data *data)
{
	if(data == NULL)
	{
		return;
	}
	FIRVulkanFilter *filter = static_cast<FIRVulkanFilter *>(data->impl);
	if(filter != NULL)
	{
		omegaVulkanWait(filter->lastNumber);
		for(auto& set : filter->plans)
		{
			for(int i = 0; i < 2; i++)
			{
				firVulkanGiveFFT(std::move(set.r2c[i]));
				firVulkanGiveFFT(std::move(set.r2cHalf[i]));
				firVulkanGiveFFT(std::move(set.c2r[i]));
				firVulkanGiveFFT(std::move(set.inverse[i]));
			}
			firVulkanGiveFFT(std::move(set.forward));
			set = FIRVulkanPlanSet();
		}
		for(OmegaVulkanBuffer *b : { &filter->H, &filter->G, &filter->in, &filter->out, &filter->copy,
			&filter->packed[0], &filter->packed[1], &filter->Xh, &filter->X })
		{
			omegaVulkanFree(b);
		}
		if(filter->pool != VK_NULL_HANDLE)
		{
			vkDestroyCommandPool(omegaVulkan()->device, filter->pool, nullptr);
		}
		if(filter->times != VK_NULL_HANDLE)
		{
			vkDestroyQueryPool(omegaVulkan()->device, filter->times, nullptr);
		}
		delete filter;
	}
	delete data;
}

//-------------------------------------------------------------------------------------------
// The set-up of the GPU's side of a filter: buffers, commands, the filter's spectrum.

static bool firVulkanSetUp(const double *firCoeff, FIRConvAddOverlapVulkan_Data *data)
{
	OmegaVulkan *v = omegaVulkan();
	FIRVulkanFilter *filter = static_cast<FIRVulkanFilter *>(data->impl);
	const size_t size = sizeof(float);
	const size_t noBatch = static_cast<size_t>(data->maxBatch);
	const size_t L = static_cast<size_t>(data->L);
	const size_t N = static_cast<size_t>(data->N);
	const size_t noG = N + (N / 4) + 2;

	std::vector<double> spectrum(N + 2);
	if(!firFilterSpectrumFFTW(firCoeff, data->M, data->N, spectrum.data()))
	{
		return false;
	}
	OmegaVulkanBuffer upload;
	VkCommandPoolCreateInfo ci{ VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
	ci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
	ci.queueFamilyIndex = v->family;
	VkCommandBufferAllocateInfo ai{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
	ai.commandBufferCount = c_noRuns;
	ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
	bool res = omegaVulkanAllocate((N + 2) * size, e_vulkanDevice, &filter->H)
		&& omegaVulkanAllocate(noG * size, e_vulkanDevice, &filter->G)
		&& omegaVulkanAllocate(noBatch * L * size, e_vulkanUpload, &filter->in)
		&& omegaVulkanAllocate(noBatch * L * size, e_vulkanDevice, &filter->out)
		&& omegaVulkanAllocate(noBatch * N * size, e_vulkanDevice, &filter->packed[0])
		&& omegaVulkanAllocate(noBatch * N * size, e_vulkanDevice, &filter->packed[1])
		&& omegaVulkanAllocate(noBatch * ((N / 2) + 2) * size, e_vulkanDevice, &filter->Xh)
		&& omegaVulkanAllocate((N + 2 + noG) * size, e_vulkanUpload, &upload)
		&& vkCreateCommandPool(v->device, &ci, nullptr, &filter->pool) == VK_SUCCESS;
	if(res)
	{
		ai.commandPool = filter->pool;
		res = (vkAllocateCommandBuffers(v->device, &ai, filter->commands) == VK_SUCCESS);
	}
	if(res)
	{
		float *h = static_cast<float *>(upload.host);
		for(size_t i = 0; i < N + 2; i++)
		{
			h[i] = static_cast<float>(spectrum[i] / static_cast<double>(N));
		}
		// H[k] = He[k] + W^k Ho[k] and H[k + N / 2] = He[k] - W^k Ho[k], W = exp(-2 pi i / N).
		typedef std::complex<double> Complex;
		const Complex *H = reinterpret_cast<const Complex *>(spectrum.data());
		float *g = h + N + 2;
		const double c_pi = 3.14159265358979323846;
		for(size_t k = 0; k < N / 2; k++)
		{
			const Complex other = std::conj(H[(N / 2) - k]);
			const Complex G = (H[k] + other + (Complex(0.0, 1.0) * std::polar(1.0, (2.0 * c_pi * static_cast<double>(k)) / static_cast<double>(N)) * (H[k] - other)))
				/ static_cast<double>(N);
			g[2 * k] = static_cast<float>(G.real());
			g[(2 * k) + 1] = static_cast<float>(G.imag());
		}
		for(size_t k = 0; k <= N / 8; k++)
		{
			const double a = (4.0 * c_pi * static_cast<double>(k)) / static_cast<double>(N);
			g[N + (2 * k)] = static_cast<float>(std::cos(a));
			g[N + (2 * k) + 1] = static_cast<float>(-std::sin(a));
		}
		VkCommandBuffer commands = firVulkanBegin(filter);
		res = (commands != VK_NULL_HANDLE);
		if(res)
		{
			const VkBufferCopy copy{ 0, 0, (N + 2) * size };
			const VkBufferCopy copyG{ (N + 2) * size, 0, noG * size };
			vkCmdCopyBuffer(commands, upload.buffer, filter->H.buffer, 1, &copy);
			vkCmdCopyBuffer(commands, upload.buffer, filter->G.buffer, 1, &copyG);
			// Both halves of the y pair start zeroed: the first call reads its tail from the one
			// it does not write, and there is no call before to have written it.
			vkCmdFillBuffer(commands, filter->packed[0].buffer, 0, VK_WHOLE_SIZE, 0);
			vkCmdFillBuffer(commands, filter->packed[1].buffer, 0, VK_WHOLE_SIZE, 0);
			const uint64_t number = firVulkanSubmit(filter, commands);
			res = (number != 0) && omegaVulkanWait(number);
		}
	}
	omegaVulkanFree(&upload);
	return res;
}

//-------------------------------------------------------------------------------------------

FIRConvAddOverlapVulkan_Data *FIRConvAddOverlapVulkan_InitBatch(const double *firCoeff, int firSize, int outputSize, int maxBatch)
{
	if(firCoeff == NULL || firSize < 2 || outputSize < 2 || (outputSize & 1) || maxBatch < 1 || firSize > outputSize + 1)
	{
		fprintf(stderr, "FIRConvAddOverlapVulkan: cannot do firSize=%d outputSize=%d maxBatch=%d\n", firSize, outputSize, maxBatch);
		return NULL;
	}
	// A size of f * 2^n, with f = 1, 3, 5 or 15 and n >= 3, like the Metal version.
	const int N = outputSize + firSize - 1;
	int f = N;
	while(f > 0 && !(f & 1))
	{
		f >>= 1;
	}
	if((N & 7) || (f != 1 && f != 3 && f != 5 && f != 15))
	{
		fprintf(stderr, "FIRConvAddOverlapVulkan: no transform of N = L + M - 1 = %d\n", N);
		return NULL;
	}
	if(!FIRConvAddOverlapVulkan_IsAvailable())
	{
		return NULL;
	}

	FIRConvAddOverlapVulkan_Data *data = new FIRConvAddOverlapVulkan_Data();
	data->impl = new FIRVulkanFilter();
	data->M = firSize;
	data->L = outputSize;
	data->N = N;
	data->Nout = (N / 2) + 1;
	data->maxBatch = maxBatch;

	// Make the FFTs of the octave upscale now, not on the audio path.
	if(!firVulkanSetUp(firCoeff, data) || firVulkanPlanSet(data, maxBatch, true, static_cast<FIRVulkanFilter *>(data->impl)->in.buffer) == nullptr)
	{
		fprintf(stderr, "FIRConvAddOverlapVulkan: set-up failed N=%d batch=%d\n", N, maxBatch);
		FIRConvAddOverlapVulkan_Free(data);
		return NULL;
	}
	omegaVulkanSaveShaders();
	return data;
}

//-------------------------------------------------------------------------------------------

FIRConvAddOverlapVulkan_Data *FIRConvAddOverlapVulkan_Init(const double *firCoeff, int firSize, int outputSize)
{
	return FIRConvAddOverlapVulkan_InitBatch(firCoeff, firSize, outputSize, 1);
}

//-------------------------------------------------------------------------------------------

int FIRConvAddOverlapVulkan_MaxBatch(const FIRConvAddOverlapVulkan_Data *data)
{
	return (data != NULL) ? data->maxBatch : 0;
}

//-------------------------------------------------------------------------------------------

bool FIRConvAddOverlapVulkan_CopyToHost(const FIRConvVulkanBuffer *buffer, float *out, size_t noSamples)
{
	if(buffer == NULL || out == NULL || noSamples > buffer->noOutSamples)
	{
		return false;
	}
	FIRConvAddOverlapVulkan_Data *data = buffer->owner;
	FIRVulkanFilter *filter = static_cast<FIRVulkanFilter *>(data->impl);
	const size_t noBytes = noSamples * sizeof(float);
	if(!noBytes)
	{
		return omegaVulkanWait(buffer->number);
	}
	if(filter->copy.buffer == VK_NULL_HANDLE
		&& !omegaVulkanAllocate(static_cast<size_t>(data->maxBatch) * data->L * sizeof(float), e_vulkanReadback, &filter->copy))
	{
		return false;
	}
	VkCommandBuffer commands = firVulkanBegin(filter);
	if(commands == VK_NULL_HANDLE)
	{
		return false;
	}
	const VkBufferCopy copy{ 0, 0, noBytes };
	vkCmdCopyBuffer(commands, buffer->output, filter->copy.buffer, 1, &copy);
	// The CPU sees it only after a barrier that names the CPU.
	VkMemoryBarrier mb{ VK_STRUCTURE_TYPE_MEMORY_BARRIER };
	mb.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
	mb.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
	vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0, nullptr, 0, nullptr);
	const uint64_t number = firVulkanSubmit(filter, commands);
	if(!number || !omegaVulkanWait(number))
	{
		return false;
	}
	memcpy(out, filter->copy.host, noBytes);
	return true;
}

//-------------------------------------------------------------------------------------------

uint64_t omega::engine::omegaVulkanCopyFIROutput(const FIRConvVulkanBuffer *in, VkBuffer to, size_t offset, size_t noSamples)
{
	if(in == NULL || !in->noOutSamples || !noSamples || noSamples > in->noOutSamples)
	{
		return 0;
	}
	// In a command buffer of the filter, so that freeing the filter waits for it.
	FIRVulkanFilter *filter = static_cast<FIRVulkanFilter *>(in->owner->impl);
	VkCommandBuffer commands = firVulkanBegin(filter);
	if(commands == VK_NULL_HANDLE)
	{
		return 0;
	}
	const VkBufferCopy copy{ 0, offset * sizeof(float), noSamples * sizeof(float) };
	vkCmdCopyBuffer(commands, in->output, to, 1, &copy);
	return firVulkanSubmit(filter, commands);
}

//-------------------------------------------------------------------------------------------

size_t FIRConvAddOverlapVulkan_BytesPerBlock(int firSize, int outputSize)
{
	// in, out and copy L each, the two halves of the y pair N each, Xh N / 2, and VkFFT's
	// own buffers 1.5 N. X, the spectrum of the real transforms, is not counted: the complex
	// transforms, all the player runs, never make it, and it is made on their first plain use.
	const size_t L = (outputSize > 0) ? static_cast<size_t>(outputSize) : 0;
	const size_t N = (L > 0) ? (static_cast<size_t>(firSize) + L - 1) : 0;
	return sizeof(float) * ((3 * L) + (4 * N));
}

//-------------------------------------------------------------------------------------------

int FIRConvAddOverlapVulkan_BatchForBudget(const int *firSizes, const int *outputSizes, int noFilters, int wanted, size_t budgetBytes)
{
	size_t perBlock = 0;

	if(wanted < 1 || firSizes == NULL || outputSizes == NULL || noFilters < 1)
	{
		return 1;
	}
	for(int i = 0; i < noFilters; i++)
	{
		perBlock += FIRConvAddOverlapVulkan_BytesPerBlock(firSizes[i], outputSizes[i]);
	}
	if(perBlock == 0)
	{
		return 1;
	}
	size_t batch = budgetBytes / perBlock;
	if(batch < 1)
	{
		batch = 1;
	}
	if(batch >= static_cast<size_t>(wanted))
	{
		return wanted;
	}
	// The same number of runs with the blocks spread evenly over them.
	const int runs = (wanted + static_cast<int>(batch) - 1) / static_cast<int>(batch);
	return (wanted + runs - 1) / runs;
}

//-------------------------------------------------------------------------------------------
// The host to host functions: a run followed by CopyToHost.
//-------------------------------------------------------------------------------------------

bool FIRConvAddOverlapVulkan_Process(const float *in, float *out, FIRConvAddOverlapVulkan_Data *data)
{
	if(out == NULL)
	{
		return false;
	}
	const FIRConvVulkanBuffer *buffer = firVulkanRun(in, NULL, 1, false, data);
	if(buffer == NULL)
	{
		return false;
	}
	const bool ok = FIRConvAddOverlapVulkan_CopyToHost(buffer, out, static_cast<size_t>(data->L));
	return ok;
}

//-------------------------------------------------------------------------------------------

bool FIRConvAddOverlapVulkan_OctaveUpscale_Process(const float *in, float *out, FIRConvAddOverlapVulkan_Data *data)
{
	if(out == NULL)
	{
		return false;
	}
	const FIRConvVulkanBuffer *buffer = firVulkanRun(in, NULL, 1, true, data);
	if(buffer == NULL)
	{
		return false;
	}
	const bool ok = FIRConvAddOverlapVulkan_CopyToHost(buffer, out, static_cast<size_t>(data->L));
	return ok;
}

//-------------------------------------------------------------------------------------------

bool FIRConvAddOverlapVulkan_OctaveUpscale_ProcessBatch(const float *in, float *out, int noBlocks, FIRConvAddOverlapVulkan_Data *data)
{
	if(out == NULL)
	{
		return false;
	}
	const FIRConvVulkanBuffer *buffer = firVulkanRun(in, NULL, noBlocks, true, data);
	if(buffer == NULL)
	{
		return false;
	}
	const bool ok = FIRConvAddOverlapVulkan_CopyToHost(buffer, out, static_cast<size_t>(noBlocks) * data->L);
	return ok;
}

//-------------------------------------------------------------------------------------------

const FIRConvVulkanBuffer *FIRConvAddOverlapVulkan_OctaveUpscale_Process_HostToDevice(const float *in, FIRConvAddOverlapVulkan_Data *data)
{
	return firVulkanRun(in, NULL, 1, true, data);
}

//-------------------------------------------------------------------------------------------

const FIRConvVulkanBuffer *FIRConvAddOverlapVulkan_OctaveUpscale_ProcessBatch_HostToDevice(const float *in, int noBlocks, FIRConvAddOverlapVulkan_Data *data)
{
	return firVulkanRun(in, NULL, noBlocks, true, data);
}

//-------------------------------------------------------------------------------------------

const FIRConvVulkanBuffer *FIRConvAddOverlapVulkan_OctaveUpscale_Process_Device(const FIRConvVulkanBuffer *in, FIRConvAddOverlapVulkan_Data *data)
{
	return firVulkanRun(NULL, in, 1, true, data);
}

//-------------------------------------------------------------------------------------------

const FIRConvVulkanBuffer *FIRConvAddOverlapVulkan_OctaveUpscale_ProcessBatch_Device(const FIRConvVulkanBuffer *in, int noBlocks, FIRConvAddOverlapVulkan_Data *data)
{
	return firVulkanRun(NULL, in, noBlocks, true, data);
}

//-------------------------------------------------------------------------------------------
#endif
//-------------------------------------------------------------------------------------------
