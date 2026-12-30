//-------------------------------------------------------------------------------------------
// OmegaVulkanStore.cxx: see OmegaVulkanStore.h.
//-------------------------------------------------------------------------------------------
#if defined(OMEGA_VULKAN)

#include "engine/inc/OmegaVulkanStore.h"

#include <cstdio>

#include <QCryptographicHash>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QSaveFile>

//-------------------------------------------------------------------------------------------
namespace omega
{
namespace engine
{
//-------------------------------------------------------------------------------------------

OmegaVulkanStore::OmegaVulkanStore(const QString& dir, const QString& name, const QByteArray& identity, const QByteArray& driverIdentity) :
	m_identity(identity), m_driverIdentity(identity + ", " + driverIdentity), m_isShaderNew(false), m_isDriverNew(false), m_isWritable(true)
{
	QDir().mkpath(dir);
	m_shadersFile = QDir(dir).filePath("shaders-" + name + ".bin");
	m_driverFile = QDir(dir).filePath("driver-" + name + ".bin");

	QByteArray owner;
	const QByteArray shaders = read(m_shadersFile);
	QDataStream s(shaders);
	s.setVersion(QDataStream::Qt_5_15);
	s >> owner >> m_shaders;
	if(s.status() != QDataStream::Ok)
	{
		m_shaders.clear();
	}
	else if(owner != m_identity)
	{
		// The list of the FFTs that this computer uses is still right, the code is not.
		const QList<QByteArray> keys = m_shaders.keys();
		m_shaders.clear();
		for(const QByteArray& key : keys)
		{
			if(key.startsWith("fft "))
			{
				m_shaders.insert(key, QByteArray());
			}
		}
	}

	const QByteArray driver = read(m_driverFile);
	QDataStream d(driver);
	d.setVersion(QDataStream::Qt_5_15);
	d >> owner >> m_driverCode;
	if(d.status() != QDataStream::Ok || owner != m_driverIdentity)
	{
		m_driverCode.clear();
	}
	m_isDriverNew = m_driverCode.isEmpty();

	for(auto it = m_shaders.constBegin(); it != m_shaders.constEnd(); ++it)
	{
		if(it.key().startsWith("fft ") && (it.value().isEmpty() || m_isDriverNew))
		{
			m_remake.append(it.key());
		}
	}
}

//-------------------------------------------------------------------------------------------

QByteArray OmegaVulkanStore::driverCode() const
{
	std::lock_guard<std::mutex> lock(m_mutex);
	return m_driverCode;
}

//-------------------------------------------------------------------------------------------

QByteArray OmegaVulkanStore::find(const QByteArray& key) const
{
	std::lock_guard<std::mutex> lock(m_mutex);
	return m_shaders.value(key);
}

//-------------------------------------------------------------------------------------------

void OmegaVulkanStore::keep(const QByteArray& key, const QByteArray& code)
{
	std::lock_guard<std::mutex> lock(m_mutex);
	if(key.startsWith("glsl "))
	{
		// Drop the same shader made from an older source.
		const QByteArray name = key.left(key.lastIndexOf(' ') + 1);
		const QList<QByteArray> keys = m_shaders.keys();
		for(const QByteArray& other : keys)
		{
			if(other.startsWith(name))
			{
				m_shaders.remove(other);
			}
		}
	}
	m_shaders.insert(key, code);
	m_isShaderNew = true;
}

//-------------------------------------------------------------------------------------------

QList<QByteArray> OmegaVulkanStore::takeRemake()
{
	std::lock_guard<std::mutex> lock(m_mutex);
	QList<QByteArray> keys;
	keys.swap(m_remake);
	return keys;
}

//-------------------------------------------------------------------------------------------

bool OmegaVulkanStore::save(const QByteArray& driverCode)
{
	std::lock_guard<std::mutex> lock(m_mutex);
	bool res = m_isWritable;
	if(res && m_isShaderNew)
	{
		QByteArray data;
		QDataStream s(&data, QIODevice::WriteOnly);
		s.setVersion(QDataStream::Qt_5_15);
		s << m_identity << m_shaders;
		res = write(m_shadersFile, data);
		m_isShaderNew = !res;
	}
	// The driver adds what it compiles to its code, so the size says if there is something new.
	if(res && !driverCode.isEmpty() && (m_isDriverNew || driverCode.size() != m_driverCode.size()))
	{
		QByteArray data;
		QDataStream s(&data, QIODevice::WriteOnly);
		s.setVersion(QDataStream::Qt_5_15);
		s << m_driverIdentity << driverCode;
		res = write(m_driverFile, data);
		m_isDriverNew = !res;
		m_driverCode = driverCode;
	}
	m_isWritable = res;	// say it once, not for every filter
	return res;
}

//-------------------------------------------------------------------------------------------

bool OmegaVulkanStore::write(const QString& name, const QByteArray& data)
{
	QSaveFile file(name);	// all or nothing: the old file stays if this fails
	const QByteArray hash = QCryptographicHash::hash(data, QCryptographicHash::Sha256);
	const bool res = file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.write(hash) == hash.size() && file.commit();
	if(!res)
	{
		fprintf(stderr, "OmegaVulkan: cannot write %s\n", name.toUtf8().constData());
	}
	return res;
}

//-------------------------------------------------------------------------------------------

QByteArray OmegaVulkanStore::read(const QString& name)
{
	const int c_hashSize = 32;
	QFile file(name);
	QByteArray data;
	if(file.open(QIODevice::ReadOnly))
	{
		data = file.readAll();
		const QByteArray hash = data.right(c_hashSize);
		data.chop(c_hashSize);
		if(hash.size() != c_hashSize || QCryptographicHash::hash(data, QCryptographicHash::Sha256) != hash)
		{
			fprintf(stderr, "OmegaVulkan: %s is damaged\n", name.toUtf8().constData());
			data.clear();
		}
	}
	return data;
}

//-------------------------------------------------------------------------------------------
} // namespace engine
} // namespace omega
//-------------------------------------------------------------------------------------------
#endif
//-------------------------------------------------------------------------------------------
