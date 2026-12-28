//-------------------------------------------------------------------------------------------
#ifndef __OMEGA_ENGINE_OMEGAMETALCOMMON_H
#define __OMEGA_ENGINE_OMEGAMETALCOMMON_H
//-------------------------------------------------------------------------------------------
// The Metal device and the command queue that all the Metal code of the engine shares. For
// the engine's own .mm files only: other code sees nothing here.
//
// One queue for everything matters. Metal runs the command buffers of a queue in the order
// they were committed, and keeps the reads of one after the writes of those before it. That
// is what lets the trellis use the output of the FIR filters without waiting for them.
//-------------------------------------------------------------------------------------------
#if defined(OMEGA_MACOSX) && defined(__OBJC__)

#import <Metal/Metal.h>

#include <cstddef>
#include <memory>

#include "engine/inc/FIRConvolutionAddOverlapMetal.h"

//-------------------------------------------------------------------------------------------
namespace omega
{
namespace engine
{
//-------------------------------------------------------------------------------------------

// The device, or nil without a GPU of Apple family 7 or later. Says why on stderr, once.
id<MTLDevice> omegaMetalDevice();

// The queue of that device, or nil.
id<MTLCommandQueue> omegaMetalQueue();

//-------------------------------------------------------------------------------------------
// The output of a FIR filter for other Metal code, without waiting for it. Defined in
// FIRConvolutionAddOverlapMetal.mm.

struct OmegaMetalFIROutput
{
	id<MTLBuffer> buffer;
	size_t noSamples;
	// The run that makes the samples. It keeps what omegaMetalFIRCompleted needs.
	std::shared_ptr<const void> run;
};

// false for a handle without a run.
bool omegaMetalFIROutput(const FIRConvMetalBuffer *handle, OmegaMetalFIROutput *output);

// true if the run, and every run its input came from, has completed without an error.
bool omegaMetalFIRCompleted(const std::shared_ptr<const void>& run);

//-------------------------------------------------------------------------------------------
} // namespace engine
} // namespace omega
//-------------------------------------------------------------------------------------------
#endif
#endif
//-------------------------------------------------------------------------------------------
