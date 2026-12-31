//-------------------------------------------------------------------------------------------
#ifndef __OMEGA_ENGINE_OMEGAVULKANCOMMON_H
#define __OMEGA_ENGINE_OMEGAVULKANCOMMON_H
//-------------------------------------------------------------------------------------------
// The Vulkan device, its one queue, memory, pipelines and compiled shaders, for the engine's
// own Vulkan files only: other code must not include this.
//
// One queue for everything matters. The commands of a queue start in the order they were
// submitted, and a pipeline barrier covers everything submitted before it. That is what lets a
// filter use the output of another, and the trellis that of the filters, without waiting on
// the CPU: every command buffer begins with omegaVulkanBarrier().
//-------------------------------------------------------------------------------------------
#if defined(OMEGA_VULKAN)

#include <volk.h>

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <vector>

#include <QByteArray>

#include "engine/inc/FIRConvolutionAddOverlapVulkan.h"

// The engine builds with default visibility, so every function would end up in the dynamic
// symbol table. The Vulkan glue below is for the engine's own files only: hide it there, so
// that nothing of the Vulkan libraries leaks into the symbol table either. GCC and Clang need
// the attribute; MSVC exports only what it is told to, and there the macro is empty.
#if defined(__GNUC__)
#define OMEGA_VULKAN_HIDDEN __attribute__((visibility("hidden")))
#else
#define OMEGA_VULKAN_HIDDEN
#endif

//-------------------------------------------------------------------------------------------
namespace omega
{
namespace engine
{
//-------------------------------------------------------------------------------------------

struct OmegaVulkan
{
	VkInstance instance;
	VkPhysicalDevice physicalDevice;
	VkDevice device;
	VkQueue queue;
	uint32_t family;
	VkPhysicalDeviceProperties properties;
	VkPhysicalDeviceMemoryProperties memory;
	VkDeviceSize maxAllocation;	// of one buffer
	bool canForceSubgroupSize;
	bool hasSmallInts;	// 8 and 16 bit integers in shaders
	bool hasTimestamps;
	int noSubgroups;	// of 32 lanes that the GPU runs at a time, an estimate for a GPU that does not tell
	VkPipelineCache pipelineCache;
	// Vulkan wants one user at a time for each of these: hold queueMutex.
	std::mutex queueMutex;
	VkCommandPool fftPool;
	VkFence fftFence;
};

// The device, made on first use, or NULL. Says why on stderr, once.
OmegaVulkan *omegaVulkan();

//-------------------------------------------------------------------------------------------
// Work. Every submit gets the next number. Waiting for a number waits for all work up to it.

uint64_t omegaVulkanSubmit(VkCommandBuffer commands);	// 0 on failure
bool omegaVulkanWait(uint64_t number);	// false: the device is lost, nothing works any more

// Everything written before, by any command buffer of the queue, can be read after it.
void omegaVulkanBarrier(VkCommandBuffer commands);

//-------------------------------------------------------------------------------------------

enum OmegaVulkanMemory
{
	e_vulkanDevice,		// for the GPU only
	e_vulkanUpload,		// host points to it: the CPU writes, the GPU reads
	e_vulkanReadback	// host points to it: the GPU writes, the CPU reads
};

struct OmegaVulkanBuffer
{
	VkBuffer buffer = VK_NULL_HANDLE;
	VkDeviceMemory memory = VK_NULL_HANDLE;
	VkDeviceSize size = 0;
	void *host = nullptr;
};

bool omegaVulkanAllocate(size_t noBytes, OmegaVulkanMemory type, OmegaVulkanBuffer *buffer);
void omegaVulkanFree(OmegaVulkanBuffer *buffer);

// The memory of the GPU that this program can use without pushing others out, its own included.
size_t omegaVulkanMemoryBudget();

//-------------------------------------------------------------------------------------------

struct OmegaVulkanPipeline
{
	VkPipeline pipeline = VK_NULL_HANDLE;
	VkPipelineLayout layout = VK_NULL_HANDLE;
	VkDescriptorSetLayout setLayout = VK_NULL_HANDLE;
};

// The pipeline of the resource :/vulkan/resource/vulkan/<name>, with noBuffers storage buffers at
// bindings 0, 1, ... and noConstantBytes of push constants. subgroupSize 0: the driver chooses.
// constants are the values of the shader's "layout(constant_id = 0, 1, ...) const int".
bool omegaVulkanMakePipeline(const char *name, int noBuffers, uint32_t noConstantBytes, uint32_t subgroupSize, OmegaVulkanPipeline *pipeline,
	const std::vector<int32_t>& constants = std::vector<int32_t>());

// Binds the pipeline, its buffers (as many as it was made with) and its constants.
// Hidden: its VkBuffer parameter would otherwise put the name in the dynamic symbol table.
OMEGA_VULKAN_HIDDEN void omegaVulkanBind(VkCommandBuffer commands, const OmegaVulkanPipeline& pipeline, const VkBuffer *buffers, int noBuffers, const void *constants, uint32_t noConstantBytes);

//-------------------------------------------------------------------------------------------
// The compiled shaders. Keys are readable text, they are used to make the shaders again.

// The SPIR-V of the resource :/vulkan/resource/vulkan/<name>, kept or compiled. Empty on failure.
QByteArray omegaVulkanCompile(const char *name);

void omegaVulkanInitGLSLang();	// before the first use of glslang, also by VkFFT

QByteArray omegaVulkanFindShader(const QByteArray& key);	// empty if there is none
void omegaVulkanKeepShader(const QByteArray& key, const QByteArray& code);
bool omegaVulkanLoadShaders(OmegaVulkan *vulkan);	// reads the files, makes pipelineCache
bool omegaVulkanSaveShaders(bool isDriverComplete = true);	// writes what is new

// Makes the FFT of this key again. FIRConvolutionAddOverlapVulkan.cxx.
bool omegaVulkanRemakeFFT(const QByteArray& key);

//-------------------------------------------------------------------------------------------

// Copies the first noSamples samples that a FIR filter made to position offset (in samples) of "to",
// without waiting. The filter can be run again or freed straight away. The number of the submit, 0 on
// failure. FIRConvolutionAddOverlapVulkan.cxx.
uint64_t omegaVulkanCopyFIROutput(const FIRConvVulkanBuffer *in, VkBuffer to, size_t offset, size_t noSamples);

//-------------------------------------------------------------------------------------------
} // namespace engine
} // namespace omega
//-------------------------------------------------------------------------------------------
#endif
#endif
//-------------------------------------------------------------------------------------------
