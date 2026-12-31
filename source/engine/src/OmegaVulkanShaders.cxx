//-------------------------------------------------------------------------------------------
// OmegaVulkanShaders.cxx: compiles the engine's Vulkan shaders, and makes sure at startup that
// they are there. See OmegaVulkanShaders.h, and OmegaVulkanStore.h for the files.
//-------------------------------------------------------------------------------------------
#include "engine/inc/OmegaVulkanShaders.h"

#if defined(OMEGA_VULKAN)

#include "common/inc/SBService.h"
#include "engine/inc/FIRConvolutionAddOverlapVulkan.h"
#include "engine/inc/OmegaVulkanCommon.h"
#include "engine/inc/OmegaVulkanStore.h"
#include "engine/inc/PCMToDSD.h"
#include "engine/inc/SDMTrellisVulkan.h"
#if defined(OMEGA_CUDA)
#include "engine/inc/OmegaCUDACommon.h"
#endif
#if defined(OMEGA_MACOSX)
#include "engine/inc/FIRConvolutionAddOverlapMetal.h"
#endif

#include <glslang/Include/glslang_c_interface.h>
#include <glslang/Public/resource_limits_c.h>

#include <QCryptographicHash>
#include <QFile>

#include <atomic>
#include <cstdio>
#include <memory>
#include <thread>
#include <vector>

