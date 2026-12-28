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
} // namespace engine
} // namespace omega
//-------------------------------------------------------------------------------------------
#endif
#endif
//-------------------------------------------------------------------------------------------
