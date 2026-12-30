//-------------------------------------------------------------------------------------------
#ifndef __OMEGA_ENGINE_OMEGAVULKANSTORE_H
#define __OMEGA_ENGINE_OMEGAVULKANSTORE_H
//-------------------------------------------------------------------------------------------
// The files that keep the compiled Vulkan shaders. No Vulkan here: it can be tested on any
// computer. For the engine's own Vulkan files and the unit tests.
//
//   shaders-<name>.bin  SPIR-V. Right only for the same identity: this version of the player and
//                       of VkFFT, and the GPU with its limits.
//   driver-<name>.bin   the machine code of the graphics driver. Right only for the same identity
//                       and the same driver identity.
//
// The key of a shader is text. "glsl <file> <hash of the source>" is one of our own, "fft ..." is
// one of VkFFT's, and says all that is needed to make it again. So when a file is out of date the
// list of the FFTs in it is still good: see takeRemake().
//
// Each file ends with the hash of what comes before it: a damaged file counts as missing. A
// file that cannot be written is no error, the shaders are compiled again next time.
//-------------------------------------------------------------------------------------------
#if defined(OMEGA_VULKAN)

#include <mutex>

#include <QByteArray>
#include <QList>
#include <QMap>
#include <QString>

#include "engine/inc/EngineDLL.h"

//-------------------------------------------------------------------------------------------
namespace omega
{
namespace engine
{
//-------------------------------------------------------------------------------------------

class ENGINE_EXPORT OmegaVulkanStore
{
	public:
		// Reads the files in dir, which is made if it is not there.
		OmegaVulkanStore(const QString& dir, const QString& name, const QByteArray& identity, const QByteArray& driverIdentity);

		// The code of the driver for vkCreatePipelineCache, empty if there is none that fits.
		QByteArray driverCode() const;

		QByteArray find(const QByteArray& key) const;	// empty if it has to be compiled
		void keep(const QByteArray& key, const QByteArray& code);

		// The FFTs that this computer uses, and that have to be made again. Empty the next time.
		QList<QByteArray> takeRemake();

		/* Writes what is new. driverCode is that of the driver now, or empty if not all shaders
		   have been made: the driver's file then stays out of date, and the next start goes on. */
		bool save(const QByteArray& driverCode);

	private:
		mutable std::mutex m_mutex;
		QString m_shadersFile;
		QString m_driverFile;
		QByteArray m_identity;
		QByteArray m_driverIdentity;
		QMap<QByteArray, QByteArray> m_shaders;	// without code: has to be made again
		QByteArray m_driverCode;
		QList<QByteArray> m_remake;
		bool m_isShaderNew;
		bool m_isDriverNew;
		bool m_isWritable;

		static bool write(const QString& name, const QByteArray& data);
		static QByteArray read(const QString& name);
};

//-------------------------------------------------------------------------------------------
} // namespace engine
} // namespace omega
//-------------------------------------------------------------------------------------------
#endif
#endif
//-------------------------------------------------------------------------------------------
