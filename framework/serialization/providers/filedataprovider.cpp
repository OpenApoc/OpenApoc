#include "framework/serialization/providers/filedataprovider.h"
#include "framework/filesystem.h"
#include "framework/logger.h"
#include "library/strings.h"
#include <fstream>

namespace OpenApoc
{
bool FileDataProvider::openArchive(const UString &path, bool write)
{
	archivePath = path;
	if (!write && !fs::exists(path))
	{
		LogWarning("Attempt to open not existing directory \"{0}\"", path);
		return false;
	}
	return true;
}
bool FileDataProvider::readDocument(const UString &path, UString &result)
{
	std::string documentPath = (static_cast<fs::path>(archivePath) / path).string();
	std::ifstream in(documentPath, std::ios::binary | std::ios::ate);
	if (!in)
	{
		LogInfo("File \"{0}\" not found in \"{1}\"", path, archivePath);
		return false;
	}
	// Read it in one go: copying the stream buffer (oss << in.rdbuf()) goes a character at a time
	// in MSVC's library
	const auto size = static_cast<std::streamsize>(in.tellg());
	if (size < 0)
	{
		LogWarning("Failed to read \"{0}\" in \"{1}\"", path, archivePath);
		return false;
	}
	result.resize(static_cast<size_t>(size));
	in.seekg(0);
	in.read(result.data(), size);
	if (in.gcount() != size)
	{
		LogWarning("Failed to read \"{0}\" in \"{1}\"", path, archivePath);
		return false;
	}
	return true;
}

bool FileDataProvider::saveDocument(const UString &path, const UString &contents)
{
	fs::path documentPath = (static_cast<fs::path>(archivePath) / path);
	fs::path directoryPath = documentPath.parent_path();
	if (!fs::exists(directoryPath))
	{
		if (!fs::create_directories(directoryPath))
		{
			LogWarning("Failed to create directory \"{0}\"", directoryPath.string());
			return false;
		}
	}
	std::ofstream out(documentPath.string(), std::ios::binary | std::ios::trunc);
	out << contents;
	return !out.bad();
}
bool FileDataProvider::finalizeSave() { return true; }
} // namespace OpenApoc