//-------------------------------------------------------------------------------------------
namespace omega
{
namespace engine
{
//-------------------------------------------------------------------------------------------

// Raise this when the format of the files, or the way VkFFT is set up, changes.
static const char c_vulkanShaderVersion[] = "BlackOmega Vulkan shaders 3, VkFFT 1.3.4";

static OmegaVulkan *g_shaderVulkan = nullptr;
static std::unique_ptr<OmegaVulkanStore> g_shaderStore;
static std::atomic<int> g_noShadersMade(0);

//-------------------------------------------------------------------------------------------
// What the SPIR-V depends on: us, VkFFT and the limits that VkFFT reads.

static QByteArray omegaVulkanShaderIdentity()
{
	const VkPhysicalDeviceLimits& l = g_shaderVulkan->properties.limits;
	return QByteArray(c_vulkanShaderVersion) + QString(", GPU %1 %2, %3 lanes %4 %5 %6, groups %7 %8 %9, shared ")
		.arg(g_shaderVulkan->properties.vendorID).arg(g_shaderVulkan->properties.deviceID).arg(l.maxComputeWorkGroupInvocations)
		.arg(l.maxComputeWorkGroupSize[0]).arg(l.maxComputeWorkGroupSize[1]).arg(l.maxComputeWorkGroupSize[2])
		.arg(l.maxComputeWorkGroupCount[0]).arg(l.maxComputeWorkGroupCount[1]).arg(l.maxComputeWorkGroupCount[2]).toLatin1()
		+ QByteArray::number(l.maxComputeSharedMemorySize);
}

//-------------------------------------------------------------------------------------------
// What the driver's machine code depends on.

static QByteArray omegaVulkanDriverIdentity()
{
	VkPhysicalDeviceIDProperties id{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES };
	VkPhysicalDeviceProperties2 p{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &id };
	vkGetPhysicalDeviceProperties2(g_shaderVulkan->physicalDevice, &p);
	return "driver " + QByteArray::number(p.properties.driverVersion) + " "
		+ QByteArray(reinterpret_cast<const char *>(id.driverUUID), VK_UUID_SIZE).toHex() + " "
		+ QByteArray(reinterpret_cast<const char *>(p.properties.pipelineCacheUUID), VK_UUID_SIZE).toHex();
}

//-------------------------------------------------------------------------------------------

bool omegaVulkanLoadShaders(OmegaVulkan *vulkan)
{
	g_shaderVulkan = vulkan;
	const QString gpu = QString("%1-%2").arg(vulkan->properties.vendorID, 4, 16, QChar('0')).arg(vulkan->properties.deviceID, 4, 16, QChar('0'));
	g_shaderStore.reset(new OmegaVulkanStore(common::SBService::applicationDataDirectory() + "vulkan", gpu,
		omegaVulkanShaderIdentity(), omegaVulkanDriverIdentity()));

	const QByteArray code = g_shaderStore->driverCode();
	VkPipelineCacheCreateInfo ci{ VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO };
	ci.initialDataSize = static_cast<size_t>(code.size());
	ci.pInitialData = (code.isEmpty()) ? nullptr : code.constData();
	if(vkCreatePipelineCache(vulkan->device, &ci, nullptr, &vulkan->pipelineCache) != VK_SUCCESS)
	{
		fprintf(stderr, "OmegaVulkan: no pipeline cache\n");
		return false;
	}
	return true;
}

//-------------------------------------------------------------------------------------------

QByteArray omegaVulkanFindShader(const QByteArray& key)
{
	return g_shaderStore->find(key);
}

//-------------------------------------------------------------------------------------------

void omegaVulkanKeepShader(const QByteArray& key, const QByteArray& code)
{
	g_shaderStore->keep(key, code);
	g_noShadersMade++;
}

//-------------------------------------------------------------------------------------------

bool omegaVulkanSaveShaders(bool isDriverComplete)
{
	QByteArray code;
	size_t size = 0;
	VkPipelineCache cache = g_shaderVulkan->pipelineCache;
	if(isDriverComplete && vkGetPipelineCacheData(g_shaderVulkan->device, cache, &size, nullptr) == VK_SUCCESS && size > 0)
	{
		code.resize(static_cast<qsizetype>(size));
		// VK_INCOMPLETE: another thread has added something in between. Next time, then.
		if(vkGetPipelineCacheData(g_shaderVulkan->device, cache, &size, code.data()) != VK_SUCCESS)
		{
			size = 0;
		}
		code.resize(static_cast<qsizetype>(size));
	}
	return g_shaderStore->save(code);
}

//-------------------------------------------------------------------------------------------
// The source of a shader. #include "file" is replaced by that file: glslang's C interface makes
// it hard to do otherwise.

static QByteArray omegaVulkanSource(const QByteArray& name, int depth)
{
	QFile file(":/vulkan/resource/vulkan/" + QString::fromLatin1(name));
	if(depth > 4 || !file.open(QIODevice::ReadOnly))
	{
		fprintf(stderr, "OmegaVulkan: no shader source %s\n", name.constData());
		return QByteArray();
	}
	QByteArray source;
	for(const QByteArray& line : file.readAll().split('\n'))
	{
		if(line.startsWith("#include \""))
		{
			const QByteArray part = omegaVulkanSource(line.split('"').at(1), depth + 1);
			if(part.isEmpty())
			{
				return QByteArray();
			}
			source += part;
		}
		else
		{
			source += line + "\n";
		}
	}
	return source;
}

//-------------------------------------------------------------------------------------------

QByteArray omegaVulkanCompile(const char *name)
{
	const QByteArray source = omegaVulkanSource(name, 0);
	if(source.isEmpty())
	{
		return QByteArray();
	}
	const QByteArray key = QByteArray("glsl ") + name + " " + QCryptographicHash::hash(source, QCryptographicHash::Sha256).toHex();
	QByteArray code = omegaVulkanFindShader(key);
	if(!code.isEmpty())
	{
		return code;
	}

	glslang_input_t in = {};
	in.language = GLSLANG_SOURCE_GLSL;
	in.stage = GLSLANG_STAGE_COMPUTE;
	in.client = GLSLANG_CLIENT_VULKAN;
	in.client_version = GLSLANG_TARGET_VULKAN_1_3;
	in.target_language = GLSLANG_TARGET_SPV;
	in.target_language_version = GLSLANG_TARGET_SPV_1_6;
	in.code = source.constData();
	in.default_version = 460;
	in.default_profile = GLSLANG_NO_PROFILE;
	in.messages = static_cast<glslang_messages_t>(GLSLANG_MSG_SPV_RULES_BIT | GLSLANG_MSG_VULKAN_RULES_BIT);
	in.resource = glslang_default_resource();

	omegaVulkanInitGLSLang();
	glslang_shader_t *shader = glslang_shader_create(&in);
	glslang_program_t *program = glslang_program_create();
	if(!glslang_shader_preprocess(shader, &in) || !glslang_shader_parse(shader, &in))
	{
		fprintf(stderr, "OmegaVulkan: %s: %s\n", name, glslang_shader_get_info_log(shader));
	}
	else
	{
		glslang_program_add_shader(program, shader);
		if(!glslang_program_link(program, in.messages))
		{
			fprintf(stderr, "OmegaVulkan: %s: %s\n", name, glslang_program_get_info_log(program));
		}
		else
		{
			glslang_program_SPIRV_generate(program, GLSLANG_STAGE_COMPUTE);
			code = QByteArray(reinterpret_cast<const char *>(glslang_program_SPIRV_get_ptr(program)),
				static_cast<qsizetype>(glslang_program_SPIRV_get_size(program) * sizeof(uint32_t)));
		}
	}
	glslang_program_delete(program);
	glslang_shader_delete(shader);
	if(!code.isEmpty())
	{
		omegaVulkanKeepShader(key, code);
	}
	return code;
}

//-------------------------------------------------------------------------------------------

void omegaVulkanInitGLSLang()
{
	static std::once_flag once;
	std::call_once(once, []() { glslang_initialize_process(); });
}

//-------------------------------------------------------------------------------------------
// Startup
//-------------------------------------------------------------------------------------------

static std::mutex g_prepareMutex;
static std::thread g_prepareThread;
static std::atomic<bool> g_isPrepareStopped(false);

//-------------------------------------------------------------------------------------------

static bool omegaVulkanIsBetterAvailable()
{
#if defined(OMEGA_CUDA)
	if(initCUDAOmega() >= 0)
	{
		return true;
	}
#endif
#if defined(OMEGA_MACOSX)
	if(FIRConvAddOverlapMetal_IsAvailable())
	{
		return true;
	}
#endif
	return false;
}

//-------------------------------------------------------------------------------------------

// The FFTs of the filter banks that the player uses, so that the first track does not wait for
// them. Making each filter once does it. The list is kept with the shaders: once is enough.

static void omegaVulkanPrepareFilterBanks()
{
	const QVector<QPair<int, int> > shapes = PCMToDSD::filterShapesVulkan();
	QByteArray list;
	for(const auto& shape : shapes)
	{
		list += QByteArray::number(shape.first) + "x" + QByteArray::number(shape.second) + " ";
	}
	const QByteArray key("banks");
	if(omegaVulkanFindShader(key) == list)
	{
		return;
	}
	for(const auto& shape : shapes)
	{
		if(g_isPrepareStopped)
		{
			return;
		}
		// The coefficients do not matter.
		std::vector<double> coeff(static_cast<size_t>(shape.first) + 1, 0.0);
		coeff[0] = 1.0;
		FIRConvAddOverlapVulkan_Data *filter = FIRConvAddOverlapVulkan_InitBatch(coeff.data(), shape.first + 1, shape.first, shape.second);
		if(filter == nullptr)
		{
			return;
		}
		FIRConvAddOverlapVulkan_Free(filter);
	}
	omegaVulkanKeepShader(key, list);
}

//-------------------------------------------------------------------------------------------

static void omegaVulkanPrepare(bool isForced)
{
	if((!isForced && omegaVulkanIsBetterAvailable()) || omegaVulkan() == nullptr)
	{
		return;
	}
	// Our own shaders: made with the pipelines of each part of the engine.
	FIRConvAddOverlapVulkan_IsAvailable();
	isSDMTrellisVulkanAvailable();

	const QList<QByteArray> keys = g_shaderStore->takeRemake();
	for(const QByteArray& key : keys)
	{
		if(g_isPrepareStopped)
		{
			break;
		}
		if(key.startsWith("fft "))
		{
			omegaVulkanRemakeFFT(key);
		}
	}
	omegaVulkanPrepareFilterBanks();
	// Stopped halfway: without the driver's file the rest is made at the next start.
	omegaVulkanSaveShaders(!g_isPrepareStopped);
}

//-------------------------------------------------------------------------------------------

void omegaVulkanPrepareShaders(bool isForced)
{
	std::lock_guard<std::mutex> lock(g_prepareMutex);
	if(!g_prepareThread.joinable())
	{
		g_isPrepareStopped = false;
		g_prepareThread = std::thread(omegaVulkanPrepare, isForced);
	}
}

//-------------------------------------------------------------------------------------------

void omegaVulkanFinishShaders()
{
	std::lock_guard<std::mutex> lock(g_prepareMutex);
	if(g_prepareThread.joinable())
	{
		g_isPrepareStopped = true;
		g_prepareThread.join();
	}
}

//-------------------------------------------------------------------------------------------

int testOmegaVulkanPrepareAll()
{
	omegaVulkanPrepare(true);
	return g_noShadersMade;
}

//-------------------------------------------------------------------------------------------

int testOmegaVulkanShadersMade()
{
	return g_noShadersMade;
}

//-------------------------------------------------------------------------------------------
} // namespace engine
} // namespace omega
//-------------------------------------------------------------------------------------------
#else
//-------------------------------------------------------------------------------------------

namespace omega
{
namespace engine
{
void omegaVulkanPrepareShaders(bool) {}
void omegaVulkanFinishShaders() {}
size_t omegaVulkanMemoryUsed() { return 0; }
int testOmegaVulkanPrepareAll() { return 0; }
int testOmegaVulkanShadersMade() { return 0; }
}
}

//-------------------------------------------------------------------------------------------
#endif
//-------------------------------------------------------------------------------------------
